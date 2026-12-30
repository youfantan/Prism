#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>
#include <d3d11.h>
#include <DirectXTex.h>

#include "../../include/io/cubemap.h"
#include "../../include/render/bootstrap.h"
#include "../../include/render/queue.h"

using namespace Prism;

struct EnvBakeParams {
    std::string hdr_input_path;
    std::string cubemap_output_path;
    std::string export_name;
    std::string dump_dds_path;
    uint32_t cubemap_size { 1024 };
    uint32_t mip_levels { 0 };
};

static uint64_t AlignUp(uint64_t val, uint64_t align) {
    return (val + align - 1) & ~(align - 1);
}

static DirectX::ScratchImage LoadHDRImage(const std::string& path) {
    DirectX::ScratchImage image;
    DirectX::TexMetadata meta {};
    const std::wstring wpath = StringToWString(path);
    const HRESULT hr = DirectX::LoadFromHDRFile(wpath.c_str(), &meta, image);
    if (FAILED(hr) || image.GetImage(0, 0, 0) == nullptr) {
        LFATAL("LoadHDRImage: failed to load HDR file '{}' (hr=0x{:08X})", path, static_cast<uint32_t>(hr));
    }
    return image;
}

static FixedByteBuffer PackImageToBuffer(BufferAllocator& buf_alloc, const DirectX::Image& img) {
    const uint64_t packed_row_bytes = static_cast<uint64_t>(img.width) * (DirectX::BitsPerPixel(img.format) / 8);
    const uint64_t total_bytes = packed_row_bytes * img.height;
    FixedByteBuffer buf(buf_alloc, total_bytes);
    if (img.rowPitch == packed_row_bytes) {
        std::memcpy(buf.Data(), img.pixels, total_bytes);
    } else {
        for (size_t y = 0; y < img.height; ++y) {
            std::memcpy(buf.Data() + y * packed_row_bytes, img.pixels + y * img.rowPitch, packed_row_bytes);
        }
    }
    return buf;
}

static ComPtr<ID3D11Device> CreateBC6HComputeDevice() {
    ComPtr<ID3D11Device> dev;
    constexpr D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &fl, 1, D3D11_SDK_VERSION, &dev, nullptr, nullptr))) {
        LDEBUG("CompressBC6H: initialized D3D11 hardware device for GPU BC6H compression");
    } else {
        LWARN("CompressBC6H: failed to create D3D11 hardware device, falling back to CPU compression");
    }
    return dev;
}

static DirectX::ScratchImage EncodeCubeMapBC6H(const std::vector<FixedByteBuffer>& faces, uint32_t size, uint32_t mip_levels) {
    RUNTIME_ASSERT(faces.size() == 6);
    DirectX::ScratchImage base_cube;
    if (FAILED(base_cube.InitializeCube(DXGI_FORMAT_R16G16B16A16_FLOAT, size, size, 1, 1))) {
        LFATAL("EncodeCubeMapBC6H: failed to initialize cube ScratchImage ({}x{})", size, size);
    }
    const uint64_t packed_row_bytes = static_cast<uint64_t>(size) * 8ull;
    for (size_t face = 0; face < 6; ++face) {
        const DirectX::Image* dst = base_cube.GetImage(0, face, 0);
        const uint8_t* src = faces[face].Data();
        if (dst->rowPitch == packed_row_bytes) {
            std::memcpy(dst->pixels, src, packed_row_bytes * size);
        } else {
            for (uint32_t y = 0; y < size; ++y) {
                std::memcpy(dst->pixels + y * dst->rowPitch, src + y * packed_row_bytes, packed_row_bytes);
            }
        }
    }

    DirectX::ScratchImage mip_chain;
    const DirectX::ScratchImage* compress_src = &base_cube;
    if (mip_levels != 1 && size > 1) {
        constexpr auto filter = DirectX::TEX_FILTER_DEFAULT | DirectX::TEX_FILTER_FORCE_NON_WIC;
        const HRESULT hr = DirectX::GenerateMipMaps(
            base_cube.GetImages(), base_cube.GetImageCount(), base_cube.GetMetadata(), filter, mip_levels, mip_chain);
        if (FAILED(hr)) {
            LFATAL("EncodeCubeMapBC6H: DirectXTex::GenerateMipMaps failed (hr=0x{:08X})", static_cast<uint32_t>(hr));
        }
        compress_src = &mip_chain;
    }

    DirectX::ScratchImage compressed;
    HRESULT hr = E_FAIL;
    if (auto gpu = CreateBC6HComputeDevice()) {
        hr = DirectX::Compress(gpu.Get(), compress_src->GetImages(), compress_src->GetImageCount(), compress_src->GetMetadata(),
            DXGI_FORMAT_BC6H_UF16, DirectX::TEX_COMPRESS_DEFAULT, DirectX::TEX_ALPHA_WEIGHT_DEFAULT, compressed);
        if (FAILED(hr)) LWARN("EncodeCubeMapBC6H: GPU BC6H compression failed (hr=0x{:08X}), falling back to CPU", static_cast<uint32_t>(hr));
    }
    if (FAILED(hr)) {
        hr = DirectX::Compress(compress_src->GetImages(), compress_src->GetImageCount(), compress_src->GetMetadata(),
            DXGI_FORMAT_BC6H_UF16, DirectX::TEX_COMPRESS_PARALLEL, DirectX::TEX_THRESHOLD_DEFAULT, compressed);
        if (FAILED(hr)) LFATAL("EncodeCubeMapBC6H: CPU BC6H compression failed (hr=0x{:08X})", static_cast<uint32_t>(hr));
    }
    return compressed;
}

static void SavePenvFile(const DirectX::ScratchImage& cube, const EnvBakeParams& params) {
    const auto& meta = cube.GetMetadata();
    RUNTIME_ASSERT(meta.arraySize == 6 && meta.width == meta.height);

    PrismModelEnvSerialize::PrismModelEnvDesc desc {
        .version = 1,
        .skybox_desc = {
            .format = UniDataFormat::BC6H_UF16,
            .width = static_cast<uint16_t>(meta.width),
            .mip_levels = static_cast<uint16_t>(meta.mipLevels)
        }
    };
    std::memcpy(desc.name, params.export_name.data(), std::min(params.export_name.size(), sizeof(desc.name) - 1));

    uint64_t offset = sizeof(PrismModelEnvSerialize::PrismModelEnvDesc);
    for (size_t face = 0; face < 6; ++face) {
        uint64_t face_bytes = 0;
        for (size_t mip = 0; mip < meta.mipLevels; ++mip) {
            face_bytes += cube.GetImage(mip, face, 0)->slicePitch;
        }
        RUNTIME_ASSERT(offset + face_bytes <= std::numeric_limits<uint32_t>::max());
        desc.skybox_desc.face_offsets[face] = static_cast<uint32_t>(offset);
        desc.skybox_desc.face_sizes[face] = static_cast<uint32_t>(face_bytes);
        offset += face_bytes;
    }

    std::ofstream out(params.cubemap_output_path, std::ios::out | std::ios::binary);
    if (!out) LFATAL("SavePenvFile: cannot open output file '{}'", params.cubemap_output_path);
    out.write(reinterpret_cast<const char*>(&desc), sizeof(desc));
    for (size_t face = 0; face < 6; ++face) {
        for (size_t mip = 0; mip < meta.mipLevels; ++mip) {
            const DirectX::Image* img = cube.GetImage(mip, face, 0);
            out.write(reinterpret_cast<const char*>(img->pixels), static_cast<std::streamsize>(img->slicePitch));
        }
    }
    if (!out) LFATAL("SavePenvFile: failed while writing '{}'", params.cubemap_output_path);
    LINFO("Saved '{}' ({}x{}, {} mips, BC6H_UF16, {:.2f} MB)", params.cubemap_output_path,
        meta.width, meta.height, meta.mipLevels, static_cast<double>(offset) / (1024.0 * 1024.0));
}

class PrismModelEnvBakery : public PrismEngine {
    const EnvBakeParams& bake_params_;
    ComputePSOHandle cubemap_bake_pso_ {};
    PersistResourceHandle hdr_input_ {};
    PersistResourceHandle cubemap_output_ {};
    BindlessHeap::Handle hdr_input_srv_ {};
    BindlessHeap::Handle cubemap_output_uav_ {};

    FixedByteBuffer LoadShaderBytecode(const std::string& filename) {
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "../shader/env_bakery/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "shader/env_bakery/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), filename)) return std::move(*buf);
        LFATAL("Cannot load compiled shader bytecode '{}'", filename);
        return FixedByteBuffer(GetBufferAllocator(), 0);
    }

public:
    struct CubeMapBakePass {
        struct CubeMapBakeConsts {
            uint32_t input_bindless_offset;
            uint32_t output_bindless_offset;
            uint32_t cubemap_size;
        };

        using EquirectSampler = StaticSamplerBinding<
            0, 0,
            StaticSamplerDesc {
                .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP
            },
            D3D12_SHADER_VISIBILITY_ALL
        >;

        using CubeMapBakeResourceDeps = ComputePipelineResourceDependencies<
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            Const32BitsBinding<CubeMapBakeConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>
        >;

        using CubeMapBakeStaticSamplers = ComputePipelineStaticSamplerDependencies<
            EquirectSampler
        >;

        using CubeMapBakePipelineBindings = ComputePipelineBindings<CubeMapBakeResourceDeps, CubeMapBakeStaticSamplers>;
    };

    PrismModelEnvBakery(const CoreBootstrapParameters& params, const EnvBakeParams& bake_params, const DirectX::Image& hdr_img)
        : PrismEngine(params), bake_params_(bake_params) {
        auto cs_bytecode = LoadShaderBytecode("equirect_to_cubemap_cs.cso");
        cubemap_bake_pso_ = GetComputePipelineManager().CreatePipeline<CubeMapBakePass::CubeMapBakePipelineBindings>(
            "CubeMapBake", [&](D3D12_COMPUTE_PIPELINE_STATE_DESC& desc) {
                desc.CS = {
                    .pShaderBytecode = cs_bytecode.Data(),
                    .BytecodeLength = cs_bytecode.GetReadLimit()
                };
            });

        hdr_input_ = GetRenderGraph().CreatePersistResource("HDRInput",
            ResourceDescHelper::Texture2D(static_cast<uint32_t>(hdr_img.width), static_cast<uint32_t>(hdr_img.height), hdr_img.format, 1));
        cubemap_output_ = GetRenderGraph().CreatePersistResource("CubeMapOutput",
            ResourceDescHelper::TextureCube(bake_params_.cubemap_size, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));

        auto hdr_buf = PackImageToBuffer(GetDMACopyEngine().GetBufferAllocator(), hdr_img);
        auto upload_h = GetDMACopyEngine().UploadTexture(std::move(hdr_buf), hdr_input_, DMACopyEngine::CopyTextureRegionInfo::UploadInfo());
        GetDMACopyEngine().Sync(upload_h);

        hdr_input_srv_ = GetRenderGraph().BindPersistSRV(hdr_input_);
        cubemap_output_uav_ = GetRenderGraph().BindPersistUAV(cubemap_output_, [&](D3D12_UNORDERED_ACCESS_VIEW_DESC& desc) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.Texture2DArray = {
                .MipSlice = 0,
                .FirstArraySlice = 0,
                .ArraySize = 6,
                .PlaneSlice = 0
            };
        });
    }

    void Bake() {
        auto& rg = GetRenderGraph();
        const CubeMapBakePass::CubeMapBakeConsts consts {
            .input_bindless_offset = GetBindlessHeap().GetDescriptorIndex(hdr_input_srv_, 0),
            .output_bindless_offset = GetBindlessHeap().GetDescriptorIndex(cubemap_output_uav_, 0),
            .cubemap_size = bake_params_.cubemap_size
        };
        const uint32_t groups = (bake_params_.cubemap_size + 7u) / 8u;
        rg.AddComputePass([this, consts, groups](ComputePassRecorder& rec) {
            CubeMapBakePass::CubeMapBakePipelineBindings bindings(
                CubeMapBakePass::CubeMapBakeResourceDeps(
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { hdr_input_srv_ }, UniResourceStates::COMPUTE_SHADER_RESOURCE),
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { cubemap_output_uav_ }, UniResourceStates::COMPUTE_UAV),
                    Const32BitsBinding<CubeMapBakePass::CubeMapBakeConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>(consts)
                )
            );
            rec.BindPSO(cubemap_bake_pso_, bindings);
            rec->Dispatch(groups, groups, 6);
            rec.CrossPassTransition(cubemap_output_, UniResourceStates::COMMON);
        });
        rg.Build();
        rg.Execute();
        rg.WaitCurrentFrame();
    }

    std::vector<FixedByteBuffer> DownloadFaces() {
        std::vector<std::future<FixedByteBuffer>> futures;
        futures.reserve(6);
        for (uint32_t face = 0; face < 6; ++face) {
            auto [h, fut] = GetDMACopyEngine().DownloadTexture(cubemap_output_, DMACopyEngine::CopyTextureRegionInfo::DownloadInfo(0, face));
            futures.push_back(std::move(fut));
        }
        std::vector<FixedByteBuffer> faces;
        faces.reserve(6);
        for (auto& fut : futures) faces.push_back(fut.get());
        return faces;
    }
};

static CoreBootstrapParameters BuildCoreParams(const DirectX::Image& hdr_img, uint32_t cubemap_size) {
    const uint64_t hdr_bpp = DirectX::BitsPerPixel(hdr_img.format) / 8;
    const uint64_t hdr_bytes = AlignUp(static_cast<uint64_t>(hdr_img.width) * hdr_bpp, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) * hdr_img.height;
    const uint64_t cubemap_bytes = AlignUp(static_cast<uint64_t>(cubemap_size) * 8ull, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) * cubemap_size * 6ull;
    const uint64_t vram_est = hdr_bytes + cubemap_bytes + (hdr_bytes + cubemap_bytes) / 2ull + (64ull << 20);
    return CoreBootstrapParameters {
        .buffers = 1,
        .parallel_threads_count = 1,
        .graphics_queue_lists = 2,
        .copy_queue_lists = 2,
        .bindless_srv_persist_slots_ = 4,
        .bindless_uav_persist_slots_ = 4,
        .persist_resources_slots_hint = 16,
        .transient_resources_slots_hint = 16,
        .main_tlsf_alloc_size = 64ull << 20,
        .dma_tlsf_alloc_size = std::max(64ull << 20, AlignUp(hdr_bytes + cubemap_bytes + (64ull << 20), 16ull << 20)),
        .dma_upload_ringbuffer_size = std::max(64ull << 20, AlignUp(hdr_bytes + (16ull << 20), 16ull << 20)),
        .dma_download_ringbuffer_size = std::max(64ull << 20, AlignUp(cubemap_bytes + (16ull << 20), 16ull << 20)),
        .persist_resource_size = std::max(64ull << 20, AlignUp(vram_est, 16ull << 20)),
        .transient_upload_size_per_frame = 4ull << 20
    };
}

int main(int argc, char** argv) {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));

    EnvBakeParams bake {};
    ParametersResolver resolver(argc, argv);
    resolver.BindResolveTarget(bake.hdr_input_path, "--input", true, "Usage: --input /path/to/env.hdr");
    resolver.BindResolveTarget(bake.cubemap_output_path, "--output", true, "Usage: --output /path/to/env.penv");
    resolver.BindResolveTarget(bake.export_name, "--export-name", true, "Usage: --export-name env_name (max 31 bytes)");
    resolver.BindResolveTarget(bake.cubemap_size, "--size", false, "Usage: --size 1024 (multiple of 4)");
    resolver.BindResolveTarget(bake.mip_levels, "--mips", false, "Usage: --mips 0 (0 = full mip chain)");
    resolver.BindResolveTarget(bake.dump_dds_path, "--dump-dds", false, "Usage: --dump-dds /path/to/debug.dds");
    resolver.Resolve();

    RUNTIME_ASSERT(bake.export_name.size() <= 31);
    RUNTIME_ASSERT(bake.cubemap_size >= 4 && bake.cubemap_size % 4 == 0);

    LINFO("Loading HDRI '{}'...", bake.hdr_input_path);
    auto hdr_image = LoadHDRImage(bake.hdr_input_path);
    const DirectX::Image* hdr_img = hdr_image.GetImage(0, 0, 0);
    LINFO("Loaded HDRI ({}x{}), baking {}x{} CubeMap...", hdr_img->width, hdr_img->height, bake.cubemap_size, bake.cubemap_size);

    const CoreBootstrapParameters boot = BuildCoreParams(*hdr_img, bake.cubemap_size);
    DirectX::ScratchImage compressed;
    {
        PrismModelEnvBakery bakery(boot, bake, *hdr_img);
        bakery.Bake();
        auto faces = bakery.DownloadFaces();
        LINFO("GPU bake & 6-face readback complete, generating mipmaps and compressing BC6H_UF16...");
        compressed = EncodeCubeMapBC6H(faces, bake.cubemap_size, bake.mip_levels);
    }

    if (!bake.dump_dds_path.empty()) {
        const HRESULT hr = DirectX::SaveToDDSFile(compressed.GetImages(), compressed.GetImageCount(),
            compressed.GetMetadata(), DirectX::DDS_FLAGS_NONE, StringToWString(bake.dump_dds_path).c_str());
        if (FAILED(hr)) LWARN("Failed to save debug DDS '{}' (hr=0x{:08X})", bake.dump_dds_path, static_cast<uint32_t>(hr));
        else LINFO("Saved debug DDS '{}'", bake.dump_dds_path);
    }

    SavePenvFile(compressed, bake);
    return 0;
}

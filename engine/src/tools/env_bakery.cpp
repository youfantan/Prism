#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <vector>
#include <d3d11.h>
#include <DirectXTex.h>

#include "../../include/io/cubemap.h"
#include "../../include/render/bootstrap.h"
#include "../../include/render/queue.h"

#include "../../thirdparty/renderdoc_app.h"

static RENDERDOC_API_1_1_2* TryGetRenderDocAPI() {
    RENDERDOC_API_1_1_2* api = nullptr;
    if (HMODULE mod = GetModuleHandleA("renderdoc.dll")) {
        auto get_api = reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(mod, "RENDERDOC_GetAPI"));
        if (get_api && get_api(eRENDERDOC_API_Version_1_1_2, reinterpret_cast<void**>(&api)) == 1) {
            return api;
        }
    }
    return nullptr;
}

using namespace Prism;

struct EnvBakeParams {
    std::string hdr_input_path;
    std::string cubemap_output_path;
    std::string export_name;
    std::string dump_dds_path;
    std::string dump_irradiance_dds_path;
    std::string dump_prefilter_dds_path;
    uint32_t cubemap_size { 1024 };
    uint32_t irradiance_map_size { 32 };
    uint32_t prefiltered_env_map_size { 256 };
    uint32_t prefiltered_mip_levels { 6 };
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
    if (meta.format == DXGI_FORMAT_R32G32B32A32_FLOAT) {
        const DirectX::Image* base = image.GetImage(0, 0, 0);
        for (size_t y = 0; y < base->height; ++y) {
            auto* row = reinterpret_cast<float*>(base->pixels + y * base->rowPitch);
            for (size_t x = 0; x < base->width * 4; ++x) {
                if (!std::isfinite(row[x]) || row[x] < 0.0f) row[x] = 0.0f;
            }
        }
    }
    if (meta.width > 1 || meta.height > 1) {
        DirectX::ScratchImage mip_chain;
        constexpr auto filter = DirectX::TEX_FILTER_BOX | DirectX::TEX_FILTER_WRAP_U | DirectX::TEX_FILTER_FORCE_NON_WIC;
        const HRESULT mip_hr = DirectX::GenerateMipMaps(
            image.GetImages(), image.GetImageCount(), image.GetMetadata(), filter, 0, mip_chain);
        if (FAILED(mip_hr)) {
            LFATAL("LoadHDRImage: DirectXTex::GenerateMipMaps failed for '{}' (hr=0x{:08X})", path, static_cast<uint32_t>(mip_hr));
        }
        return mip_chain;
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

static DirectX::ScratchImage BuildCubeMapFP16(const std::vector<FixedByteBuffer>& faces, uint32_t size) {
    RUNTIME_ASSERT(faces.size() == 6);
    DirectX::ScratchImage cube;
    if (FAILED(cube.InitializeCube(DXGI_FORMAT_R16G16B16A16_FLOAT, size, size, 1, 1))) {
        LFATAL("BuildCubeMapFP16: failed to initialize cube ScratchImage ({}x{})", size, size);
    }
    const uint64_t packed_row_bytes = static_cast<uint64_t>(size) * 8ull;
    for (size_t face = 0; face < 6; ++face) {
        const DirectX::Image* dst = cube.GetImage(0, face, 0);
        const uint8_t* src = faces[face].Data();
        if (dst->rowPitch == packed_row_bytes) {
            std::memcpy(dst->pixels, src, packed_row_bytes * size);
        } else {
            for (uint32_t y = 0; y < size; ++y) {
                std::memcpy(dst->pixels + y * dst->rowPitch, src + y * packed_row_bytes, packed_row_bytes);
            }
        }
    }
    return cube;
}

static DirectX::ScratchImage CompressCubeMapBC6H(const DirectX::ScratchImage& src_fp16) {
    DirectX::ScratchImage compressed;
    HRESULT hr = E_FAIL;
    if (auto gpu = CreateBC6HComputeDevice()) {
        hr = DirectX::Compress(gpu.Get(), src_fp16.GetImages(), src_fp16.GetImageCount(), src_fp16.GetMetadata(),
            DXGI_FORMAT_BC6H_UF16, DirectX::TEX_COMPRESS_DEFAULT, DirectX::TEX_ALPHA_WEIGHT_DEFAULT, compressed);
        if (FAILED(hr)) LWARN("CompressCubeMapBC6H: GPU BC6H compression failed (hr=0x{:08X}), falling back to CPU", static_cast<uint32_t>(hr));
    }
    if (FAILED(hr)) {
        hr = DirectX::Compress(src_fp16.GetImages(), src_fp16.GetImageCount(), src_fp16.GetMetadata(),
            DXGI_FORMAT_BC6H_UF16, DirectX::TEX_COMPRESS_PARALLEL, DirectX::TEX_THRESHOLD_DEFAULT, compressed);
        if (FAILED(hr)) LFATAL("CompressCubeMapBC6H: CPU BC6H compression failed (hr=0x{:08X})", static_cast<uint32_t>(hr));
    }
    return compressed;
}

static DirectX::ScratchImage EncodeCubeMapBC6H(const std::vector<FixedByteBuffer>& faces, uint32_t size, uint32_t mip_levels) {
    DirectX::ScratchImage base_cube = BuildCubeMapFP16(faces, size);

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
    return CompressCubeMapBC6H(*compress_src);
}

static void SavePenvFile(const DirectX::ScratchImage& skybox, const DirectX::ScratchImage* irradiance,
    const DirectX::ScratchImage* prefiltered, const EnvBakeParams& params) {
    PrismModelEnvSerialize::PrismModelEnvDesc desc { .version = 1 };
    std::memcpy(desc.name, params.export_name.data(), std::min(params.export_name.size(), sizeof(desc.name) - 1));

    uint64_t offset = sizeof(PrismModelEnvSerialize::PrismModelEnvDesc);
    auto fill_desc = [&](PrismModelEnvSerialize::PrismCubeMapDesc& out_desc, const DirectX::ScratchImage& cube, UniDataFormat fmt) {
        const auto& meta = cube.GetMetadata();
        RUNTIME_ASSERT(meta.arraySize == 6 && meta.width == meta.height);
        out_desc.format = fmt;
        out_desc.width = static_cast<uint16_t>(meta.width);
        out_desc.mip_levels = static_cast<uint16_t>(meta.mipLevels);
        for (size_t face = 0; face < 6; ++face) {
            uint64_t face_bytes = 0;
            for (size_t mip = 0; mip < meta.mipLevels; ++mip) face_bytes += cube.GetImage(mip, face, 0)->slicePitch;
            RUNTIME_ASSERT(offset + face_bytes <= std::numeric_limits<uint32_t>::max());
            out_desc.face_offsets[face] = static_cast<uint32_t>(offset);
            out_desc.face_sizes[face] = static_cast<uint32_t>(face_bytes);
            offset += face_bytes;
        }
    };

    fill_desc(desc.skybox_desc, skybox, UniDataFormat::BC6H_UF16);
    if (irradiance != nullptr) fill_desc(desc.irradiance_map_desc, *irradiance, UniDataFormat::R16G16B16A16_FLOAT);
    if (prefiltered != nullptr) fill_desc(desc.prefiltered_env_map_desc, *prefiltered, UniDataFormat::BC6H_UF16);

    std::ofstream out(params.cubemap_output_path, std::ios::out | std::ios::binary);
    if (!out) LFATAL("SavePenvFile: cannot open output file '{}'", params.cubemap_output_path);
    out.write(reinterpret_cast<const char*>(&desc), sizeof(desc));

    auto write_cube = [&](const DirectX::ScratchImage& cube) {
        const auto& meta = cube.GetMetadata();
        for (size_t face = 0; face < 6; ++face) {
            for (size_t mip = 0; mip < meta.mipLevels; ++mip) {
                const DirectX::Image* img = cube.GetImage(mip, face, 0);
                out.write(reinterpret_cast<const char*>(img->pixels), static_cast<std::streamsize>(img->slicePitch));
            }
        }
    };
    write_cube(skybox);
    if (irradiance != nullptr) write_cube(*irradiance);
    if (prefiltered != nullptr) write_cube(*prefiltered);
    if (!out) LFATAL("SavePenvFile: failed while writing '{}'", params.cubemap_output_path);

    LINFO("Saved '{}' (SkyBox {}x{} {} mips BC6H_UF16, Irradiance {}x{} FP16, Prefiltered {}x{} {} mips BC6H_UF16, {:.2f} MB)",
        params.cubemap_output_path, desc.skybox_desc.width, desc.skybox_desc.width, desc.skybox_desc.mip_levels,
        desc.irradiance_map_desc.width, desc.irradiance_map_desc.width,
        desc.prefiltered_env_map_desc.width, desc.prefiltered_env_map_desc.width, desc.prefiltered_env_map_desc.mip_levels,
        static_cast<double>(offset) / (1024.0 * 1024.0));
}

class PrismModelEnvBakery : public PrismEngine {
    const EnvBakeParams& bake_params_;
    uint32_t cubemap_mip_levels_ {};
    uint32_t hdr_height_ {};
    uint32_t hdr_mip_levels_ {};
    ComputePSOHandle cubemap_bake_pso_ {};
    ComputePSOHandle irradiance_bake_pso_ {};
    ComputePSOHandle prefiltered_env_bake_pso_ {};
    PersistResourceHandle hdr_input_ {};
    PersistResourceHandle cubemap_ {};
    PersistResourceHandle irradiance_map_ {};
    PersistResourceHandle prefiltered_env_map_ {};
    BindlessHeap::Handle hdr_input_srv_ {};
    std::vector<BindlessHeap::Handle> cubemap_output_uavs_;
    BindlessHeap::Handle cubemap_input_srv_ {};
    BindlessHeap::Handle irradiance_output_uav_ {};
    std::vector<BindlessHeap::Handle> prefiltered_env_output_uavs_;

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
            uint32_t mip_size;
            float hdr_mip_level;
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

        using ConstsBinding = Const32BitsBinding<CubeMapBakeConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
        using CubeMapBakeResourceDeps = ComputePipelineResourceDependencies<
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            ConstsBinding
        >;

        using CubeMapBakeStaticSamplers = ComputePipelineStaticSamplerDependencies<
            EquirectSampler
        >;

        using CubeMapBakePipelineBindings = ComputePipelineBindings<CubeMapBakeResourceDeps, CubeMapBakeStaticSamplers>;
        static constexpr uint32_t kConstsRPI = CubeMapBakeResourceDeps::RootParamIndex<ConstsBinding>();
    };

    struct IrradianceBakePass {
        struct IrradianceBakeConsts {
            uint32_t input_cubemap_bindless_offset;
            uint32_t input_cubemap_size;
            uint32_t output_irradiance_bindless_offset;
            uint32_t output_irradiance_size;
        };

        using IrradianceBakeStaticSamplerDeps = ComputePipelineStaticSamplerDependencies<
            LinearClampSampler<0, 0, D3D12_SHADER_VISIBILITY_ALL>
        >;

        using IrradianceBakeResourceDeps = ComputePipelineResourceDependencies<
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            Const32BitsBinding<IrradianceBakeConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>
        >;
        using IrradianceBakePipelineBindings = ComputePipelineBindings<IrradianceBakeResourceDeps, IrradianceBakeStaticSamplerDeps>;
    };

    struct PrefilteredEnvBakePass {
        struct PrefilteredEnvBakeConsts {
            uint32_t src_cubemap_offset;
            uint32_t src_cubemap_size;
            uint32_t dst_prefilter_offset;
            uint32_t mip_size;
            float roughness;
            uint32_t sample_count;
        };

        using ConstsBinding = Const32BitsBinding<PrefilteredEnvBakeConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
        using PrefilteredEnvBakeStaticSamplerDeps = ComputePipelineStaticSamplerDependencies<
            LinearClampSampler<0, 0, D3D12_SHADER_VISIBILITY_ALL>
        >;
        using PrefilteredEnvBakeResourceDeps = ComputePipelineResourceDependencies<
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            ConstsBinding
        >;
        using PrefilteredEnvBakePipelineBindings = ComputePipelineBindings<PrefilteredEnvBakeResourceDeps, PrefilteredEnvBakeStaticSamplerDeps>;
        static constexpr uint32_t kConstsRPI = PrefilteredEnvBakeResourceDeps::RootParamIndex<ConstsBinding>();
    };

    PrismModelEnvBakery(const CoreBootstrapParameters& params, const EnvBakeParams& bake_params, const DirectX::ScratchImage& hdr_mips)
        : PrismEngine(params), bake_params_(bake_params),
          cubemap_mip_levels_(std::bit_width(bake_params_.cubemap_size)),
          hdr_height_(static_cast<uint32_t>(hdr_mips.GetMetadata().height)),
          hdr_mip_levels_(static_cast<uint32_t>(hdr_mips.GetMetadata().mipLevels)) {
        const auto& hdr_meta = hdr_mips.GetMetadata();
        auto cubemap_shader_buf = LoadShaderBytecode("equirect_to_cubemap_cs.cso");
        cubemap_bake_pso_ = GetComputePipelineManager().CreatePipeline<CubeMapBakePass::CubeMapBakePipelineBindings>(
            "CubeMapBake", [&](D3D12_COMPUTE_PIPELINE_STATE_DESC& desc) {
                desc.CS = {
                    .pShaderBytecode = cubemap_shader_buf.Data(),
                    .BytecodeLength = cubemap_shader_buf.GetReadLimit()
                };
            });
        auto irradiance_bake_shader_buf = LoadShaderBytecode("irradiance_bake.cso");
        irradiance_bake_pso_ = GetComputePipelineManager().CreatePipeline<IrradianceBakePass::IrradianceBakePipelineBindings>(
            "IrradianceMapBake", [&](D3D12_COMPUTE_PIPELINE_STATE_DESC& desc) {
                desc.CS = {
                    .pShaderBytecode = irradiance_bake_shader_buf.Data(),
                    .BytecodeLength = irradiance_bake_shader_buf.GetReadLimit()
                };
            });
        auto prefilter_bake_shader_buf = LoadShaderBytecode("prefilter_env_cs.cso");
        prefiltered_env_bake_pso_ = GetComputePipelineManager().CreatePipeline<PrefilteredEnvBakePass::PrefilteredEnvBakePipelineBindings>(
            "PrefilteredEnvBake", [&](D3D12_COMPUTE_PIPELINE_STATE_DESC& desc) {
                desc.CS = {
                    .pShaderBytecode = prefilter_bake_shader_buf.Data(),
                    .BytecodeLength = prefilter_bake_shader_buf.GetReadLimit()
                };
            });

        hdr_input_ = GetRenderGraph().CreatePersistResource("HDRInput",
            ResourceDescHelper::Texture2D(static_cast<uint32_t>(hdr_meta.width), static_cast<uint32_t>(hdr_meta.height),
                hdr_meta.format, static_cast<uint16_t>(hdr_meta.mipLevels)));
        cubemap_ = GetRenderGraph().CreatePersistResource("CubeMap",
            ResourceDescHelper::TextureCube(bake_params_.cubemap_size, DXGI_FORMAT_R16G16B16A16_FLOAT,
                static_cast<uint16_t>(cubemap_mip_levels_), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
        irradiance_map_ = GetRenderGraph().CreatePersistResource("IrradianceMap",
            ResourceDescHelper::TextureCube(bake_params_.irradiance_map_size, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
        prefiltered_env_map_ = GetRenderGraph().CreatePersistResource("PrefilteredEnvMap",
            ResourceDescHelper::TextureCube(bake_params_.prefiltered_env_map_size, DXGI_FORMAT_R16G16B16A16_FLOAT,
                static_cast<uint16_t>(bake_params_.prefiltered_mip_levels), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
        for (uint32_t mip = 0; mip < hdr_mip_levels_; ++mip) {
            auto hdr_buf = PackImageToBuffer(GetDMACopyEngine().GetBufferAllocator(), *hdr_mips.GetImage(mip, 0, 0));
            GetDMACopyEngine().UploadTexture(std::move(hdr_buf), hdr_input_, DMACopyEngine::CopyTextureRegionInfo::UploadInfo(0, mip));
        }
        GetDMACopyEngine().Flush();

        hdr_input_srv_ = GetRenderGraph().BindPersistSRV(hdr_input_);
        cubemap_output_uavs_.reserve(cubemap_mip_levels_);
        for (uint32_t mip = 0; mip < cubemap_mip_levels_; ++mip) {
            cubemap_output_uavs_.push_back(GetRenderGraph().BindPersistUAV(cubemap_, [mip](D3D12_UNORDERED_ACCESS_VIEW_DESC& desc) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
                desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                desc.Texture2DArray = {
                    .MipSlice = mip,
                    .FirstArraySlice = 0,
                    .ArraySize = 6,
                    .PlaneSlice = 0
                };
            }));
        }
        cubemap_input_srv_ = GetRenderGraph().BindPersistSRV(cubemap_, [this](D3D12_SHADER_RESOURCE_VIEW_DESC& desc) {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.TextureCube = {
                .MostDetailedMip = 0,
                .MipLevels = cubemap_mip_levels_,
                .ResourceMinLODClamp = 0.0f
            };
        });
        irradiance_output_uav_ = GetRenderGraph().BindPersistUAV(irradiance_map_, [&](D3D12_UNORDERED_ACCESS_VIEW_DESC& desc) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.Texture2DArray = {
                .MipSlice = 0,
                .FirstArraySlice = 0,
                .ArraySize = 6,
                .PlaneSlice = 0
            };
        });
        prefiltered_env_output_uavs_.reserve(bake_params_.prefiltered_mip_levels);
        for (uint32_t mip = 0; mip < bake_params_.prefiltered_mip_levels; ++mip) {
            prefiltered_env_output_uavs_.push_back(GetRenderGraph().BindPersistUAV(prefiltered_env_map_, [mip](D3D12_UNORDERED_ACCESS_VIEW_DESC& desc) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
                desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                desc.Texture2DArray = {
                    .MipSlice = mip,
                    .FirstArraySlice = 0,
                    .ArraySize = 6,
                    .PlaneSlice = 0
                };
            }));
        }
    }

    void Bake() {
        auto& rg = GetRenderGraph();
        const uint32_t hdr_srv_idx = GetBindlessHeap().GetDescriptorIndex(hdr_input_srv_, 0);
        const uint32_t cube_srv_idx = GetBindlessHeap().GetDescriptorIndex(cubemap_input_srv_, 0);
        const IrradianceBakePass::IrradianceBakeConsts irradiancebake_consts {
            .input_cubemap_bindless_offset = cube_srv_idx,
            .input_cubemap_size = bake_params_.cubemap_size,
            .output_irradiance_bindless_offset = GetBindlessHeap().GetDescriptorIndex(irradiance_output_uav_),
            .output_irradiance_size = bake_params_.irradiance_map_size
        };
        rg.AddComputePass([this, hdr_srv_idx](ComputePassRecorder& rec) {
            CubeMapBakePass::CubeMapBakePipelineBindings bindings(
                CubeMapBakePass::CubeMapBakeResourceDeps(
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { hdr_input_srv_ }, UniResourceStates::COMPUTE_SHADER_RESOURCE),
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), cubemap_output_uavs_, UniResourceStates::COMPUTE_UAV),
                    CubeMapBakePass::ConstsBinding {}
                )
            );
            rec.BindPSO(cubemap_bake_pso_, bindings);
            const float hdr_max_mip = static_cast<float>(hdr_mip_levels_ - 1u);
            for (uint32_t mip = 0; mip < cubemap_mip_levels_; ++mip) {
                const uint32_t mip_size = std::max(1u, bake_params_.cubemap_size >> mip);
                const float hdr_mip = std::clamp(std::log2(static_cast<float>(hdr_height_) / (2.0f * static_cast<float>(mip_size))), 0.0f, hdr_max_mip);
                const CubeMapBakePass::CubeMapBakeConsts consts {
                    .input_bindless_offset = hdr_srv_idx,
                    .output_bindless_offset = GetBindlessHeap().GetDescriptorIndex(cubemap_output_uavs_[mip], 0),
                    .mip_size = mip_size,
                    .hdr_mip_level = hdr_mip
                };
                const uint32_t groups = (mip_size + 7u) / 8u;
                rec->BindPushConstants(CubeMapBakePass::kConstsRPI, consts);
                rec->Dispatch(groups, groups, 6);
            }
            rec.CrossPassTransition(cubemap_, UniResourceStates::COMPUTE_SHADER_RESOURCE);
        });
        rg.AddComputePass([this, irradiancebake_consts](ComputePassRecorder& rec) {
            IrradianceBakePass::IrradianceBakePipelineBindings bindings(
                IrradianceBakePass::IrradianceBakeResourceDeps(
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { cubemap_input_srv_ }, UniResourceStates::COMPUTE_SHADER_RESOURCE),
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { irradiance_output_uav_ }, UniResourceStates::COMPUTE_UAV),
                    Const32BitsBinding<IrradianceBakePass::IrradianceBakeConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>(irradiancebake_consts)
                )
            );
            const uint32_t groups = (bake_params_.irradiance_map_size + 7u) / 8u;
            rec.BindPSO(irradiance_bake_pso_, bindings);
            rec->Dispatch(groups, groups, 6);
            rec.CrossPassTransition(irradiance_map_, UniResourceStates::COMMON);
        });
        rg.AddComputePass([this, cube_srv_idx](ComputePassRecorder& rec) {
            PrefilteredEnvBakePass::PrefilteredEnvBakePipelineBindings bindings(
                PrefilteredEnvBakePass::PrefilteredEnvBakeResourceDeps(
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { cubemap_input_srv_ }, UniResourceStates::COMPUTE_SHADER_RESOURCE),
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), prefiltered_env_output_uavs_, UniResourceStates::COMPUTE_UAV),
                    PrefilteredEnvBakePass::ConstsBinding {}
                )
            );
            rec.BindPSO(prefiltered_env_bake_pso_, bindings);
            const uint32_t mip_count = bake_params_.prefiltered_mip_levels;
            for (uint32_t mip = 0; mip < mip_count; ++mip) {
                const uint32_t mip_size = std::max(1u, bake_params_.prefiltered_env_map_size >> mip);
                const float roughness = mip_count > 1u ? static_cast<float>(mip) / static_cast<float>(mip_count - 1u) : 0.0f;
                const PrefilteredEnvBakePass::PrefilteredEnvBakeConsts consts {
                    .src_cubemap_offset = cube_srv_idx,
                    .src_cubemap_size = bake_params_.cubemap_size,
                    .dst_prefilter_offset = GetBindlessHeap().GetDescriptorIndex(prefiltered_env_output_uavs_[mip], 0),
                    .mip_size = mip_size,
                    .roughness = roughness,
                    .sample_count = 1024u
                };
                const uint32_t groups = (mip_size + 7u) / 8u;
                rec->BindPushConstants(PrefilteredEnvBakePass::kConstsRPI, consts);
                rec->Dispatch(groups, groups, 6);
            }
            rec.CrossPassTransition(cubemap_, UniResourceStates::COMMON);
            rec.CrossPassTransition(prefiltered_env_map_, UniResourceStates::COMMON);
        });
        rg.Build();
        rg.Execute();
        rg.WaitCurrentFrame();
    }

    PersistResourceHandle GetCubeMap() {
        return cubemap_;
    }

    PersistResourceHandle GetIrradianceMap() {
        return irradiance_map_;
    }

    PersistResourceHandle GetPrefilteredMap() {
        return prefiltered_env_map_;
    }

    std::vector<FixedByteBuffer> DownloadFaces(PersistResourceHandle res, uint32_t mip = 0) {
        const uint32_t mip_levels = res->desc.MipLevels;
        std::vector<std::future<FixedByteBuffer>> futures;
        futures.reserve(6);
        for (uint32_t face = 0; face < 6; ++face) {
            const uint32_t sub = mip + face * mip_levels;
            auto [h, fut] = GetDMACopyEngine().DownloadTexture(res, DMACopyEngine::CopyTextureRegionInfo::DownloadInfo(0, sub));
            futures.push_back(std::move(fut));
        }
        std::vector<FixedByteBuffer> faces;
        faces.reserve(6);
        for (auto& fut : futures) faces.push_back(fut.get());
        return faces;
    }

    DirectX::ScratchImage DownloadCubeMapFP16(PersistResourceHandle res) {
        const uint32_t base_size = static_cast<uint32_t>(res->desc.Width);
        const uint32_t mip_levels = res->desc.MipLevels;
        DirectX::ScratchImage cube;
        if (FAILED(cube.InitializeCube(DXGI_FORMAT_R16G16B16A16_FLOAT, base_size, base_size, 1, mip_levels))) {
            LFATAL("DownloadCubeMapFP16: failed to initialize cube ScratchImage ({}x{}, {} mips)", base_size, base_size, mip_levels);
        }
        for (uint32_t mip = 0; mip < mip_levels; ++mip) {
            auto faces = DownloadFaces(res, mip);
            const uint32_t mip_size = std::max(1u, base_size >> mip);
            const uint64_t packed_row_bytes = static_cast<uint64_t>(mip_size) * 8ull;
            for (size_t face = 0; face < 6; ++face) {
                const DirectX::Image* dst = cube.GetImage(mip, face, 0);
                const uint8_t* src = faces[face].Data();
                if (dst->rowPitch == packed_row_bytes) {
                    std::memcpy(dst->pixels, src, packed_row_bytes * mip_size);
                } else {
                    for (uint32_t y = 0; y < mip_size; ++y) {
                        std::memcpy(dst->pixels + y * dst->rowPitch, src + y * packed_row_bytes, packed_row_bytes);
                    }
                }
            }
        }
        return cube;
    }
};

static CoreBootstrapParameters BuildCoreParams(const DirectX::Image& hdr_img, uint32_t cubemap_size) {
    const uint64_t hdr_bpp = DirectX::BitsPerPixel(hdr_img.format) / 8;
    const uint64_t hdr_base_bytes = AlignUp(static_cast<uint64_t>(hdr_img.width) * hdr_bpp, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) * hdr_img.height;
    const uint64_t hdr_bytes = hdr_base_bytes + hdr_base_bytes / 2ull;
    const uint64_t cubemap_base_bytes = AlignUp(static_cast<uint64_t>(cubemap_size) * 8ull, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) * cubemap_size * 6ull;
    const uint64_t cubemap_bytes = cubemap_base_bytes + cubemap_base_bytes / 2ull;
    const uint64_t vram_est = hdr_bytes + cubemap_bytes + (hdr_bytes + cubemap_bytes) / 2ull + (64ull << 20);
    return CoreBootstrapParameters {
        .buffers = 1,
        .parallel_threads_count = 1,
        .graphics_queue_lists = 2,
        .copy_queue_lists = 2,
        .bindless_srv_persist_slots_ = 16,
        .bindless_uav_persist_slots_ = 32,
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
    resolver.BindResolveTarget(bake.irradiance_map_size, "--irradiance-size", false, "Usage: --irradiance-size 32");
    resolver.BindResolveTarget(bake.prefiltered_env_map_size, "--prefilter-size", false, "Usage: --prefilter-size 256 (multiple of 4)");
    resolver.BindResolveTarget(bake.prefiltered_mip_levels, "--prefilter-mips", false, "Usage: --prefilter-mips 6");
    resolver.BindResolveTarget(bake.mip_levels, "--mips", false, "Usage: --mips 0 (0 = full mip chain)");
    resolver.BindResolveTarget(bake.dump_dds_path, "--dump-dds", false, "Usage: --dump-dds /path/to/debug.dds");
    resolver.BindResolveTarget(bake.dump_irradiance_dds_path, "--dump-irradiance-dds", false, "Usage: --dump-irradiance-dds /path/to/irr.dds");
    resolver.BindResolveTarget(bake.dump_prefilter_dds_path, "--dump-prefilter-dds", false, "Usage: --dump-prefilter-dds /path/to/prefilter.dds");
    resolver.Resolve();

    RUNTIME_ASSERT(bake.export_name.size() <= 31);
    RUNTIME_ASSERT(bake.cubemap_size >= 4 && bake.cubemap_size % 4 == 0);
    RUNTIME_ASSERT(bake.irradiance_map_size >= 4);
    RUNTIME_ASSERT(bake.prefiltered_env_map_size >= 4 && bake.prefiltered_env_map_size % 4 == 0);
    RUNTIME_ASSERT(bake.prefiltered_mip_levels >= 1 && (bake.prefiltered_env_map_size >> (bake.prefiltered_mip_levels - 1)) >= 4);

    LINFO("Loading HDRI '{}'...", bake.hdr_input_path);
    auto hdr_image = LoadHDRImage(bake.hdr_input_path);
    const DirectX::Image* hdr_img = hdr_image.GetImage(0, 0, 0);
    LINFO("Loaded HDRI ({}x{}), baking {}x{} CubeMap, {}x{} IrradianceMap & {}x{} ({} mips) PrefilteredEnvMap...",
        hdr_img->width, hdr_img->height, bake.cubemap_size, bake.cubemap_size,
        bake.irradiance_map_size, bake.irradiance_map_size,
        bake.prefiltered_env_map_size, bake.prefiltered_env_map_size, bake.prefiltered_mip_levels);

    const CoreBootstrapParameters boot = BuildCoreParams(*hdr_img, bake.cubemap_size);
    DirectX::ScratchImage compressed_cubemap;
    DirectX::ScratchImage irradiance_map;
    DirectX::ScratchImage compressed_prefiltered;
    {
        PrismModelEnvBakery bakery(boot, bake, hdr_image);
        auto* render_doc_api = TryGetRenderDocAPI();
        {
            if (render_doc_api) render_doc_api->StartFrameCapture(nullptr, nullptr);
            bakery.Bake();
            if (render_doc_api) render_doc_api->EndFrameCapture(nullptr, nullptr);
        }
        auto cubemap_faces = bakery.DownloadFaces(bakery.GetCubeMap());
        auto irradiance_faces = bakery.DownloadFaces(bakery.GetIrradianceMap());
        auto prefiltered_fp16 = bakery.DownloadCubeMapFP16(bakery.GetPrefilteredMap());
        LINFO("GPU bake & readback complete, compressing SkyBox & PrefilteredEnvMap BC6H_UF16 and packing IrradianceMap FP16...");
        compressed_cubemap = EncodeCubeMapBC6H(cubemap_faces, bake.cubemap_size, bake.mip_levels);
        irradiance_map = BuildCubeMapFP16(irradiance_faces, bake.irradiance_map_size);
        compressed_prefiltered = CompressCubeMapBC6H(prefiltered_fp16);
    }

    if (!bake.dump_dds_path.empty()) {
        const HRESULT hr = DirectX::SaveToDDSFile(compressed_cubemap.GetImages(), compressed_cubemap.GetImageCount(),
            compressed_cubemap.GetMetadata(), DirectX::DDS_FLAGS_NONE, StringToWString(bake.dump_dds_path).c_str());
        if (FAILED(hr)) LWARN("Failed to save debug DDS '{}' (hr=0x{:08X})", bake.dump_dds_path, static_cast<uint32_t>(hr));
        else LINFO("Saved debug DDS '{}'", bake.dump_dds_path);
    }
    if (!bake.dump_irradiance_dds_path.empty()) {
        const HRESULT hr = DirectX::SaveToDDSFile(irradiance_map.GetImages(), irradiance_map.GetImageCount(),
            irradiance_map.GetMetadata(), DirectX::DDS_FLAGS_NONE, StringToWString(bake.dump_irradiance_dds_path).c_str());
        if (FAILED(hr)) LWARN("Failed to save irradiance DDS '{}' (hr=0x{:08X})", bake.dump_irradiance_dds_path, static_cast<uint32_t>(hr));
        else LINFO("Saved irradiance DDS '{}'", bake.dump_irradiance_dds_path);
    }
    if (!bake.dump_prefilter_dds_path.empty()) {
        const HRESULT hr = DirectX::SaveToDDSFile(compressed_prefiltered.GetImages(), compressed_prefiltered.GetImageCount(),
            compressed_prefiltered.GetMetadata(), DirectX::DDS_FLAGS_NONE, StringToWString(bake.dump_prefilter_dds_path).c_str());
        if (FAILED(hr)) LWARN("Failed to save prefilter DDS '{}' (hr=0x{:08X})", bake.dump_prefilter_dds_path, static_cast<uint32_t>(hr));
        else LINFO("Saved prefilter DDS '{}'", bake.dump_prefilter_dds_path);
    }

    SavePenvFile(compressed_cubemap, &irradiance_map, &compressed_prefiltered, bake);
    return 0;
}

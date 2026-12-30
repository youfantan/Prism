#include "../../include/render/bootstrap.h"

using namespace Prism;

struct EnvBakeParams {
    FixedByteBuffer hdr_input;
    uint32_t width;
    uint32_t height;
    DXGI_FORMAT hdr_format;

    uint32_t cubemap_size;
    DXGI_FORMAT cubemap_format;
};

class PrismModelEnvBakery : PrismEngine {
    EnvBakeParams& bake_params_;
    ComputePSOHandle cubemap_bako_pso_;
    VirtualResourceHandle hdr_input_;
    VirtualResourceHandle cubemap_output_;
    BindlessHeap::Handle hdr_input_srv_;
    BindlessHeap::Handle cubemap_output_uav_;
public:
    struct CubeMapBakePass {
        struct CubeMapBakeConsts {
            uint32_t input_bindless_offset;
            uint32_t output_bindless_offset;
        };

        using CubeMapBakeResourceDeps = ComputePipelineResourceDependencies<
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>, // Input HDR
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>, // Output CubeMaps
            ConstantBufferBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL> // CubeMapBakeConsts
        >;

        using CubeMapBakeStaticSamplers = ComputePipelineStaticSamplerDependencies<
            LinearClampSampler<0>
        >;

        using CubeMapBakePipelineBindings = ComputePipelineBindings<CubeMapBakeResourceDeps, CubeMapBakeStaticSamplers>;
    };

    explicit PrismModelEnvBakery(const BootstrapParameters& params, EnvBakeParams& bake_params) : PrismEngine(params), bake_params_(bake_params) {
        cubemap_bako_pso_ = GetComputePipelineManager().CreatePipeline<CubeMapBakePass::CubeMapBakePipelineBindings>("CubeMapBake", [&](D3D12_COMPUTE_PIPELINE_STATE_DESC& desc) {

        });
        hdr_input_ = GetResourceManager().DeclareResource("HDRInput",
            ResourceManager::Texture2DDesc(bake_params_.width, bake_params_.height, bake_params_.hdr_format),
            ResourceLifetimeType::PERSIST, ResourceMemoryType::REMOTE, 1);
        cubemap_output_ = GetResourceManager().DeclareResource("CubeMapOutput",
            ResourceManager::Texture2DCubeDesc(bake_params_.cubemap_size, bake_params_.cubemap_format),
            ResourceLifetimeType::PERSIST, ResourceMemoryType::REMOTE, 1);
        hdr_input_srv_ = GetBindlessHeap().AllocateSRVHandle(hdr_input_);
        cubemap_output_uav_ = GetBindlessHeap().AllocateUAVHandle(cubemap_output_);
        GetBindlessHeap().BindSRVHandle(hdr_input_srv_, hdr_input_);
        GetBindlessHeap().BindUAVHandle(cubemap_output_uav_, cubemap_output_, [&](D3D12_UNORDERED_ACCESS_VIEW_DESC& desc) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Format = bake_params_.cubemap_format;
            desc.Texture2DArray = {
                .MipSlice = 1,
                .FirstArraySlice = 0,
                .ArraySize = 6,
                .PlaneSlice = 0
            };
        });
    }

    void LoopRender() override {
        auto& rg = GetRenderGraph();
        auto bake_consts = rg.AllocateConstantBuffer<CubeMapBakePass::CubeMapBakeConsts>();
        *bake_consts = {
            .input_bindless_offset = GetBindlessHeap().GetDescriptorIndex(hdr_input_srv_, 0),
            .output_bindless_offset = GetBindlessHeap().GetDescriptorIndex(cubemap_output_uav_, 0)
        };
        rg.AddCopyPass([this](CopyPassRecorder& rec) {
            std::vector<FixedByteBuffer> upload;
            upload.emplace_back(std::move(bake_params_.hdr_input));
            rec.UploadTexture(std::move(upload), hdr_input_, GetRenderGraph().CopyMaskAll(hdr_input_));
        });
        rg.AddComputePass([this, bake_consts](ComputePassRecorder& rec) {
            CubeMapBakePass::CubeMapBakePipelineBindings bindings(
                CubeMapBakePass::CubeMapBakeResourceDeps(
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { hdr_input_srv_ }, UniResourceStates::COMPUTE_SHADER_RESOURCE),
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { cubemap_output_uav_ }, UniResourceStates::COMPUTE_UAV),
                    ConstantBufferBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>(bake_consts.GetResource(), bake_consts.GetOffset())
                )
            );
        });
        rg.Build();
        rg.Execute();
        rg.WaitLastFrame();
        Stop();
    }
};

int main(int argc, char** argv) {

}
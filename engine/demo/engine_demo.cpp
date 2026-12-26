#include "../include/render/bootstrap.h"
#include "../include/render/camera.h"

using namespace Prism;

struct GBuffer {
    using DrawConstsBinding = Const32BitsBinding<DrawConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
    using CameraCBBinding = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>;

    using GBufferResourceDeps = GraphicsPipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>, /* VertexBuffer SSBO Binding */
        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>, /* PrimitiveDesc SSBO Binding */
        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_ALL>, /* MaterialDesc SSBO Binding */
        ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_ALL>, /* MotionDesc SSBO Binding */
        DrawConstsBinding, /* b0 Draw Constants */
        CameraCBBinding /* b1 Camera Constants */
    >;

    using GBufferIADeps = GraphicsPipelineIADependencies<
        IndexBufferBinding<DXGI_FORMAT_R32_UINT> /* IndexBuffer */
    >;

    using GBufferTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;

    using GBufferStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        LinearWrapSampler<0>
    >;

    using GBufferPipelineBindings = GraphicsPipelineBindings<GBufferTargetDeps, GBufferIADeps, GBufferResourceDeps, GBufferStaticSamplerDeps>;
    static constexpr uint32_t kDrawConstsRPI = GBufferResourceDeps::RootParamIndex<DrawConstsBinding>();
};

class Demo : public PrismEngine {
    FreeCamera camera_;
    PerformanceMonitor perf_monitor_;
    RTVHeap rtv_heap_;
    DSVHeap dsv_heap_;
    VirtualResourceHandle depth_stencil_buffer_ { nullptr };
    RTVHeap::Handle backbuffer_rtv_ {};
    DSVHeap::Handle depth_dsv_ {};
    ResidencyAssetsHandle<PrismModelResidencyAssets> showcase_pm_handle_;
    GraphicsPSOHandle gbuffer_pso_ { nullptr };

    FixedByteBuffer LoadShaderBytecode(const std::string& filename) {
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "../shader/engine_demo/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "shader/engine_demo/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), filename)) return std::move(*buf);
        LFATAL("Cannot load compiled shader bytecode '{}'", filename);
        return FixedByteBuffer(GetBufferAllocator(), 0);
    }

public:
    explicit Demo(const BootstrapParameters& params)
        : PrismEngine(params),
          camera_(params.width, params.height, XMConvertToRadians(60.0f)),
          rtv_heap_(GetDevice(), GetRenderContext(), params.buffers + 8),
          dsv_heap_(GetDevice(), GetRenderContext(), params.buffers + 4) {
        camera_.SetPosition(0.0f, 2.5f, 8.0f);
        camera_.SetLookAt(0.0f, 1.5f, 0.0f);

        depth_stencil_buffer_ = GetResourceManager().DeclareResource("DepthStencilBuffer",
            ResourceManager::Texture2DDesc(params.width, params.height, DXGI_FORMAT_D32_FLOAT, 1,
                D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
            ResourceLifetimeType::PERSIST, ResourceMemoryType::REMOTE, params.buffers, UniResourceStates::COMMON,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_D32_FLOAT,
                .DepthStencil = {
                    .Depth = 1.0f,
                    .Stencil = 0
                }
            });
        GetResourceManager().InstancingResource(depth_stencil_buffer_);

        backbuffer_rtv_ = rtv_heap_.BindHandle(GetRenderGraph().ImportBackBuffer());
        depth_dsv_ = dsv_heap_.BindHandle(depth_stencil_buffer_);

        showcase_pm_handle_ = GetResidencyManager().Register<PrismModelResidencyAssets>(GetPrismModelLoader().LoadModel("showcase.pm"));

        auto vs_buf = LoadShaderBytecode("gbuffer_vs.cso");
        auto ps_buf = LoadShaderBytecode("gbuffer_ps.cso");
        gbuffer_pso_ = GetGraphicsPipelineManager().CreatePipeline<GBuffer::GBufferPipelineBindings>("GBuffer", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = vs_buf.Data(), .BytecodeLength = vs_buf.GetReadLimit() };
            desc.PS = { .pShaderBytecode = ps_buf.Data(), .BytecodeLength = ps_buf.GetReadLimit() };
            desc.BlendState = {
                .AlphaToCoverageEnable = FALSE,
                .IndependentBlendEnable = FALSE,
                .RenderTarget = {{
                    .BlendEnable = FALSE,
                    .LogicOpEnable = FALSE,
                    .SrcBlend = D3D12_BLEND_ONE,
                    .DestBlend = D3D12_BLEND_ZERO,
                    .BlendOp = D3D12_BLEND_OP_ADD,
                    .SrcBlendAlpha = D3D12_BLEND_ONE,
                    .DestBlendAlpha = D3D12_BLEND_ZERO,
                    .BlendOpAlpha = D3D12_BLEND_OP_ADD,
                    .LogicOp = D3D12_LOGIC_OP_NOOP,
                    .RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL
                }}
            };
            desc.SampleMask = UINT_MAX;
            desc.RasterizerState = {
                .FillMode = D3D12_FILL_MODE_SOLID,
                .CullMode = D3D12_CULL_MODE_NONE,
                .FrontCounterClockwise = TRUE,
                .DepthBias = D3D12_DEFAULT_DEPTH_BIAS,
                .DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP,
                .SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS,
                .DepthClipEnable = TRUE,
                .MultisampleEnable = FALSE,
                .AntialiasedLineEnable = FALSE,
                .ForcedSampleCount = 0,
                .ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF
            };
            desc.DepthStencilState = {
                .DepthEnable = TRUE,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL,
                .DepthFunc = D3D12_COMPARISON_FUNC_LESS,
                .StencilEnable = FALSE,
                .StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK,
                .StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK
            };
            desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            desc.SampleDesc = { .Count = 1, .Quality = 0 };
        });
    }

    void LoopRender() override {
        const float dt = GetDeltaTime();
        camera_.Update(dt);
        perf_monitor_.UpdateWindowTitle(GetWindow(), "Prism Renderer");

        auto& rg = GetRenderGraph();
        rg.Reset();

        auto cam_cb = rg.AllocateConstantBuffer<FreeCamera::CameraInfo>();
        *cam_cb = camera_.BuildCameraInfo();

        auto showcase_pm_opt = GetResidencyManager().Acquire(showcase_pm_handle_);
        const auto& params = GetBootParams();

        rg.AddGraphicsPass(
            GBuffer::GBufferTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&dsv_heap_, depth_dsv_, UniLoadOp::CLEAR, UniStoreOp::STORE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE, 1.0f),
                RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>(&rtv_heap_, std::array { backbuffer_rtv_ }, UniLoadOp::CLEAR, UniStoreOp::STORE, std::array { 0.1f, 0.12f, 0.16f, 1.0f })
            ),
            [this, showcase_pm_opt, cam_cb, width = params.width, height = params.height](GraphicsPassRecorder<GBuffer::GBufferTargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                if (!showcase_pm_opt.has_value()) return;
                auto* pm = *showcase_pm_opt;

                GBuffer::GBufferPipelineBindings bindings(
                    GBuffer::GBufferIADeps(IndexBufferBinding<DXGI_FORMAT_R32_UINT>(pm->index_buffer_ssbo)),
                    GBuffer::GBufferResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), pm->bindless_handles),
                        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>(pm->vertex_buffer_ssbo),
                        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>(pm->primitive_desc_ssbo),
                        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_ALL>(pm->material_desc_ssbo),
                        ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_ALL>(pm->motion_desc_ssbo),
                        GBuffer::DrawConstsBinding {},
                        GBuffer::CameraCBBinding(cam_cb.GetResource(), cam_cb.GetOffset())
                    )
                );
                rec.BindPSO(gbuffer_pso_, bindings);

                for (auto obj_uid : pm->GetDrawableInstanceIds()) {
                    auto drawable = pm->GetDrawableInfoOfInstance(obj_uid);
                    for (const auto& draw_info : drawable) {
                        rec->BindPushConstants(GBuffer::kDrawConstsRPI, draw_info.dc);
                        rec->DrawIndexed(draw_info.indices_count, 1, draw_info.indices_offset, 0, 0);
                    }
                }
            }
        );

        rg.Build();
        rg.Execute();
    }

    void OnClose(WPARAM) override {
        Stop();
    }
    void OnActive(WPARAM wp) override {
        if (LOWORD(wp) == WA_INACTIVE) {
            camera_.ResetInput();
        }
    }
    void OnKeyDown(WPARAM key) override {
        if (key == VK_ESCAPE) Stop();
        else {
            camera_.OnKeyDown(key);
        }
    }

    void OnKeyUp(WPARAM key) override {
        camera_.OnKeyUp(key);
    }

    void OnMouseButtonDown(int button, int x, int y) override {
        camera_.OnMouseButtonDown(button, x, y);
    }

    void OnMouseButtonUp(int button) override {
        camera_.OnMouseButtonUp(button);
    }

    void OnMouseMove(int x, int y) override {
        camera_.OnMouseMove(x, y);
    }

    void OnMouseWheel(int delta) override {
        camera_.OnMouseWheel(delta);
    }
};

int main() {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    BootstrapParameters params {
        .width = 1920,
        .height = 1080,
        .buffers = 2,
        .fps_limit = 0,
        .parallel_threads_count = 1,
        .graphics_queue_lists = 32,
        .copy_queue_lists = 32,
        .bindless_heap_slots = 64,
        .resources_slots_hint = 128,
        .main_tlsf_alloc_size = 256 * 1024 * 1024,
        .residency_tlsf_alloc_size = 128 * 1024 * 1024,
        .upload_ringbuffer_size = 96 * 1024 * 1024,
        .residency_buffer_limit = 96 * 1024 * 1024,
        .residency_texture_limit = 96 * 1024 * 1024,
        .per_frame_constant_buffer_size = 4 * 1024 * 1024,
        .per_frame_transient_size = 32 * 1024 * 1024,
        .persist_buffer_size = 64 * 1024 * 1024,
        .persist_texture_size = 64 * 1024 * 1024,
        .readback_buffer_size = 32 * 1024 * 1024,
    };
    Demo demo(params);
    demo.Start();
}

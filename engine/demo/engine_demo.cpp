#include "../include/render/bootstrap.h"
#include "../include/render/camera.h"

using namespace Prism;

struct GBuffer {
    using DrawConstsBinding = Const32BitsBinding<DrawConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
    using CameraCBBinding = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>;

    using GBufferResourceDeps = PipelineResourceDependencies<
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
        RenderTargetBinding<
            DXGI_FORMAT_R8G8B8A8_UNORM, // RGB = Albedo, A = AO
            DXGI_FORMAT_R16G16B16A16_FLOAT, // RGB = Normal, A = Roughness
            DXGI_FORMAT_R16G16B16A16_FLOAT // RGB = Emissive, A = Metallic
        >
    >;

    using GBufferStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        LinearWrapSampler<0>
    >;

    using GBufferPipelineBindings = GraphicsPipelineBindings<GBufferTargetDeps, GBufferIADeps, GBufferResourceDeps, GBufferStaticSamplerDeps>;
    static constexpr uint32_t kDrawConstsRPI = GBufferResourceDeps::RootParamIndex<DrawConstsBinding>();
};

struct ShadowMap {
    static constexpr uint32_t kResolution = 2048;
    static constexpr float kOrthoSize = 40.0f;
    static constexpr float kNearZ = 0.1f;
    static constexpr float kFarZ = 100.0f;

    struct ShadowConstants {
        XMFLOAT4X4 light_vp;
    };

    using DrawConstsBinding = Const32BitsBinding<DrawConsts, 0, 0, D3D12_SHADER_VISIBILITY_VERTEX>;
    using ShadowCBBinding = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>;

    using ShadowResourceDeps = PipelineResourceDependencies<
        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* VertexBuffer SSBO */
        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* PrimitiveDesc SSBO */
        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* MotionDesc SSBO */
        DrawConstsBinding, /* b0 Draw Constants */
        ShadowCBBinding /* b1 Shadow Constants */
    >;

    using ShadowIADeps = GraphicsPipelineIADependencies<
        IndexBufferBinding<DXGI_FORMAT_R32_UINT>
    >;

    using ShadowTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<>
    >;

    using ShadowStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<>;
    using ShadowPipelineBindings = GraphicsPipelineBindings<ShadowTargetDeps, ShadowIADeps, ShadowResourceDeps, ShadowStaticSamplerDeps>;
    static constexpr uint32_t kDrawConstsRPI = ShadowResourceDeps::RootParamIndex<DrawConstsBinding>();

    static XMFLOAT4X4 BuildLightVP(const float light_dir[3], const float center[3]) {
        const XMVECTOR dir = XMVector3Normalize(XMVectorSet(light_dir[0], light_dir[1], light_dir[2], 0.0f));
        const XMVECTOR focus = XMVectorSet(center[0], center[1], center[2], 1.0f);
        const XMVECTOR eye = XMVectorSubtract(focus, XMVectorScale(dir, kFarZ * 0.5f));
        const XMVECTOR up = std::abs(XMVectorGetY(dir)) > 0.99f
            ? XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)
            : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        const XMMATRIX view = XMMatrixLookAtRH(eye, focus, up);
        const XMMATRIX proj = XMMatrixOrthographicRH(kOrthoSize, kOrthoSize, kNearZ, kFarZ);
        XMFLOAT4X4 out {};
        XMStoreFloat4x4(&out, view * proj);
        return out;
    }
};

struct PBRDeferredLighting {
    static constexpr uint32_t kMaxPointLights = 16;

    struct GBufferOutputConsts {
        uint32_t albedo_ao_tex_offset;
        uint32_t normal_roughness_tex_offset;
        uint32_t emissive_metal_tex_offset;
        uint32_t depth_stencil_tex_offset;
        uint32_t shadow_map_tex_offset;
    };

    struct DirectionalLight {
        XMFLOAT4X4 light_vp;
        float direction[3];
        float intensity;
        float color[3];
        float shadow_bias;
        float shadow_normal_bias;
        float shadow_texel_size;
        float _pad[2] {};
    };

    struct PointLight {
        float position[3];
        float radius;
        float color[3];
        float intensity;
    };

    struct LightConstants {
        DirectionalLight sun;
        float ambient_color[3];
        float ambient_intensity;
        float sky_color[3];
        uint32_t point_light_count;
        PointLight point_lights[kMaxPointLights];
    };

    using GBufferOutputBinding = Const32BitsBinding<GBufferOutputConsts, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL>;
    using CameraCBBinding = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_PIXEL>;
    using LightCBBinding = ConstantBufferBinding<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>;

    using LightingResourceDeps = PipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>,
        GBufferOutputBinding,
        CameraCBBinding,
        LightCBBinding
    >;

    using LightingIADeps = GraphicsPipelineIADependencies<>;

    using LightingTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_UNKNOWN>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;

    using LightingStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        ShadowComparisonSampler<0>
    >;
    using LightingPipelineBindings = GraphicsPipelineBindings<LightingTargetDeps, LightingIADeps, LightingResourceDeps, LightingStaticSamplerDeps>;
};

class Demo : public PrismEngine {
    FreeCamera camera_;
    PerformanceMonitor perf_monitor_;
    RTVHeap::Handle backbuffer_rtv_ {};
    ResidencyAssetsHandle<PrismModelResidencyAssets> showcase_pm_handle_;
    GraphicsPSOHandle shadow_pso_ { nullptr };
    GraphicsPSOHandle gbuffer_pso_ { nullptr };
    GraphicsPSOHandle lighting_pso_ { nullptr };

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
          camera_(params.width, params.height, XMConvertToRadians(60.0f)) {
        camera_.SetPosition(0.0f, 2.5f, 8.0f);
        camera_.SetLookAt(0.0f, 1.5f, 0.0f);

        backbuffer_rtv_ = GetRTVHeap().BindHandle(GetRenderGraph().ImportBackBuffer());

        showcase_pm_handle_ = GetResidencyManager().Register<PrismModelResidencyAssets>(GetPrismModelLoader().LoadModel("showcase.pm"));

        auto shadow_vs_buf = LoadShaderBytecode("shadow_vs.cso");
        shadow_pso_ = GetGraphicsPipelineManager().CreatePipeline<ShadowMap::ShadowPipelineBindings>("ShadowMap", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = shadow_vs_buf.Data(), .BytecodeLength = shadow_vs_buf.GetReadLimit() };
            desc.PS = { .pShaderBytecode = nullptr, .BytecodeLength = 0 };
            desc.BlendState = {
                .AlphaToCoverageEnable = FALSE,
                .IndependentBlendEnable = FALSE
            };
            desc.SampleMask = UINT_MAX;
            desc.RasterizerState = {
                .FillMode = D3D12_FILL_MODE_SOLID,
                .CullMode = D3D12_CULL_MODE_NONE,
                .FrontCounterClockwise = TRUE,
                .DepthBias = 1000,
                .DepthBiasClamp = 0.0f,
                .SlopeScaledDepthBias = 1.5f,
                .DepthClipEnable = FALSE,
                .MultisampleEnable = FALSE,
                .AntialiasedLineEnable = FALSE,
                .ForcedSampleCount = 0,
                .ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF
            };
            desc.DepthStencilState = {
                .DepthEnable = TRUE,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL,
                .DepthFunc = D3D12_COMPARISON_FUNC_LESS,
                .StencilEnable = FALSE
            };
            desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            desc.SampleDesc = { .Count = 1, .Quality = 0 };
        });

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

        auto lighting_vs_buf = LoadShaderBytecode("pbr_deferred_lighting_vs.cso");
        auto lighting_ps_buf = LoadShaderBytecode("pbr_deferred_lighting_ps.cso");
        lighting_pso_ = GetGraphicsPipelineManager().CreatePipeline<PBRDeferredLighting::LightingPipelineBindings>("PBRDeferredLighting", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = lighting_vs_buf.Data(), .BytecodeLength = lighting_vs_buf.GetReadLimit() };
            desc.PS = { .pShaderBytecode = lighting_ps_buf.Data(), .BytecodeLength = lighting_ps_buf.GetReadLimit() };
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
                .DepthClipEnable = FALSE,
                .MultisampleEnable = FALSE,
                .AntialiasedLineEnable = FALSE,
                .ForcedSampleCount = 0,
                .ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF
            };
            desc.DepthStencilState = {
                .DepthEnable = FALSE,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO,
                .DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS,
                .StencilEnable = FALSE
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
        auto gbuffer_ds = rg.AllocateTransientResource("GBuffer/DepthStencilBuffer",
            ResourceManager::Texture2DDesc(params.width, params.height, DXGI_FORMAT_R32_TYPELESS, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
            ResourceMemoryType::REMOTE, 1, UniResourceStates::DEPTH_WRITE,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_D32_FLOAT,
                .DepthStencil = {
                    .Depth = 1.0f,
                    .Stencil = 0
                }
            }
        );
        auto gbuffer_rt_albedo_ao = rg.AllocateTransientResource("GBuffer/RenderTarget_Albedo_AO",
            ResourceManager::Texture2DDesc(params.width, params.height, DXGI_FORMAT_R8G8B8A8_UNORM, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            ResourceMemoryType::REMOTE, 1, UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                .Color = { 0.0f, 0.0f, 0.0f, 0.0f }
            }
        );

        auto gbuffer_rt_normal_roughness = rg.AllocateTransientResource("GBuffer/RenderTarget_Normal_Roughness",
            ResourceManager::Texture2DDesc(params.width, params.height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            ResourceMemoryType::REMOTE, 1, UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                .Color = { 0.0f, 0.0f, 0.0f, 0.0f }
            }
        );

        auto gbuffer_rt_emissive_metallic = rg.AllocateTransientResource("GBuffer/RenderTarget_Emissive_Metallic",
            ResourceManager::Texture2DDesc(params.width, params.height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            ResourceMemoryType::REMOTE, 1, UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                .Color = { 0.0f, 0.0f, 0.0f, 0.0f }
            }
        );

        auto shadow_map = rg.AllocateTransientResource("ShadowMap/SunDepth",
            ResourceManager::Texture2DDesc(ShadowMap::kResolution, ShadowMap::kResolution, DXGI_FORMAT_R32_TYPELESS, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
            ResourceMemoryType::REMOTE, 1, UniResourceStates::DEPTH_WRITE,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_D32_FLOAT,
                .DepthStencil = {
                    .Depth = 1.0f,
                    .Stencil = 0
                }
            }
        );

        auto shadow_map_dsv = rg.BindTransientResource<DSVHeap>(shadow_map);
        auto shadow_map_srv = rg.BindTransientResource<BindlessHeap>(shadow_map);

        auto gbuffer_depth_dsv = rg.BindTransientResource<DSVHeap>(gbuffer_ds);
        auto gbuffer_rtv_albedo_ao = rg.BindTransientResource<RTVHeap>(gbuffer_rt_albedo_ao);
        auto gbuffer_rtv_normal_roughness = rg.BindTransientResource<RTVHeap>(gbuffer_rt_normal_roughness);
        auto gbuffer_rtv_emissive_metallic = rg.BindTransientResource<RTVHeap>(gbuffer_rt_emissive_metallic);

        auto gbuffer_srv_albedo_ao = rg.BindTransientResource<BindlessHeap>(gbuffer_rt_albedo_ao);
        auto gbuffer_srv_normal_roughness = rg.BindTransientResource<BindlessHeap>(gbuffer_rt_normal_roughness);
        auto gbuffer_srv_emissive_metallic = rg.BindTransientResource<BindlessHeap>(gbuffer_rt_emissive_metallic);
        auto gbuffer_srv_depth = rg.BindTransientResource<BindlessHeap>(gbuffer_ds);

        constexpr float kSunDir[3] { -0.4f, -0.8f, -0.5f };
        constexpr float kSceneCenter[3] { 0.0f, 1.5f, 0.0f };
        const XMFLOAT4X4 sun_light_vp = ShadowMap::BuildLightVP(kSunDir, kSceneCenter);

        auto shadow_cb = rg.AllocateConstantBuffer<ShadowMap::ShadowConstants>();
        shadow_cb->light_vp = sun_light_vp;

        auto light_cb = rg.AllocateConstantBuffer<PBRDeferredLighting::LightConstants>();
        *light_cb = {
            .sun = {
                .light_vp = sun_light_vp,
                .direction = { kSunDir[0], kSunDir[1], kSunDir[2] },
                .intensity = 2.0f,
                .color = { 1.0f, 0.96f, 0.90f },
                .shadow_bias = 0.0005f,
                .shadow_normal_bias = 0.04f,
                .shadow_texel_size = 1.0f / static_cast<float>(ShadowMap::kResolution)
            },
            .ambient_color = { 0.6f, 0.7f, 0.9f },
            .ambient_intensity = 0.2f,
            .sky_color = { 0.06f, 0.09f, 0.14f },
            .point_light_count = 2,
            .point_lights = {
                {
                    .position = { -3.5f, 3.0f, 3.0f },
                    .radius = 15.0f,
                    .color = { 1.0f, 0.8f, 0.55f },
                    .intensity = 15.0f
                },
                {
                    .position = { 3.5f, 2.5f, -2.5f },
                    .radius = 15.0f,
                    .color = { 0.45f, 0.7f, 1.0f },
                    .intensity = 15.0f
                }
            }
        };

        rg.AddGraphicsPass(
            ShadowMap::ShadowTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&GetDSVHeap(), shadow_map_dsv, UniLoadOp::CLEAR, UniStoreOp::STORE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE, 1.0f),
                RenderTargetBinding<> {}
            ),
            [this, showcase_pm_opt, shadow_cb](GraphicsPassRecorder<ShadowMap::ShadowTargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(ShadowMap::kResolution), .height = static_cast<float>(ShadowMap::kResolution) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(ShadowMap::kResolution), .bottom = static_cast<int32_t>(ShadowMap::kResolution) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                if (!showcase_pm_opt.has_value()) return;
                auto* pm = *showcase_pm_opt;

                ShadowMap::ShadowPipelineBindings bindings(
                    ShadowMap::ShadowIADeps(IndexBufferBinding<DXGI_FORMAT_R32_UINT>(pm->index_buffer_ssbo)),
                    ShadowMap::ShadowResourceDeps(
                        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm->vertex_buffer_ssbo),
                        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm->primitive_desc_ssbo),
                        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm->motion_desc_ssbo),
                        ShadowMap::DrawConstsBinding {},
                        ShadowMap::ShadowCBBinding(shadow_cb.GetResource(), shadow_cb.GetOffset())
                    )
                );
                rec.BindPSO(shadow_pso_, bindings);

                for (auto obj_uid : pm->GetDrawableInstanceIds()) {
                    auto drawable = pm->GetDrawableInfoOfInstance(obj_uid);
                    for (const auto& draw_info : drawable) {
                        rec->BindPushConstants(ShadowMap::kDrawConstsRPI, draw_info.dc);
                        rec->DrawIndexed(draw_info.indices_count, 1, draw_info.indices_offset, 0, 0);
                    }
                }
            }
        );

        rg.AddGraphicsPass(
            GBuffer::GBufferTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&GetDSVHeap(), gbuffer_depth_dsv, UniLoadOp::CLEAR, UniStoreOp::STORE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE, 1.0f),
                RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT>(
                    &GetRTVHeap(), std::array { gbuffer_rtv_albedo_ao, gbuffer_rtv_normal_roughness, gbuffer_rtv_emissive_metallic }, UniLoadOp::CLEAR, UniStoreOp::STORE, std::array { 0.0f, 0.0f, 0.0f, 0.0f }
                )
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

        std::vector<BindlessHeap::Handle> gbuffer_srv_handles {
            gbuffer_srv_albedo_ao,
            gbuffer_srv_normal_roughness,
            gbuffer_srv_emissive_metallic,
            gbuffer_srv_depth,
            shadow_map_srv
        };
        PBRDeferredLighting::GBufferOutputConsts gbuffer_output_consts {
            .albedo_ao_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_albedo_ao),
            .normal_roughness_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_normal_roughness),
            .emissive_metal_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_emissive_metallic),
            .depth_stencil_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_depth),
            .shadow_map_tex_offset = GetBindlessHeap().GetDescriptorIndex(shadow_map_srv)
        };

        rg.AddGraphicsPass(
            PBRDeferredLighting::LightingTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_UNKNOWN> {},
                RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>(
                    &GetRTVHeap(), std::array { backbuffer_rtv_ }, UniLoadOp::DONT_CARE, UniStoreOp::STORE
                )
            ),
            [this, cam_cb, light_cb, gbuffer_output_consts, gbuffer_srv_handles = std::move(gbuffer_srv_handles), width = params.width, height = params.height](GraphicsPassRecorder<PBRDeferredLighting::LightingTargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                PBRDeferredLighting::LightingPipelineBindings bindings(
                    PBRDeferredLighting::LightingIADeps(),
                    PBRDeferredLighting::LightingResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>(&GetBindlessHeap(), gbuffer_srv_handles),
                        PBRDeferredLighting::GBufferOutputBinding(gbuffer_output_consts),
                        PBRDeferredLighting::CameraCBBinding(cam_cb.GetResource(), cam_cb.GetOffset()),
                        PBRDeferredLighting::LightCBBinding(light_cb.GetResource(), light_cb.GetOffset())
                    )
                );
                rec.BindPSO(lighting_pso_, bindings);
                rec->Draw(3);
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
        .width = 1600,
        .height = 800,
        .buffers = 3,
        .fps_limit = 0,
        .parallel_threads_count = 1,
        .graphics_queue_lists = 32,
        .copy_queue_lists = 32,
        .bindless_persist_srv_slots = 256,
        .bindless_persist_uav_slots = 64,
        .per_frame_bindless_transient_srv_slots = 16,
        .per_frame_bindless_transient_uav_slots = 16,
        .rtv_heap_slots = 64,
        .per_frame_rtv_transient_slots = 16,
        .dsv_heap_slots = 32,
        .per_frame_dsv_transient_slots = 8,
        .resources_slots_hint = 128,
        .main_tlsf_alloc_size = 128 * 1024 * 1024,
        .residency_tlsf_alloc_size = 128 * 1024 * 1024,
        .upload_ringbuffer_size = 96 * 1024 * 1024,
        .residency_buffer_limit = 96 * 1024 * 1024,
        .residency_texture_limit = 96 * 1024 * 1024,
        .per_frame_constant_buffer_size = 4 * 1024 * 1024,
        .per_frame_transient_size = 128 * 1024 * 1024,
        .persist_buffer_size = 64 * 1024 * 1024,
        .persist_texture_size = 256 * 1024 * 1024,
        .readback_buffer_size = 32 * 1024 * 1024,
    };
    Demo demo(params);
    demo.Start();
}

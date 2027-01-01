#include "../include/render/bootstrap.h"
#include "../include/render/camera.h"

using namespace Prism;

struct GBuffer {
    using DrawConstsBinding = Const32BitsBinding<DrawConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
    using CameraCBBinding = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>;

    using ResourceDeps = PipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>, // VertexBuffer
        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>, // PrimitiveDesc
        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_ALL>, // MaterialDesc
        ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_ALL>, // MotionDesc
        DrawConstsBinding,
        CameraCBBinding
    >;

    using IADeps = GraphicsPipelineIADependencies<
        IndexBufferBinding<DXGI_FORMAT_R32_UINT>
    >;

    using TargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<
            DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, // RGB = Albedo, A = AO
            DXGI_FORMAT_R16G16B16A16_FLOAT,  // RGB = World Normal, A = Roughness
            DXGI_FORMAT_R16G16B16A16_FLOAT   // RGB = Emissive, A = Metallic
        >
    >;

    using StaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        LinearWrapSampler<0>
    >;

    using PipelineBindings = GraphicsPipelineBindings<TargetDeps, IADeps, ResourceDeps, StaticSamplerDeps>;
    static constexpr uint32_t kDrawConstsRPI = ResourceDeps::RootParamIndex<DrawConstsBinding>();
};

struct RTShadow {
    static constexpr uint32_t kGroupSize = 8;

    struct Consts {
        uint32_t normal_roughness_tex_offset;
        uint32_t depth_tex_offset;
        uint32_t shadow_mask_uav_offset;
        uint32_t light_count;
    };

    using ResourceDeps = ComputePipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>, // SRV: GBuffer normal + depth
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>, // UAV: shadow mask
        AccelerationStructureBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>, // t0: Scene TLAS
        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>,          // t1: LightDesc SSBO
        Const32BitsBinding<Consts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>,   // b0: RTShadowConsts
        ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>         // b1: CameraCB
    >;

    using StaticSamplerDeps = ComputePipelineStaticSamplerDependencies<>;
    using PipelineBindings = ComputePipelineBindings<ResourceDeps, StaticSamplerDeps>;
};

struct DeferredLighting {
    struct GBufferOutputConsts {
        uint32_t albedo_ao_tex_offset;
        uint32_t normal_roughness_tex_offset;
        uint32_t emissive_metal_tex_offset;
        uint32_t depth_stencil_tex_offset;
        uint32_t rt_shadow_mask_tex_offset;
    };

    struct LightConstants {
        float ambient_color[3];
        float ambient_intensity;
        float sky_color[3];
        uint32_t light_count;
    };

    using ResourceDeps = PipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>,
        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_PIXEL>,
        Const32BitsBinding<GBufferOutputConsts, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL>,
        ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_PIXEL>,
        ConstantBufferBinding<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>
    >;

    using IADeps = GraphicsPipelineIADependencies<>;

    using TargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_UNKNOWN>,
        RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>
    >;

    using StaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<>;
    using PipelineBindings = GraphicsPipelineBindings<TargetDeps, IADeps, ResourceDeps, StaticSamplerDeps>;
};

struct ToneMapping {
    struct Consts {
        uint32_t hdr_tex_offset;
    };

    using ResourceDeps = GraphicsPipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>,
        Const32BitsBinding<Consts, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL>
    >;

    using StaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<>;
    using IADeps = GraphicsPipelineIADependencies<>;

    using TargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_UNKNOWN>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;

    using PipelineBindings = GraphicsPipelineBindings<TargetDeps, IADeps, ResourceDeps, StaticSamplerDeps>;
};

class RayTracingDemo : public PrismRenderEngine {
    FreeCamera camera_;
    PerformanceMonitor perf_monitor_;
    RTVHeap::Handle backbuffer_rtv_ {};
    std::optional<PrismModel> showcase_pm_;
    std::vector<BindlessHeap::Handle> showcase_tex_slots_;
    GraphicsPSOHandle gbuffer_pso_ { nullptr };
    ComputePSOHandle rt_shadow_pso_ { nullptr };
    GraphicsPSOHandle lighting_pso_ { nullptr };
    GraphicsPSOHandle tone_mapping_pso_ { nullptr };

    FixedByteBuffer LoadShaderBytecode(const std::string& filename) {
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "../shader/engine_demo_raytracing/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "shader/engine_demo_raytracing/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), filename)) return std::move(*buf);
        LFATAL("Cannot load compiled shader bytecode '{}'", filename);
        return FixedByteBuffer(GetBufferAllocator(), 0);
    }

    std::string FindAssets(const std::string& file_name) {
        if (std::string path = std::format("./{}", file_name); std::ifstream(path, std::ios::in).good()) return path;
        if (std::string path = std::format("../assets/{}", file_name); std::ifstream(path, std::ios::in).good()) return path;
        LFATAL("Cannot find assets {}", file_name);
        return {};
    }

    static D3D12_BLEND_DESC MakeOpaqueBlendDesc() {
        return {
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
    }

    static D3D12_RASTERIZER_DESC MakeDefaultRasterDesc(bool depth_clip) {
        return {
            .FillMode = D3D12_FILL_MODE_SOLID,
            .CullMode = D3D12_CULL_MODE_NONE,
            .FrontCounterClockwise = TRUE,
            .DepthBias = D3D12_DEFAULT_DEPTH_BIAS,
            .DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP,
            .SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS,
            .DepthClipEnable = depth_clip ? TRUE : FALSE,
            .MultisampleEnable = FALSE,
            .AntialiasedLineEnable = FALSE,
            .ForcedSampleCount = 0,
            .ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF
        };
    }

public:
    explicit RayTracingDemo(const BootstrapParameters& params)
        : PrismRenderEngine(params),
          camera_(params.width, params.height, XMConvertToRadians(60.0f)) {
        camera_.SetPosition(0.0f, 2.5f, 8.0f);
        camera_.SetLookAt(0.0f, 1.5f, 0.0f);
        camera_.Aperture() = 4.0f;
        camera_.ShutterTime() = 1.0f / 60.0f;
        camera_.ISO() = 100.0f;

        backbuffer_rtv_ = GetRenderGraph().BindPersistRTV(GetRenderContext().GetBackBuffer());

        showcase_pm_.emplace(GetPrismModelLoader().LoadModel(FindAssets("SunTemple.pm")));
        showcase_tex_slots_.reserve(showcase_pm_->textures.size());
        for (const auto& tex : showcase_pm_->textures) showcase_tex_slots_.push_back(tex.bindless_slot);

        auto gbuffer_vs = LoadShaderBytecode("gbuffer_vs.cso");
        auto gbuffer_ps = LoadShaderBytecode("gbuffer_ps.cso");
        gbuffer_pso_ = GetGraphicsPipelineManager().CreatePipeline<GBuffer::PipelineBindings>("GBuffer", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = gbuffer_vs.Data(), .BytecodeLength = gbuffer_vs.GetReadLimit() };
            desc.PS = { .pShaderBytecode = gbuffer_ps.Data(), .BytecodeLength = gbuffer_ps.GetReadLimit() };
            desc.BlendState = MakeOpaqueBlendDesc();
            desc.SampleMask = UINT_MAX;
            desc.RasterizerState = MakeDefaultRasterDesc(true);
            desc.DepthStencilState = {
                .DepthEnable = TRUE,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL,
                .DepthFunc = D3D12_COMPARISON_FUNC_LESS,
                .StencilEnable = FALSE
            };
            desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            desc.SampleDesc = { .Count = 1, .Quality = 0 };
        });

        auto rt_shadow_cs = LoadShaderBytecode("rt_shadow_cs.cso");
        rt_shadow_pso_ = GetComputePipelineManager().CreatePipeline<RTShadow::PipelineBindings>("RTShadow", [&](D3D12_COMPUTE_PIPELINE_STATE_DESC& desc) {
            desc.CS = { .pShaderBytecode = rt_shadow_cs.Data(), .BytecodeLength = rt_shadow_cs.GetReadLimit() };
        });

        auto lighting_vs = LoadShaderBytecode("deferred_lighting_vs.cso");
        auto lighting_ps = LoadShaderBytecode("deferred_lighting_ps.cso");
        lighting_pso_ = GetGraphicsPipelineManager().CreatePipeline<DeferredLighting::PipelineBindings>("DeferredLighting", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = lighting_vs.Data(), .BytecodeLength = lighting_vs.GetReadLimit() };
            desc.PS = { .pShaderBytecode = lighting_ps.Data(), .BytecodeLength = lighting_ps.GetReadLimit() };
            desc.BlendState = MakeOpaqueBlendDesc();
            desc.SampleMask = UINT_MAX;
            desc.RasterizerState = MakeDefaultRasterDesc(false);
            desc.DepthStencilState = {
                .DepthEnable = FALSE,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO,
                .DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS,
                .StencilEnable = FALSE
            };
            desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            desc.SampleDesc = { .Count = 1, .Quality = 0 };
        });

        auto tone_vs = LoadShaderBytecode("tone_mapping_vs.cso");
        auto tone_ps = LoadShaderBytecode("tone_mapping_ps.cso");
        tone_mapping_pso_ = GetGraphicsPipelineManager().CreatePipeline<ToneMapping::PipelineBindings>("ToneMapping", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = tone_vs.Data(), .BytecodeLength = tone_vs.GetReadLimit() };
            desc.PS = { .pShaderBytecode = tone_ps.Data(), .BytecodeLength = tone_ps.GetReadLimit() };
            desc.BlendState = MakeOpaqueBlendDesc();
            desc.SampleMask = UINT_MAX;
            desc.RasterizerState = MakeDefaultRasterDesc(false);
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
        perf_monitor_.UpdateWindowTitle(GetWindow(), "Prism RayTracing Demo");

        auto& rg = GetRenderGraph();
        rg.Reset();

        auto cam_cb = rg.AllocateConstantBuffer<FreeCamera::CameraInfo>();
        *cam_cb = camera_.BuildCameraInfo();

        auto& streaming = GetStreamingAssetsManager();
        showcase_pm_->AcquireGeometry(streaming);
        showcase_pm_->AcquireAllTextures(streaming);
        const bool pm_ready = showcase_pm_->IsGeometryReady(streaming);
        const auto& params = GetBootParams();

        const uint32_t light_count = pm_ready ? static_cast<uint32_t>(showcase_pm_->lights.size()) : 0u;
        auto light_descs = rg.AllocateConstantBufferArray<LightDesc>(std::max<uint32_t>(1u, light_count));
        if (pm_ready) {
            for (const auto [i, src_light] : JointForEach(showcase_pm_->lights)) {
                light_descs[i] = LightDesc {
                    .color = { src_light.color[0], src_light.color[1], src_light.color[2] },
                    .intensity = src_light.intensity,
                    .direction = { src_light.direction[0], src_light.direction[1], src_light.direction[2] },
                    .bindless_shadow_map_index = kInvalidU32,
                    .position = { src_light.position[0], src_light.position[1], src_light.position[2] },
                    .range = src_light.range,
                    .inner_cone_angle = src_light.inner_cone_angle,
                    .outer_cone_angle = src_light.outer_cone_angle,
                    .type = static_cast<uint32_t>(src_light.type)
                };
            }
        }

        // 1. Acceleration Structure Build Pass (BLAS once on ready + TLAS per frame)
        TransientResourceHandle tlas_buffer = nullptr;
        if (pm_ready) {
            auto& pm = *showcase_pm_;
            std::vector<VirtualResourceHandle> ref_blases;
            ref_blases.reserve(pm.instances.size());
            for (const auto& inst : pm.instances) {
                if (inst.blas_buffer != nullptr) ref_blases.push_back(inst.blas_buffer);
            }

            if (!ref_blases.empty()) {
                static constexpr auto kTLASFlags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
                const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS tlas_inputs {
                    .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                    .Flags = kTLASFlags,
                    .NumDescs = static_cast<uint32_t>(ref_blases.size()),
                    .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY
                };
                D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO tlas_prebuild {};
                GetDevice()->GetRaytracingAccelerationStructurePrebuildInfo(&tlas_inputs, &tlas_prebuild);

                tlas_buffer = rg.AllocateTransientRemote("RT/SceneTLAS",
                    ResourceDescHelper::Buffer(tlas_prebuild.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),
                    UniResourceStates::ACCELERATION_STRUCTURE_READ);
                auto tlas_scratch = rg.AllocateTransientRemote("RT/TLAS_Scratch",
                    ResourceDescHelper::Buffer(tlas_prebuild.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),
                    UniResourceStates::COMPUTE_UAV);
                auto tlas_insts = rg.AllocateConstantBufferArray<D3D12_RAYTRACING_INSTANCE_DESC>(static_cast<uint32_t>(ref_blases.size()));

                uint32_t tlas_idx = 0;
                for (const auto& inst : pm.instances) {
                    if (inst.blas_buffer == nullptr) continue;
                    tlas_insts[tlas_idx++] = D3D12_RAYTRACING_INSTANCE_DESC {
                        .Transform = {
                            { 1.0f, 0.0f, 0.0f, 0.0f },
                            { 0.0f, 1.0f, 0.0f, 0.0f },
                            { 0.0f, 0.0f, 1.0f, 0.0f }
                        },
                        .InstanceID = inst.primitives[inst.blas_primitive_indices[0]].primitive_id,
                        .InstanceMask = 0x01,
                        .InstanceContributionToHitGroupIndex = 0,
                        .Flags = static_cast<UINT>(D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE | D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE),
                        .AccelerationStructure = inst.blas_buffer->GetResourcePtr(0)->GetGPUVirtualAddress()
                    };
                }

                const bool need_build_blas = !pm.IsBLASBuilt();
                if (need_build_blas) pm.PinGeometry(streaming);

                rg.AddComputePass([&rg, &pm, need_build_blas, tlas_buffer, tlas_scratch, tlas_insts,
                    ref_blases = std::move(ref_blases)](ComputePassRecorder& rec) {
                    if (need_build_blas) {
                        for (auto& inst : pm.instances) {
                            if (inst.blas_buffer == nullptr || inst.blas_built) continue;
                            auto transforms = rg.AllocateConstantBufferArray<XMFLOAT3X4>(static_cast<uint32_t>(inst.blas_primitive_indices.size()));
                            auto blas_scratch = rg.AllocateTransientRemote(std::format("RT/BLAS_Scratch#{}", inst.id),
                                ResourceDescHelper::Buffer(inst.blas_prebuild.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),
                                UniResourceStates::COMPUTE_UAV);
                            rec.BuildBLAS(UniBLASBuildDesc {
                                .dest_blas = inst.blas_buffer,
                                .scratch = blas_scratch,
                                .flags = PrismModel::kBLASBuildFlags,
                                .geometry_descs = pm.BuildInstanceBLASGeometryDescs(inst, transforms),
                                .ref_inputs = { pm.vertex_buffer.resource, pm.index_buffer.resource, transforms.GetResource() }
                            });
                            inst.blas_built = true;
                        }
                    }

                    rec.BuildTLAS(UniTLASBuildDesc {
                        .dest_tlas = tlas_buffer,
                        .scratch = tlas_scratch,
                        .instance_descs = tlas_insts.GetResource(),
                        .instance_count = tlas_insts.Count(),
                        .flags = kTLASFlags,
                        .ref_blases = ref_blases
                    });
                });
            }
        }

        // 2. GBuffer Pass
        auto gbuffer_ds = rg.AllocateTransientRemote("GBuffer/DepthStencil",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R32_TYPELESS, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
            UniResourceStates::DEPTH_WRITE,
            D3D12_CLEAR_VALUE { .Format = DXGI_FORMAT_D32_FLOAT, .DepthStencil = { .Depth = 1.0f, .Stencil = 0 } });
        auto gbuffer_rt_albedo_ao = rg.AllocateTransientRemote("GBuffer/Albedo_AO",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE { .Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, .Color = { 0.0f, 0.0f, 0.0f, 0.0f } });
        auto gbuffer_rt_normal_roughness = rg.AllocateTransientRemote("GBuffer/Normal_Roughness",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE { .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .Color = { 0.0f, 0.0f, 0.0f, 0.0f } });
        auto gbuffer_rt_emissive_metallic = rg.AllocateTransientRemote("GBuffer/Emissive_Metallic",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE { .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .Color = { 0.0f, 0.0f, 0.0f, 0.0f } });

        auto gbuffer_dsv = rg.BindTransientDSV(gbuffer_ds);
        auto gbuffer_rtv_albedo_ao = rg.BindTransientRTV(gbuffer_rt_albedo_ao);
        auto gbuffer_rtv_normal_roughness = rg.BindTransientRTV(gbuffer_rt_normal_roughness);
        auto gbuffer_rtv_emissive_metallic = rg.BindTransientRTV(gbuffer_rt_emissive_metallic);

        auto gbuffer_srv_albedo_ao = rg.BindTransientSRV(gbuffer_rt_albedo_ao);
        auto gbuffer_srv_normal_roughness = rg.BindTransientSRV(gbuffer_rt_normal_roughness);
        auto gbuffer_srv_emissive_metallic = rg.BindTransientSRV(gbuffer_rt_emissive_metallic);
        auto gbuffer_srv_depth = rg.BindTransientSRV(gbuffer_ds);

        rg.AddGraphicsPass(
            GBuffer::TargetDeps(
                DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&GetDSVHeap(), gbuffer_dsv, UniLoadOp::CLEAR, UniStoreOp::STORE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE, 1.0f),
                RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT>(
                    &GetRTVHeap(), std::array { gbuffer_rtv_albedo_ao, gbuffer_rtv_normal_roughness, gbuffer_rtv_emissive_metallic },
                    UniLoadOp::CLEAR, UniStoreOp::STORE, std::array { 0.0f, 0.0f, 0.0f, 0.0f }
                )
            ),
            [this, pm_ready, cam_cb, width = params.width, height = params.height](GraphicsPassRecorder<GBuffer::TargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                if (!pm_ready) return;
                const auto& pm = *showcase_pm_;

                GBuffer::PipelineBindings bindings(
                    GBuffer::IADeps(IndexBufferBinding<DXGI_FORMAT_R32_UINT>(pm.index_buffer.resource)),
                    GBuffer::ResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), showcase_tex_slots_),
                        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>(pm.vertex_buffer.resource),
                        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>(pm.primitive_buffer.resource),
                        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_ALL>(pm.material_buffer.resource),
                        ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_ALL>(pm.motion_buffer.resource),
                        GBuffer::DrawConstsBinding {},
                        GBuffer::CameraCBBinding(cam_cb.GetResource(), cam_cb.GetOffset())
                    )
                );
                rec.BindPSO(gbuffer_pso_, bindings);

                for (const auto& inst : pm.instances) {
                    for (const auto& prim : inst.primitives) {
                        if (pm.IsTransparent(prim)) continue;
                        DrawConsts dc { .primitive_id = prim.primitive_id, .bindless_slot_start = pm.bindless_slot_start };
                        rec->BindPushConstants(GBuffer::kDrawConstsRPI, dc);
                        rec->DrawIndexed(prim.indices_count, 1, prim.indices_offset, 0, 0);
                    }
                }
            }
        );

        // 3. Inline RayTracing Hard Shadow Pass (Compute + DXR 1.1 RayQuery)
        std::vector<BindlessHeap::Handle> lighting_srv_handles {
            gbuffer_srv_albedo_ao,
            gbuffer_srv_normal_roughness,
            gbuffer_srv_emissive_metallic,
            gbuffer_srv_depth
        };
        uint32_t rt_shadow_mask_tex_offset = kInvalidU32;
        if (tlas_buffer != nullptr) {
            auto rt_shadow_mask = rg.AllocateTransientRemote("RT/ShadowMask",
                ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R32_UINT, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),
                UniResourceStates::COMPUTE_UAV);
            auto rt_shadow_mask_uav = rg.BindTransientUAV(rt_shadow_mask);
            auto rt_shadow_mask_srv = rg.BindTransientSRV(rt_shadow_mask);
            lighting_srv_handles.push_back(rt_shadow_mask_srv);
            rt_shadow_mask_tex_offset = GetBindlessHeap().GetDescriptorIndex(rt_shadow_mask_srv);

            const RTShadow::Consts rt_consts {
                .normal_roughness_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_normal_roughness),
                .depth_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_depth),
                .shadow_mask_uav_offset = GetBindlessHeap().GetDescriptorIndex(rt_shadow_mask_uav),
                .light_count = light_count
            };

            rg.AddComputePass([this, cam_cb, light_descs, tlas_buffer, rt_consts,
                gbuffer_srv_normal_roughness, gbuffer_srv_depth, rt_shadow_mask_uav,
                width = params.width, height = params.height](ComputePassRecorder& rec) {
                RTShadow::PipelineBindings bindings(
                    RTShadow::ResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(),
                            std::vector { gbuffer_srv_normal_roughness, gbuffer_srv_depth }, UniResourceStates::COMPUTE_SHADER_RESOURCE),
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(),
                            std::vector { rt_shadow_mask_uav }, UniResourceStates::COMPUTE_UAV),
                        AccelerationStructureBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>(tlas_buffer),
                        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>(light_descs.GetResource(), light_descs.GetOffset()),
                        Const32BitsBinding<RTShadow::Consts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>(rt_consts),
                        ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>(cam_cb.GetResource(), cam_cb.GetOffset())
                    )
                );
                rec.BindPSO(rt_shadow_pso_, bindings);
                rec->Dispatch(
                    (width + RTShadow::kGroupSize - 1) / RTShadow::kGroupSize,
                    (height + RTShadow::kGroupSize - 1) / RTShadow::kGroupSize,
                    1
                );
            });
        }

        // 4. Deferred Lighting Pass
        const DeferredLighting::GBufferOutputConsts gbuffer_output_consts {
            .albedo_ao_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_albedo_ao),
            .normal_roughness_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_normal_roughness),
            .emissive_metal_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_emissive_metallic),
            .depth_stencil_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_depth),
            .rt_shadow_mask_tex_offset = rt_shadow_mask_tex_offset
        };
        auto light_cb = rg.AllocateConstantBuffer<DeferredLighting::LightConstants>();
        *light_cb = {
            .ambient_color = { 1.0f, 1.0f, 1.0f },
            .ambient_intensity = 30.0f,
            .sky_color = { 52.0f, 88.0f, 92.0f },
            .light_count = light_count
        };
        auto hdr_rt = rg.AllocateTransientRemote("Lighting/HDR",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE { .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .Color = { 0.0f, 0.0f, 0.0f, 0.0f } });
        auto hdr_rtv = rg.BindTransientRTV(hdr_rt);
        auto hdr_srv = rg.BindTransientSRV(hdr_rt);

        rg.AddGraphicsPass(
            DeferredLighting::TargetDeps(
                DepthStencilBinding<DXGI_FORMAT_UNKNOWN> {},
                RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>(&GetRTVHeap(), std::array { hdr_rtv }, UniLoadOp::DONT_CARE, UniStoreOp::STORE)
            ),
            [this, cam_cb, light_cb, light_descs, gbuffer_output_consts, lighting_srv_handles = std::move(lighting_srv_handles),
                width = params.width, height = params.height](GraphicsPassRecorder<DeferredLighting::TargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                DeferredLighting::PipelineBindings bindings(
                    DeferredLighting::IADeps(),
                    DeferredLighting::ResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>(&GetBindlessHeap(), lighting_srv_handles),
                        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_PIXEL>(light_descs.GetResource(), light_descs.GetOffset()),
                        Const32BitsBinding<DeferredLighting::GBufferOutputConsts, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL>(gbuffer_output_consts),
                        ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_PIXEL>(cam_cb.GetResource(), cam_cb.GetOffset()),
                        ConstantBufferBinding<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>(light_cb.GetResource(), light_cb.GetOffset())
                    )
                );
                rec.BindPSO(lighting_pso_, bindings);
                rec->Draw(3);
            }
        );

        // 5. ToneMapping Pass
        const ToneMapping::Consts tone_consts {
            .hdr_tex_offset = GetBindlessHeap().GetDescriptorIndex(hdr_srv)
        };
        rg.AddGraphicsPass(
            ToneMapping::TargetDeps(
                DepthStencilBinding<DXGI_FORMAT_UNKNOWN> {},
                RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>(&GetRTVHeap(), std::array { backbuffer_rtv_ }, UniLoadOp::DONT_CARE, UniStoreOp::STORE)
            ),
            [this, hdr_srv, tone_consts, width = params.width, height = params.height](GraphicsPassRecorder<ToneMapping::TargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                ToneMapping::PipelineBindings bindings(
                    ToneMapping::IADeps(),
                    ToneMapping::ResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>(&GetBindlessHeap(), std::vector { hdr_srv }),
                        Const32BitsBinding<ToneMapping::Consts, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL>(tone_consts)
                    )
                );
                rec.BindPSO(tone_mapping_pso_, bindings);
                rec->Draw(3);
            }
        );

        rg.Build();
        rg.Execute();
        GetRenderContext().Present();
    }

    void OnClose(WPARAM) override { Stop(); }
    void OnActive(WPARAM wp) override { if (LOWORD(wp) == WA_INACTIVE) camera_.ResetInput(); }
    void OnKeyDown(WPARAM key) override { if (key == VK_ESCAPE) Stop(); else camera_.OnKeyDown(key); }
    void OnKeyUp(WPARAM key) override { camera_.OnKeyUp(key); }
    void OnMouseButtonDown(int button, int x, int y) override { camera_.OnMouseButtonDown(button, x, y); }
    void OnMouseButtonUp(int button) override { camera_.OnMouseButtonUp(button); }
    void OnMouseMove(int x, int y) override { camera_.OnMouseMove(x, y); }
    void OnMouseWheel(int delta) override { camera_.OnMouseWheel(delta); }
};

int main() {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    BootstrapParameters params {
        .width = 1920,
        .height = 1080,
        .buffers = 3,
        .fps_limit = 0,
        .allow_vsync = false,
        .full_screen = WindowMode::BORDERLESS_FULL_SCREEN,
        .parallel_threads_count = 2,
        .graphics_queue_lists = 32,
        .copy_queue_lists = 32,
        .rtv_persist_slots_ = 64,
        .rtv_transient_slots_per_frame_ = 16,
        .dsv_persist_slots_ = 32,
        .dsv_transient_slots_per_frame_ = 8,
        .bindless_srv_persist_slots_ = 1024,
        .bindless_srv_transient_slots_per_frame_ = 16,
        .bindless_uav_persist_slots_ = 64,
        .bindless_uav_transient_slots_per_frame_ = 16,
        .persist_resources_slots_hint = 256,
        .transient_resources_slots_hint = 512,
        .resident_resources_slots_hint = 2048,
        .main_tlsf_alloc_size = 1024ull * 1024 * 1024,
        .dma_tlsf_alloc_size = 348ull * 1024 * 1024,
        .dma_upload_ringbuffer_size = 256ull * 1024 * 1024,
        .dma_download_ringbuffer_size = 256ull * 1024 * 1024,
        .persist_resource_size = 256ull * 1024 * 1024,
        .resident_resource_size = 1500ull * 1024 * 1024,
        .transient_remote_size_per_frame = 256ull * 1024 * 1024,
        .transient_upload_size_per_frame = 8ull * 1024 * 1024,
        .transient_readback_size_per_frame = 8ull * 1024 * 1024,
    };
    RayTracingDemo demo(params);
    demo.Start();
}

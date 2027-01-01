#include "../include/render/bootstrap.h"
#include "../include/render/camera.h"

using namespace Prism;

std::string FindAssets(std::string_view file_name) {
    if (std::string path = std::format("./{}", file_name); std::ifstream(path, std::ios::in).good()) return path;
    if (std::string path = std::format("../assets/{}", file_name); std::ifstream(path, std::ios::in).good()) return path;
    LFATAL("Cannot found assets {}", file_name);
    return {};
}

constexpr static std::string_view kEnvPath = "san_giuseppe_bridge.penv";
constexpr static std::string_view kModelPath = "EmeraldSquare_Day.pm";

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
            DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, // RGB = Albedo, A = AO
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

    using DrawConstsBinding = Const32BitsBinding<DrawConsts, 0, 0, D3D12_SHADER_VISIBILITY_VERTEX>;
    using ShadowConstsBinding = Const32BitsBinding<uint32_t, 1, 0, D3D12_SHADER_VISIBILITY_VERTEX>;

    using ShadowResourceDeps = PipelineResourceDependencies<
        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* VertexBuffer SSBO */
        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* PrimitiveDesc SSBO */
        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* MotionDesc SSBO */
        ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* LightDesc SSBO */
        DrawConstsBinding, /* b0 Draw Constants */
        ShadowConstsBinding /* b1 Shadow Constants */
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

    static Mat4DFP32 BuildLightVP(FreeCamera& camera, const Vec3DFP32& light_dir, const float center[3]) {
        const XMVECTOR dir = XMVector3Normalize(XMVectorSet(light_dir.x, light_dir.y, light_dir.z, 0.0f));
        const XMVECTOR focus = XMVectorSet(center[0], center[1], center[2], 1.0f);
        const XMVECTOR eye = XMVectorSubtract(focus, XMVectorScale(dir, camera.GetFarZ() * 0.5f));
        const XMVECTOR up = std::abs(XMVectorGetY(dir)) > 0.99f
            ? XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)
            : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        const XMMATRIX view = XMMatrixLookAtRH(eye, focus, up);
        const XMMATRIX proj = XMMatrixOrthographicRH(kOrthoSize, kOrthoSize, camera.GetNearZ(), camera.GetFarZ());
        Mat4DFP32 out {};
        XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(&out), view * proj);
        return out;
    }
};

struct PBRDeferredLighting {
    struct GBufferOutputConsts {
        uint32_t albedo_ao_tex_offset;
        uint32_t normal_roughness_tex_offset;
        uint32_t emissive_metal_tex_offset;
        uint32_t depth_stencil_tex_offset;
    };

    struct LightConstants {
        float ambient_color[3];
        float ambient_intensity;
        float sky_color[3];
        uint32_t light_count;
        uint32_t irradiance_tex_offset;
        uint32_t prefiltered_tex_offset;
        float prefiltered_max_mip;
        float ibl_intensity;
    };

    using GBufferOutputBinding = Const32BitsBinding<GBufferOutputConsts, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL>;
    using CameraCBBinding = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_PIXEL>;
    using LightCBBinding = ConstantBufferBinding<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>;
    using LightDescSSBOBinding = ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_PIXEL>;

    using LightingResourceDeps = PipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>,
        LightDescSSBOBinding,
        GBufferOutputBinding,
        CameraCBBinding,
        LightCBBinding
    >;

    using LightingIADeps = GraphicsPipelineIADependencies<>;

    using LightingTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_UNKNOWN>,
        RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>
    >;

    using LightingStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        ShadowComparisonSampler<0>,
        LinearClampSampler<1, 0, D3D12_SHADER_VISIBILITY_PIXEL>
    >;
    using LightingPipelineBindings = GraphicsPipelineBindings<LightingTargetDeps, LightingIADeps, LightingResourceDeps, LightingStaticSamplerDeps>;
};

struct ToneMapping {
    enum class OutputMode {
        SDR_sRGB,
        HDR_scRGB,
        HDR10_PQ,
    };

    struct ToneMappingConsts {
        uint32_t hdr_tex_offset;
        uint32_t output_mode;
        float paper_white_nits;
        float max_display_nits;
    };

    using ToneMappingResourceDeps = GraphicsPipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
        Const32BitsBinding<ToneMappingConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>, // Tone Mapping Constants
        ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL> // CameraInfo Constant Buffer
    >;

    using ToneMappingStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<>;

    using ToneMappingIADeps = GraphicsPipelineIADependencies<>;

    using ToneMappingTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_UNKNOWN>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;

    using ToneMappingPipelineBindings = GraphicsPipelineBindings<ToneMappingTargetDeps, ToneMappingIADeps, ToneMappingResourceDeps, ToneMappingStaticSamplerDeps>;
};

struct SkyBox {
    struct SkyBoxConsts {
        Mat4DFP32 world_transform;
        uint32_t cubemap_bindless_index;
        float intensity;
    };

    using VertexBinding = PerVertexSlotBinding<0,
        IAElement<"POSITION", DXGI_FORMAT_R32G32B32_FLOAT, 0>
    >;

    using SkyBoxResourceDeps = GraphicsPipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>,
        Const32BitsBinding<SkyBoxConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>,
        ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>
    >;

    using SkyBoxStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        LinearClampSampler<0, 0, D3D12_SHADER_VISIBILITY_PIXEL>
    >;

    using SkyBoxIADeps = GraphicsPipelineIADependencies<
        VertexBinding
    >;

    using SkyBoxTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>
    >;

    using SkyBoxPipelineBindings = GraphicsPipelineBindings<SkyBoxTargetDeps, SkyBoxIADeps, SkyBoxResourceDeps, SkyBoxStaticSamplerDeps>;
};

struct ForwardTransparent {
    using DrawConstsBinding = Const32BitsBinding<DrawConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
    using CameraCBBinding = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>;
    using LightCBBinding = ConstantBufferBinding<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>;

    using TransparentResourceDeps = PipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>,
        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* VertexBuffer SSBO Binding */
        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* PrimitiveDesc SSBO Binding */
        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>, /* MaterialDesc SSBO Binding */
        ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_VERTEX>, /* MotionDesc SSBO Binding */
        ReadOnlySSBOBinding<4, 0, D3D12_SHADER_VISIBILITY_PIXEL>, /* LightDesc SSBO Binding */
        DrawConstsBinding, /* b0 Draw Constants */
        CameraCBBinding, /* b1 Camera Constants */
        LightCBBinding /* b2 Light Constants */
    >;

    using TransparentIADeps = GraphicsPipelineIADependencies<
        IndexBufferBinding<DXGI_FORMAT_R32_UINT> /* IndexBuffer */
    >;

    using TransparentTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>
    >;

    using TransparentStaticSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        LinearWrapSampler<0, 0, D3D12_SHADER_VISIBILITY_PIXEL>,
        ShadowComparisonSampler<1, 0, D3D12_SHADER_VISIBILITY_PIXEL>,
        LinearClampSampler<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>
    >;
    using TransparentPipelineBindings = GraphicsPipelineBindings<TransparentTargetDeps, TransparentIADeps, TransparentResourceDeps, TransparentStaticSamplerDeps>;
    static constexpr uint32_t kDrawConstsRPI = TransparentResourceDeps::RootParamIndex<DrawConstsBinding>();
};

struct Blur {
    struct BlurConsts {
        uint32_t depth_buffer_bindless_offset;
        uint32_t back_buffer_bindless_offset;
        uint32_t blur_buffer_bindless_offset;
        uint32_t pick_x;
        uint32_t pick_y;
    };
    using BlurCB = Const32BitsBinding<BlurConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
    using BlurCameraCB = ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>;

    using BlurResourceDeps = ComputePipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
        BlurCB,
        BlurCameraCB
    >;
    using BlurStaticSamplerDeps = ComputePipelineStaticSamplerDependencies<LinearClampSampler<0, 0, D3D12_SHADER_VISIBILITY_ALL>>;
    using BlurPipelineBindings = ComputePipelineBindings<BlurResourceDeps, BlurStaticSamplerDeps>;
};

class Demo : public PrismRenderEngine {
    FreeCamera camera_;
    PerformanceMonitor perf_monitor_;
    RTVHeap::Handle backbuffer_rtv_ {};
    BindlessHeap::Handle backbuffer_srv_ {};
    std::optional<PrismModel> showcase_pm_;
    std::vector<BindlessHeap::Handle> showcase_tex_slots_;
    GraphicsPSOHandle shadow_pso_ { nullptr };
    GraphicsPSOHandle gbuffer_pso_ { nullptr };
    GraphicsPSOHandle lighting_pso_ { nullptr };
    GraphicsPSOHandle skybox_pso_ { nullptr };
    GraphicsPSOHandle transparent_back_pso_ { nullptr };
    GraphicsPSOHandle transparent_front_pso_ { nullptr };
    GraphicsPSOHandle tone_mapping_pso_ { nullptr };
    ComputePSOHandle blur_pso_ { nullptr };
    PersistResourceHandle cubemap_vertex_buffer_;
    ToneMapping::ToneMappingConsts tone_mapping_consts_;
    PrismModelCubeMap skybox_;

    FixedByteBuffer LoadShaderBytecode(const std::string& filename) {
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "../shader/engine_demo_pbr/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), "shader/engine_demo_pbr/" + filename)) return std::move(*buf);
        if (auto buf = ReadFileIntoBuffer(GetBufferAllocator(), filename)) return std::move(*buf);
        LFATAL("Cannot load compiled shader bytecode '{}'", filename);
        return FixedByteBuffer(GetBufferAllocator(), 0);
    }

public:
    explicit Demo(const BootstrapParameters& params)
        : PrismRenderEngine(params),
          camera_(params.width, params.height, XMConvertToRadians(60.0f)) {
        camera_.SetPosition(0.0f, 2.5f, 8.0f);
        camera_.SetLookAt(0.0f, 1.5f, 0.0f);
        camera_.Aperture() = 4.0f;
        camera_.ShutterTime() = 1.0f / 400.0f;
        camera_.ISO() = 100.0f;
        camera_.SetFarZ(1000.0f);

        tone_mapping_consts_ = {
            .hdr_tex_offset = kInvalidU32,
            .output_mode = static_cast<uint32_t>(ToneMapping::OutputMode::SDR_sRGB),
            .paper_white_nits = 200.0f,
            .max_display_nits = 1000.0f
        };

        backbuffer_rtv_ = GetRenderGraph().BindPersistRTV(GetRenderContext().GetBackBuffer());
        backbuffer_srv_ = GetRenderGraph().BindPersistSRV(GetRenderContext().GetBackBuffer());
        skybox_ = GetCubeMapLoader().LoadCubeMap(FindAssets(kEnvPath));
        {
            static constexpr Vec3DFP32 kCubeVertices[36] {
                {  1.0f, -1.0f, -1.0f }, {  1.0f, -1.0f,  1.0f }, {  1.0f,  1.0f,  1.0f },
                {  1.0f,  1.0f,  1.0f }, {  1.0f,  1.0f, -1.0f }, {  1.0f, -1.0f, -1.0f },
                { -1.0f, -1.0f,  1.0f }, { -1.0f, -1.0f, -1.0f }, { -1.0f,  1.0f, -1.0f },
                { -1.0f,  1.0f, -1.0f }, { -1.0f,  1.0f,  1.0f }, { -1.0f, -1.0f,  1.0f },
                { -1.0f,  1.0f, -1.0f }, {  1.0f,  1.0f, -1.0f }, {  1.0f,  1.0f,  1.0f },
                {  1.0f,  1.0f,  1.0f }, { -1.0f,  1.0f,  1.0f }, { -1.0f,  1.0f, -1.0f },
                { -1.0f, -1.0f,  1.0f }, {  1.0f, -1.0f,  1.0f }, {  1.0f, -1.0f, -1.0f },
                {  1.0f, -1.0f, -1.0f }, { -1.0f, -1.0f, -1.0f }, { -1.0f, -1.0f,  1.0f },
                { -1.0f, -1.0f,  1.0f }, { -1.0f,  1.0f,  1.0f }, {  1.0f,  1.0f,  1.0f },
                {  1.0f,  1.0f,  1.0f }, {  1.0f, -1.0f,  1.0f }, { -1.0f, -1.0f,  1.0f },
                {  1.0f, -1.0f, -1.0f }, {  1.0f,  1.0f, -1.0f }, { -1.0f,  1.0f, -1.0f },
                { -1.0f,  1.0f, -1.0f }, { -1.0f, -1.0f, -1.0f }, {  1.0f, -1.0f, -1.0f }
            };
            cubemap_vertex_buffer_ = GetRenderGraph().CreatePersistResource("SkyBox/CubeVB", ResourceDescHelper::Buffer(sizeof(kCubeVertices)));
            FixedByteBuffer vb_data(GetDMACopyEngine().GetBufferAllocator(), sizeof(kCubeVertices));
            std::memcpy(vb_data.Data(), kCubeVertices, sizeof(kCubeVertices));
            auto upload_h = GetDMACopyEngine().UploadBuffer(std::move(vb_data), cubemap_vertex_buffer_);
            GetDMACopyEngine().Sync(upload_h);
        }
        showcase_pm_.emplace(GetPrismModelLoader().LoadModel(FindAssets(kModelPath)));
        showcase_tex_slots_.reserve(showcase_pm_->textures.size());
        for (const auto& tex : showcase_pm_->textures) showcase_tex_slots_.push_back(tex.bindless_slot);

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

        auto skybox_vs_buf = LoadShaderBytecode("cubemap_vs.cso");
        auto skybox_ps_buf = LoadShaderBytecode("cubemap_ps.cso");
        skybox_pso_ = GetGraphicsPipelineManager().CreatePipeline<SkyBox::SkyBoxPipelineBindings>("SkyBox", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = skybox_vs_buf.Data(), .BytecodeLength = skybox_vs_buf.GetReadLimit() };
            desc.PS = { .pShaderBytecode = skybox_ps_buf.Data(), .BytecodeLength = skybox_ps_buf.GetReadLimit() };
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
                .DepthEnable = TRUE,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO,
                .DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
                .StencilEnable = FALSE
            };
            desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            desc.SampleDesc = { .Count = 1, .Quality = 0 };
        });
        auto blur_cs_buf = LoadShaderBytecode("blur_cs.cso");
        blur_pso_ = GetComputePipelineManager().CreatePipeline<Blur::BlurPipelineBindings>("Blur", [&](D3D12_COMPUTE_PIPELINE_STATE_DESC& desc) {
            desc.CS = { .pShaderBytecode = blur_cs_buf.Data(), .BytecodeLength = blur_cs_buf.GetReadLimit() };
        });

        auto transparent_vs_buf = LoadShaderBytecode("transparent_vs.cso");
        auto transparent_ps_buf = LoadShaderBytecode("transparent_ps.cso");
        auto build_transparent_pso = [&](const char* name, D3D12_CULL_MODE cull_mode) {
            return GetGraphicsPipelineManager().CreatePipeline<ForwardTransparent::TransparentPipelineBindings>(name, [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
                desc.VS = { .pShaderBytecode = transparent_vs_buf.Data(), .BytecodeLength = transparent_vs_buf.GetReadLimit() };
                desc.PS = { .pShaderBytecode = transparent_ps_buf.Data(), .BytecodeLength = transparent_ps_buf.GetReadLimit() };
                desc.BlendState = {
                    .AlphaToCoverageEnable = FALSE,
                    .IndependentBlendEnable = FALSE,
                    .RenderTarget = {{
                        .BlendEnable = TRUE,
                        .LogicOpEnable = FALSE,
                        .SrcBlend = D3D12_BLEND_ONE,
                        .DestBlend = D3D12_BLEND_INV_SRC_ALPHA,
                        .BlendOp = D3D12_BLEND_OP_ADD,
                        .SrcBlendAlpha = D3D12_BLEND_ONE,
                        .DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA,
                        .BlendOpAlpha = D3D12_BLEND_OP_ADD,
                        .LogicOp = D3D12_LOGIC_OP_NOOP,
                        .RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL
                    }}
                };
                desc.SampleMask = UINT_MAX;
                desc.RasterizerState = {
                    .FillMode = D3D12_FILL_MODE_SOLID,
                    .CullMode = cull_mode,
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
                    .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO,
                    .DepthFunc = D3D12_COMPARISON_FUNC_LESS,
                    .StencilEnable = FALSE
                };
                desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
                desc.SampleDesc = { .Count = 1, .Quality = 0 };
            });
        };
        transparent_back_pso_ = build_transparent_pso("ForwardTransparentBack", D3D12_CULL_MODE_FRONT);
        transparent_front_pso_ = build_transparent_pso("ForwardTransparentFront", D3D12_CULL_MODE_BACK);

        auto tone_mapping_vs_buf = LoadShaderBytecode("tone_mapping_vs.cso");
        auto tone_mapping_ps_buf = LoadShaderBytecode("tone_mapping_ps.cso");
        tone_mapping_pso_ = GetGraphicsPipelineManager().CreatePipeline<ToneMapping::ToneMappingPipelineBindings>("ToneMapping", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
            desc.VS = { .pShaderBytecode = tone_mapping_vs_buf.Data(), .BytecodeLength = tone_mapping_vs_buf.GetReadLimit() };
            desc.PS = { .pShaderBytecode = tone_mapping_ps_buf.Data(), .BytecodeLength = tone_mapping_ps_buf.GetReadLimit() };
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

        auto& streaming = GetStreamingAssetsManager();
        showcase_pm_->AcquireGeometry(streaming);
        showcase_pm_->AcquireAllTextures(streaming);
        skybox_.Acquire();
        const bool pm_ready = showcase_pm_->IsGeometryReady(streaming);
        const auto& params = GetBootParams();
        auto gbuffer_ds = rg.AllocateTransientRemote("GBuffer/DepthStencilBuffer",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R32_TYPELESS, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
            UniResourceStates::DEPTH_WRITE,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_D32_FLOAT,
                .DepthStencil = {
                    .Depth = 1.0f,
                    .Stencil = 0
                }
            }
        );
        auto gbuffer_rt_albedo_ao = rg.AllocateTransientRemote("GBuffer/RenderTarget_Albedo_AO",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
                .Color = { 0.0f, 0.0f, 0.0f, 0.0f }
            }
        );

        auto gbuffer_rt_normal_roughness = rg.AllocateTransientRemote("GBuffer/RenderTarget_Normal_Roughness",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                .Color = { 0.0f, 0.0f, 0.0f, 0.0f }
            }
        );

        auto gbuffer_rt_emissive_metallic = rg.AllocateTransientRemote("GBuffer/RenderTarget_Emissive_Metallic",
            ResourceDescHelper::Texture2D(params.width, params.height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                .Color = { 0.0f, 0.0f, 0.0f, 0.0f }
            }
        );

        auto gbuffer_depth_dsv = rg.BindTransientDSV(gbuffer_ds);
        auto gbuffer_depth_ro_dsv = rg.BindTransientDSV(gbuffer_ds, [](D3D12_DEPTH_STENCIL_VIEW_DESC& desc) {
            desc.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        });
        auto gbuffer_rtv_albedo_ao = rg.BindTransientRTV(gbuffer_rt_albedo_ao);
        auto gbuffer_rtv_normal_roughness = rg.BindTransientRTV(gbuffer_rt_normal_roughness);
        auto gbuffer_rtv_emissive_metallic = rg.BindTransientRTV(gbuffer_rt_emissive_metallic);

        auto gbuffer_srv_albedo_ao = rg.BindTransientSRV(gbuffer_rt_albedo_ao);
        auto gbuffer_srv_normal_roughness = rg.BindTransientSRV(gbuffer_rt_normal_roughness);
        auto gbuffer_srv_emissive_metallic = rg.BindTransientSRV(gbuffer_rt_emissive_metallic);
        auto gbuffer_srv_depth = rg.BindTransientSRV(gbuffer_ds);

        std::vector<BindlessHeap::Handle> gbuffer_srv_handles {
            gbuffer_srv_albedo_ao,
            gbuffer_srv_normal_roughness,
            gbuffer_srv_emissive_metallic,
            gbuffer_srv_depth
        };
        std::vector<BindlessHeap::Handle> transparent_srv_handles = showcase_tex_slots_;

        struct DirectionalShadowTask {
            uint32_t light_index;
            DSVHeap::Handle dsv;
        };
        std::vector<DirectionalShadowTask> dir_shadow_tasks;

        constexpr float kSceneCenter[3] { 0.0f, 1.5f, 0.0f };
        const uint32_t light_count = pm_ready ? static_cast<uint32_t>(showcase_pm_->lights.size()) : 0u;
        auto light_descs = rg.AllocateConstantBufferArray<LightDesc>(std::max<uint32_t>(1u, light_count));
        if (pm_ready) {
            using LightType = PrismModelSerialize::PrismModelLightDesc::Type;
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
                if (src_light.type == LightType::DIRECTIONAL_CAST) {
                    auto shadow_map = rg.AllocateTransientRemote(std::format("ShadowMap/Directional #{}", i),
                        ResourceDescHelper::Texture2D(ShadowMap::kResolution, ShadowMap::kResolution, DXGI_FORMAT_R32_TYPELESS, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
                        UniResourceStates::DEPTH_WRITE,
                        D3D12_CLEAR_VALUE {
                            .Format = DXGI_FORMAT_D32_FLOAT,
                            .DepthStencil = {
                                .Depth = 1.0f,
                                .Stencil = 0
                            }
                        }
                    );
                    auto shadow_map_dsv = rg.BindTransientDSV(shadow_map);
                    auto shadow_map_srv = rg.BindTransientSRV(shadow_map);
                    gbuffer_srv_handles.push_back(shadow_map_srv);
                    transparent_srv_handles.push_back(shadow_map_srv);
                    dir_shadow_tasks.push_back({ .light_index = static_cast<uint32_t>(i), .dsv = shadow_map_dsv });

                    light_descs[i].bindless_shadow_map_index = GetBindlessHeap().GetDescriptorIndex(shadow_map_srv);
                    light_descs[i].shadow_vp = ShadowMap::BuildLightVP(camera_, light_descs[i].direction, kSceneCenter);
                    light_descs[i].shadow_bias = 0.0005f;
                    light_descs[i].shadow_normal_bias = 0.04f;
                    light_descs[i].shadow_texel_size = 1.0f / static_cast<float>(ShadowMap::kResolution);
                }
            }
        }

        uint32_t irradiance_tex_offset = kInvalidU32;
        if (skybox_.IsIrradianceResident()) {
            const auto irr_slot = skybox_.GetIrradianceBindlessSlot();
            gbuffer_srv_handles.push_back(irr_slot);
            transparent_srv_handles.push_back(irr_slot);
            irradiance_tex_offset = GetBindlessHeap().GetDescriptorIndex(irr_slot);
        }
        uint32_t prefiltered_tex_offset = kInvalidU32;
        float prefiltered_max_mip = 0.0f;
        if (skybox_.IsPrefilteredResident()) {
            const auto pref_slot = skybox_.GetPrefilteredBindlessSlot();
            gbuffer_srv_handles.push_back(pref_slot);
            transparent_srv_handles.push_back(pref_slot);
            prefiltered_tex_offset = GetBindlessHeap().GetDescriptorIndex(pref_slot);
            prefiltered_max_mip = static_cast<float>(skybox_.prefiltered.desc.mip_levels - 1u);
        }

        auto light_cb = rg.AllocateConstantBuffer<PBRDeferredLighting::LightConstants>();
        *light_cb = {
            .ambient_color = { 1.0f, 1.0f, 1.0f },
            .ambient_intensity = 50.0f,
            .sky_color = { 52.0f, 88.0f, 92.0f },
            .light_count = light_count,
            .irradiance_tex_offset = irradiance_tex_offset,
            .prefiltered_tex_offset = prefiltered_tex_offset,
            .prefiltered_max_mip = prefiltered_max_mip,
            .ibl_intensity = 100.0f
        };

        for (const auto& task : dir_shadow_tasks) {
            rg.AddGraphicsPass(
                ShadowMap::ShadowTargetDeps(
                    DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&GetDSVHeap(), task.dsv, UniLoadOp::CLEAR, UniStoreOp::STORE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE, 1.0f),
                    RenderTargetBinding<> {}
                ),
                [this, pm_ready, light_descs, light_index = task.light_index](GraphicsPassRecorder<ShadowMap::ShadowTargetDeps>& rec) {
                    rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(ShadowMap::kResolution), .height = static_cast<float>(ShadowMap::kResolution) } });
                    rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(ShadowMap::kResolution), .bottom = static_cast<int32_t>(ShadowMap::kResolution) } });
                    rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                    if (!pm_ready) return;
                    const auto& pm = *showcase_pm_;

                    ShadowMap::ShadowPipelineBindings bindings(
                        ShadowMap::ShadowIADeps(IndexBufferBinding<DXGI_FORMAT_R32_UINT>(pm.index_buffer.resource)),
                        ShadowMap::ShadowResourceDeps(
                            ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm.vertex_buffer.resource),
                            ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm.primitive_buffer.resource),
                            ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm.motion_buffer.resource),
                            ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_VERTEX>(light_descs.GetResource(), light_descs.GetOffset()),
                            ShadowMap::DrawConstsBinding {},
                            ShadowMap::ShadowConstsBinding(light_index)
                        )
                    );
                    rec.BindPSO(shadow_pso_, bindings);

                    for (const auto& inst : pm.instances) {
                        for (const auto& prim : inst.primitives) {
                            if (pm.IsTransparent(prim)) continue;
                            DrawConsts dc { .primitive_id = prim.primitive_id, .bindless_slot_start = pm.bindless_slot_start };
                            rec->BindPushConstants(ShadowMap::kDrawConstsRPI, dc);
                            rec->DrawIndexed(prim.indices_count, 1, prim.indices_offset, 0, 0);
                        }
                    }
                }
            );
        }

        rg.AddGraphicsPass(
            GBuffer::GBufferTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&GetDSVHeap(), gbuffer_depth_dsv, UniLoadOp::CLEAR, UniStoreOp::STORE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE, 1.0f),
                RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT>(
                    &GetRTVHeap(), std::array { gbuffer_rtv_albedo_ao, gbuffer_rtv_normal_roughness, gbuffer_rtv_emissive_metallic }, UniLoadOp::CLEAR, UniStoreOp::STORE, std::array { 0.0f, 0.0f, 0.0f, 0.0f }
                )
            ),
            [this, pm_ready, cam_cb, width = params.width, height = params.height](GraphicsPassRecorder<GBuffer::GBufferTargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                if (!pm_ready) return;
                const auto& pm = *showcase_pm_;

                GBuffer::GBufferPipelineBindings bindings(
                    GBuffer::GBufferIADeps(IndexBufferBinding<DXGI_FORMAT_R32_UINT>(pm.index_buffer.resource)),
                    GBuffer::GBufferResourceDeps(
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

        PBRDeferredLighting::GBufferOutputConsts gbuffer_output_consts {
            .albedo_ao_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_albedo_ao),
            .normal_roughness_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_normal_roughness),
            .emissive_metal_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_emissive_metallic),
            .depth_stencil_tex_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_depth)
        };
        auto hdr_rt = rg.AllocateTransientRemote("RenderTargetHDR",
            ResourceDescHelper::Texture2D(GetBootParams().width, GetBootParams().height, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
            UniResourceStates::RENDER_TARGET,
            D3D12_CLEAR_VALUE {
                .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                .Color = { 0.0f, 0.0f, 0.0f, 0.0f }
            }
        );
        auto hdr_rtv = rg.BindTransientRTV(hdr_rt);
        auto hdr_srv = rg.BindTransientSRV(hdr_rt);

        rg.AddGraphicsPass(
            PBRDeferredLighting::LightingTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_UNKNOWN> {},
                RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>(
                    &GetRTVHeap(), std::array { hdr_rtv }, UniLoadOp::DONT_CARE, UniStoreOp::STORE
                )
            ),
            [this, cam_cb, light_cb, light_descs, gbuffer_output_consts, gbuffer_srv_handles = std::move(gbuffer_srv_handles), width = params.width, height = params.height](GraphicsPassRecorder<PBRDeferredLighting::LightingTargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                PBRDeferredLighting::LightingPipelineBindings bindings(
                    PBRDeferredLighting::LightingIADeps(),
                    PBRDeferredLighting::LightingResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>(&GetBindlessHeap(), gbuffer_srv_handles),
                        PBRDeferredLighting::LightDescSSBOBinding(light_descs.GetResource(), light_descs.GetOffset()),
                        PBRDeferredLighting::GBufferOutputBinding(gbuffer_output_consts),
                        PBRDeferredLighting::CameraCBBinding(cam_cb.GetResource(), cam_cb.GetOffset()),
                        PBRDeferredLighting::LightCBBinding(light_cb.GetResource(), light_cb.GetOffset())
                    )
                );
                rec.BindPSO(lighting_pso_, bindings);
                rec->Draw(3);
            }
        );

        if (skybox_.IsResident()) {
            Mat4DFP32 skybox_world {};
            XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(&skybox_world),
                XMMatrixTranslation(cam_cb->camera_pos[0], cam_cb->camera_pos[1], cam_cb->camera_pos[2]));
            const SkyBox::SkyBoxConsts skybox_consts {
                .world_transform = skybox_world,
                .cubemap_bindless_index = GetBindlessHeap().GetDescriptorIndex(skybox_.GetBindlessSlot()),
                .intensity = 100.0f
            };
            rg.AddGraphicsPass(
                SkyBox::SkyBoxTargetDeps(
                    DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&GetDSVHeap(), gbuffer_depth_ro_dsv,
                        UniLoadOp::LOAD, UniStoreOp::DONT_CARE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE,
                        1.0f, uint8_t { 0 }, UniResourceStates::DEPTH_READ),
                    RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>(
                        &GetRTVHeap(), std::array { hdr_rtv }, UniLoadOp::LOAD, UniStoreOp::STORE
                    )
                ), [this, cam_cb, skybox_consts, width = params.width, height = params.height](GraphicsPassRecorder<SkyBox::SkyBoxTargetDeps>& rec) {
                    rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                    rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                    rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);
                    SkyBox::SkyBoxPipelineBindings bindings(
                        SkyBox::SkyBoxIADeps(
                            SkyBox::VertexBinding(cubemap_vertex_buffer_, sizeof(Vec3DFP32))
                        ),
                        SkyBox::SkyBoxResourceDeps(
                            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>(&GetBindlessHeap(), std::vector { skybox_.GetBindlessSlot() }),
                            Const32BitsBinding<SkyBox::SkyBoxConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>(skybox_consts),
                            ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>(cam_cb.GetResource(), cam_cb.GetOffset())
                        )
                    );
                    rec.BindPSO(skybox_pso_, bindings);
                    rec->Draw(36);
                }
            );
        }

        rg.AddGraphicsPass(
            ForwardTransparent::TransparentTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&GetDSVHeap(), gbuffer_depth_ro_dsv,
                    UniLoadOp::LOAD, UniStoreOp::DONT_CARE, UniLoadOp::DONT_CARE, UniStoreOp::DONT_CARE,
                    1.0f, uint8_t { 0 }, UniResourceStates::DEPTH_READ),
                RenderTargetBinding<DXGI_FORMAT_R16G16B16A16_FLOAT>(
                    &GetRTVHeap(), std::array { hdr_rtv }, UniLoadOp::LOAD, UniStoreOp::STORE
                )
            ),
            [this, pm_ready, cam_cb, light_descs, light_cb, transparent_srv_handles = std::move(transparent_srv_handles), width = params.width, height = params.height](GraphicsPassRecorder<ForwardTransparent::TransparentTargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);

                if (!pm_ready) return;
                auto& pm = *showcase_pm_;

                ForwardTransparent::TransparentPipelineBindings bindings(
                    ForwardTransparent::TransparentIADeps(IndexBufferBinding<DXGI_FORMAT_R32_UINT>(pm.index_buffer.resource)),
                    ForwardTransparent::TransparentResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_PIXEL>(&GetBindlessHeap(), transparent_srv_handles),
                        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm.vertex_buffer.resource),
                        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm.primitive_buffer.resource),
                        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_PIXEL>(pm.material_buffer.resource),
                        ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_VERTEX>(pm.motion_buffer.resource),
                        ReadOnlySSBOBinding<4, 0, D3D12_SHADER_VISIBILITY_PIXEL>(light_descs.GetResource(), light_descs.GetOffset()),
                        ForwardTransparent::DrawConstsBinding {},
                        ForwardTransparent::CameraCBBinding(cam_cb.GetResource(), cam_cb.GetOffset()),
                        ForwardTransparent::LightCBBinding(light_cb.GetResource(), light_cb.GetOffset())
                    )
                );
                std::vector<const PrismModel::DrawablePrimitive*> front_primitives;
                std::vector<const PrismModel::DrawablePrimitive*> back_primitives;
                const Vec3DFP32 cam_pos { cam_cb->camera_pos[0], cam_cb->camera_pos[1], cam_cb->camera_pos[2] };
                for (const auto& inst : pm.instances) {
                    const auto& transparent_draws = pm.SortInstancePrimitivesByDistance<false>(inst.id, cam_pos, [&](const PrismModel::DrawablePrimitive& prim) {
                        return pm.IsTransparent(prim);
                    });
                    for (const uint32_t idx : transparent_draws) {
                        const auto& prim = inst.primitives[idx];
                        if (pm.IsDoubleSided(prim)) {
                            back_primitives.push_back(&prim);
                        }
                        front_primitives.push_back(&prim);
                    }
                }
                DrawConsts dc { .bindless_slot_start = pm.bindless_slot_start };
                rec.BindPSO(transparent_front_pso_, bindings);
                for (auto* p : front_primitives) {
                    dc.primitive_id = p->primitive_id;
                    rec->BindPushConstants(ForwardTransparent::kDrawConstsRPI, dc);
                    rec->DrawIndexed(p->indices_count, 1, p->indices_offset, 0, 0);
                }
                rec.BindPSO(transparent_back_pso_, bindings);
                for (auto* p : back_primitives) {
                    dc.primitive_id = p->primitive_id;
                    rec->BindPushConstants(ForwardTransparent::kDrawConstsRPI, dc);
                    rec->DrawIndexed(p->indices_count, 1, p->indices_offset, 0, 0);
                }
            }
        );

        auto blur_buffer = rg.AllocateTransientRemote("BlurBuffer",
            ResourceDescHelper::Texture2D(GetBootParams().width, GetBootParams().height, DXGI_FORMAT_R16G16B16A16_UNORM, 1,
                D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
        auto blur_buffer_uav = rg.BindTransientUAV(blur_buffer);
        auto blur_buffer_srv = rg.BindTransientSRV(blur_buffer);
        tone_mapping_consts_.hdr_tex_offset = GetBindlessHeap().GetDescriptorIndex(hdr_srv);
        rg.AddComputePass([&](ComputePassRecorder& rec) {
            Blur::BlurPipelineBindings bindings(
                Blur::BlurResourceDeps(
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { gbuffer_srv_depth, backbuffer_srv_ }, UniResourceStates::COMPUTE_SHADER_RESOURCE),
                    BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { blur_buffer_uav }, UniResourceStates::COMPUTE_UAV),
                    Blur::BlurCB(Blur::BlurConsts {
                        .depth_buffer_bindless_offset = GetBindlessHeap().GetDescriptorIndex(gbuffer_srv_depth),
                        .back_buffer_bindless_offset = GetBindlessHeap().GetDescriptorIndex(hdr_srv),
                        .blur_buffer_bindless_offset = GetBindlessHeap().GetDescriptorIndex(blur_buffer_uav),
                        .pick_x = 960,
                        .pick_y = 540
                    }),
                    Blur::BlurCameraCB(cam_cb.GetResource(), cam_cb.GetOffset())
                )
            );
            constexpr uint32_t kGroupSize = 8;
            auto dispatch_x = (GetBootParams().width + kGroupSize - 1) / (kGroupSize);
            auto dispatch_y = (GetBootParams().height + kGroupSize - 1) / (kGroupSize);
            rec.BindPSO(blur_pso_, bindings);
            rec->Dispatch(dispatch_x, dispatch_y, 1);
        });

        rg.AddGraphicsPass(
            ToneMapping::ToneMappingTargetDeps(
                DepthStencilBinding<DXGI_FORMAT_UNKNOWN> {},
                RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>(
                    &GetRTVHeap(), std::array { backbuffer_rtv_ }, UniLoadOp::DONT_CARE, UniStoreOp::STORE
                )
            ), [this, blur_buffer_srv, hdr_srv, cam_cb, width = params.width, height = params.height](GraphicsPassRecorder<ToneMapping::ToneMappingTargetDeps>& rec) {
                rec->SetViewPorts({ UniViewport { .x = 0.0f, .y = 0.0f, .width = static_cast<float>(width), .height = static_cast<float>(height) } });
                rec->SetScissorRects({ UniRect { .left = 0, .top = 0, .right = static_cast<int32_t>(width), .bottom = static_cast<int32_t>(height) } });
                rec->SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);
                ToneMapping::ToneMappingPipelineBindings bindings(
                    ToneMapping::ToneMappingIADeps(),
                    ToneMapping::ToneMappingResourceDeps(
                        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>(&GetBindlessHeap(), std::vector { blur_buffer_srv }),
                        Const32BitsBinding<ToneMapping::ToneMappingConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL>(tone_mapping_consts_),
                        ConstantBufferBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>(cam_cb.GetResource(), cam_cb.GetOffset())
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
        .persist_resource_size = 1024ull * 1024 * 1024,
        .resident_resource_size = 2048ull * 1024 * 1024,
        .transient_remote_size_per_frame = 256ull * 1024 * 1024,
        .transient_upload_size_per_frame = 8ull * 1024 * 1024,
        .transient_readback_size_per_frame = 8ull * 1024 * 1024,
    };
    Demo demo(params);
    demo.Start();
}

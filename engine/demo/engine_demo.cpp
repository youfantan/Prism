#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

#include "../include/graph/render_graph.h"
#include "../include/render/graphics_pipeline.h"
#include "../include/io/image.h"
#include "../include/io/model.h"
#include "../include/render/camera.h"

using namespace Prism;

namespace {
    struct DemoApp {
        bool closed = false;
        FreeCamera* camera { nullptr };
        void OnClose(WPARAM) { closed = true; }
        void OnActive(WPARAM wp) { if (LOWORD(wp) == WA_INACTIVE && camera) camera->ResetInput(); }
        void OnKeyDown(WPARAM key) {
            if (key == VK_ESCAPE) closed = true;
            else if (camera) camera->OnKeyDown(key);
        }
        void OnKeyUp(WPARAM key) { if (camera) camera->OnKeyUp(key); }
        void OnMouseButtonDown(int button, int x, int y) { if (camera) camera->OnMouseButtonDown(button, x, y); }
        void OnMouseButtonUp(int button) { if (camera) camera->OnMouseButtonUp(button); }
        void OnMouseMove(int x, int y) { if (camera) camera->OnMouseMove(x, y); }
        void OnMouseWheel(int delta) { if (camera) camera->OnMouseWheel(delta); }
    };

    struct DrawPushConst {
        XMFLOAT4X4 vp_matrix;
        float camera_pos[4];
        uint32_t primitive_id;
        uint32_t instance_id;
    };

    std::string ResolveFile(std::initializer_list<std::string> candidates) {
        for (const auto& p : candidates) {
            if (std::filesystem::exists(p)) return p;
        }
        LFATAL("Required file not found (first candidate: {})", *candidates.begin());
        return {};
    }

    ByteBuffer LoadShaderBlob(TLSFAllocator<HeapAllocator>& alloc, const std::string& filename) {
        const auto path = ResolveFile({
            "../shader/engine_demo/" + filename
        });
        auto buf = ReadFileIntoBuffer(alloc, path);
        if (!buf) LFATAL("Failed to read compiled shader '{}'", path);
        return std::move(buf.value());
    }
}

int main() {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    constexpr uint32_t kWidth = 1920, kHeight = 1080, kBuffers = 2;
    constexpr uint64_t kMaxTextures = 64;

    DemoApp app;
    Window<DemoApp> window(GetModuleHandle(nullptr), kWidth, kHeight, &app);
    DXDevice device;
    TLSFAllocator<HeapAllocator> cpu_alloc(TLSFAllocatorProfile{ .Total = 256 * 1024 * 1024 });
    FenceSet fences(device);
    CommandQueue<UniGraphicsCommandList> gqueue(device, fences, 8);
    CommandQueue<UniCopyCommandList> cpqueue(device, fences, 32);
    RenderContext ctx(device, gqueue, [&](DXGI_SWAP_CHAIN_DESC& desc) {
        desc.BufferCount = kBuffers;
        desc.BufferDesc.Width = kWidth;
        desc.BufferDesc.Height = kHeight;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.OutputWindow = window.GetHandle();
        desc.SampleDesc.Count = 1;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    });

    ResourceManager res_mgr(
        fences, ctx,
        FixedPoolAllocator<HeapAllocator, Resource, sizeof(Resource) * ResourcesCountHint>{},
        CommonDXAllocator{device}
    );
    RenderGraph graph(TLSFAllocatorProfile{ .Total = 64 * 1024 * 1024 }, ctx, res_mgr, gqueue, cpqueue);

    using TargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;
    using IADeps = GraphicsPipelineIADependencies<
        IndexBufferBinding<DXGI_FORMAT_R32_UINT>
    >;
    using VertexSSBO = ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_VERTEX>;
    using PrimSSBO = ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_VERTEX>;
    using TransformSSBO = ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_VERTEX>;
    using MaterialSSBO = ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_PIXEL>;
    using TexHeap = TextureHeapBinding<0, 1, kMaxTextures, D3D12_SHADER_VISIBILITY_PIXEL>;
    using PushConst = Const32BitsBinding<DrawPushConst, 0, 0, D3D12_SHADER_VISIBILITY_ALL>;
    using ResDeps = GraphicsPipelineResourceDependencies<VertexSSBO, PrimSSBO, TransformSSBO, MaterialSSBO, TexHeap, PushConst>;
    using SamplerDeps = GraphicsPipelineStaticSamplerDependencies<LinearWrapSampler<0, 0, D3D12_SHADER_VISIBILITY_PIXEL>>;
    using PipelineBinding = GraphicsPipelineBindings<TargetDeps, IADeps, ResDeps, SamplerDeps>;

    auto vs = LoadShaderBlob(cpu_alloc, "gbuffer_vs.cso");
    auto ps = LoadShaderBlob(cpu_alloc, "gbuffer_ps.cso");

    GraphicsPipelineManager gp_mgr(device);
    auto fill_common_pso = [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
        desc.VS = { vs.Data(), vs.GetLimit() };
        desc.PS = { ps.Data(), ps.GetLimit() };
        desc.RasterizerState = { .FillMode = D3D12_FILL_MODE_SOLID, .CullMode = D3D12_CULL_MODE_NONE, .DepthClipEnable = TRUE };
        desc.DepthStencilState = {
            .DepthEnable = TRUE,
            .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL,
            .DepthFunc = D3D12_COMPARISON_FUNC_LESS
        };
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.SampleDesc.Count = 1;
    };
    auto opaque_pipeline = gp_mgr.CreatePipeline<PipelineBinding>("PBR_Opaque", fill_common_pso);
    auto blend_pipeline = gp_mgr.CreatePipeline<PipelineBinding>("PBR_Blend", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
        fill_common_pso(desc);
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.BlendState.RenderTarget[0] = {
            .BlendEnable = TRUE,
            .LogicOpEnable = FALSE,
            .SrcBlend = D3D12_BLEND_SRC_ALPHA,
            .DestBlend = D3D12_BLEND_INV_SRC_ALPHA,
            .BlendOp = D3D12_BLEND_OP_ADD,
            .SrcBlendAlpha = D3D12_BLEND_ONE,
            .DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA,
            .BlendOpAlpha = D3D12_BLEND_OP_ADD,
            .LogicOp = D3D12_LOGIC_OP_NOOP,
            .RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL
        };
    });

    ImageLoader image_loader(cpu_alloc, device);
    ModelLoader loader(cpu_alloc, image_loader);
    const auto model_path = ResolveFile({
        "../assets/modern_showcase_hall.glb"
    });
    ModelGLB model = loader.LoadGLB(model_path);
    if (model.images.size() > kMaxTextures) {
        LFATAL("Model '{}' has {} images, exceeding kMaxTextures ({})", model.name, model.images.size(), kMaxTextures);
    }

    FreeCamera camera(kWidth, kHeight, XMConvertToRadians(60.0f));
    camera.SetPosition(0.0f, 2.15f, 9.6f);
    camera.SetLookAt(0.0f, 1.75f, -2.0f);
    app.camera = &camera;
    auto cam_info = camera.BuildCameraInfo();

    auto model_vb = graph.AllocatePersistResource(std::format("{}_VB", model.name), ResourceManager::BufferDesc(model.vertex_buffer.GetLimit()), ResourceMemoryType::REMOTE, 1);
    auto model_ib = graph.AllocatePersistResource(std::format("{}_IB", model.name), ResourceManager::BufferDesc(model.index_buffer.GetLimit()), ResourceMemoryType::REMOTE, 1);
    auto model_prim = graph.AllocatePersistResource(std::format("{}_Prim", model.name), ResourceManager::BufferDesc(model.primitive_desc_buffer.GetLimit()), ResourceMemoryType::REMOTE, 1);
    auto model_mat = graph.AllocatePersistResource(std::format("{}_Mat", model.name), ResourceManager::BufferDesc(model.material_desc_buffer.GetLimit()), ResourceMemoryType::REMOTE, 1);
    auto model_xfrm = graph.AllocatePersistResource(std::format("{}_Xfrm", model.name), ResourceManager::BufferDesc(model.transform_buffer.GetLimit()), ResourceMemoryType::REMOTE, 1);
    auto back_buffer = graph.GetBackBuffer();
    auto depth_stencil_buffer = graph.AllocatePersistResource(
        "DepthStencilBuffer",
        ResourceManager::Texture2DDesc(kWidth, kHeight, DXGI_FORMAT_D32_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
        ResourceMemoryType::REMOTE, kBuffers,
        D3D12_CLEAR_VALUE {
            .Format = DXGI_FORMAT_D32_FLOAT,
            .DepthStencil = {
                .Depth = 1.0f,
                .Stencil = 0
            }
        }
    );

    RTVHeap rtv_heap(device, ctx, kBuffers);
    auto back_buffer_rtv = rtv_heap.BindHandle(back_buffer);

    DSVHeap dsv_heap(device, ctx, kBuffers);
    auto depth_stencil_buffer_dsv = dsv_heap.BindHandle(depth_stencil_buffer);

    TextureHeap tex_heap(device, ctx, kMaxTextures);
    std::vector<TextureHeap::Handle> tex_handles;
    tex_handles.reserve(model.images.size());

    auto upload_buf = [&](ByteBuffer&& buf, VirtualResourceHandle dst) {
        std::vector<ByteBuffer> v;
        v.push_back(std::move(buf));
        graph.BeginCopyPass().UploadBuffer(std::move(v), dst, graph.CopyMaskAll(dst));
    };
    upload_buf(std::move(model.vertex_buffer), model_vb);
    upload_buf(std::move(model.index_buffer), model_ib);
    upload_buf(std::move(model.primitive_desc_buffer), model_prim);
    upload_buf(std::move(model.material_desc_buffer), model_mat);
    upload_buf(std::move(model.transform_buffer), model_xfrm);

    for (size_t i = 0; i < model.images.size(); ++i) {
        auto& img = model.images[i];
        auto tex_res = graph.AllocatePersistResource(
            std::format("{}_Tex_{}", model.name, i),
            ResourceManager::Texture2DDesc(img.width, img.height, GetUniDataFormatD3D12(img.format)),
            ResourceMemoryType::REMOTE, 1
        );
        tex_handles.push_back(tex_heap.BindHandle(tex_res));
        std::vector<ByteBuffer> v;
        v.push_back(img.TakeBuffer());
        graph.BeginCopyPass().UploadTexture(std::move(v), tex_res, graph.CopyMaskAll(tex_res));
    }

    auto is_blend_prim = [&](const ModelGLB::Primitive& p) -> bool {
        if (p.material_index < 0 || static_cast<size_t>(p.material_index) >= model.material_descs.size()) return false;
        return model.material_descs[p.material_index].alpha_mode == static_cast<uint32_t>(ModelGLB::AlphaMode::ALPHA_BLEND);
    };

    constexpr uint32_t kPushSlot = ResDeps::RootParamIndex<PushConst>();
    auto make_draw_fn = [&](bool blend_pass) {
        return [&, blend_pass](UniGraphicsCommandList& cmd) {
            cmd.SetViewPorts({ UniViewport{ .x = 0, .y = 0, .width = static_cast<float>(kWidth), .height = static_cast<float>(kHeight) } });
            cmd.SetScissorRects({ UniRect{ .left = 0, .top = 0, .right = static_cast<int32_t>(kWidth), .bottom = static_cast<int32_t>(kHeight) } });
            cmd.SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);
            for (uint32_t inst_id = 0; inst_id < model.instances.size(); ++inst_id) {
                const auto& mesh = model.meshes[model.instances[inst_id].mesh_index];
                for (uint32_t j = 0; j < mesh.primitive_count; ++j) {
                    const auto& p = model.primitives[mesh.first_primitive + j];
                    if (is_blend_prim(p) != blend_pass) continue;
                    cmd.BindPushConstants(kPushSlot, DrawPushConst {
                        .vp_matrix = cam_info.vp_matrix,
                        .camera_pos = { cam_info.camera_pos[0], cam_info.camera_pos[1], cam_info.camera_pos[2], 1.0f },
                        .primitive_id = p.primitive_id,
                        .instance_id = inst_id
                    });
                    cmd.DrawIndexed(p.index_count, 1, p.index_offset, 0, 0);
                }
            }
        };
    };
    GraphicsDrawcall<PipelineBinding> opaque_drawcall(opaque_pipeline, make_draw_fn(false));
    GraphicsDrawcall<PipelineBinding> blend_drawcall(blend_pipeline, make_draw_fn(true));

    window.Show();
    PerformanceMonitor perf(0.25);
    while (!app.closed) {
        while (window.FetchMessage()) {}
        perf.UpdateWindowTitle(window, "Prism Renderer");
        camera.Update(std::min(perf.DeltaTime(), 0.1f));
        cam_info = camera.BuildCameraInfo();
        graph.Reset();
        graph.BeginGraphicsPass()
            .Draw(opaque_drawcall, PipelineBinding(
                TargetDeps(
                    DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&dsv_heap, depth_stencil_buffer_dsv, UniLoadOp::CLEAR, UniStoreOp::STORE),
                    RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>(&rtv_heap, std::array{ back_buffer_rtv }, UniLoadOp::CLEAR, UniStoreOp::STORE, std::array{ 0.08f, 0.10f, 0.15f, 1.0f })
                ),
                IADeps(
                    IndexBufferBinding<DXGI_FORMAT_R32_UINT>(model_ib)
                ),
                ResDeps(VertexSSBO(model_vb), PrimSSBO(model_prim), TransformSSBO(model_xfrm), MaterialSSBO(model_mat), TexHeap(&tex_heap, tex_handles), PushConst())
            ))
            .Draw(blend_drawcall, PipelineBinding(
                TargetDeps(
                    DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>(&dsv_heap, depth_stencil_buffer_dsv, UniLoadOp::LOAD, UniStoreOp::STORE),
                    RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>(&rtv_heap, std::array{ back_buffer_rtv }, UniLoadOp::LOAD, UniStoreOp::STORE)
                ),
                IADeps(
                    IndexBufferBinding<DXGI_FORMAT_R32_UINT>(model_ib)
                ),
                ResDeps(VertexSSBO(model_vb), PrimSSBO(model_prim), TransformSSBO(model_xfrm), MaterialSSBO(model_mat), TexHeap(&tex_heap, tex_handles), PushConst())
            ));
        graph.Build();
        graph.Execute();
    }

    auto g_fv = gqueue.GetQueueFence().CurrentValue();
    if (!gqueue.GetQueueFence().IsCompleted(g_fv)) DXASSERT(gqueue.GetQueueFence()->SetEventOnCompletion(g_fv, nullptr));
    auto c_fv = cpqueue.GetQueueFence().CurrentValue();
    if (!cpqueue.GetQueueFence().IsCompleted(c_fv)) DXASSERT(cpqueue.GetQueueFence()->SetEventOnCompletion(c_fv, nullptr));
    return 0;
}

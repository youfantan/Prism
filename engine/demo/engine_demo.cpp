#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

#include "../include/graph/render_graph.h"
#include "../include/io/model.h"
#include "../include/render/graphics_pipeline.h"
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

    FixedByteBuffer LoadShaderBlob(BufferAllocator& alloc, const std::string& filename) {
        const auto path = ResolveFile({
            "../shader/engine_demo/" + filename
        });
        auto buf = ReadFileIntoBuffer(alloc, path);
        if (!buf) LFATAL("Failed to read compiled shader '{}'", path);
        return std::move(buf.value());
    }
}

struct DrawConstants {
    XMFLOAT4X4 vp_matrix;
    float camera_pos[4];
    uint32_t primitive_id;
    uint32_t instance_id;
};

void MakeGBufferPass(GraphicsPipelineManager& pmgr, RenderGraph& rg, PrismModelLoader::Model& model) {
    using GBufferResDeps = GraphicsPipelineResourceDependencies<
        BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>, /* TextureHeap */
        ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>, /* PrimitiveDescs */
        ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>, /* MaterialDescs */
        ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_ALL>, /* PrimitiveInstances */
        ConstantBufferBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL> /* DrawConstants */
    >;
    using GBufferIADeps = GraphicsPipelineIADependencies<
        IndexBufferBinding<DXGI_FORMAT_R32_UINT>
    >;
    using GBufferTargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;
    using GBufferSamplerDeps = GraphicsPipelineStaticSamplerDependencies<
        LinearWrapSampler<0, 0, D3D12_SHADER_VISIBILITY_ALL>
    >;
    using GBufferBindings = GraphicsPipelineBindings<GBufferTargetDeps, GBufferIADeps, GBufferResDeps, GBufferSamplerDeps>;
    GBufferTargetDeps target();
    GBufferBindings bindings();
    rg.AddGraphicsPass(target, [pso = pmgr.GetPipeline("GBuffer"), bindings = std::move(bindings)](GraphicsPassRecorder& recorder) {
        recorder.BindPSO(pso, bindings);
    });

}

struct BootstrapParameters {
    uint32_t width;
    uint32_t height;
    uint32_t buffers;
    uint32_t graphics_queue_lists;
    uint32_t copy_queue_lists;
    uint32_t bindless_heap_slots;
    uint64_t main_tlsf_alloc_size;
    uint64_t residency_vram_size;
};

int main() {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    BootstrapParameters params {
        .width = 1280,
        .height = 720,
        .buffers = 2,
        .graphics_queue_lists = 32,
        .copy_queue_lists = 32,
        .bindless_heap_slots = 64,
        .main_tlsf_alloc_size = 256 * 1024 * 1024,
        .residency_vram_size = 256 * 1024 * 1024,
    };
    DemoApp app;
    Window<DemoApp> window(GetModuleHandle(nullptr), params.width, params.height, &app);
    TLSFAllocator<HeapAllocator> alloc(TLSFAllocatorProfile{ .Total = params.main_tlsf_alloc_size });
    BufferAllocatorAdapter buffer_alloc(alloc);
    DXDevice device;
    FenceSet fences(device);
    CommandQueue<UniGraphicsCommandList> graphics_queue(device, fences, params.graphics_queue_lists);
    CommandQueue<UniCopyCommandList> copy_queue(device, fences, params.copy_queue_lists);
    RenderContext ctx(device, graphics_queue, [&](DXGI_SWAP_CHAIN_DESC& desc) {
        desc.BufferCount = params.buffers;
        desc.BufferDesc.Width = params.width;
        desc.BufferDesc.Height = params.height;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.OutputWindow = window.GetHandle();
        desc.SampleDesc.Count = 1;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    });
    ResourceManager res_mgr(fences, ctx, ResourceManager::RAMAllocator(), ResourceManager::ResAllocator(device));
    BindlessHeap bindless_heap(device, params.bindless_heap_slots);
    ResidencyManager rsd_mgr(ctx, res_mgr, bindless_heap, copy_queue, alloc, params.residency_vram_size);
    RenderGraph graph(alloc, ctx, res_mgr, graphics_queue, copy_queue);

    PrismModelLoader pm_loader(buffer_alloc);
    FreeCamera camera(params.width, params.height, XMConvertToRadians(60.0f));
    auto showcase_pm_handle = rsd_mgr.Register<PrismModelResidencyAssets>(pm_loader.LoadModel("showcase.pm"));
    
}

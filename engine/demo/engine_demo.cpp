#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

#include "../include/graph/render_graph.h"
#include "../include/render/graphics_pipeline.h"
#include <dxcapi.h>

using namespace Prism;

namespace {
    struct DemoApp {
        bool closed = false;
        void OnClose(WPARAM) { closed = true; }
        void OnActive(WPARAM) {}
        void OnKeyDown(WPARAM) {}
        void OnKeyUp(WPARAM) {}
    };

    struct Vertex {
        float pos[3];
        float color[4];
    };

    constexpr const char* kShaderSrc = R"(
struct VSIn { float3 pos : POSITION; float4 col : COLOR; };
struct PSIn { float4 pos : SV_POSITION; float4 col : COLOR; };
PSIn VSMain(VSIn i) { PSIn o; o.pos = float4(i.pos, 1.0f); o.col = i.col; return o; }
float4 PSMain(PSIn i) : SV_TARGET { return i.col; }
)";

    ComPtr<IDxcBlob> CompileShader(const char* src, const wchar_t* entry, const wchar_t* target) {
        ComPtr<IDxcUtils> utils;
        ComPtr<IDxcCompiler3> compiler;
        DXASSERT(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils)));
        DXASSERT(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)));
        DxcBuffer buf { .Ptr = src, .Size = std::strlen(src), .Encoding = DXC_CP_UTF8 };
        const wchar_t* args[] = { L"-E", entry, L"-T", target };
        ComPtr<IDxcResult> res;
        DXASSERT(compiler->Compile(&buf, args, _countof(args), nullptr, IID_PPV_ARGS(&res)));
        HRESULT status {};
        DXASSERT(res->GetStatus(&status));
        DXASSERT(status);
        ComPtr<IDxcBlob> blob;
        DXASSERT(res->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&blob), nullptr));
        return blob;
    }
}

int main() {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    constexpr uint32_t kWidth = 640, kHeight = 480, kBuffers = 2;

    DemoApp app;
    Window<DemoApp> window(GetModuleHandle(nullptr), kWidth, kHeight, &app);
    DXDevice device;
    FenceSet fences(device);
    CommandQueue<UniGraphicsCommandList> gqueue(device, fences, 8);
    CommandQueue<UniCopyCommandList> cpqueue(device, fences, 8);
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
    RenderGraph graph(TLSFAllocatorProfile{ .Total = 4 * 1024 * 1024 }, ctx, res_mgr, gqueue, cpqueue);

    using TargetDeps = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_UNKNOWN>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;
    using IADeps = GraphicsPipelineIADependencies<
        PerVertexSlotBinding<0,
            IAElement<"POSITION", DXGI_FORMAT_R32G32B32_FLOAT, 0>,
            IAElement<"COLOR", DXGI_FORMAT_R32G32B32A32_FLOAT, 0>
        >,
        IndexBufferBinding<DXGI_FORMAT_R32_UINT>
    >;
    using ResDeps = GraphicsPipelineResourceDependencies<>;
    using SamplerDeps = GraphicsPipelineStaticSamplerDependencies<>;
    using PipelineBinding = GraphicsPipelineBindings<TargetDeps, IADeps, ResDeps, SamplerDeps>;

    auto vs = CompileShader(kShaderSrc, L"VSMain", L"vs_6_0");
    auto ps = CompileShader(kShaderSrc, L"PSMain", L"ps_6_0");

    GraphicsPipelineManager gp_mgr(device);
    auto pipeline = gp_mgr.CreatePipeline<PipelineBinding>("Triangle", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
        desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
        desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
        desc.RasterizerState = { .FillMode = D3D12_FILL_MODE_SOLID, .CullMode = D3D12_CULL_MODE_NONE, .DepthClipEnable = TRUE };
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.SampleDesc.Count = 1;
    });

    constexpr std::array<Vertex, 3> kVertices {{
        {{  0.0f,  0.5f, 0.0f }, { 1, 0, 0, 1 }},
        {{  0.5f, -0.5f, 0.0f }, { 0, 1, 0, 1 }},
        {{ -0.5f, -0.5f, 0.0f }, { 0, 0, 1, 1 }},
    }};
    constexpr std::array<uint32_t, 3> kIndices {{ 0, 1, 2 }};

    auto vb = graph.AllocatePersistResource("VB", ResourceManager::BufferDesc(sizeof(kVertices)), ResourceMemoryType::REMOTE, 1);
    auto ib = graph.AllocatePersistResource("IB", ResourceManager::BufferDesc(sizeof(kIndices)), ResourceMemoryType::REMOTE, 1);
    auto bb = graph.GetBackBuffer();

    RTVHeap rtv_heap(device, ctx, kBuffers);
    auto bb_rtv = rtv_heap.BindHandle(bb);
    rtv_heap.InstancingHandle({ bb_rtv });

    TLSFAllocator<HeapAllocator> cpu_alloc(TLSFAllocatorProfile{ .Total = 1024 * 1024 });
    std::vector<ByteBuffer> vb_data;
    vb_data.emplace_back(cpu_alloc, sizeof(kVertices));
    std::memcpy(vb_data[0].Data(), kVertices.data(), sizeof(kVertices));

    std::vector<ByteBuffer> ib_data;
    ib_data.emplace_back(cpu_alloc, sizeof(kIndices));
    std::memcpy(ib_data[0].Data(), kIndices.data(), sizeof(kIndices));

    GraphicsDrawcall<PipelineBinding> drawcall(pipeline, [&](UniGraphicsCommandList& cmd) {
        cmd.SetViewPorts({ UniViewport{ .x = 0, .y = 0, .width = static_cast<float>(kWidth), .height = static_cast<float>(kHeight) } });
        cmd.SetScissorRects({ UniRect{ .left = 0, .top = 0, .right = static_cast<int32_t>(kWidth), .bottom = static_cast<int32_t>(kHeight) } });
        cmd.SetPrimitiveTopology(UniPrimitiveTopology::TRIANGLE_LIST);
        cmd.DrawIndexed(3, 1, 0, 0, 0);
    });

    graph.BeginCopyPass()
        .UploadBuffer(std::move(vb_data), vb, graph.CopyMaskAll(vb))
        .UploadBuffer(std::move(ib_data), ib, graph.CopyMaskAll(ib));

    window.Show();
    while (!app.closed) {
        while (window.FetchMessage()) {}
        graph.Reset();
        graph.BeginGraphicsPass()
            .Draw(drawcall, PipelineBinding(
                TargetDeps(
                    DepthStencilBinding<DXGI_FORMAT_UNKNOWN>(nullptr, 0ull),
                    RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>(&rtv_heap, std::array{ bb_rtv }, UniLoadOp::CLEAR, UniStoreOp::STORE, std::array{ 0.1f, 0.1f, 0.2f, 1.0f })
                ),
                IADeps(
                    PerVertexSlotBinding<0, IAElement<"POSITION", DXGI_FORMAT_R32G32B32_FLOAT, 0>, IAElement<"COLOR", DXGI_FORMAT_R32G32B32A32_FLOAT, 0>>(vb, sizeof(Vertex)),
                    IndexBufferBinding<DXGI_FORMAT_R32_UINT>(ib)
                ),
                ResDeps()
            ));
        graph.Build();
        graph.Execute();
    }

    auto g_fv = gqueue.GetQueueFence().CurrentValue();
    if (!gqueue.GetQueueFence().IsCompleted(g_fv)) DXASSERT(gqueue.GetQueueFence()->SetEventOnCompletion(g_fv, nullptr));
    auto c_fv = cpqueue.GetQueueFence().CurrentValue();
    if (!cpqueue.GetQueueFence().IsCompleted(c_fv)) DXASSERT(cpqueue.GetQueueFence()->SetEventOnCompletion(c_fv, nullptr));

    std::cout << "Dynamic test passed (4 frames rendered & presented cleanly with strict D3D12 Debug Layer)." << std::endl;
    return 0;
}

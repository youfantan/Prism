#include <iostream>

#include "../include/graph/render_graph.h"
#include "../include/render/graphics_pipeline.h"

using namespace Prism;

int main() {
    DXDevice device;
    RenderContext ctx;
    GraphicsPipelineManager gp_mgr(device);
    RenderGraph graph(ctx, gp_mgr);
    using TargetDependencies = GraphicsPipelineTargetDependencies<
        DepthStencilBinding<DXGI_FORMAT_D32_FLOAT>,
        RenderTargetBinding<DXGI_FORMAT_R8G8B8A8_UNORM>
    >;
    using ResourceDependencies = GraphicsPipelineResourceDependencies<
        ConstantBufferBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>,
        SRVBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>
   >;
    using IADependencies = GraphicsPipelineIADependencies<
        PerVertexSlotBinding<0,
            IAElement<"Position", DXGI_FORMAT_R8G8B8A8_UNORM, 0>,
            IAElement<"UV", DXGI_FORMAT_R8G8B8A8_UNORM, 1>
        >,
        IndexBufferBinding<>
    >;
    using StaticSamplerDependencies = GraphicsPipelineStaticSamplerDependencies<
        LinearClampSampler<0>
    >;
    using PipelineBinding = GraphicsPipelineBindings<TargetDependencies, IADependencies, ResourceDependencies, StaticSamplerDependencies>;
    auto ds_buffer = graph.AllocatePersistResource("DepthBuffer");
    auto rt_buffer = graph.AllocatePersistResource("BackBuffer");
    auto cb_buffer = graph.AllocatePersistResource("CBuffer");
    auto sb_buffer = graph.AllocatePersistResource("SBuffer");
    auto v_buffer = graph.AllocatePersistResource("VertexBuffer");
    auto i_buffer = graph.AllocatePersistResource("IndexBuffer");
    auto pipeline = gp_mgr.CreatePipeline<PipelineBinding>("Test", [](D3D12_GRAPHICS_PIPELINE_STATE_DESC&) {

    });

    graph.BeginRenderPass("TestPass")
        .AddGraphicsPipeline(gp_mgr.GetPipeline<PipelineBinding>("Test"), [](RenderContext& ctx, ID3D12GraphicsCommandList* cmd) {

        })
        .Compile();
}

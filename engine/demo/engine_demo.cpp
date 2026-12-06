#include <iostream>

#include "../include/graph/render_graph.h"
#include "../include/render/graphics_pipeline.h"

using namespace Prism;

int main() {
    DXDevice device;
    GraphicsPipelineManager mgr(device);
    ResourceAllocator alloc;
    RenderContext ctx;
    RenderGraph graph(ctx, alloc, mgr);
    DescriptorsHeap heap(device, ctx, 64);
    using ResourceDependencies = GraphicsPipelineResourceDependencies<
        CBVBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>,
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
    using PipelineBinding = GraphicsPipelineBindings<IADependencies, ResourceDependencies, StaticSamplerDependencies>;
    GraphicsPipelineHandle color_pso = mgr.CreatePipeline<PipelineBinding>("ColorPSO", [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {

    });
    D3D12_RESOURCE_DESC sample_desc {};
    auto cbv = graph.AllocatePersistResource("cbv", sample_desc, ResourceMemoryType::RAM, 1);
    auto srv = graph.AllocatePersistResource("srv", sample_desc, ResourceMemoryType::GRAM, 1);
    auto vertices = graph.AllocatePersistResource("vertices", sample_desc, ResourceMemoryType::GRAM, 1);
    auto indices = graph.AllocatePersistResource("indices", sample_desc, ResourceMemoryType::GRAM, 1);
    ResourceDependencies bound_resources(cbv, srv);
    IADependencies bound_ias(vertices, indices);
    PipelineBinding bound(bound_ias, bound_resources);
    graph.BeginPass("ColorPass")
        .AddGraphicsPipeline(color_pso, bound, [](RenderContext& ctx, ID3D12GraphicsCommandList* cmd) {

        })
        .Compile();
}

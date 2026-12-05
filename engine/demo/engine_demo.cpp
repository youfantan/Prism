#include <iostream>

#include "../include/graph/render_graph.h"
#include "../include/render/graphics_pipeline.h"

using namespace Prism;

int main() {
    GraphicsPipelineManager mgr;
    using ResourceDependencies = GraphicsPipelineResourceDependencies<
        CBVBinding<0, 0>,
        SRVBinding<0, 0>,
        TextureHeapBinding<D3D12_SHADER_VISIBILITY_ALL, 64, 1, 0>
   >;
    using IADependencies = GraphicsPipelineIADependencies<
        PerVertexSlot<0,
            IAElement<"Mat", DXGI_FORMAT_R8G8B8A8_UNORM, 0>,
            IAElement<"Mat", DXGI_FORMAT_R8G8B8A8_UNORM, 1>,
            IAElement<"Mat", DXGI_FORMAT_R8G8B8A8_UNORM, 2>,
            IAElement<"Mat", DXGI_FORMAT_R8G8B8A8_UNORM, 3>
        >,
        IndexBufferBinding<>
    >;
    using StaticSamplerDependencies = GraphicsPipelineStaticSamplerDependencies<
        LinearClampSampler<0>
    >;
    using PipelineLayout = GraphicsPipelineLayout<IADependencies, ResourceDependencies, StaticSamplerDependencies>;
    mgr.CreatePipeline<PipelineLayout>("demo", [&](auto& desc) {

    });
}

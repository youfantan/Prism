#pragma once
#include <cstdint>
#include <d3d12.h>

#include "../render/graphics_pipeline.h"
#include "../render/resource.h"

namespace Prism
{
    class RenderGraphContext {
        ResourceAllocator& res_alloc_;
        GraphicsPipelineManager& gpipline_mgr_;

        std::vector<ResourceHandle> persist_resources_;
        std::vector<ResourceHandle> transient_resources_;

    public:



    };

    class RenderGraph {
        RenderGraphContext ctx_;
    public:
    };
}

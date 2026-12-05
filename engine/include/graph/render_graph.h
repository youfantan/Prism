#pragma once
#include <cstdint>
#include <d3d12.h>

#include "../render/graphics_pipeline.h"
#include "../render/resource.h"

namespace Prism
{
    class RenderPass {
        struct Pipeline {
            std::string pipeline_name;
            std::function<void(RenderContext&, ID3D12GraphicsCommandList*, void*)> prefill;
            std::function<void(RenderContext&, ID3D12GraphicsCommandList*)> drawcall;
        };
        std::vector<Pipeline> pipelines_;
        GraphicsPipelineManager& graphics_pipeline_mgr_;
    public:
        template<typename Bindings>
        RenderPass& AddGraphicsPipeline(const std::string& pipeline_name, std::function<void(RenderContext& ctx, ID3D12GraphicsCommandList*)>&& drawcall) {
            auto prefill = [&, name = pipeline_name](RenderContext& ctx, ID3D12GraphicsCommandList* cmd, void* preal_bindings) {
                Bindings& real_bindings = *static_cast<Bindings*>(real_bindings);
                std::vector<ResourceUsage> usages = real_bindings.CollectResourcesUsages();
                for (ResourceUsage& usage : usages) {
                    usage.handle->Transition(usage.state, ctx, cmd);
                }
                auto pso_handle = graphics_pipeline_mgr_.GetPipeline<Bindings>(name);
                pso_handle.PrefillCommands(cmd, real_bindings);
            };
            pipelines_.emplace_back(std::move(pipeline_name), std::move(prefill), std::move(drawcall));
            return *this;
        }

        template<typename Bindings>
        void Execute(RenderContext& ctx, ID3D12GraphicsCommandList* cmd, Bindings& bindings) {
            for (auto& pipeline : pipelines_) {
                pipeline.prefill(ctx, cmd, &bindings);
                pipeline.drawcall(ctx, cmd);
            }
        }
    };

    class RenderGraph {

    };
}

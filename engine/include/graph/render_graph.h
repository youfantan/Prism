#pragma once
#include <cstdint>
#include <d3d12.h>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

#include "../render/resource.h"
#include "../unicmd/copy_cmd_list.h"
#include "../unicmd/graphics_cmd_list.h"

namespace Prism {
    class RenderGraph;

    using GraphicsPassInstance = std::function<void(UniGraphicsCommandList &)>;
    using CopyPassInstance = std::function<void(UniCopyCommandList &)>;

    template<typename... Drawcalls>
    class GraphicsPass {
        RenderGraph &graph_;
        std::tuple<Drawcalls...> drawcalls_;

    public:
        GraphicsPass(RenderGraph &graph, Drawcalls &&... drawcalls) : graph_(graph),
                                                                      drawcalls_{std::move(drawcalls)...} {
        }

        void operator()(Drawcalls::PipelineBindings &&... bindings);
    };

    class CopyPass {
        using Callback = std::function<void(std::function<void(UniCopyCommandList &)> &&)>;
        Callback callback_;
        RenderGraph& graph_;

        bool CopyMaskX(uint64_t mask, uint64_t i) {

        }

        uint64_t CopyMaskTotal(uint64_t mask);

    public:
        using Instance = std::function<void(UniCopyCommandList &)>;

        CopyPass(RenderGraph &graph) : graph_(graph) {}

        uint64_t CopyMaskAll() {

        }

        uint64_t CopyMaskCurrent() {

        }

        void UploadBuffer(ByteBuffer &&buffer, VirtualResourceHandle dst);
    };

    class RenderGraph {
        RenderContext &render_ctx_;
        GraphicsPipelineManager &graphics_pipeline_mgr_;

        std::deque<VirtualResource> persist_resources_map_;
        std::deque<VirtualResource> transient_resources_map_;
        std::deque<std::variant<GraphicsPassInstance, CopyPassInstance> > passes_;

        void SaveGraphicsPass(GraphicsPassInstance &&pass) {
            passes_.emplace_back(GraphicsPassInstance(std::move(pass)));
        }

        void SaveCopyPass(CopyPassInstance &&pass) {
            passes_.emplace_back(CopyPassInstance(std::move(pass)));
        }

    public:
        RenderGraph(RenderContext &rc, GraphicsPipelineManager &gpm)
            : render_ctx_(rc), graphics_pipeline_mgr_(gpm) {
        }

        template<typename... Drawcalls>
        requires (is_specialization_of_v<Drawcalls, GraphicsDrawcall> && ...)
        GraphicsPass<Drawcalls...> BeginGraphicsPass(Drawcalls &&... drawcalls) const {
            return { *this, std::forward<Drawcalls>(drawcalls)... };
        }

        CopyPass BeginCopyPass() const {
            return { *this };
        }

        VirtualResourceHandle AllocatePersistResource(const std::string &alias, const D3D12_RESOURCE_DESC &desc,
                                                      ResourceMemoryType mem_type, uint64_t layers) {
            VirtualResource vr{alias};
            auto found = std::find(transient_resources_map_.begin(), transient_resources_map_.end(), vr);
            if (found != transient_resources_map_.end()) {
                return &*found;
            }
            persist_resources_map_.emplace_back(alias, desc, ResourceLifetimeType::PERSIST, mem_type, layers);
            return &persist_resources_map_.back();
        }

        VirtualResourceHandle AllocateTransientResource(const D3D12_RESOURCE_DESC &desc, ResourceMemoryType mem_type) {
            transient_resources_map_.emplace_back(
                std::format("[TRANSIENT_RESOURCE] #{}", transient_resources_map_.size()), desc,
                ResourceLifetimeType::TRANSIENT, mem_type, 1);
            return &transient_resources_map_.back();
        }

        void Build() {
        }

        template<typename... Drawcalls>
        friend class GraphicsPass;
        friend CopyPass;
    };

    template<typename... Drawcalls>
    void GraphicsPass<Drawcalls...>::operator()(typename Drawcalls::PipelineBindings &&... bindings) {
        graph_.SaveGraphicsPass([this, ...bindings = std::move(bindings)](UniGraphicsCommandList &cmdlist) {
            std::apply([&](auto &... drawcalls) {
                ((drawcalls.Record(cmdlist, bindings)), ...);
            }, drawcalls_);
        });
    }

    inline uint64_t CopyPass::CopyMaskTotal(uint64_t mask) {
        uint64_t total {};
        for (uint64_t i = 0; i < graph_.render_ctx_.GetBufferCount(); ++i) {
            if (CopyMaskX(mask, i)) {
                ++total;
            }
        }
        return total;
    }

    inline void CopyPass::UploadBuffer(ByteBuffer&& buffer, VirtualResourceHandle dst, uint64_t copy_mask) {
        auto total = CopyMaskTotal(total);
        if (total > dst->layers) {
            LFATAL("cannot Upload buffer: layers not matched. dst (alias '{}')", dst->alias);
        }
        std::vector<VirtualResourceHandle> srcs;
        for (uint64_t i = 0; i < dst->layers; ++i) {
            if (CopyMaskX(copy_mask, i)) {
                srcs.push_back(graph_.AllocateTransientResource(ResourceManager::BufferDesc(buffer.GetLimit()), ResourceMemoryType::UPLOAD));
            }
        }
        callback_([this, buffer = std::move(buffer), srcs = std::move(srcs), dst, copy_mask](UniCopyCommandList &cmdlist) {
            for (uint64_t i = 0; i < dst->layers; ++i) {
                if (CopyMaskX(copy_mask, i)) {
                    memcpy(srcs.front()->real_handle->GetMapped(0), buffer.Data(), buffer.GetLimit());
                    UniBufferCopyRegion region {
                        .src = srcs[i],
                        .dst = dst,
                        .src_offset = 0,
                        .dst_offset = 0,
                        .size = buffer.GetLimit()
                    };
                    cmdlist.CopyBuffer(region);
                }
            }
        });
    }
}

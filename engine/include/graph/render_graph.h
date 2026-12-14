#pragma once
#include <bit>
#include <cstdint>
#include <d3d12.h>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

#include "../render/command.h"
#include "../render/resource.h"
#include "../unicmd/copy_cmd_list.h"
#include "../unicmd/graphics_cmd_list.h"
#include "../unicmd/graphics_cmd_transpiler_d3d12.h"
#include "../unicmd/copy_cmd_transpiler_d3d12.h"

namespace Prism {
    class RenderGraph;

    using GraphicsPassInstance = MoveOnlyFunction<void(UniGraphicsCommandList&)>;
    using CopyPassInstance = MoveOnlyFunction<void(UniCopyCommandList&)>;
    using PreExecuteInstance = MoveOnlyFunction<void()>;

    template<typename Instance>
    struct PassInstanceTrait {

    };

    template<> struct PassInstanceTrait<GraphicsPassInstance> {
        using CommandListType = UniGraphicsCommandList;
    };

    template<> struct PassInstanceTrait<CopyPassInstance> {
        using CommandListType = UniCopyCommandList;
    };

    class GraphicsPass {
        RenderGraph& graph_;

    public:
        explicit GraphicsPass(RenderGraph& graph) : graph_(graph) {}
        GraphicsPass(const GraphicsPass&) = delete;
        GraphicsPass(GraphicsPass&& other) noexcept : graph_(other.graph_) {}
        NO_COPY_MOVE_ASSIGNOP(GraphicsPass);

        template<typename Bindings>
        GraphicsPass& Draw(const GraphicsDrawcall<Bindings>& drawcall, Bindings&& bindings);
        template<typename Bindings>
        GraphicsPass& Draw(const GraphicsDrawcall<Bindings>&&, Bindings&&) = delete;

        GraphicsPass& CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst);
        GraphicsPass& CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst);
    };

    class CopyPass {
        RenderGraph& graph_;

    public:
        explicit CopyPass(RenderGraph& graph) : graph_(graph) {}
        CopyPass(const CopyPass&) = delete;
        CopyPass(CopyPass&& other) noexcept : graph_(other.graph_) {}
        NO_COPY_MOVE_ASSIGNOP(CopyPass);

        CopyPass& UploadBuffer(std::vector<ByteBuffer>&& buffer, VirtualResourceHandle dst, uint64_t copy_mask);
        CopyPass& UploadTexture(std::vector<ByteBuffer>&& tex_buffer, VirtualResourceHandle dst, uint64_t copy_mask, uint64_t src_subresource = 0, uint64_t dst_subresource = 0);
    };

    class RenderGraph {
        TLSFAllocator<HeapAllocator> allocator_;
        RenderContext& render_ctx_;
        ResourceManager& res_mgr_;
        CommandQueue<UniGraphicsCommandList>& graphics_queue_;
        CommandQueue<UniCopyCommandList>& copy_queue_;
        AsyncConditionalExecutor& cleaner_;

        std::deque<VirtualResource> persist_resources_map_;
        std::deque<VirtualResource> transient_resources_map_;
        std::deque<std::variant<GraphicsPassInstance, CopyPassInstance> > passes_;
        std::deque<PreExecuteInstance> pre_instances_;
        std::deque<std::variant<UniGraphicsCommandList, UniCopyCommandList>> compiled_passes_;
        std::map<VirtualResourceHandle, UniResourceStates> all_states_map_;

        void SaveGraphicsPass(GraphicsPassInstance&& pass) {
            passes_.emplace_back(std::move(pass));
        }

        void SaveCopyPass(CopyPassInstance&& pass) {
            passes_.emplace_back(std::move(pass));
        }

        void SavePreExecutes(PreExecuteInstance&& inst) {
            pre_instances_.emplace_back(std::move(inst));
        }
    public:
        RenderGraph(TLSFAllocatorProfile profile, RenderContext& rc, ResourceManager& res_mgr,
        CommandQueue<UniGraphicsCommandList>& gqueue, CommandQueue<UniCopyCommandList>& cpqueue,
        AsyncConditionalExecutor& cleaner)
            : allocator_(profile), render_ctx_(rc), res_mgr_(res_mgr), graphics_queue_(gqueue), copy_queue_(cpqueue), cleaner_(cleaner){

        }

        GraphicsPass BeginGraphicsPass() {
            return GraphicsPass { *this };
        }

        CopyPass BeginCopyPass() {
            return CopyPass { *this };
        }

        VirtualResourceHandle AllocatePersistResource(const std::string &alias, const D3D12_RESOURCE_DESC &desc,
                                                      ResourceMemoryType mem_type, uint64_t layers) {
            VirtualResource vr{alias};
            auto found = std::find(persist_resources_map_.begin(), persist_resources_map_.end(), vr);
            if (found != persist_resources_map_.end()) {
                return &*found;
            }
            persist_resources_map_.emplace_back(alias, desc, ResourceLifetimeType::PERSIST, mem_type, layers);
            auto h = &persist_resources_map_.back();
            all_states_map_[h] = UniResourceStates::COMMON;
            return h;
        }

        VirtualResourceHandle AllocateTransientResource(const D3D12_RESOURCE_DESC &desc, ResourceMemoryType mem_type, uint64_t layers) {
            transient_resources_map_.emplace_back(
                std::format("[TRANSIENT_RESOURCE] #{}", transient_resources_map_.size()), desc,
                ResourceLifetimeType::TRANSIENT, mem_type, layers);
            auto h = &transient_resources_map_.back();
            all_states_map_[h] = UniResourceStates::COMMON;
            return h;
        }

        static bool CopyMaskX(uint64_t mask, uint64_t i) {
            return (mask & (1ull << i)) != 0;
        }

        static uint64_t CopyMaskTotal(uint64_t mask) {
            return static_cast<uint64_t>(std::popcount(mask));
        }

        uint64_t CopyMaskAll(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : ((1ull << render_ctx_.GetBufferCount()) - 1ull);
        }

        uint64_t CopyMaskCurrent(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : (1ull << render_ctx_.GetBufferIndex());
        }

        void Build() {
            for (auto& p : passes_) {
                std::visit([&]<typename InstType>(InstType& pass) {
                    typename PassInstanceTrait<InstType>::CommandListType cmdlist(allocator_, all_states_map_);
                    pass(cmdlist);
                    cmdlist.Close();
                    compiled_passes_.emplace_back(std::move(cmdlist));
                }, p);
            }
        }

        void Execute() {
            for (auto& h : persist_resources_map_) if (h.real_handle == nullptr) res_mgr_.InstancingResource(&h);
            for (auto& h : transient_resources_map_) res_mgr_.InstancingResource(&h);
            for (auto& i : pre_instances_) i();
            uint64_t g_sync {}, cp_sync {};
            for (auto& p : compiled_passes_) {
                std::visit([&]<typename CmdType>(CmdType& cmdlist) {
                    if constexpr (std::is_same_v<CmdType, UniGraphicsCommandList>) {
                        UniGraphicsCommandTranspilerD3D12 transpiler(cmdlist, render_ctx_);
                        g_sync = graphics_queue_.Commit(&transpiler).GetValue();
                    } else if constexpr (std::is_same_v<CmdType, UniCopyCommandList>) {
                        UniCopyCommandTranspilerD3D12 transpiler(cmdlist, render_ctx_);
                        cp_sync = copy_queue_.Commit(&transpiler).GetValue();
                    }
                }, p);
            }
            graphics_queue_.Wait(g_sync).Sync();
            copy_queue_.Wait(cp_sync).Sync();
            for (const auto& h : transient_resources_map_) res_mgr_.DestroyResource(h.real_handle);
            std::map<VirtualResourceHandle, UniResourceStates> keep_states;
            for (const auto& pair : all_states_map_) {
                if (pair.first->lifetime_type == ResourceLifetimeType::PERSIST) keep_states[pair.first] = pair.second;
            }
            all_states_map_ = std::move(keep_states);
            transient_resources_map_.clear();
            passes_.clear();
            pre_instances_.clear();
            compiled_passes_.clear();
        }

        friend class GraphicsPass;
        friend class CopyPass;
    };

    template<typename Bindings>
    GraphicsPass& GraphicsPass::Draw(const GraphicsDrawcall<Bindings>& drawcall, Bindings&& bindings) {
        graph_.SaveGraphicsPass([&drawcall, bindings = std::move(bindings)](UniGraphicsCommandList& cmdlist) {
            drawcall.Record(cmdlist, bindings);
        });
        return *this;
    }

    inline GraphicsPass& GraphicsPass::CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst) {
        if (src->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
            LFATAL("Cannot execute GraphicsPass::CopyBuffer: src (alias '{}') or dst (alias '{}') is not buffer", src->alias, dst->alias);
        }
        if (src->layers != dst->layers) {
            LFATAL("Cannot execute GraphicsPass::CopyBuffer: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
        }
        if (src->desc.Width != dst->desc.Width) {
            LFATAL("Cannot execute GraphicsPass::CopyBuffer: src (alias '{}') or dst (alias '{}') length is not equal", src->alias, dst->alias);
        }
        graph_.SaveGraphicsPass([&graph = graph_, src, dst](UniGraphicsCommandList& cmdlist) {
            UniBufferCopyRegion region {
                .src = src,
                .dst = dst,
                .size = src->desc.Width,
                .copy_mask = graph.CopyMaskCurrent(src)
            };
            cmdlist.CopyBuffer(region);
        });
        return *this;
    }

    inline GraphicsPass& GraphicsPass::CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst) {
        if (src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
            LFATAL("Cannot execute GraphicsPass::CopyTexture: src (alias '{}') or dst (alias '{}') is not texture", src->alias, dst->alias);
        }
        if (src->layers != dst->layers) {
            LFATAL("Cannot execute GraphicsPass::CopyTexture: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
        }
        if (src->desc.Width != dst->desc.Width || src->desc.Height != dst->desc.Height) {
            LFATAL("Cannot execute GraphicsPass::CopyTexture: src (alias '{}') or dst (alias '{}') size is not equal", src->alias, dst->alias);
        }
        graph_.SaveGraphicsPass([&graph = graph_, src, dst](UniGraphicsCommandList& cmdlist) {
            UniTextureCopyRegion region {
                .src = src,
                .dst = dst,
                .src_subresource = 0,
                .dst_subresource = 0,
                .width = static_cast<uint32_t>(src->desc.Width),
                .height = src->desc.Height,
                .copy_mask = graph.CopyMaskCurrent(src)
            };
            cmdlist.CopyTexture(region);
        });
        return *this;
    }

    inline CopyPass& CopyPass::UploadBuffer(std::vector<ByteBuffer>&& buffer, VirtualResourceHandle dst, uint64_t copy_mask) {
        const auto total = RenderGraph::CopyMaskTotal(copy_mask);
        if (total == 0 || total > dst->layers || buffer.size() != total) {
            LFATAL("Cannot execute CopyPass::UploadBuffer: layers not matched. dst {} (alias '{}') layers / {} copy layers", dst->layers, dst->alias, total);
        }
        uint64_t limit = buffer[0].GetLimit();
        for (uint64_t i = 1; i < total; ++i) {
            if (limit != buffer[i].GetLimit()) {
                LFATAL("Cannot execute CopyPass::UploadBuffer: buffer size of resource (alias '{}') each layers is not same, layer 0 {} bytes / layer {} {} bytes", dst->alias, limit, i, buffer[i].GetLimit());
            }
        }
        auto src = graph_.AllocateTransientResource(ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes([src, dst, copy_mask, limit, buffer = std::move(buffer)] {
            size_t buf_idx = 0;
            for (uint64_t i = 0; i < dst->layers; ++i) {
                if (RenderGraph::CopyMaskX(copy_mask, i)) {
                    memcpy(src->real_handle->GetMapped(i), buffer[buf_idx].Data(), limit);
                    ++buf_idx;
                }
            }
        });
        graph_.SaveCopyPass([src, dst, copy_mask, limit](UniCopyCommandList& cmdlist) {
            UniBufferCopyRegion region {
                .src = src,
                .dst = dst,
                .src_offset = 0,
                .dst_offset = 0,
                .size = limit,
                .copy_mask = copy_mask
            };
            cmdlist.CopyBuffer(region);
        });
        return *this;
    }

    inline CopyPass& CopyPass::UploadTexture(std::vector<ByteBuffer>&& tex_buffer, VirtualResourceHandle dst, uint64_t copy_mask, uint64_t src_subresource, uint64_t dst_subresource) {
        const auto total = RenderGraph::CopyMaskTotal(copy_mask);
        if (total == 0 || total > dst->layers || tex_buffer.size() != total) {
            LFATAL("Cannot execute CopyPass::UploadTexture: layers not matched. dst {} (alias '{}') layers / {} copy layers", dst->layers, dst->alias, total);
        }
        uint64_t limit = tex_buffer[0].GetLimit();
        for (uint64_t i = 1; i < total; ++i) {
            if (limit != tex_buffer[i].GetLimit()) {
                LFATAL("Cannot execute CopyPass::UploadTexture: buffer size of resource (alias '{}') each layers is not same, layer 0 {} bytes / layer {} {} bytes", dst->alias, limit, i, tex_buffer[i].GetLimit());
            }
        }
        auto src = graph_.AllocateTransientResource(ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes( [src, dst, copy_mask, limit, buffer = std::move(tex_buffer)] {
            size_t buf_idx = 0;
            for (uint64_t i = 0; i < dst->layers; ++i) {
                if (RenderGraph::CopyMaskX(copy_mask, i)) {
                    memcpy(src->real_handle->GetMapped(i), buffer[buf_idx].Data(), limit);
                    ++buf_idx;
                }
            }
        });
        graph_.SaveCopyPass([src, dst, copy_mask, limit, src_subresource, dst_subresource](UniCopyCommandList& cmdlist) {
            UniTextureCopyRegion region {
                .src = src,
                .dst = dst,
                .src_subresource = static_cast<uint32_t>(src_subresource),
                .dst_subresource = static_cast<uint32_t>(dst_subresource),
                .width = static_cast<uint32_t>(dst->desc.Width),
                .height = dst->desc.Height,
                .copy_mask = copy_mask
            };
            cmdlist.CopyTexture(region);
        });
        return *this;
    }
}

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

        CopyPass& UploadBuffer(std::vector<FixedByteBuffer>&& buffer, VirtualResourceHandle dst, uint64_t copy_mask);
        CopyPass& UploadTexture(std::vector<FixedByteBuffer>&& tex_buffer, VirtualResourceHandle dst, uint64_t copy_mask, uint64_t src_subresource = 0, uint64_t dst_subresource = 0);
    };

    template<typename T>
    requires std::is_default_constructible_v<T>
    class StructuredUploadBufferView {
        RenderGraph& graph_;
        VirtualResourceHandle vrh_;
        T t;

        InplaceFunction<void(T&)> callback = [&src = t, vrh = vrh_](uint64_t layer) {
            memcpy(vrh->real_handle->GetMapped(layer), &src, sizeof(T));
        };
    public:
        StructuredUploadBufferView(RenderGraph& graph, VirtualResourceHandle vrh) : graph_(graph), vrh_(vrh) {}

        T* operator->() {
            return &t;
        }

        const T* operator->() const {
            return &t;
        }
    };

    class RenderGraph {
        TLSFAllocator<HeapAllocator> tlsf_allocator_;
        BufferAllocatorAdapter<TLSFAllocator<HeapAllocator>> allocator_ { tlsf_allocator_ };
        RenderContext& render_ctx_;
        ResourceManager& res_mgr_;
        CommandQueue<UniGraphicsCommandList>& graphics_queue_;
        CommandQueue<UniCopyCommandList>& copy_queue_;

        std::deque<VirtualResource> persist_resources_map_;

        struct FrameResource {
            Synchronizer graphics_sync_;
            Synchronizer copy_sync_;
            std::deque<VirtualResource> transient_resources_map_ {};
            std::deque<std::variant<GraphicsPassInstance, CopyPassInstance> > passes_ {};
            std::deque<PreExecuteInstance> pre_instances_ {};
            std::deque<std::variant<UniGraphicsCommandList, UniCopyCommandList>> compiled_passes_ {};
            bool completed_ { true };
        };

        std::vector<FrameResource> frame_resources_;

        FrameResource& GetCurrentFrameResource() {
            return frame_resources_[render_ctx_.GetBufferIndex()];
        }

        void SaveGraphicsPass(GraphicsPassInstance&& pass) {
            GetCurrentFrameResource().passes_.emplace_back(std::move(pass));
        }

        void SaveCopyPass(CopyPassInstance&& pass) {
            GetCurrentFrameResource().passes_.emplace_back(std::move(pass));
        }

        void SavePreExecutes(PreExecuteInstance&& inst) {
            GetCurrentFrameResource().pre_instances_.emplace_back(std::move(inst));
        }
    public:
        constexpr static const char* IMPORT_BUILTIN_BACKBUFFER_ALIAS = "BackBuffer";

        RenderGraph(TLSFAllocatorProfile profile, RenderContext& rc, ResourceManager& res_mgr,
        CommandQueue<UniGraphicsCommandList>& gqueue, CommandQueue<UniCopyCommandList>& cpqueue)
            : tlsf_allocator_(profile), render_ctx_(rc), res_mgr_(res_mgr), graphics_queue_(gqueue), copy_queue_(cpqueue) {
            for (uint64_t i = 0; i < render_ctx_.GetBufferCount(); ++i) {
                frame_resources_.emplace_back(graphics_queue_.CreateSynchronizer(), copy_queue_.CreateSynchronizer());
            }
            auto* backbuffer = res_mgr_.CreateExistedResource(IMPORT_BUILTIN_BACKBUFFER_ALIAS, render_ctx_.GetBackBuffers(), ResourceMemoryType::HOSTED_REMOTE);
            persist_resources_map_.emplace_back(IMPORT_BUILTIN_BACKBUFFER_ALIAS, backbuffer->GetDesc(), ResourceLifetimeType::PERSIST, backbuffer->GetMemoryType(), backbuffer->GetLayers(), UniResourceStates::COMMON, backbuffer);
        }

        VirtualResourceHandle GetBackBuffer() {
            return &persist_resources_map_.front();
        }

        void Reset() {
            CheckAndCleanFrameResource(render_ctx_.GetBufferIndex());
        }

        GraphicsPass BeginGraphicsPass() {
            return GraphicsPass { *this };
        }

        CopyPass BeginCopyPass() {
            return CopyPass { *this };
        }

        VirtualResourceHandle AllocatePersistResource(const std::string &alias, const D3D12_RESOURCE_DESC &desc, ResourceMemoryType mem_type, uint64_t layers, std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt) {
            VirtualResource vr{alias};
            auto found = std::find(persist_resources_map_.begin(), persist_resources_map_.end(), vr);
            if (found != persist_resources_map_.end()) {
                if (mem_type != found->mem_type || layers != found->layers) LWARN("Resource(alias '{}') info not matched while calling RenderGraph::AllocatePersistResource", alias);
                return &*found;
            }
            persist_resources_map_.emplace_back(alias, desc, ResourceLifetimeType::PERSIST, mem_type, layers, UniResourceStates::COMMON, clear_value);
            auto h = &persist_resources_map_.back();
            return h;
        }

        VirtualResourceHandle AllocateTransientResource(const D3D12_RESOURCE_DESC &desc, ResourceMemoryType mem_type, uint64_t layers, std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt) {
            GetCurrentFrameResource().transient_resources_map_.emplace_back(
                std::format("[TRANSIENT_RESOURCE] #{}", GetCurrentFrameResource().transient_resources_map_.size()), desc,
                ResourceLifetimeType::TRANSIENT, mem_type, layers, UniResourceStates::COMMON, clear_value);
            auto h = &GetCurrentFrameResource().transient_resources_map_.back();
            return h;
        }

        uint64_t CopyMaskAll(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : ((1ull << render_ctx_.GetBufferCount()) - 1ull);
        }

        uint64_t CopyMaskCurrent(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : (1ull << render_ctx_.GetBufferIndex());
        }

        void Build() {
            for (auto& p : GetCurrentFrameResource().passes_) {
                std::visit([&]<typename InstType>(InstType& pass) {
                    typename PassInstanceTrait<InstType>::CommandListType cmdlist(allocator_, render_ctx_);
                    pass(cmdlist);
                    cmdlist.Close();
                    GetCurrentFrameResource().compiled_passes_.emplace_back(std::move(cmdlist));
                }, p);
            }
        }

        void Execute() {
            for (auto& h : persist_resources_map_) if (h.real_handle == nullptr) res_mgr_.InstancingResource(&h);
            for (auto& h : GetCurrentFrameResource().transient_resources_map_) res_mgr_.InstancingResource(&h);
            for (auto& i : GetCurrentFrameResource().pre_instances_) i();

            for (auto& p : GetCurrentFrameResource().compiled_passes_) {
                std::visit([&]<typename CmdType>(CmdType& cmdlist) {
                    if constexpr (std::is_same_v<CmdType, UniGraphicsCommandList>) {
                        UniGraphicsCommandTranspilerD3D12 transpiler(cmdlist, render_ctx_);
                        GetCurrentFrameResource().graphics_sync_ = graphics_queue_.Commit(&transpiler);
                    } else if constexpr (std::is_same_v<CmdType, UniCopyCommandList>) {
                        UniCopyCommandTranspilerD3D12 transpiler(cmdlist, render_ctx_);
                        GetCurrentFrameResource().copy_sync_ = copy_queue_.Commit(&transpiler);
                    }
                }, p);
            }
            auto* bb = GetBackBuffer();
            auto& bb_state = bb->GetTrackStates(render_ctx_.GetBufferIndex());
            if (bb_state != UniResourceStates::COMMON && bb_state != UniResourceStates::PRESENT) {
                UniGraphicsCommandList present_cmd(allocator_, render_ctx_);
                present_cmd.ResourceBarrier({{ bb_state, UniResourceStates::PRESENT, bb }});
                present_cmd.Close();
                bb_state = UniResourceStates::COMMON;
                UniGraphicsCommandTranspilerD3D12 transpiler(present_cmd, render_ctx_);
                GetCurrentFrameResource().graphics_sync_ = graphics_queue_.Commit(&transpiler);
            }
            auto& fr = GetCurrentFrameResource();
            fr.completed_ = false;
            render_ctx_.Present();
            fr.graphics_sync_ = graphics_queue_.Signal();
        }

        void CheckAndCleanFrameResource(uint64_t i) {
            auto& fr = frame_resources_[i];
            if (fr.completed_) return;
            fr.graphics_sync_.CPUSync();
            fr.copy_sync_.CPUSync();
            for (const auto& h : fr.transient_resources_map_) res_mgr_.DestroyResource(h.real_handle);
            fr.transient_resources_map_.clear();
            fr.passes_.clear();
            fr.pre_instances_.clear();
            fr.compiled_passes_.clear();
            fr.completed_ = true;
            res_mgr_.CleanResource();
        }

        ~RenderGraph() {
            for (uint64_t i = 0; i < render_ctx_.GetBufferCount(); ++i) {
                CheckAndCleanFrameResource(i);
            }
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

    inline CopyPass& CopyPass::UploadBuffer(std::vector<FixedByteBuffer>&& buffer, VirtualResourceHandle dst, uint64_t copy_mask) {
        const auto total = CopyMaskTotal(copy_mask);
        if (total == 0 || total > dst->layers || buffer.size() != total) {
            LFATAL("Cannot execute CopyPass::UploadBuffer: layers not matched. dst {} (alias '{}') layers / {} copy layers", dst->layers, dst->alias, total);
        }
        uint64_t limit = buffer[0].GetReadLimit();
        for (uint64_t i = 1; i < total; ++i) {
            if (limit != buffer[i].GetReadLimit()) {
                LFATAL("Cannot execute CopyPass::UploadBuffer: buffer size of resource (alias '{}') each layers is not same, layer 0 {} bytes / layer {} {} bytes", dst->alias, limit, i, buffer[i].GetReadLimit());
            }
        }
        auto src = graph_.AllocateTransientResource(ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes([src, dst, copy_mask, limit, buffer = std::move(buffer)] {
            size_t buf_idx = 0;
            ApplyCopyMask(copy_mask, [&](auto i) {
                memcpy(src->real_handle->GetMapped(i), buffer[buf_idx].Data(), limit);
                ++buf_idx;
            });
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

    inline CopyPass& CopyPass::UploadTexture(std::vector<FixedByteBuffer>&& tex_buffer, VirtualResourceHandle dst, uint64_t copy_mask, uint64_t src_subresource, uint64_t dst_subresource) {
        const auto total = CopyMaskTotal(copy_mask);
        if (total == 0 || total > dst->layers || tex_buffer.size() != total) {
            LFATAL("Cannot execute CopyPass::UploadTexture: layers not matched. dst {} (alias '{}') layers / {} copy layers", dst->layers, dst->alias, total);
        }
        uint64_t limit = tex_buffer[0].GetReadLimit();
        for (uint64_t i = 1; i < total; ++i) {
            if (limit != tex_buffer[i].GetReadLimit()) {
                LFATAL("Cannot execute CopyPass::UploadTexture: buffer size of resource (alias '{}') each layers is not same, layer 0 {} bytes / layer {} {} bytes", dst->alias, limit, i, tex_buffer[i].GetReadLimit());
            }
        }
        auto src = graph_.AllocateTransientResource(ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes( [src, dst, copy_mask, limit, buffer = std::move(tex_buffer)] {
            size_t buf_idx = 0;
            ApplyCopyMask(copy_mask, [&](auto i) {
                memcpy(src->real_handle->GetMapped(i), buffer[buf_idx].Data(), limit);
                ++buf_idx;
            });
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

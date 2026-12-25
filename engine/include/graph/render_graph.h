#pragma once
#include <bit>
#include <cstdint>
#include <d3d12.h>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

#include "../render/queue.h"
#include "../render/graphics_pipeline.h"
#include "../render/resource.h"
#include "../unicmd/copy_cmd_list.h"
#include "../unicmd/graphics_cmd_list.h"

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

    template<typename TargetDependencies>
    struct GraphicsPassRecorder {
        GraphicsPassRecorder(UniGraphicsCommandList& cmd, RenderGraph& graph) : cmd_(cmd), graph_(graph) {}
        NO_COPY_MOVE(GraphicsPassRecorder);

        UniGraphicsCommandList* operator->() const { return &cmd_; }

        template<typename PipelineBindings>
        void BindPSO(GraphicsPSOHandle h_pso, const PipelineBindings& pso_bindings) {
            static_assert(std::is_same_v<typename PipelineBindings::TargetDependencies, TargetDependencies>,
                "PSO TargetDependencies mismatch with GraphicsPass");
            h_pso->PrefillCommands(cmd_, pso_bindings);
        }
    private:
        UniGraphicsCommandList& cmd_;
        RenderGraph& graph_;
    };

    struct CopyPassRecorder {
        CopyPassRecorder(UniCopyCommandList& cmd, RenderGraph& graph) : cmd_(cmd), graph_(graph) {}
        NO_COPY_MOVE(CopyPassRecorder);

        UniCopyCommandList* operator->() const { return &cmd_; }

        void UploadBuffer(std::vector<FixedByteBuffer>&& buffer, VirtualResourceHandle dst, uint64_t copy_mask);
        void UploadTexture(std::vector<FixedByteBuffer>&& tex_buffer, VirtualResourceHandle dst, uint64_t copy_mask, uint64_t src_subresource = 0, uint64_t dst_subresource = 0);
    private:
        UniCopyCommandList& cmd_;
        RenderGraph& graph_;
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
        TLSFAllocator<HeapAllocator>& tlsf_alloc_;
        BufferAllocatorAdapter<TLSFAllocator<HeapAllocator>> buf_alloc_ { tlsf_alloc_ };
        RenderContext& render_ctx_;
        ResourceManager& res_mgr_;
        CommandQueue<UniGraphicsCommandList>& graphics_queue_;
        CommandQueue<UniCopyCommandList>& copy_queue_;

        struct FrameResource {
            Synchronizer graphics_sync_;
            Synchronizer copy_sync_;
            std::deque<VirtualResource> transient_resources_;
            TransientResourceMap transient_resource_map_;
            std::vector<std::vector<UniResourceAliasingBarrier>> transient_aliasing_barriers;
            std::vector<std::vector<TransientResourceMap::TransientAllocateInfo>> transient_alloc_infos;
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

        RenderGraph(TLSFAllocator<HeapAllocator>& allocator, RenderContext& rc, ResourceManager& res_mgr,
        CommandQueue<UniGraphicsCommandList>& gqueue, CommandQueue<UniCopyCommandList>& cpqueue)
            : tlsf_alloc_(allocator), render_ctx_(rc), res_mgr_(res_mgr), graphics_queue_(gqueue), copy_queue_(cpqueue) {
            graphics_queue_.BindContext(render_ctx_);
            copy_queue_.BindContext(render_ctx_);
            for (uint64_t i = 0; i < render_ctx_.GetBufferCount(); ++i) {
                frame_resources_.emplace_back(graphics_queue_.CreateSynchronizer(), copy_queue_.CreateSynchronizer());
            }
            auto backbuffer_handle = res_mgr_.HostResource(IMPORT_BUILTIN_BACKBUFFER_ALIAS, render_ctx_.GetBackBuffers(), UniResourceStates::COMMON, ResourceMemoryType::HOSTED_REMOTE);
        }

        VirtualResourceHandle GetBackBuffer() {
            return &persist_resources_map_.front();
        }

        void Reset() {
            CheckAndCleanFrameResource(render_ctx_.GetBufferIndex());
        }

        template<typename TargetDependencies>
        requires (!std::is_reference_v<TargetDependencies>)
        void AddGraphicsPass(TargetDependencies&& target, MoveOnlyFunction<void(GraphicsPassRecorder<std::type_identity_t<TargetDependencies>>&)>&& pred) {
            SaveGraphicsPass([target = std::move(target), pred = std::move(pred), this](UniGraphicsCommandList& cmd) {
                TargetDependencies::BindGraphicsCommands(cmd, target);
                GraphicsPassRecorder<TargetDependencies> recorder(cmd, *this);
                pred(recorder);
                cmd.EndRenderPass();
            });
        }

        void AddCopyPass(MoveOnlyFunction<void(CopyPassRecorder&)>&& pred) {
            SaveCopyPass([pred = std::move(pred), this](UniCopyCommandList& cmd) {
                CopyPassRecorder recorder(cmd, *this);
                pred(recorder);
            });
        }

        void AddGraphicsCopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst) {
            if (src->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
                LFATAL("Cannot execute RenderGraph::AddGraphicsCopyBuffer: src (alias '{}') or dst (alias '{}') is not buffer", src->alias, dst->alias);
            }
            if (src->layers != dst->layers) {
                LFATAL("Cannot execute RenderGraph::AddGraphicsCopyBuffer: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
            }
            if (src->desc.Width != dst->desc.Width) {
                LFATAL("Cannot execute RenderGraph::AddGraphicsCopyBuffer: src (alias '{}') or dst (alias '{}') length is not equal", src->alias, dst->alias);
            }
            SaveGraphicsPass([this, src, dst](UniGraphicsCommandList& cmd) {
                UniBufferCopyRegion region {
                    .src = src,
                    .dst = dst,
                    .size = src->desc.Width,
                    .copy_mask = CopyMaskCurrent(src)
                };
                cmd.CopyBuffer(region);
            });
        }

        void AddGraphicsCopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst) {
            if (src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
                LFATAL("Cannot execute RenderGraph::AddGraphicsCopyTexture: src (alias '{}') or dst (alias '{}') is not texture", src->alias, dst->alias);
            }
            if (src->layers != dst->layers) {
                LFATAL("Cannot execute RenderGraph::AddGraphicsCopyTexture: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
            }
            if (src->desc.Width != dst->desc.Width || src->desc.Height != dst->desc.Height) {
                LFATAL("Cannot execute RenderGraph::AddGraphicsCopyTexture: src (alias '{}') or dst (alias '{}') size is not equal", src->alias, dst->alias);
            }
            SaveGraphicsPass([this, src, dst](UniGraphicsCommandList& cmd) {
                UniTextureCopyRegion region {
                    .src = src,
                    .dst = dst,
                    .src_subresource = 0,
                    .dst_subresource = 0,
                    .width = static_cast<uint32_t>(src->desc.Width),
                    .height = src->desc.Height,
                    .copy_mask = CopyMaskCurrent(src)
                };
                cmd.CopyTexture(region);
            });
        }

        VirtualResourceHandle ImportPesistResource(const std::string& alias) {
            auto found = res_mgr_.FindResourceByAlias(alias);
            if (!found) LFATAL("Cannot found persist resource (alias '{}')", alias);
            return found.value();
        }

        VirtualResourceHandle AllocateTransientResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type,
            uint32_t layers, UniResourceStates initial_states = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE>&& clear_value = std::nullopt) {
            auto* t = tlsf_alloc_.Construct<VirtualResource>(alias, desc, lifetime_type, mem_type, layers, initial_states, std::move(clear_value));
            return t;
        }

        uint64_t CopyMaskAll(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : ((1ull << render_ctx_.GetBufferCount()) - 1ull);
        }

        uint64_t CopyMaskCurrent(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : (1ull << render_ctx_.GetBufferIndex());
        }

        void Build() {
            std::map<VirtualResourceHandle, TransientResourceMap::TransientUsage> transient_usages_map;
            uint64_t graphics_pass_id {};
            auto& transient_map = GetCurrentFrameResource().transient_resource_map_;
            auto& transient_barriers = GetCurrentFrameResource().transient_aliasing_barriers;
            auto& transient_alloc_infos = GetCurrentFrameResource().transient_alloc_infos;
            for (auto& p : GetCurrentFrameResource().passes_) {
                std::visit([&]<typename InstType>(InstType& pass) {
                    if constexpr (std::is_same_v<InstType, GraphicsPassInstance>) {
                        auto cmdlist = graphics_queue_.CreateCommandList(buf_alloc_);
                        pass(cmdlist);
                        cmdlist.Close();
                        auto usages = cmdlist.ref_handles_;
                        for (auto h : usages) {
                            if (h->lifetime_type == ResourceLifetimeType::TRANSIENT && h->mem_type == ResourceMemoryType::REMOTE) {
                                transient_map.UpdatePassUsage(h, graphics_pass_id);
                            }
                        }
                        GetCurrentFrameResource().compiled_passes_.emplace_back(std::move(cmdlist));
                        ++graphics_pass_id;
                    } else if constexpr (std::is_same_v<InstType, CopyPassInstance>) {
                        auto cmdlist = copy_queue_.CreateCommandList(buf_alloc_);
                        pass(cmdlist);
                        cmdlist.Close();
                        GetCurrentFrameResource().compiled_passes_.emplace_back(std::move(cmdlist));
                    }
                }, p);
            }
            std::vector<TransientResourceMap::TransientUsage> usages;
            usages.reserve(transient_usages_map.size());
            for (auto& pair : transient_usages_map) {
                usages.push_back(pair.second);
            }
            transient_map.Build(graphics_pass_id);
            transient_barriers.resize(graphics_pass_id);

            for (auto& ai : GetCurrentFrameResource().transient_resource_map_.GetAllocateInfos()) {
                transient_alloc_infos[ai.begin_pass].emplace_back(ai);
                for (auto& b : ai.aliasing_barriers) {
                    transient_barriers[ai.begin_pass].push_back(b);
                }
            }
        }

        void Execute() {
            auto& transient_map = GetCurrentFrameResource().transient_resource_map_;
            auto& transient_barriers = GetCurrentFrameResource().transient_aliasing_barriers;
            auto& transient_alloc_infos = GetCurrentFrameResource().transient_alloc_infos;
            for (auto& i : GetCurrentFrameResource().pre_instances_) i();
            uint64_t graphics_pass_id {};
            for (auto& p : GetCurrentFrameResource().compiled_passes_) {
                std::visit([&]<typename CmdType>(CmdType& cmdlist) {
                    if constexpr (std::is_same_v<CmdType, UniGraphicsCommandList>) {
                        auto& pass_aliasing_barriers = transient_barriers[graphics_pass_id];
                        for (auto& ai : transient_alloc_infos[graphics_pass_id]) {
                            ai.resource->d3d12_resources[0] = transient_map.CreatePlacedResource(ai);
                        }
                        UniGraphicsCommandTranspilerD3D12 transpiler(cmdlist, render_ctx_);
                        for (auto b : pass_aliasing_barriers) transpiler.InjectBarrier(0, b);
                        GetCurrentFrameResource().graphics_sync_ = graphics_queue_.Commit(&transpiler);
                        ++graphics_pass_id;
                    } else if constexpr (std::is_same_v<CmdType, UniCopyCommandList>) {
                        GetCurrentFrameResource().copy_sync_ = copy_queue_.Commit(cmdlist);
                    }
                }, p);
            }
            auto* bb = GetBackBuffer();
            auto& bb_state = bb->GetTrackStates(render_ctx_.GetBufferIndex());
            if (bb_state != UniResourceStates::COMMON && bb_state != UniResourceStates::PRESENT) {
                auto present_cmd = graphics_queue_.CreateCommandList();
                present_cmd.ResourceBarrier({{ bb_state, UniResourceStates::PRESENT, bb }});
                present_cmd.Close();
                bb_state = UniResourceStates::COMMON;
                GetCurrentFrameResource().graphics_sync_ = graphics_queue_.Commit(present_cmd);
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

        template<typename> friend struct GraphicsPassRecorder;
        friend struct CopyPassRecorder;
    };

    inline void CopyPassRecorder::UploadBuffer(std::vector<FixedByteBuffer>&& buffer, VirtualResourceHandle dst, uint64_t copy_mask) {
        const auto total = CopyMaskTotal(copy_mask);
        if (total == 0 || total > dst->layers || buffer.size() != total) {
            LFATAL("Cannot execute CopyPassRecorder::UploadBuffer: layers not matched. dst {} (alias '{}') layers / {} copy layers", dst->layers, dst->alias, total);
        }
        uint64_t limit = buffer[0].GetReadLimit();
        for (uint64_t i = 1; i < total; ++i) {
            if (limit != buffer[i].GetReadLimit()) {
                LFATAL("Cannot execute CopyPassRecorder::UploadBuffer: buffer size of resource (alias '{}') each layers is not same, layer 0 {} bytes / layer {} {} bytes", dst->alias, limit, i, buffer[i].GetReadLimit());
            }
        }
        auto src = graph_.AllocateTransientResource(ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes([src, copy_mask, limit, buffer = std::move(buffer)] {
            size_t buf_idx = 0;
            ApplyCopyMask(copy_mask, [&](auto i) {
                memcpy(src->real_handle->GetMapped(i), buffer[buf_idx].Data(), limit);
                ++buf_idx;
            });
        });
        UniBufferCopyRegion region {
            .src = src,
            .dst = dst,
            .src_offset = 0,
            .dst_offset = 0,
            .size = limit,
            .copy_mask = copy_mask
        };
        cmd_.CopyBuffer(region);
    }

    inline void CopyPassRecorder::UploadTexture(std::vector<FixedByteBuffer>&& tex_buffer, VirtualResourceHandle dst, uint64_t copy_mask, uint64_t src_subresource, uint64_t dst_subresource) {
        const auto total = CopyMaskTotal(copy_mask);
        if (total == 0 || total > dst->layers || tex_buffer.size() != total) {
            LFATAL("Cannot execute CopyPassRecorder::UploadTexture: layers not matched. dst {} (alias '{}') layers / {} copy layers", dst->layers, dst->alias, total);
        }
        uint64_t limit = tex_buffer[0].GetReadLimit();
        for (uint64_t i = 1; i < total; ++i) {
            if (limit != tex_buffer[i].GetReadLimit()) {
                LFATAL("Cannot execute CopyPassRecorder::UploadTexture: buffer size of resource (alias '{}') each layers is not same, layer 0 {} bytes / layer {} {} bytes", dst->alias, limit, i, tex_buffer[i].GetReadLimit());
            }
        }
        auto src = graph_.AllocateTransientResource(ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes([src, copy_mask, limit, buffer = std::move(tex_buffer)] {
            size_t buf_idx = 0;
            ApplyCopyMask(copy_mask, [&](auto i) {
                memcpy(src->real_handle->GetMapped(i), buffer[buf_idx].Data(), limit);
                ++buf_idx;
            });
        });
        UniTextureCopyRegion region {
            .src = src,
            .dst = dst,
            .src_subresource = static_cast<uint32_t>(src_subresource),
            .dst_subresource = static_cast<uint32_t>(dst_subresource),
            .width = static_cast<uint32_t>(dst->desc.Width),
            .height = dst->desc.Height,
            .copy_mask = copy_mask
        };
        cmd_.CopyTexture(region);
    }
}

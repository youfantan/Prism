#pragma once
#include <bit>
#include <cstdint>
#include <d3d12.h>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

#include "queue.h"
#include "compute_pipeline.h"
#include "graphics_pipeline.h"
#include "resource.h"
#include "../unicmd/compute_cmd_list.h"
#include "../unicmd/copy_cmd_list.h"
#include "../unicmd/graphics_cmd_list.h"

namespace Prism {
    class RenderGraph;

    using GraphicsPassInstance = MoveOnlyFunction<void(UniGraphicsCommandList&)>;
    using ComputePassInstance = MoveOnlyFunction<void(UniComputeCommandList&)>;
    using CopyPassInstance = MoveOnlyFunction<void(UniCopyCommandList&)>;
    using PreExecuteInstance = MoveOnlyFunction<void()>;

    template<typename Instance>
    struct PassInstanceTrait {

    };

    template<> struct PassInstanceTrait<GraphicsPassInstance> {
        using CommandListType = UniGraphicsCommandList;
    };

    template<> struct PassInstanceTrait<ComputePassInstance> {
        using CommandListType = UniComputeCommandList;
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

        void CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst);
        void CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst);
    private:
        UniGraphicsCommandList& cmd_;
        RenderGraph& graph_;
    };

    struct ComputePassRecorder {
        ComputePassRecorder(UniComputeCommandList& cmd, RenderGraph& graph) : cmd_(cmd), graph_(graph) {}
        NO_COPY_MOVE(ComputePassRecorder);

        UniComputeCommandList* operator->() const { return &cmd_; }

        template<typename PipelineBindings>
        void BindPSO(ComputePSOHandle h_pso, const PipelineBindings& pso_bindings) {
            h_pso->PrefillCommands(cmd_, pso_bindings);
        }

        void CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst);
        void CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst);
    private:
        UniComputeCommandList& cmd_;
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
    requires std::is_trivially_copyable_v<T>
    class StructuredConstantBufferView {
        VirtualResourceHandle vrh_;
        uint64_t offset_;
        T* mapped_;
    public:
        explicit StructuredConstantBufferView(const ConstantResourceMap::Allocation& alloc)
            : vrh_(alloc.resource), offset_(alloc.offset), mapped_(static_cast<T*>(alloc.ptr)) {}

        T* operator->() { return mapped_; }
        const T* operator->() const { return mapped_; }
        T& operator*() { return *mapped_; }
        const T& operator*() const { return *mapped_; }
        VirtualResourceHandle GetResource() const { return vrh_; }
        uint64_t GetOffset() const { return offset_; }
    };

    template<typename T>
    requires std::is_trivially_copyable_v<T>
    class StructuredUploadArrayView {
        VirtualResourceHandle vrh_;
        uint64_t offset_;
        T* mapped_;
        uint32_t count_;
    public:
        StructuredUploadArrayView(const ConstantResourceMap::Allocation& alloc, uint32_t count)
            : vrh_(alloc.resource), offset_(alloc.offset), mapped_(static_cast<T*>(alloc.ptr)), count_(count) {}

        T& operator[](uint32_t index) { return mapped_[index]; }
        const T& operator[](uint32_t index) const { return mapped_[index]; }
        T* Data() { return mapped_; }
        const T* Data() const { return mapped_; }
        uint32_t Count() const { return count_; }
        T* begin() { return mapped_; }
        T* end() { return mapped_ + count_; }
        const T* begin() const { return mapped_; }
        const T* end() const { return mapped_ + count_; }
        VirtualResourceHandle GetResource() const { return vrh_; }
        uint64_t GetOffset() const { return offset_; }
    };

    class RenderGraph {
        TLSFAllocator<HeapAllocator>& tlsf_alloc_;
        BufferAllocatorAdapter<TLSFAllocator<HeapAllocator>> buf_alloc_ { tlsf_alloc_ };
        RenderContext& render_ctx_;
        ResourceManager& res_mgr_;
        CommandQueue<UniGraphicsCommandList>& graphics_queue_;
        CommandQueue<UniCopyCommandList>& copy_queue_;
        VirtualResourceHandle backbuffer_handle {};
        RTVHeap& rtv_heap_;
        DSVHeap& dsv_heap_;
        BindlessHeap& bindless_heap_;

        struct DeferredTransientBinding {
            VirtualResourceHandle res {};
            enum class BindingType : uint8_t {
                RTV, DSV, BindlessSRV, BindlessUAV
            } type {};
            bool have_desc { false };
            bool instanced { false };
            union {
                RTVHeap::DescType rtv_desc {};
                DSVHeap::DescType dsv_desc;
                BindlessHeap::SRVDescType bindless_srv_desc;
                BindlessHeap::UAVDescType bindless_uav_desc;
            } desc {};
            union {
                RTVHeap::Handle rtv_handle;
                DSVHeap::Handle dsv_handle;
                BindlessHeap::Handle bindless_handle {};
            } handle {};
        };

        struct FrameResource {
            Synchronizer graphics_sync_;
            Synchronizer copy_sync_;
            TransientResourceMap transient_resource_map_;
            ConstantResourceMap constant_resource_map_;
            std::vector<VirtualResourceHandle> transient_resources_ {};
            std::vector<DeferredTransientBinding> deferred_instance_transient_bindings_ {};
            std::vector<std::vector<UniResourceAliasingBarrier>> transient_aliasing_barriers {};
            std::vector<std::vector<TransientResourceMap::TransientAllocateInfo>> transient_alloc_infos {};
            std::map<std::string, VirtualResourceHandle> cached_transient_resources_;
            std::deque<std::variant<GraphicsPassInstance, ComputePassInstance, CopyPassInstance>> passes_ {};
            std::deque<PreExecuteInstance> pre_instances_ {};
            std::deque<std::variant<UniGraphicsCommandList, UniComputeCommandList, UniCopyCommandList>> compiled_passes_ {};
            bool completed_ { true };

            FrameResource(Synchronizer&& gsync, Synchronizer&& csync, TransientResourceMap&& tmap, ConstantResourceMap&& cmap)
                : graphics_sync_(std::move(gsync)), copy_sync_(std::move(csync)),
                  transient_resource_map_(std::move(tmap)), constant_resource_map_(std::move(cmap)) {}
        };

        std::vector<FrameResource> frame_resources_;

        FrameResource& GetCurrentFrameResource() {
            return frame_resources_[render_ctx_.GetBufferIndex()];
        }

        void SaveGraphicsPass(GraphicsPassInstance&& pass) {
            GetCurrentFrameResource().passes_.emplace_back(std::move(pass));
        }

        void SaveComputePass(ComputePassInstance&& pass) {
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
            CommandQueue<UniGraphicsCommandList>& gqueue, CommandQueue<UniCopyCommandList>& cpqueue,
            RTVHeap& rtv_heap, DSVHeap& dsv_heap, BindlessHeap& bindless_heap,
            uint64_t per_frame_transient_size, uint64_t per_frame_cbuffer_size)
            : tlsf_alloc_(allocator), render_ctx_(rc), res_mgr_(res_mgr), graphics_queue_(gqueue), copy_queue_(cpqueue),
              rtv_heap_(rtv_heap), dsv_heap_(dsv_heap), bindless_heap_(bindless_heap) {
            graphics_queue_.BindContext(render_ctx_);
            copy_queue_.BindContext(render_ctx_);
            auto& top_gram = res_mgr_.GetTopGRAMAllocator();
            for (uint64_t i = 0; i < render_ctx_.GetBufferCount(); ++i) {
                frame_resources_.emplace_back(
                    graphics_queue_.CreateSynchronizer(),
                    copy_queue_.CreateSynchronizer(),
                    TransientResourceMap(render_ctx_.GetDevice(), top_gram.GetTransientHeap(i), per_frame_transient_size),
                    ConstantResourceMap(res_mgr_, std::format("FrameConstantBuffer #{}", i), per_frame_cbuffer_size)
                );
            }
            backbuffer_handle = res_mgr_.HostResource(IMPORT_BUILTIN_BACKBUFFER_ALIAS, render_ctx_.GetBackBuffers(), UniResourceStates::COMMON, ResourceMemoryType::HOSTED_REMOTE);
        }

        VirtualResourceHandle GetBackBuffer() const {
            return backbuffer_handle;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        StructuredConstantBufferView<T> AllocateConstantBuffer() {
            return StructuredConstantBufferView<T>(GetCurrentFrameResource().constant_resource_map_.Allocate(sizeof(T)));
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        StructuredUploadArrayView<T> AllocateUploadArray(uint32_t count) {
            constexpr uint64_t align = alignof(T) > 16 ? alignof(T) : 16;
            return StructuredUploadArrayView<T>(
                GetCurrentFrameResource().constant_resource_map_.Allocate(sizeof(T) * count, align),
                count
            );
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

        void AddComputePass(MoveOnlyFunction<void(ComputePassRecorder&)>&& pred) {
            SaveComputePass([pred = std::move(pred), this](UniComputeCommandList& cmd) {
                cmd.BeginComputePass();
                ComputePassRecorder recorder(cmd, *this);
                pred(recorder);
                cmd.EndComputePass();
            });
        }

        void AddCopyPass(MoveOnlyFunction<void(CopyPassRecorder&)>&& pred) {
            SaveCopyPass([pred = std::move(pred), this](UniCopyCommandList& cmd) {
                CopyPassRecorder recorder(cmd, *this);
                pred(recorder);
            });
        }

        VirtualResourceHandle ImportBackBuffer() {
            return res_mgr_.FindResourceByAlias(IMPORT_BUILTIN_BACKBUFFER_ALIAS).value();
        }

        VirtualResourceHandle ImportPesistResource(const std::string& alias) {
            auto found = res_mgr_.FindResourceByAlias(alias);
            if (!found) LFATAL("Cannot found persist resource (alias '{}')", alias);
            return found.value();
        }

        VirtualResourceHandle AllocateTransientResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc, ResourceMemoryType mem_type = ResourceMemoryType::REMOTE,
            uint32_t layers = 1, UniResourceStates initial_states = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE>&& clear_value = std::nullopt) {
            VirtualResourceHandle t = nullptr;
            if (mem_type == ResourceMemoryType::REMOTE) {
                t = tlsf_alloc_.Construct<VirtualResource>(alias, desc, ResourceLifetimeType::TRANSIENT, mem_type, 1, initial_states, std::move(clear_value));
            } else {
                t = res_mgr_.DeclareResource(alias, desc, ResourceLifetimeType::TRANSIENT, mem_type, layers, initial_states, std::move(clear_value));
                res_mgr_.InstancingResource(t);
            }
            GetCurrentFrameResource().transient_resources_.push_back(t);
            return t;
        }

        template<typename Heap>
        requires (std::is_same_v<Heap, RTVHeap> || std::is_same_v<Heap, DSVHeap> || std::is_same_v<Heap, BindlessHeap>)
        typename Heap::Handle BindTransientResource(VirtualResourceHandle res, const typename Heap::DescType* desc = nullptr) {
            if (res == nullptr || res->lifetime_type != ResourceLifetimeType::TRANSIENT) {
                LFATAL("Cannot bind non-transient or null resource via RenderGraph::BindTransientResource");
            }
            DeferredTransientBinding binding {};
            binding.res = res;
            binding.have_desc = desc != nullptr;
            if constexpr (std::is_same_v<Heap, RTVHeap>) {
                auto h = rtv_heap_.AllocateTransientHandle(res);
                binding.type = DeferredTransientBinding::BindingType::RTV;
                if (desc != nullptr) binding.desc.rtv_desc = *desc;
                binding.handle.rtv_handle = h;
                GetCurrentFrameResource().deferred_instance_transient_bindings_.push_back(binding);
                return h;
            } else if constexpr (std::is_same_v<Heap, DSVHeap>) {
                auto h = dsv_heap_.AllocateTransientHandle(res);
                binding.type = DeferredTransientBinding::BindingType::DSV;
                if (desc != nullptr) binding.desc.dsv_desc = *desc;
                binding.handle.dsv_handle = h;
                GetCurrentFrameResource().deferred_instance_transient_bindings_.push_back(binding);
                return h;
            } else {
                auto h = bindless_heap_.AllocateTransientSRVHandle(res);
                binding.type = DeferredTransientBinding::BindingType::BindlessSRV;
                if (desc != nullptr) binding.desc.bindless_srv_desc = *desc;
                binding.handle.bindless_handle = h;
                GetCurrentFrameResource().deferred_instance_transient_bindings_.push_back(binding);
                return h;
            }
        }

        template<typename Heap, std::invocable<typename Heap::DescType&> Fn>
        requires (std::is_same_v<Heap, RTVHeap> || std::is_same_v<Heap, DSVHeap> || std::is_same_v<Heap, BindlessHeap>)
        typename Heap::Handle BindTransientResource(VirtualResourceHandle res, Fn&& pred) {
            if (res == nullptr || res->lifetime_type != ResourceLifetimeType::TRANSIENT) {
                LFATAL("Cannot bind non-transient or null resource via RenderGraph::BindTransientResource");
            }
            typename Heap::DescType desc {};
            if constexpr (std::is_same_v<Heap, BindlessHeap>) {
                desc = BindlessHeap::MakeDefaultSRVDesc(res->desc);
            } else {
                desc = Heap::MakeDefaultDesc(res->desc);
            }
            std::forward<Fn>(pred)(desc);
            return BindTransientResource<Heap>(res, &desc);
        }

        BindlessHeap::Handle BindTransientUAV(VirtualResourceHandle res, const BindlessHeap::UAVDescType* desc = nullptr) {
            if (res == nullptr || res->lifetime_type != ResourceLifetimeType::TRANSIENT) {
                LFATAL("Cannot bind non-transient or null resource via RenderGraph::BindTransientUAV");
            }
            auto h = bindless_heap_.AllocateTransientUAVHandle(res);
            DeferredTransientBinding binding {};
            binding.res = res;
            binding.type = DeferredTransientBinding::BindingType::BindlessUAV;
            binding.have_desc = desc != nullptr;
            if (desc != nullptr) binding.desc.bindless_uav_desc = *desc;
            binding.handle.bindless_handle = h;
            GetCurrentFrameResource().deferred_instance_transient_bindings_.push_back(binding);
            return h;
        }

        template<std::invocable<BindlessHeap::UAVDescType&> Fn>
        BindlessHeap::Handle BindTransientUAV(VirtualResourceHandle res, Fn&& pred) {
            if (res == nullptr || res->lifetime_type != ResourceLifetimeType::TRANSIENT) {
                LFATAL("Cannot bind non-transient or null resource via RenderGraph::BindTransientUAV");
            }
            auto desc = BindlessHeap::MakeDefaultUAVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindTransientUAV(res, &desc);
        }

        uint64_t CopyMaskAll(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : ((1ull << render_ctx_.GetBufferCount()) - 1ull);
        }

        uint64_t CopyMaskCurrent(VirtualResourceHandle vrh) const {
            return vrh->layers == 1u ? 1ull : (1ull << render_ctx_.GetBufferIndex());
        }

        void Build() {
            uint64_t direct_pass_id {};
            auto& fr = GetCurrentFrameResource();
            auto& transient_map = fr.transient_resource_map_;
            auto& transient_barriers = fr.transient_aliasing_barriers;
            auto& transient_alloc_infos = fr.transient_alloc_infos;
            for (auto& p : fr.passes_) {
                std::visit([&]<typename InstType>(InstType& pass) {
                    if constexpr (std::is_same_v<InstType, GraphicsPassInstance>) {
                        auto cmdlist = graphics_queue_.CreateCommandList(buf_alloc_);
                        pass(cmdlist);
                        cmdlist.Close();
                        for (auto h : cmdlist.ref_handles_) {
                            if (h->lifetime_type == ResourceLifetimeType::TRANSIENT && h->mem_type == ResourceMemoryType::REMOTE) {
                                transient_map.UpdatePassUsage(h, direct_pass_id);
                            }
                        }
                        fr.compiled_passes_.emplace_back(std::move(cmdlist));
                        ++direct_pass_id;
                    } else if constexpr (std::is_same_v<InstType, ComputePassInstance>) {
                        UniComputeCommandList cmdlist(buf_alloc_, render_ctx_);
                        pass(cmdlist);
                        cmdlist.Close();
                        for (auto h : cmdlist.ref_handles_) {
                            if (h->lifetime_type == ResourceLifetimeType::TRANSIENT && h->mem_type == ResourceMemoryType::REMOTE) {
                                transient_map.UpdatePassUsage(h, direct_pass_id);
                            }
                        }
                        fr.compiled_passes_.emplace_back(std::move(cmdlist));
                        ++direct_pass_id;
                    } else if constexpr (std::is_same_v<InstType, CopyPassInstance>) {
                        auto cmdlist = copy_queue_.CreateCommandList(buf_alloc_);
                        pass(cmdlist);
                        cmdlist.Close();
                        fr.compiled_passes_.emplace_back(std::move(cmdlist));
                    }
                }, p);
            }
            transient_map.Build(direct_pass_id);
            transient_barriers.resize(direct_pass_id);
            transient_alloc_infos.resize(direct_pass_id);

            for (const auto& ai : transient_map.GetAllocateInfos()) {
                transient_alloc_infos[ai.begin_pass].emplace_back(ai);
                for (const auto& b : ai.aliasing_barriers) {
                    transient_barriers[ai.begin_pass].push_back(b);
                }
            }
        }

        void Execute() {
            auto& fr = GetCurrentFrameResource();
            auto& transient_map = fr.transient_resource_map_;
            auto& transient_barriers = fr.transient_aliasing_barriers;
            auto& transient_alloc_infos = fr.transient_alloc_infos;
            auto& cached_transient_resources = fr.cached_transient_resources_;
            for (auto& i : fr.pre_instances_) i();
            auto prepare_direct_pass = [&](uint64_t pass_id) {
                for (auto& ai : transient_alloc_infos[pass_id]) {
                    transient_map.CreatePlacedResource(ai);
                }
                for (auto& b : fr.deferred_instance_transient_bindings_) {
                    if (b.instanced || !b.res->Instanced()) continue;
                    if (b.type == DeferredTransientBinding::BindingType::RTV) {
                        rtv_heap_.BindTransientHandle(b.handle.rtv_handle, b.have_desc ? &b.desc.rtv_desc : nullptr);
                    } else if (b.type == DeferredTransientBinding::BindingType::DSV) {
                        dsv_heap_.BindTransientHandle(b.handle.dsv_handle, b.have_desc ? &b.desc.dsv_desc : nullptr);
                    } else if (b.type == DeferredTransientBinding::BindingType::BindlessSRV) {
                        bindless_heap_.BindTransientSRVHandle(b.handle.bindless_handle, b.have_desc ? &b.desc.bindless_srv_desc : nullptr);
                    } else {
                        bindless_heap_.BindTransientUAVHandle(b.handle.bindless_handle, b.have_desc ? &b.desc.bindless_uav_desc : nullptr);
                    }
                    b.instanced = true;
                }
            };
            uint64_t direct_pass_id {};
            for (auto& p : fr.compiled_passes_) {
                std::visit([&]<typename CmdType>(CmdType& cmdlist) {
                    if constexpr (std::is_same_v<CmdType, UniGraphicsCommandList>) {
                        prepare_direct_pass(direct_pass_id);
                        UniGraphicsCommandTranspilerD3D12 transpiler(cmdlist, render_ctx_);
                        for (const auto& b : transient_barriers[direct_pass_id]) transpiler.InjectBarrier(0, b);
                        fr.graphics_sync_ = graphics_queue_.Commit(&transpiler);
                        ++direct_pass_id;
                    } else if constexpr (std::is_same_v<CmdType, UniComputeCommandList>) {
                        prepare_direct_pass(direct_pass_id);
                        UniComputeCommandTranspilerD3D12 transpiler(cmdlist, render_ctx_);
                        for (const auto& b : transient_barriers[direct_pass_id]) transpiler.InjectBarrier(0, b);
                        fr.graphics_sync_ = graphics_queue_.Commit(&transpiler);
                        ++direct_pass_id;
                    } else if constexpr (std::is_same_v<CmdType, UniCopyCommandList>) {
                        fr.copy_sync_ = copy_queue_.Commit(cmdlist);
                    }
                }, p);
            }
            auto* bb = ImportBackBuffer();
            auto& bb_state = bb->GetTrackStates(render_ctx_.GetBufferIndex());
            if (bb_state != UniResourceStates::COMMON && bb_state != UniResourceStates::PRESENT) {
                auto present_cmd = graphics_queue_.CreateCommandList(buf_alloc_);
                present_cmd.ResourceBarrier({{ bb_state, UniResourceStates::PRESENT, bb }});
                present_cmd.Close();
                bb_state = UniResourceStates::COMMON;
                fr.graphics_sync_ = graphics_queue_.Commit(present_cmd);
            }
            render_ctx_.Present();
            fr.graphics_sync_ = graphics_queue_.Signal();
            fr.completed_ = false;
        }

        void CheckAndCleanFrameResource(uint64_t i) {
            auto& fr = frame_resources_[i];
            if (fr.completed_) return;
            fr.graphics_sync_.CPUSync();
            fr.copy_sync_.CPUSync();
            for (auto h : fr.transient_resources_) {
                if (h->mem_type == ResourceMemoryType::REMOTE) {
                    if (h->Instanced() && h->d3d12_resources[0] != nullptr) h->d3d12_resources[0]->Release();
                    tlsf_alloc_.Deconstruct(h);
                } else {
                    res_mgr_.DestroyResource(h);
                }
            }
            fr.transient_resources_.clear();
            fr.deferred_instance_transient_bindings_.clear();
            rtv_heap_.ResetTransient(static_cast<uint32_t>(i));
            dsv_heap_.ResetTransient(static_cast<uint32_t>(i));
            bindless_heap_.ResetTransient(static_cast<uint32_t>(i));
            fr.transient_resource_map_.Reset();
            fr.constant_resource_map_.Reset();
            fr.transient_aliasing_barriers.clear();
            fr.transient_alloc_infos.clear();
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
        friend struct ComputePassRecorder;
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
        auto src = graph_.AllocateTransientResource(std::format("UploadBuffer/{}", dst->alias), ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes([src, copy_mask, limit, buffer = std::move(buffer)] {
            size_t buf_idx = 0;
            ApplyCopyMask(copy_mask, [&](auto i) {
                memcpy(src->GetMapped(i), buffer[buf_idx].Data(), limit);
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
        auto src = graph_.AllocateTransientResource(std::format("UploadTexture/{}", dst->alias), ResourceManager::BufferDesc(limit), ResourceMemoryType::UPLOAD, dst->layers);
        graph_.SavePreExecutes([src, copy_mask, limit, buffer = std::move(tex_buffer)] {
            size_t buf_idx = 0;
            ApplyCopyMask(copy_mask, [&](auto i) {
                memcpy(src->GetMapped(i), buffer[buf_idx].Data(), limit);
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

    template<typename TargetDependencies>
    void GraphicsPassRecorder<TargetDependencies>::CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst) {
        if (src->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
            LFATAL("Cannot execute GraphicsPassRecorder::CopyBuffer: src (alias '{}') or dst (alias '{}') is not buffer", src->alias, dst->alias);
        }
        if (src->layers != dst->layers) {
            LFATAL("Cannot execute GraphicsPassRecorder::CopyBuffer: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
        }
        if (src->desc.Width != dst->desc.Width) {
            LFATAL("Cannot execute GraphicsPassRecorder::CopyBuffer: src (alias '{}') or dst (alias '{}') length is not equal", src->alias, dst->alias);
        }
        UniBufferCopyRegion region {
            .src = src,
            .dst = dst,
            .size = src->desc.Width,
            .copy_mask = graph_.CopyMaskCurrent(src)
        };
        cmd_.CopyBuffer(region);
    }

    template<typename TargetDependencies>
    void GraphicsPassRecorder<TargetDependencies>::CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst) {
        if (src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
            LFATAL("Cannot execute GraphicsPassRecorder::CopyTexture: src (alias '{}') or dst (alias '{}') is not texture", src->alias, dst->alias);
        }
        if (src->layers != dst->layers) {
            LFATAL("Cannot execute GraphicsPassRecorder::CopyTexture: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
        }
        if (src->desc.Width != dst->desc.Width || src->desc.Height != dst->desc.Height) {
            LFATAL("Cannot execute GraphicsPassRecorder::CopyTexture: src (alias '{}') or dst (alias '{}') size is not equal", src->alias, dst->alias);
        }
        UniTextureCopyRegion region {
            .src = src,
            .dst = dst,
            .src_subresource = 0,
            .dst_subresource = 0,
            .width = static_cast<uint32_t>(src->desc.Width),
            .height = src->desc.Height,
            .copy_mask = graph_.CopyMaskCurrent(src)
        };
        cmd_.CopyTexture(region);
    }

    inline void ComputePassRecorder::CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst) {
        if (src->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
            LFATAL("Cannot execute ComputePassRecorder::CopyBuffer: src (alias '{}') or dst (alias '{}') is not buffer", src->alias, dst->alias);
        }
        if (src->layers != dst->layers) {
            LFATAL("Cannot execute ComputePassRecorder::CopyBuffer: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
        }
        if (src->desc.Width != dst->desc.Width) {
            LFATAL("Cannot execute ComputePassRecorder::CopyBuffer: src (alias '{}') or dst (alias '{}') length is not equal", src->alias, dst->alias);
        }
        UniBufferCopyRegion region {
            .src = src,
            .dst = dst,
            .size = src->desc.Width,
            .copy_mask = graph_.CopyMaskCurrent(src)
        };
        cmd_.EndComputePass();
        cmd_.CopyBuffer(region);
        cmd_.BeginComputePass();
    }

    inline void ComputePassRecorder::CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst) {
        if (src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER || dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
            LFATAL("Cannot execute ComputePassRecorder::CopyTexture: src (alias '{}') or dst (alias '{}') is not texture", src->alias, dst->alias);
        }
        if (src->layers != dst->layers) {
            LFATAL("Cannot execute ComputePassRecorder::CopyTexture: src (alias '{}') or dst (alias '{}') layers count is not equal", src->alias, dst->alias);
        }
        if (src->desc.Width != dst->desc.Width || src->desc.Height != dst->desc.Height) {
            LFATAL("Cannot execute ComputePassRecorder::CopyTexture: src (alias '{}') or dst (alias '{}') size is not equal", src->alias, dst->alias);
        }
        UniTextureCopyRegion region {
            .src = src,
            .dst = dst,
            .src_subresource = 0,
            .dst_subresource = 0,
            .width = static_cast<uint32_t>(src->desc.Width),
            .height = src->desc.Height,
            .copy_mask = graph_.CopyMaskCurrent(src)
        };
        cmd_.EndComputePass();
        cmd_.CopyTexture(region);
        cmd_.BeginComputePass();
    }
}

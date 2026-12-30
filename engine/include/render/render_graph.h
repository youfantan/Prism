#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "compute_pipeline.h"
#include "descriptor.h"
#include "graphics_pipeline.h"
#include "queue.h"
#include "resource.h"
#include "../unicmd/compute_cmd_list.h"
#include "../unicmd/graphics_cmd_list.h"

namespace Prism {
    class RenderGraph;

    using GraphicsPassInstance = MoveOnlyFunction<void(UniGraphicsCommandList&)>;
    using ComputePassInstance = MoveOnlyFunction<void(UniComputeCommandList&)>;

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

        void CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst, uint32_t src_subresource = 0, uint32_t dst_subresource = 0);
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

        void CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst, uint32_t src_subresource = 0, uint32_t dst_subresource = 0);
        void CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst);
    private:
        UniComputeCommandList& cmd_;
        RenderGraph& graph_;
    };

    template<typename T>
    requires std::is_trivially_copyable_v<T>
    class StructuredConstantBufferView {
        TransientResourceHandle handle_;
        T* mapped_;
    public:
        explicit StructuredConstantBufferView(TransientResourceHandle h)
            : handle_(h), mapped_(static_cast<T*>(h->GetMapped(0))) {}

        T* operator->() { return mapped_; }
        const T* operator->() const { return mapped_; }
        T& operator*() { return *mapped_; }
        const T& operator*() const { return *mapped_; }
        TransientResourceHandle GetResource() const { return handle_; }
        uint64_t GetOffset() const { return handle_->offset; }
    };

    template<typename T>
    requires std::is_trivially_copyable_v<T>
    class StructuredUploadArrayView {
        TransientResourceHandle handle_;
        T* mapped_;
        uint32_t count_;
    public:
        StructuredUploadArrayView(TransientResourceHandle h, uint32_t count)
            : handle_(h), mapped_(static_cast<T*>(h->GetMapped(0))), count_(count) {}

        T& operator[](uint32_t index) { return mapped_[index]; }
        const T& operator[](uint32_t index) const { return mapped_[index]; }
        T* Data() { return mapped_; }
        const T* Data() const { return mapped_; }
        uint32_t Count() const { return count_; }
        T* begin() { return mapped_; }
        T* end() { return mapped_ + count_; }
        const T* begin() const { return mapped_; }
        const T* end() const { return mapped_ + count_; }
        TransientResourceHandle GetResource() const { return handle_; }
        uint64_t GetOffset() const { return handle_->offset; }
    };

    class RenderGraph {
        TLSFRAMAllocator<HeapAllocator>& tlsf_alloc_;
        BufferAllocatorAdapter<TLSFRAMAllocator<HeapAllocator>> buf_alloc_ { tlsf_alloc_ };
        RenderContext& render_ctx_;
        PersistResourceManager& persist_mgr_;
        ResidentResourceManager& resident_mgr_;
        GraphicsEngine& graphics_engine_;
        RTVHeap& rtv_heap_;
        DSVHeap& dsv_heap_;
        BindlessHeap& bindless_heap_;
        std::optional<VirtualResource> backbuffer_res_;

        struct FrameResource {
            TransientResourceManager transient_mgr_;
            GraphicsEngine::Handle graphics_handle_ {};
            std::deque<std::variant<GraphicsPassInstance, ComputePassInstance>> passes_ {};
            std::deque<std::variant<UniGraphicsCommandList, UniComputeCommandList>> compiled_passes_ {};
            std::optional<UniGraphicsCommandList> present_cmd_ {};
            bool completed_ { true };

            FrameResource(const BootstrapParameters& params, TopGRAMAllocator& top_gram)
                : transient_mgr_(params, top_gram) {}
            NO_COPY_MOVE(FrameResource);
        };

        std::deque<FrameResource> frame_resources_;

        FrameResource& GetCurrentFrameResource() {
            return frame_resources_[render_ctx_.GetBufferIndex()];
        }

        uint32_t CurrentLayerOf(VirtualResourceHandle h) const {
            return h->layers == 1u ? 0u : static_cast<uint32_t>(render_ctx_.GetBufferIndex());
        }

    public:
        constexpr static const char* IMPORT_BUILTIN_BACKBUFFER_ALIAS = "BackBuffer";

        RenderGraph(const BootstrapParameters& params, TLSFRAMAllocator<HeapAllocator>& allocator,
            RenderContext& rc, TopGRAMAllocator& top_gram,
            PersistResourceManager& persist_mgr, ResidentResourceManager& resident_mgr,
            GraphicsEngine& graphics_engine,
            RTVHeap& rtv_heap, DSVHeap& dsv_heap, BindlessHeap& bindless_heap)
            : tlsf_alloc_(allocator), render_ctx_(rc), persist_mgr_(persist_mgr), resident_mgr_(resident_mgr),
              graphics_engine_(graphics_engine),
              rtv_heap_(rtv_heap), dsv_heap_(dsv_heap), bindless_heap_(bindless_heap) {
            for (uint64_t i = 0; i < render_ctx_.GetBufferCount(); ++i) {
                frame_resources_.emplace_back(params, top_gram);
            }
            RefreshBackBuffer();
        }
        NO_COPY_MOVE(RenderGraph);

        void RefreshBackBuffer() {
            const auto& bbs = render_ctx_.GetBackBuffers();
            RUNTIME_ASSERT(!bbs.empty());
            backbuffer_res_.emplace(IMPORT_BUILTIN_BACKBUFFER_ALIAS, bbs.back()->GetDesc(),
                ResourceLifetimeType::PERSIST, ResourceMemoryType::HOSTED_REMOTE,
                static_cast<uint32_t>(bbs.size()), UniResourceStates::COMMON, bbs);
        }

        VirtualResourceHandle GetBackBuffer() {
            return &backbuffer_res_.value();
        }

        PersistResourceHandle CreatePersistResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc,
            uint32_t layers = 1,
            UniResourceStates initial_state = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt) {
            return persist_mgr_.CreatePersistResource(alias, desc, layers, initial_state, std::move(clear_value));
        }

        void DestroyPersistResource(PersistResourceHandle h) {
            persist_mgr_.DestroyPersistResource(h);
        }

        ResidentResourceHandle DeclareResidentResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc,
            uint32_t layers = 1,
            UniResourceStates initial_state = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt) {
            return resident_mgr_.DeclareResidentResource(alias, desc, layers, initial_state, std::move(clear_value));
        }

        TransientResourceHandle AllocateTransientRemote(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc,
            UniResourceStates initial_state = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt) {
            return GetCurrentFrameResource().transient_mgr_.CreateTransientRemoteResource(alias, desc, initial_state, std::move(clear_value));
        }

        TransientResourceHandle AllocateTransientUpload(const std::string& alias, const D3D12_RESOURCE_DESC& desc) {
            return GetCurrentFrameResource().transient_mgr_.CreateTransientUploadResource(alias, desc);
        }

        TransientResourceHandle AllocateTransientReadback(const std::string& alias, const D3D12_RESOURCE_DESC& desc) {
            return GetCurrentFrameResource().transient_mgr_.CreateTransientReadbackResource(alias, desc);
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        StructuredConstantBufferView<T> AllocateConstantBuffer(const std::string& alias = "FrameCB") {
            auto h = GetCurrentFrameResource().transient_mgr_.CreateTransientUploadResource(alias, ResourceDescHelper::Buffer(sizeof(T)));
            return StructuredConstantBufferView<T>(h);
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        StructuredUploadArrayView<T> AllocateConstantBufferArray(uint32_t count, const std::string& alias = "FrameUploadArray") {
            auto h = GetCurrentFrameResource().transient_mgr_.CreateTransientUploadResource(alias, ResourceDescHelper::Buffer(sizeof(T) * count));
            return StructuredUploadArrayView<T>(h, count);
        }

        RTVHeap::Handle BindTransientRTV(TransientResourceHandle res, const RTVHeap::DescType* desc = nullptr) {
            return rtv_heap_.BindTransientResource(res, desc);
        }

        template<std::invocable<RTVHeap::DescType&> Fn>
        RTVHeap::Handle BindTransientRTV(TransientResourceHandle res, Fn&& pred) {
            return rtv_heap_.BindTransientResource(res, std::forward<Fn>(pred));
        }

        DSVHeap::Handle BindTransientDSV(TransientResourceHandle res, const DSVHeap::DescType* desc = nullptr) {
            return dsv_heap_.BindTransientResource(res, desc);
        }

        template<std::invocable<DSVHeap::DescType&> Fn>
        DSVHeap::Handle BindTransientDSV(TransientResourceHandle res, Fn&& pred) {
            return dsv_heap_.BindTransientResource(res, std::forward<Fn>(pred));
        }

        BindlessHeap::Handle BindTransientSRV(TransientResourceHandle res, const BindlessHeap::SRVDescType* desc = nullptr) {
            return bindless_heap_.BindTransientShaderResource(res, desc);
        }

        template<std::invocable<BindlessHeap::SRVDescType&> Fn>
        BindlessHeap::Handle BindTransientSRV(TransientResourceHandle res, Fn&& pred) {
            return bindless_heap_.BindTransientShaderResource(res, std::forward<Fn>(pred));
        }

        BindlessHeap::Handle BindTransientUAV(TransientResourceHandle res, const BindlessHeap::UAVDescType* desc = nullptr) {
            return bindless_heap_.BindTransientUnorderedAccess(res, desc);
        }

        template<std::invocable<BindlessHeap::UAVDescType&> Fn>
        BindlessHeap::Handle BindTransientUAV(TransientResourceHandle res, Fn&& pred) {
            return bindless_heap_.BindTransientUnorderedAccess(res, std::forward<Fn>(pred));
        }

        template<typename TargetDependencies>
        requires (!std::is_reference_v<TargetDependencies>)
        void AddGraphicsPass(TargetDependencies&& target, MoveOnlyFunction<void(GraphicsPassRecorder<std::type_identity_t<TargetDependencies>>&)>&& pred) {
            GetCurrentFrameResource().passes_.emplace_back(GraphicsPassInstance(
                [target = std::move(target), pred = std::move(pred), this](UniGraphicsCommandList& cmd) {
                    TargetDependencies::BindGraphicsCommands(cmd, target);
                    GraphicsPassRecorder<TargetDependencies> recorder(cmd, *this);
                    pred(recorder);
                    cmd.EndRenderPass();
                }
            ));
        }

        void AddComputePass(MoveOnlyFunction<void(ComputePassRecorder&)>&& pred) {
            GetCurrentFrameResource().passes_.emplace_back(ComputePassInstance(
                [pred = std::move(pred), this](UniComputeCommandList& cmd) {
                    cmd.BeginComputePass();
                    ComputePassRecorder recorder(cmd, *this);
                    pred(recorder);
                    cmd.EndComputePass();
                }
            ));
        }

        void Reset() {
            CheckAndCleanFrameResource(render_ctx_.GetBufferIndex());
        }

        void Build() {
            auto& fr = GetCurrentFrameResource();
            uint64_t pass_id = 0;
            for (auto& p : fr.passes_) {
                std::visit([&]<typename InstType>(InstType& pass) {
                    if constexpr (std::is_same_v<InstType, GraphicsPassInstance>) {
                        UniGraphicsCommandList cmdlist(buf_alloc_, render_ctx_);
                        pass(cmdlist);
                        cmdlist.Close();
                        for (auto h : cmdlist.ref_handles_) {
                            if (h->lifetime_type == ResourceLifetimeType::TRANSIENT && h->mem_type == ResourceMemoryType::REMOTE) {
                                static_cast<TransientResource*>(h)->UpdatePassID(pass_id);
                            }
                        }
                        fr.compiled_passes_.emplace_back(std::move(cmdlist));
                    } else {
                        UniComputeCommandList cmdlist(buf_alloc_, render_ctx_);
                        pass(cmdlist);
                        cmdlist.Close();
                        for (auto h : cmdlist.ref_handles_) {
                            if (h->lifetime_type == ResourceLifetimeType::TRANSIENT && h->mem_type == ResourceMemoryType::REMOTE) {
                                static_cast<TransientResource*>(h)->UpdatePassID(pass_id);
                            }
                        }
                        fr.compiled_passes_.emplace_back(std::move(cmdlist));
                    }
                }, p);
                ++pass_id;
            }
            if (pass_id > 0) fr.transient_mgr_.Build(pass_id - 1);
        }

        void Execute() {
            const uint64_t frame_idx = render_ctx_.GetBufferIndex();
            auto& fr = frame_resources_[frame_idx];
            const uint64_t pass_count = fr.compiled_passes_.size();

            for (uint64_t pid = 0; pid < pass_count; ++pid) {
                for (auto h : fr.transient_mgr_.GetPassInstancingResources(pid)) {
                    fr.transient_mgr_.InstancingRemoteResource(h);
                }
            }
            bindless_heap_.FlushTransient(frame_idx);

            std::deque<GraphicsEngine::TranspilerVariant> transpilers;
            for (uint64_t pid = 0; pid < pass_count; ++pid) {
                std::visit([&]<typename CmdType>(CmdType& cmdlist) {
                    if constexpr (std::is_same_v<CmdType, UniGraphicsCommandList>) {
                        auto& t = std::get<UniGraphicsCommandTranspilerD3D12>(transpilers.emplace_back(std::in_place_type<UniGraphicsCommandTranspilerD3D12>, cmdlist, render_ctx_));
                        for (const auto& b : fr.transient_mgr_.GetPassAliasingBarriers(pid)) t.InjectBarrier(0, b);
                    } else {
                        auto& t = std::get<UniComputeCommandTranspilerD3D12>(transpilers.emplace_back(std::in_place_type<UniComputeCommandTranspilerD3D12>, cmdlist, render_ctx_));
                        for (const auto& b : fr.transient_mgr_.GetPassAliasingBarriers(pid)) t.InjectBarrier(0, b);
                    }
                }, fr.compiled_passes_[pid]);
            }

            auto* bb = GetBackBuffer();
            auto& bb_state = bb->GetTrackStates(static_cast<uint32_t>(frame_idx));
            if (bb_state != UniResourceStates::COMMON && bb_state != UniResourceStates::PRESENT) {
                fr.present_cmd_.emplace(buf_alloc_, render_ctx_);
                fr.present_cmd_->ResourceBarrier({{ bb_state, UniResourceStates::PRESENT, bb }});
                fr.present_cmd_->Close();
                bb_state = UniResourceStates::COMMON;
                transpilers.emplace_back(std::in_place_type<UniGraphicsCommandTranspilerD3D12>, *fr.present_cmd_, render_ctx_);
            }

            fr.graphics_handle_ = graphics_engine_.CommitBatch(transpilers);
            render_ctx_.Present();
            fr.completed_ = false;
        }

        void WaitLastFrame() const {
            const auto curr = render_ctx_.GetBufferIndex();
            const auto last = curr == 0 ? render_ctx_.GetBufferCount() - 1 : curr - 1;
            graphics_engine_.Sync(frame_resources_[last].graphics_handle_);
        }

        void CheckAndCleanFrameResource(uint64_t i) {
            auto& fr = frame_resources_[i];
            if (fr.completed_) return;
            graphics_engine_.Sync(fr.graphics_handle_);
            rtv_heap_.ResetTransient(i);
            dsv_heap_.ResetTransient(i);
            bindless_heap_.ResetTransient(i);
            fr.transient_mgr_.Reset();
            fr.passes_.clear();
            fr.compiled_passes_.clear();
            fr.present_cmd_.reset();
            fr.completed_ = true;
        }

        ~RenderGraph() {
            for (uint64_t i = 0; i < render_ctx_.GetBufferCount(); ++i) {
                CheckAndCleanFrameResource(i);
            }
        }

        template<typename> friend struct GraphicsPassRecorder;
        friend struct ComputePassRecorder;
    };

    template<typename TargetDependencies>
    void GraphicsPassRecorder<TargetDependencies>::CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst) {
        RUNTIME_ASSERT(src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER && dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER);
        RUNTIME_ASSERT(src->desc.Width == dst->desc.Width);
        cmd_.CopyBuffer(UniBufferCopyRegion {
            .src = src,
            .dst = dst,
            .size = src->desc.Width,
            .src_layer = graph_.CurrentLayerOf(src),
            .dst_layer = graph_.CurrentLayerOf(dst)
        });
    }

    template<typename TargetDependencies>
    void GraphicsPassRecorder<TargetDependencies>::CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst, uint32_t src_subresource, uint32_t dst_subresource) {
        RUNTIME_ASSERT(src->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER && dst->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER);
        cmd_.CopyTexture(UniTextureCopyRegion {
            .src = src,
            .dst = dst,
            .src_subresource = src_subresource,
            .dst_subresource = dst_subresource,
            .src_layer = graph_.CurrentLayerOf(src),
            .dst_layer = graph_.CurrentLayerOf(dst)
        });
    }

    inline void ComputePassRecorder::CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst) {
        RUNTIME_ASSERT(src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER && dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER);
        RUNTIME_ASSERT(src->desc.Width == dst->desc.Width);
        cmd_.EndComputePass();
        cmd_.CopyBuffer(UniBufferCopyRegion {
            .src = src,
            .dst = dst,
            .size = src->desc.Width,
            .src_layer = graph_.CurrentLayerOf(src),
            .dst_layer = graph_.CurrentLayerOf(dst)
        });
        cmd_.BeginComputePass();
    }

    inline void ComputePassRecorder::CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst, uint32_t src_subresource, uint32_t dst_subresource) {
        RUNTIME_ASSERT(src->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER && dst->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER);
        cmd_.EndComputePass();
        cmd_.CopyTexture(UniTextureCopyRegion {
            .src = src,
            .dst = dst,
            .src_subresource = src_subresource,
            .dst_subresource = dst_subresource,
            .src_layer = graph_.CurrentLayerOf(src),
            .dst_layer = graph_.CurrentLayerOf(dst)
        });
        cmd_.BeginComputePass();
    }
}

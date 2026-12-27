#pragma once

#include <deque>
#include <mutex>
#include <vector>

#include "sync.h"
#include "../base.h"
#include "../unicmd/compute_cmd_transpiler_d3d12.h"
#include "../unicmd/copy_cmd_transpiler_d3d12.h"
#include "../unicmd/graphics_cmd_transpiler_d3d12.h"
#include "../unicmd/unicmds.h"
#include "../unicmd/unicmd_types_transpiler_d3d12.h"

namespace Prism
{

    template<typename UniCommandListType>
    requires (std::is_same_v<UniCommandListType, UniGraphicsCommandList> ||
        std::is_same_v<UniCommandListType, UniCopyCommandList> ||
        std::is_same_v<UniCommandListType, UniComputeCommandList>)
    class CommandQueue {
        using CommandListTrait = UniCommandListTrait<UniCommandListType>;
        DXDevice& device_;
        FenceSet& fences_;
        RenderContext* rctx_ { nullptr };
        struct Recorder {
            ComPtr<ID3D12GraphicsCommandList> list;
            ComPtr<ID3D12CommandAllocator> alloc;
            uint64_t fence_value {};
        };
        std::vector<Recorder> recorders_;
        ComPtr<ID3D12CommandQueue> queue_;
        std::mutex mtx_;

        uint64_t last_sync_ {};
        Recorder* AcquireRecorderUnlocked(Fence& qfence) {
            if (recorders_.empty()) LFATAL("CommandQueue has no recorders");
            Recorder* oldest = &recorders_[0];
            for (auto& recorder : recorders_) {
                if (qfence.IsCompleted(recorder.fence_value)) return &recorder;
                if (recorder.fence_value < oldest->fence_value) oldest = &recorder;
            }
            if (!qfence.IsCompleted(oldest->fence_value)) {
                DXASSERT(qfence->SetEventOnCompletion(oldest->fence_value, nullptr));
            }
            return oldest;
        }
    public:
        CommandQueue(DXDevice& device, FenceSet& fences, uint64_t max_commandlist_size)
            : device_(device), fences_(fences), recorders_(max_commandlist_size) {
            const D3D12_COMMAND_QUEUE_DESC desc {
                .Type = CommandListTrait::ListType,
                .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
                .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
                .NodeMask = 0
            };
            DXASSERT(device_->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue_)));
            std::wstring name;
            if constexpr (std::is_same_v<UniCommandListType, UniGraphicsCommandList>) {
                name = L"Graphics Queue";
            } else if constexpr (std::is_same_v<UniCommandListType, UniCopyCommandList>) {
                name = L"Copy Queue";
            } else if constexpr (std::is_same_v<UniCommandListType, UniComputeCommandList>) {
                name = L"Compute Queue";
            }
            DXASSERT(queue_->SetName(name.c_str()));
            for (auto& recorder : recorders_) {
                DXASSERT(device_->CreateCommandAllocator(CommandListTrait::ListType, IID_PPV_ARGS(&recorder.alloc)));
                DXASSERT(device_->CreateCommandList(0, CommandListTrait::ListType, recorder.alloc.Get(), nullptr, IID_PPV_ARGS(&recorder.list)));
                DXASSERT(recorder.list->Close());
                recorder.fence_value = 0;
            }
        }

        void BindContext(RenderContext& rctx) {
            rctx_ = &rctx;
        }

        DXDevice& GetDevice() const {
            return device_;
        }

        UniCommandListType CreateCommandList(BufferAllocator& cmd_alloc) {
            if (rctx_ == nullptr) LFATAL("CommandQueue::CreateCommandList requires RenderContext to be bound via BindContext");
            return UniCommandListType(cmd_alloc, *rctx_);
        }

        Fence& GetQueueFence() {
            if constexpr (std::is_same_v<UniCommandListType, UniGraphicsCommandList>) return fences_.GetRenderFence();
            if constexpr (std::is_same_v<UniCommandListType, UniCopyCommandList>) return fences_.GetCopyFence();
            if constexpr (std::is_same_v<UniCommandListType, UniComputeCommandList>) return fences_.GetComputeFence();
        }

        template<typename Transpiler>
        Synchronizer Commit(Transpiler* transpiler) {
            std::lock_guard lock(mtx_);
            auto& qfence = GetQueueFence();
            uint64_t fv = qfence.AssignAndIncrease();
            Recorder* select = AcquireRecorderUnlocked(qfence);
            DXASSERT(select->alloc->Reset());
            DXASSERT(select->list->Reset(select->alloc.Get(), nullptr));
            uint64_t graphics_fv {}, copy_fv {}, compute_fv {};
            auto [gfv, cpfv, cmfv] = transpiler->template SynchronizeResources<UniCommandListType>(fv);
            if (gfv > graphics_fv) graphics_fv = gfv;
            if (cpfv > copy_fv) copy_fv = cpfv;
            if (cmfv > compute_fv) compute_fv = cmfv;
            if constexpr (!std::is_same_v<UniCommandListType, UniGraphicsCommandList>) {
                if (graphics_fv > 0) DXASSERT(queue_->Wait(fences_.GetRenderFence(), graphics_fv));
            }
            if constexpr (!std::is_same_v<UniCommandListType, UniCopyCommandList>) {
                if (copy_fv > 0) DXASSERT(queue_->Wait(fences_.GetCopyFence(), copy_fv));
            }
            if constexpr (!std::is_same_v<UniCommandListType, UniComputeCommandList>) {
                if (compute_fv > 0) DXASSERT(queue_->Wait(fences_.GetComputeFence(), compute_fv));
            }
            transpiler->Translate(select->list.Get());
            DXASSERT(select->list->Close());
            ID3D12CommandList* lists[1] = { select->list.Get() };
            queue_->ExecuteCommandLists(1, lists);
            select->fence_value = fv;
            queue_->Signal(qfence, fv);
            Synchronizer sync(qfence);
            sync.GetFenceValue() = fv;
            last_sync_ = fv;
            return sync;
        }

        Synchronizer Commit(UniCommandListType& cmdlist) {
            if (rctx_ == nullptr) LFATAL("CommandQueue::Commit requires RenderContext to be bound via BindContext");
            typename CommandListTrait::TranspilerType transpiler(cmdlist, *rctx_);
            return Commit(&transpiler);
        }

        template<typename Transpiler>
        Synchronizer BatchedCommit(std::vector<Transpiler*>& transpilers) {
            std::lock_guard lock(mtx_);
            auto& qfence = GetQueueFence();
            uint64_t fv = qfence.AssignAndIncrease();
            Recorder* select = AcquireRecorderUnlocked(qfence);
            DXASSERT(select->alloc->Reset());
            DXASSERT(select->list->Reset(select->alloc.Get(), nullptr));
            uint64_t graphics_fv {}, copy_fv {}, compute_fv {};
            for (auto& transpiler : transpilers) {
                auto [gfv, cpfv, cmfv] = transpiler->template SynchronizeResources<UniCommandListType>(fv);
                if (gfv > graphics_fv) graphics_fv = gfv;
                if (cpfv > copy_fv) copy_fv = cpfv;
                if (cmfv > compute_fv) compute_fv = cmfv;
            }
            if constexpr (!std::is_same_v<UniCommandListType, UniGraphicsCommandList>) {
                if (graphics_fv > 0) DXASSERT(queue_->Wait(fences_.GetRenderFence(), graphics_fv));
            }
            if constexpr (!std::is_same_v<UniCommandListType, UniCopyCommandList>) {
                if (copy_fv > 0) DXASSERT(queue_->Wait(fences_.GetCopyFence(), copy_fv));
            }
            if constexpr (!std::is_same_v<UniCommandListType, UniComputeCommandList>) {
                if (compute_fv > 0) DXASSERT(queue_->Wait(fences_.GetComputeFence(), compute_fv));
            }
            for (auto& transpiler : transpilers) {
                transpiler->Translate(select->list.Get());
            }
            DXASSERT(select->list->Close());
            ID3D12CommandList* lists[1] = { select->list.Get() };
            queue_->ExecuteCommandLists(1, lists);
            select->fence_value = fv;
            queue_->Signal(qfence, fv);
            Synchronizer sync(qfence);
            sync.GetFenceValue() = fv;
            last_sync_ = fv;
            return sync;
        }

        Synchronizer BatchedCommit(const std::vector<UniCommandListType*>& cmdlists) {
            if (rctx_ == nullptr) LFATAL("CommandQueue::BatchedCommit requires RenderContext to be bound via BindContext");
            std::vector<typename CommandListTrait::TranspilerType> transpilers;
            transpilers.reserve(cmdlists.size());
            for (auto* cmd : cmdlists) transpilers.emplace_back(*cmd, *rctx_);
            std::vector<typename CommandListTrait::TranspilerType*> ptrs;
            ptrs.reserve(transpilers.size());
            for (auto& t : transpilers) ptrs.push_back(&t);
            return BatchedCommit(ptrs);
        }

        Synchronizer Signal() {
            std::lock_guard lock(mtx_);
            auto& qfence = GetQueueFence();
            uint64_t fv = qfence.AssignAndIncrease();
            DXASSERT(queue_->Signal(qfence, fv));
            last_sync_ = fv;
            Synchronizer sync(qfence);
            sync.GetFenceValue() = fv;
            return sync;
        }

        void Flush() {
            Signal().CPUSync();
        }

        Synchronizer CreateSynchronizer() {
            return Synchronizer { GetQueueFence() };
        }

        ID3D12CommandQueue* operator->() const {
            return queue_.Get();
        }

        operator ID3D12CommandQueue*() const {
            return queue_.Get();
        }

        ~CommandQueue() {
            Flush();
        }
    };



}

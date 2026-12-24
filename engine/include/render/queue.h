#pragma once

#include <deque>
#include <mutex>
#include <vector>

#include "sync.h"
#include "../base.h"
#include "../unicmd/copy_cmd_transpiler_d3d12.h"
#include "../unicmd/graphics_cmd_transpiler_d3d12.h"
#include "../unicmd/unicmds.h"
#include "../unicmd/unicmd_types_transpiler_d3d12.h"

namespace Prism
{
    // template<D3D12_COMMAND_LIST_TYPE Type>
    // struct CommandRecorder {
    //     ComPtr<ID3D12CommandAllocator> allocator;
    //     ComPtr<ID3D12GraphicsCommandList> list;
    //     uint64_t fence_value;
    //     std::function<void(ID3D12GraphicsCommandList*)> rp;
    //     HANDLE sync_event;
    //
    //     /* CommandRecorder Status Semantics
    //      * RESET: CommandList is closed and idle (may still be in-flight on GPU; check fence_value before Reset).
    //      * RECORDING: Record task is bound in the recorder, waiting for or executing on an Executor thread.
    //      * READY: Record task is finished and CommandList is closed, waiting for CommandQueue::Execute().
    //      */
    //     enum class Status {
    //         RESET,
    //         RECORDING,
    //         READY,
    //     } status;
    //
    //     explicit CommandRecorder(DXDevice& device) : device_(device), fence_value(0), status(Status::RESET) {
    //         DXASSERT(device_->CreateCommandAllocator(Type, IID_PPV_ARGS(&allocator)));
    //         DXASSERT(device_->CreateCommandList(0, Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
    //         DXASSERT(list->Close());
    //         sync_event = CreateEventEx(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
    //     }
    //
    //     NO_COPY_MOVE(CommandRecorder)
    //
    //     void Reset() const {
    //         DXASSERT(allocator->Reset());
    //         DXASSERT(list->Reset(allocator.Get(), nullptr));
    //     }
    //
    //     /* This function is automatically executed by Executor */
    //     void operator()() {
    //         if (status == Status::RECORDING && rp) {
    //             rp(list.Get());
    //             DXASSERT(list->Close());
    //             rp = nullptr;
    //             status = Status::READY;
    //             SetEvent(sync_event);
    //         } else {
    //             LFATAL("cannot execute command recorder because its status is invalid");
    //         }
    //     }
    //
    //     /* This function is manually executed by Caller/CommandQueue */
    //     CPUSync Bind(std::function<void(ID3D12GraphicsCommandList*)>&& r) {
    //         ResetEvent(sync_event);
    //         rp = std::move(r);
    //         return CPUSync { sync_event };
    //     }
    //
    //     ~CommandRecorder() {
    //         if (sync_event) {
    //             CloseHandle(sync_event);
    //         }
    //     }
    // private:
    //     DXDevice& device_;
    // };
    //
    // template<D3D12_COMMAND_LIST_TYPE Type>
    // class CommandQueue {
    //     using RecoderStatus = CommandRecorder<Type>::Status;
    //     struct Executor {
    //         CommandQueue& queue;
    //         std::mutex& mtx;
    //         std::deque<CommandRecorder<Type>*>& recorder_tasks;
    //
    //         constexpr static uint64_t MaxSingleFetchTaskCount = 2;
    //
    //         explicit Executor(CommandQueue& q, std::mutex& m, std::deque<CommandRecorder<Type>*>& r) : queue(q), mtx(m), recorder_tasks(r) {
    //
    //         }
    //
    //         void Dispatch() {
    //             std::vector<CommandRecorder<Type>*> fetch_tasks;
    //             {
    //                 std::lock_guard lock(mtx);
    //                 if (!recorder_tasks.empty()) {
    //                     for (uint64_t i = 0; i < (MaxSingleFetchTaskCount < recorder_tasks.size() ? MaxSingleFetchTaskCount : recorder_tasks.size()); ++i) {
    //                         fetch_tasks.push_back(recorder_tasks.back());
    //                         fetch_tasks.pop_back();
    //                     }
    //                 }
    //             }
    //             for (auto* t : fetch_tasks) {
    //                 (*t)();
    //             }
    //         }
    //     };
    //
    //     ComPtr<ID3D12CommandQueue> queue_;
    //     uint64_t dispatchers_count_;
    //     Fence fence_;
    //     std::deque<CommandRecorder<Type>> recoders_;
    //     std::vector<CommandRecorder<Type>*> recorder_tasks_;
    //     std::vector<CommandRecorder<Type>*> pending_submit_;
    //     std::mutex mtx_;
    //     ParallelExecutor& pool_;
    //
    //     CommandRecorder<Type>& AssignRecoder() {
    //         int64_t min_i = -1;
    //         uint64_t min_fv = std::numeric_limits<uint64_t>::max();
    //         for (uint64_t i = 0; i < ctx_.GetConfig().max_command_lists_per_queue; ++i) {
    //             if (recoders_[i].status == RecoderStatus::RESET && min_fv > recoders_[i].fence_value) {
    //                 min_fv = recoders_[i].fence_value;
    //                 min_i = static_cast<int64_t>(i);
    //             }
    //         }
    //         if (min_i == -1) {
    //             LFATAL("cannot assign recorder, try to add the limit of config 'max_command_lists_per_queue'(current {})", ctx_.GetConfig().max_command_lists_per_queue);
    //         }
    //         auto& selected = recoders_[static_cast<size_t>(min_i)];
    //         if (fence_->GetCompletedValue() < min_fv) {
    //             GPUSync future(fence_, selected.fence_value);
    //             future.CPUWait();
    //         }
    //         selected.Reset();
    //         selected.status = RecoderStatus::RECORDING;
    //         return selected;
    //     }
    // public:
    //     CommandQueue(EngineContext& ctx, uint64_t threads)
    //         : ctx_(ctx), dispatchers_count_(threads), fence_(ctx),
    //     executors_(dispatchers_count_, *this, recorder_tasks_) {
    //         D3D12_COMMAND_QUEUE_DESC desc {
    //             .Type = Type,
    //             .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
    //             .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
    //             .NodeMask = 0
    //         };
    //         DXASSERT(ctx_.GetDevice()->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue_)));
    //         for (uint64_t i = 0; i < ctx_.GetConfig().max_command_lists_per_queue; ++i) {
    //             recoders_.emplace_back(ctx_);
    //         }
    //         executors_.Start();
    //     }
    //     NO_COPY_MOVE(CommandQueue);
    //
    //     template<typename Rp>
    //     requires (requires (Rp&& rp, ID3D12GraphicsCommandList* list)
    //     {
    //         { rp(list) };
    //     } && std::is_move_constructible_v<Rp> )
    //     CPUSync Record(Rp&& rp) {
    //         std::lock_guard lock(mtx_);
    //         auto& recorder = AssignRecoder();
    //         auto sync = recorder.Bind(std::forward<Rp>(rp));
    //         pending_submit_.push_back(&recorder);
    //         if (executors_.Empty()) {
    //             recorder();
    //         } else {
    //             executors_.Feed([&] {
    //                 recorder_tasks_.push_back(&recorder);
    //             });
    //         }
    //         return sync;
    //     }
    //
    //     GPUSync Execute() {
    //         std::lock_guard lock(mtx_);
    //         executors_.WaitIdle();
    //         if (pending_submit_.empty()) {
    //             return GPUSync { fence_, fence_.CurrentValue() };
    //         }
    //         uint64_t fv = fence_.AssignAndIncrease();
    //         std::vector<ID3D12CommandList*> lists;
    //         lists.reserve(pending_submit_.size());
    //         for (auto* recorder : pending_submit_) {
    //             if (recorder->status == RecoderStatus::READY) {
    //                 lists.push_back(recorder->list.Get());
    //                 recorder->fence_value = fv;
    //                 recorder->status = RecoderStatus::RESET;
    //             }
    //         }
    //         pending_submit_.clear();
    //         if (lists.empty()) {
    //             return GPUSync { fence_, fence_.CurrentValue() };
    //         }
    //         queue_->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data());
    //         DXASSERT(queue_->Signal(fence_, fv));
    //         return GPUSync { fence_, fv };
    //     }
    //
    //     ~CommandQueue() {
    //         std::lock_guard<std::mutex> lock(mtx_);
    //         executors_.StopAll();
    //         uint64_t fv = fence_.AssignAndIncrease();
    //         DXASSERT(queue_->Signal(fence_, fv));
    //         GPUSync(fence_, fv).CPUWait();
    //     }
    // };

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
            auto [gfv, cpfv, cmfv] = transpiler->SynchronizeResources(fv);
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
                auto [gfv, cpfv, cmfv] = transpiler->SynchronizeResources(fv);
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

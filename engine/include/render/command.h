#pragma once

#include <deque>
#include <functional>
#include <limits>
#include <mutex>
#include <vector>

#include "sync.h"
#include "../base.h"
#include "../parallel/threads.h"

namespace Prism
{
    template<D3D12_COMMAND_LIST_TYPE Type>
    struct CommandRecorder {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        uint64_t fence_value;
        std::function<void(ID3D12GraphicsCommandList*)> rp;
        HANDLE sync_event;

        /* CommandRecorder Status Semantics
         * RESET: CommandList is closed and idle (may still be in-flight on GPU; check fence_value before Reset).
         * RECORDING: Record task is bound in the recorder, waiting for or executing on an Executor thread.
         * READY: Record task is finished and CommandList is closed, waiting for CommandQueue::Execute().
         */
        enum class Status {
            RESET,
            RECORDING,
            READY,
        } status;

        explicit CommandRecorder(EngineContext& ctx) : ctx_(ctx), fence_value(0), status(Status::RESET) {
            DXASSERT(ctx_.GetDevice()->CreateCommandAllocator(Type, IID_PPV_ARGS(&allocator)));
            DXASSERT(ctx_.GetDevice()->CreateCommandList(0, Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
            DXASSERT(list->Close());
            sync_event = CreateEventEx(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
        }

        NO_COPY_MOVE(CommandRecorder)

        void Reset() const {
            DXASSERT(allocator->Reset());
            DXASSERT(list->Reset(allocator.Get(), nullptr));
        }

        /* This function is automatically executed by Executor */
        void operator()() {
            if (status == Status::RECORDING && rp) {
                rp(list.Get());
                DXASSERT(list->Close());
                rp = nullptr;
                status = Status::READY;
                SetEvent(sync_event);
            } else {
                LFATAL("cannot execute command recorder because its status is invalid");
            }
        }

        /* This function is manually executed by Caller/CommandQueue */
        CPUSync Bind(std::function<void(ID3D12GraphicsCommandList*)>&& r) {
            ResetEvent(sync_event);
            rp = std::move(r);
            return CPUSync { sync_event };
        }

        ~CommandRecorder() {
            if (sync_event) {
                CloseHandle(sync_event);
            }
        }
    private:
        EngineContext& ctx_;
    };

    template<D3D12_COMMAND_LIST_TYPE Type>
    class CommandQueue {
        using RecoderStatus = CommandRecorder<Type>::Status;
        struct Executor {
            CommandQueue& queue;
            std::vector<CommandRecorder<Type>*>& recorder_tasks;
            CommandRecorder<Type>* current_task { nullptr };

            explicit Executor(CommandQueue& q, std::vector<CommandRecorder<Type>*>& tasks)
                : queue(q), recorder_tasks(tasks) {}
            NO_COPY_MOVE(Executor);

            bool HasTask() const {
                return !recorder_tasks.empty();
            }

            void Fetch() {
                current_task = recorder_tasks.back();
                recorder_tasks.pop_back();
            }

            void Execute() {
                if (current_task) {
                    (*current_task)();
                    current_task = nullptr;
                }
            }
        };

        EngineContext& ctx_;
        ComPtr<ID3D12CommandQueue> queue_;
        uint64_t dispatchers_count_;
        Fence fence_;
        std::deque<CommandRecorder<Type>> recoders_;
        std::vector<CommandRecorder<Type>*> recorder_tasks_;
        std::vector<CommandRecorder<Type>*> pending_submit_;
        std::mutex mtx_;
        WorkerGroup<Executor> executors_;

        CommandRecorder<Type>& AssignRecoder() {
            int64_t min_i = -1;
            uint64_t min_fv = std::numeric_limits<uint64_t>::max();
            for (uint64_t i = 0; i < ctx_.GetConfig().max_command_lists_per_queue; ++i) {
                if (recoders_[i].status == RecoderStatus::RESET && min_fv > recoders_[i].fence_value) {
                    min_fv = recoders_[i].fence_value;
                    min_i = static_cast<int64_t>(i);
                }
            }
            if (min_i == -1) {
                LFATAL("cannot assign recorder, try to add the limit of config 'max_command_lists_per_queue'(current {})", ctx_.GetConfig().max_command_lists_per_queue);
            }
            auto& selected = recoders_[static_cast<size_t>(min_i)];
            if (fence_->GetCompletedValue() < min_fv) {
                GPUSync future(fence_, selected.fence_value);
                future.CPUWait();
            }
            selected.Reset();
            selected.status = RecoderStatus::RECORDING;
            return selected;
        }
    public:
        CommandQueue(EngineContext& ctx, uint64_t threads)
            : ctx_(ctx), dispatchers_count_(threads), fence_(ctx),
        executors_(dispatchers_count_, *this, recorder_tasks_) {
            D3D12_COMMAND_QUEUE_DESC desc {
                .Type = Type,
                .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
                .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
                .NodeMask = 0
            };
            DXASSERT(ctx_.GetDevice()->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue_)));
            for (uint64_t i = 0; i < ctx_.GetConfig().max_command_lists_per_queue; ++i) {
                recoders_.emplace_back(ctx_);
            }
            executors_.Start();
        }
        NO_COPY_MOVE(CommandQueue);

        template<typename Rp>
        requires (requires (Rp&& rp, ID3D12GraphicsCommandList* list)
        {
            { rp(list) };
        } && std::is_move_constructible_v<Rp> )
        CPUSync Record(Rp&& rp) {
            std::lock_guard lock(mtx_);
            auto& recorder = AssignRecoder();
            auto sync = recorder.Bind(std::forward<Rp>(rp));
            pending_submit_.push_back(&recorder);
            if (executors_.Empty()) {
                recorder();
            } else {
                executors_.Feed([&] {
                    recorder_tasks_.push_back(&recorder);
                });
            }
            return sync;
        }

        GPUSync Execute() {
            std::lock_guard lock(mtx_);
            executors_.WaitIdle();
            if (pending_submit_.empty()) {
                return GPUSync { fence_, fence_.CurrentValue() };
            }
            uint64_t fv = fence_.AssignAndIncrease();
            std::vector<ID3D12CommandList*> lists;
            lists.reserve(pending_submit_.size());
            for (auto* recorder : pending_submit_) {
                if (recorder->status == RecoderStatus::READY) {
                    lists.push_back(recorder->list.Get());
                    recorder->fence_value = fv;
                    recorder->status = RecoderStatus::RESET;
                }
            }
            pending_submit_.clear();
            if (lists.empty()) {
                return GPUSync { fence_, fence_.CurrentValue() };
            }
            queue_->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data());
            DXASSERT(queue_->Signal(fence_, fv));
            return GPUSync { fence_, fv };
        }

        ~CommandQueue() {
            std::lock_guard<std::mutex> lock(mtx_);
            executors_.StopAll();
            uint64_t fv = fence_.AssignAndIncrease();
            DXASSERT(queue_->Signal(fence_, fv));
            GPUSync(fence_, fv).CPUWait();
        }
    };

    struct RenderPassRecorder {
        void BindCBV() {

        }

        void BindSRV() {

        }

        void Bind
    };
}

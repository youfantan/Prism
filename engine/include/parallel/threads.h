#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "../base.h"
#include "../utils.h"
#include "../io/ram_alloc.h"

namespace Prism
{

    template<typename Dispatchable>
    concept is_dispatchable = requires(Dispatchable& worker)
    {
        requires std::is_move_constructible_v<Dispatchable>;
        worker.Dispatch();
    };

    class WorkerGroup {
        TLSFRAMAllocator<HeapAllocator>& alloc_;
        using dispatch_closure = void(*)(void* worker_ptr);
        using destroy_closure = void(*)(TLSFRAMAllocator<HeapAllocator>& alloc, void* worker_ptr);

        struct DispatchableInstance {
            dispatch_closure dispatch;
            destroy_closure destroy;
            void* worker_ptr;
            std::mutex mtx;
            std::atomic<bool> stop_flag { false };
            bool running {};
            size_t index {};

            DispatchableInstance(dispatch_closure dispatch, destroy_closure destroy, void* worker_ptr, size_t index)
                : dispatch(dispatch), destroy(destroy), worker_ptr(worker_ptr), index(index) {}
        };
        uint64_t thread_count_;
        std::vector<DispatchableInstance*> instances_;
        std::deque<DispatchableInstance*> roller_;
        std::mutex mtx_;
        std::condition_variable cv_;
        std::condition_variable done_cv_;
        std::vector<std::thread> threads_;
        bool stop_ {};

        void DestroyInstance(DispatchableInstance* inst) {
            inst->destroy(alloc_, inst->worker_ptr);
            alloc_.Deconstruct(inst);
        }

        void Remove(DispatchableInstance* inst) {
            inst->stop_flag.store(true);
            {
                std::unique_lock lock(mtx_);
                done_cv_.wait(lock, [&] { return !inst->running; });
                std::erase(roller_, inst);
                auto* back = instances_.back();
                instances_[inst->index] = back;
                back->index = inst->index;
                instances_.pop_back();
            }
            DestroyInstance(inst);
        }

    public:
        template<typename Dispatchable>
        struct DispatchableHandle {
            DispatchableHandle(const DispatchableHandle&) = delete;
            DispatchableHandle(DispatchableHandle&& other) noexcept
                : group_(std::exchange(other.group_, nullptr)),
                  inst_(std::exchange(other.inst_, nullptr)) {}
            NO_COPY_MOVE_ASSIGNOP(DispatchableHandle);

            template<typename Rp>
            requires requires(Rp&& pred, Dispatchable& self) { std::forward<Rp>(pred)(self); }
            void Access(Rp&& pred) {
                if (inst_ == nullptr) return;
                std::lock_guard lock(inst_->mtx);
                std::forward<Rp>(pred)(*static_cast<Dispatchable*>(inst_->worker_ptr));
            }

            void Cancel() {
                if (inst_ == nullptr) return;
                auto* group = std::exchange(group_, nullptr);
                auto* inst = std::exchange(inst_, nullptr);
                group->Remove(inst);
            }

            ~DispatchableHandle() { Cancel(); }
        private:
            friend class WorkerGroup;
            DispatchableHandle(WorkerGroup& group, DispatchableInstance& inst) : group_(&group), inst_(&inst) {}
            WorkerGroup* group_ {};
            DispatchableInstance* inst_ {};
        };

        explicit WorkerGroup(TLSFRAMAllocator<HeapAllocator>& alloc, uint64_t thread_count) : alloc_(alloc), thread_count_(thread_count) {}
        NO_COPY_MOVE(WorkerGroup);

        void Start() {
            if (!threads_.empty()) return;
            stop_ = false;
            for (uint64_t i = 0; i < thread_count_; ++i) {
                threads_.emplace_back([this] {
                    while (true) {
                        DispatchableInstance* task {};
                        {
                            std::unique_lock lock(mtx_);
                            cv_.wait(lock, [this] { return stop_ || !roller_.empty(); });
                            if (stop_) break;
                            task = roller_.front();
                            roller_.pop_front();
                            task->running = true;
                        }
                        {
                            std::lock_guard task_lock(task->mtx);
                            if (!task->stop_flag.load()) {
                                task->dispatch(task->worker_ptr);
                            }
                        }
                        {
                            std::lock_guard lock(mtx_);
                            task->running = false;
                            if (task->stop_flag.load()) {
                                done_cv_.notify_all();
                            } else {
                                roller_.push_back(task);
                                if (roller_.size() == 1) cv_.notify_one();
                            }
                        }
                    }
                });
            }
        }

        template<typename Dispatchable>
        requires (std::same_as<Dispatchable, std::remove_cvref_t<Dispatchable>> && is_dispatchable<Dispatchable>)
        DispatchableHandle<Dispatchable> Add(Dispatchable&& dispatchable) {
            DispatchableInstance* inst {};
            {
                std::lock_guard lock(mtx_);
                auto* ptr = alloc_.Construct<Dispatchable>(std::move(dispatchable));
                inst = alloc_.Construct<DispatchableInstance>(
                    [](void* worker_ptr) { static_cast<Dispatchable*>(worker_ptr)->Dispatch(); },
                    [](TLSFRAMAllocator<HeapAllocator>& alloc, void* worker_ptr) { alloc.Deconstruct(static_cast<Dispatchable*>(worker_ptr)); },
                    ptr,
                    instances_.size()
                );
                instances_.push_back(inst);
                roller_.push_back(inst);
            }
            cv_.notify_one();
            return DispatchableHandle<Dispatchable> { *this, *inst };
        }

        void Clean() {}

        void Stop() {
            {
                std::lock_guard lock(mtx_);
                stop_ = true;
            }
            cv_.notify_all();
            for (auto& thread : threads_) {
                if (thread.joinable()) thread.join();
            }
            threads_.clear();
        }

        ~WorkerGroup() {
            Stop();
            for (auto* inst : instances_) {
                DestroyInstance(inst);
            }
            instances_.clear();
            roller_.clear();
        }
    };
}

#pragma once

#include <condition_variable>
#include <functional>
#include <list>
#include <mutex>

#include "../base.h"
#include "../utils.h"

namespace Prism
{
    template<typename Context>
    struct Worker {
        template<typename ... Args>
        Worker(std::mutex& mtx,
               std::condition_variable& cv_task,
               std::condition_variable& cv_done,
               bool& stop_flag,
               size_t& inflight_tasks,
               Args&&... args)
            : mtx_(mtx)
            , cv_task_(cv_task)
            , cv_done_(cv_done)
            , stop_flag_(stop_flag)
            , inflight_tasks_(inflight_tasks)
            , ctx_(std::forward<Args>(args)...) {}
        NO_COPY_MOVE(Worker);

        Context& GetContext() {
            return ctx_;
        }

        void Run() {
            if (thread_handle_ != INVALID_HANDLE_VALUE && thread_handle_ != nullptr) {
                LFATAL("cannot start the worker, the thread handle is invalid");
            }
            thread_handle_ = CreateThread(nullptr, 0, [](LPVOID param) -> DWORD {
                auto* worker = static_cast<Worker*>(param);
                while (true) {
                    {
                        std::unique_lock<std::mutex> lock(worker->mtx_);
                        worker->cv_task_.wait(lock, [worker] {
                            return worker->stop_flag_ || worker->ctx_.HasTask();
                        });
                        if (worker->stop_flag_ && !worker->ctx_.HasTask()) {
                            break;
                        }
                        worker->ctx_.Fetch();
                    }
                    worker->ctx_.Execute();
                    {
                        std::lock_guard<std::mutex> lock(worker->mtx_);
                        if (--worker->inflight_tasks_ == 0) {
                            worker->cv_done_.notify_all();
                        }
                    }
                }
                return 0;
            }, this, 0, nullptr);
            if (thread_handle_ == nullptr) {
                thread_handle_ = INVALID_HANDLE_VALUE;
                LFATAL("cannot create thread");
            }
        }

        void Join() {
            if (thread_handle_ != INVALID_HANDLE_VALUE && thread_handle_ != nullptr) {
                WaitForSingleObject(thread_handle_, INFINITE);
                CloseHandle(thread_handle_);
                thread_handle_ = INVALID_HANDLE_VALUE;
            }
        }

        HANDLE GetHandle() const {
            return thread_handle_;
        }

        ~Worker() {
            Join();
        }
    private:
        std::mutex& mtx_;
        std::condition_variable& cv_task_;
        std::condition_variable& cv_done_;
        bool& stop_flag_;
        size_t& inflight_tasks_;
        Context ctx_;
        HANDLE thread_handle_ { INVALID_HANDLE_VALUE };
    };

    template<typename Context>
    class WorkerGroup {
        std::mutex mtx_;
        std::condition_variable cv_task_;
        std::condition_variable cv_done_;
        bool stop_flag_ { false };
        size_t inflight_tasks_ { 0 };
        std::list<Worker<Context>> group_;
    public:
        template<typename ...Args>
        explicit WorkerGroup(uint64_t numbers, Args&&... args) {
            for (uint64_t i = 0; i < numbers; ++i) {
                group_.emplace_back(mtx_, cv_task_, cv_done_, stop_flag_, inflight_tasks_, std::forward<Args>(args)...);
            }
        }
        NO_COPY_MOVE(WorkerGroup);

        void Start() {
            for (auto& worker : group_) {
                worker.Run();
            }
        }

        bool Empty() const {
            return group_.empty();
        }

        void Feed(const std::function<void()>& func) {
            {
                std::lock_guard lock(mtx_);
                func();
                ++inflight_tasks_;
            }
            cv_task_.notify_one();
        }

        void WaitIdle() {
            std::unique_lock lock(mtx_);
            cv_done_.wait(lock, [this] {
                return inflight_tasks_ == 0;
            });
        }

        void StopAll() {
            {
                std::lock_guard<std::mutex> lock(mtx_);
                stop_flag_ = true;
            }
            cv_task_.notify_all();
            for (auto& worker : group_) {
                worker.Join();
            }
        }

        ~WorkerGroup() {
            StopAll();
        }
    };
}

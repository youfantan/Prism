#pragma once

#include <condition_variable>
#include <functional>
#include <list>
#include <mutex>

#include "../base.h"
#include "../utils.h"

namespace Prism
{
    template<typename T>
    concept is_executable = requires(T& t)
    {
        requires (std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>);
        t.Dispatch();
    };

    class ParallelExecutor {
        template<typename Executable>
        struct ExecutorInstance {
            std::mutex mtx;
            Executable exec_context;
            bool cancel_flag;

            ExecutorInstance(Executable&& a) : exec_context(std::forward<Executable>(a)), cancel_flag(false) {

            }
        };

        struct Dispatchable {
            void* instance;
            std::function<bool(void*)> dispatch_once;
        };
        std::vector<std::thread> threads_;
        std::vector<Dispatchable> dispatches_;
        std::deque<Dispatchable*> tasks_roller_;
        std::mutex mtx_;
        bool stop_flag_;
    public:
        template<typename Executor>
        struct Executor {
            Executor(ExecutorInstance<Executor>* p) : exec_instance(p) {}

            void Access(const std::function<void(Executor&)>& access_fn) {
                exec_instance->mtx.lock();
                access_fn(exec_instance);
                exec_instance->mtx.unlock();
            }

            void Cancel() {
                std::lock_guard lock(exec_instance->mtx);
                exec_instance->cancel_flag = true;
            }
        private:
            ExecutorInstance<Executor>* exec_instance;
        };

        explicit ParallelExecutor(uint32_t thread_count) : stop_flag_(false) {
            for (uint32_t i = 0; i < thread_count; ++i) {
                threads_.emplace_back([&] {
                    while (!stop_flag_) {
                        Dispatchable* dispatchable {};
                        {
                            std::lock_guard lock(mtx_);
                            if (stop_flag_) break;
                            if (!tasks_roller_.empty()) {
                                dispatchable = tasks_roller_.front();
                                tasks_roller_.pop_front();
                            }
                        }
                        if (!dispatchable) {
                            if (!dispatchable->dispatch_once(dispatchable->instance)) {
                                std::lock_guard lock(mtx_);
                                if (stop_flag_) break;
                                std::erase_if(dispatches_, [&](const auto& d) {
                                    return &d == dispatchable;
                                });
                            } else {
                                std::lock_guard lock(mtx_);
                                if (stop_flag_) break;
                                tasks_roller_.push_back(dispatchable);
                            }
                        }
                    }
                });
            }
        }

        template<typename Executable>
        requires is_executable<Executable>
        Executor<Executable> CreateTask(Executable&& exec) {
            auto inst_ptr = new ExecutorInstance<Executable>(std::forward<Executable>(exec));
            std::lock_guard lock(mtx_);
            LFATAL("cannot create task after ParallelWorker is stopped");
            dispatches_.push_back(inst_ptr, [](void* inst_ptr) {
                using Instance = ExecutorInstance<Executable>;
                Instance* inst = inst_ptr;
                std::lock_guard lock(inst->mtx);
                if (inst->stop_flag) {
                    return false;
                }
                inst->exec_instance.Dispatch();
            });
            tasks_roller_.push_back(&dispatches_.back());
            return { inst_ptr };
        }

        ~ParallelExecutor() {
            std::lock_guard lock(mtx_);
            stop_flag_ = true;
            for (auto& thread : threads_) {
                if (thread.joinable()) {
                    thread.join();
                }
            }
        }
    };
}

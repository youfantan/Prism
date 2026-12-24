#pragma once

#include "framework.h"
#include "../base.h"
#include "../utils.h"
#include "../parallel/threads.h"

namespace Prism
{
    class Fence {
        DXDevice& device_;
        ComPtr<ID3D12Fence> fence_;
        std::atomic<uint64_t> alloc_fence_value_;
    public:
        explicit Fence(DXDevice& device) : device_(device), alloc_fence_value_(0) {
            DXASSERT(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
        }

        uint64_t AssignAndIncrease() {
            return ++alloc_fence_value_;
        }

        uint64_t CurrentValue() const {
            return alloc_fence_value_;
        }

        bool IsCompleted(uint64_t value) const {
            return fence_->GetCompletedValue() >= value;
        }

        ID3D12Fence* operator->() const {
            return fence_.Get();
        }

        operator ID3D12Fence*() const {
            return fence_.Get();
        }
    };

    struct FenceSet {
        FenceSet(DXDevice& device) : device_(device), render_fence_(device), copy_fence_(device), compute_fence_(device) {

        }

        Fence& GetRenderFence() {
            return render_fence_;
        }

        Fence& GetCopyFence() {
            return copy_fence_;
        }

        Fence& GetComputeFence() {
            return compute_fence_;
        }
    private:
        DXDevice& device_;
        Fence render_fence_;
        Fence copy_fence_;
        Fence compute_fence_;
    };

    class Synchronizer {
        Fence& fence_;
        HANDLE cpu_event_;
        uint64_t fence_value_;

    public:
        explicit Synchronizer(Fence& fence) : fence_(fence), cpu_event_(CreateEvent(nullptr, false, false, nullptr)), fence_value_(0) {}
        Synchronizer(const Synchronizer&) = delete;
        Synchronizer(Synchronizer&& other) noexcept : fence_(other.fence_), cpu_event_(other.cpu_event_), fence_value_(other.fence_value_) {
            other.cpu_event_ = nullptr;
            other.fence_value_ = 0;
        }

        Synchronizer& operator=(const Synchronizer& other) {
            if (this == &other) return *this;
            if (&fence_ != &other.fence_) LFATAL("Cannot assign a different Synchronizer with different fence");
            fence_value_ = other.fence_value_;
            return *this;
        }

        void CPUSync() const {
            if (cpu_event_ == nullptr) LFATAL("Cannot use a invalid Synchronizer");
            if (fence_->GetCompletedValue() < fence_value_) {
                ResetEvent(cpu_event_);
                DXASSERT(fence_->SetEventOnCompletion(fence_value_, cpu_event_));
                WaitForSingleObject(cpu_event_, INFINITE);
            }
        }

        uint64_t& GetFenceValue() {
            return fence_value_;
        }

        bool Completed() const {
            return fence_.IsCompleted(fence_value_);
        }

        ~Synchronizer() {
            if (cpu_event_ != nullptr) CloseHandle(cpu_event_);
        }
    };
}

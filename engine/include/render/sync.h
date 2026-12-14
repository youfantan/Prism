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
        uint64_t alloc_fence_value_;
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

    class CPUSync {
        HANDLE event_;
    public:
        CPUSync() : event_(CreateEvent(nullptr, false, false, nullptr)) {}
        CPUSync(const CPUSync& other) = delete;
        CPUSync(CPUSync&& other) noexcept : event_(other.event_) {
            other.event_ = INVALID_HANDLE_VALUE;
        }
        NO_COPY_MOVE_ASSIGNOP(CPUSync);

        HANDLE GetRawEvent() const {
            return event_;
        }

        void Sync() {
            if (event_ != INVALID_HANDLE_VALUE) {
                WaitForSingleObject(event_, INFINITE);
                event_ = INVALID_HANDLE_VALUE;
            }
        }

        ~CPUSync() {
            CloseHandle(event_);
        }
    };

    class GPUSync {
        Fence& fence_;
        uint64_t value_;
    public:
        GPUSync(Fence& fence, uint64_t value) : fence_(fence), value_(value) {}
        GPUSync(const GPUSync& other) = delete;
        NO_COPY_MOVE_ASSIGNOP(GPUSync);

        GPUSync(GPUSync&& other) noexcept : fence_(other.fence_), value_(other.value_) {
            other.value_ = 0;
        }

        uint64_t GetValue() const {
            return value_;
        }

        void CPUWait() const {
            if (fence_->GetCompletedValue() < value_) {
                DXASSERT(fence_->SetEventOnCompletion(value_, nullptr));
            }
        }

        void GPUWait(ID3D12CommandQueue* queue) {
            DXASSERT(queue->Wait(fence_, value_));
        }

        ~GPUSync() = default;
    };
}

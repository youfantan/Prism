#pragma once

#include "framework.h"
#include "../base.h"
#include "../utils.h"

namespace Prism
{
    class Fence {
        EngineContext& ctx_;
        ComPtr<ID3D12Fence> fence_;
        uint64_t alloc_fence_value_;
    public:
        explicit Fence(EngineContext& ctx) : ctx_(ctx), alloc_fence_value_(0) {
            DXASSERT(ctx.GetDevice()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
        }

        uint64_t AssignAndIncrease() {
            return ++alloc_fence_value_;
        }

        uint64_t CurrentValue() const {
            return alloc_fence_value_;
        }

        ID3D12Fence* operator->() const {
            return fence_.Get();
        }

        operator ID3D12Fence*() const {
            return fence_.Get();
        }
    };

    class CPUSync {
        HANDLE event_;
    public:
        explicit CPUSync(HANDLE event) : event_(event) {}
        CPUSync(const CPUSync& other) = delete;
        CPUSync(CPUSync&& other) noexcept : event_(other.event_) {
            other.event_ = INVALID_HANDLE_VALUE;
        }
        NO_COPY_MOVE_ASSIGNOP(CPUSync);

        void Sync() {
            if (event_ != INVALID_HANDLE_VALUE) {
                WaitForSingleObject(event_, INFINITE);
                event_ = INVALID_HANDLE_VALUE;
            }
        }

        ~CPUSync() = default;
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

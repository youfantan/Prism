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
        explicit Fence(DXDevice& device);
        uint64_t AssignAndIncrease();
        uint64_t CurrentValue() const;
        bool IsCompleted(uint64_t value) const;
        ID3D12Fence* operator->() const;
        operator ID3D12Fence*() const;
    };

    struct FenceSet {
        explicit FenceSet(DXDevice& device);
        Fence& GetRenderFence();
        Fence& GetCopyFence();
        Fence& GetComputeFence();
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
        explicit Synchronizer(Fence& fence);
        Synchronizer(const Synchronizer&) = delete;
        Synchronizer(Synchronizer&& other) noexcept;
        Synchronizer& operator=(const Synchronizer& other);
        void CPUSync() const;
        uint64_t& GetFenceValue();
        bool Completed() const;
        ~Synchronizer();
    };
}

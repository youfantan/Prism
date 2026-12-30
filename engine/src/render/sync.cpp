#include "../../include/render/sync.h"

namespace Prism
{
    Fence::Fence(DXDevice& device) : device_(device), alloc_fence_value_(0) {
        DXASSERT(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
    }

    uint64_t Fence::AssignAndIncrease() { return ++alloc_fence_value_; }
    uint64_t Fence::CurrentValue() const { return alloc_fence_value_; }
    bool Fence::IsCompleted(uint64_t value) const { return fence_->GetCompletedValue() >= value; }
    ID3D12Fence* Fence::operator->() const { return fence_.Get(); }
    Fence::operator ID3D12Fence*() const { return fence_.Get(); }

    FenceSet::FenceSet(DXDevice& device) : device_(device), render_fence_(device), copy_fence_(device), compute_fence_(device) {}
    Fence& FenceSet::GetRenderFence() { return render_fence_; }
    Fence& FenceSet::GetCopyFence() { return copy_fence_; }
    Fence& FenceSet::GetComputeFence() { return compute_fence_; }

    Synchronizer::Synchronizer(Fence& fence)
        : fence_(fence), cpu_event_(CreateEvent(nullptr, false, false, nullptr)), fence_value_(0) {}

    Synchronizer::Synchronizer(Synchronizer&& other) noexcept
        : fence_(other.fence_), cpu_event_(other.cpu_event_), fence_value_(other.fence_value_) {
        other.cpu_event_ = nullptr;
        other.fence_value_ = 0;
    }

    Synchronizer& Synchronizer::operator=(const Synchronizer& other) {
        if (this == &other) return *this;
        if (&fence_ != &other.fence_) LFATAL("Cannot assign a different Synchronizer with different fence");
        fence_value_ = other.fence_value_;
        return *this;
    }

    void Synchronizer::CPUSync() const {
        if (cpu_event_ == nullptr) LFATAL("Cannot use a invalid Synchronizer");
        if (fence_->GetCompletedValue() < fence_value_) {
            ResetEvent(cpu_event_);
            DXASSERT(fence_->SetEventOnCompletion(fence_value_, cpu_event_));
            WaitForSingleObject(cpu_event_, INFINITE);
        }
    }

    uint64_t& Synchronizer::GetFenceValue() { return fence_value_; }
    bool Synchronizer::Completed() const { return fence_.IsCompleted(fence_value_); }

    Synchronizer::~Synchronizer() {
        if (cpu_event_ != nullptr) CloseHandle(cpu_event_);
    }
}

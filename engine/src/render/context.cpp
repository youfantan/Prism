#include "../../include/render/context.h"
#include "../../include/render/resource.h"

namespace Prism
{
    FrameContext::FrameContext(DXDevice& device, uint64_t buffer_count) : device_(device) {
        Reset(buffer_count);
    }

    void FrameContext::Reset(uint64_t buffer_count) {
        RUNTIME_ASSERT(buffer_count > 0 && buffer_count <= kMaxLayers);
        buffer_count_ = buffer_count;
        buffer_index_ = 0;
    }

    void FrameContext::AdvanceFrame() {
        buffer_index_ = (buffer_index_ + 1) % buffer_count_;
        ++total_frames_;
    }

    uint64_t FrameContext::GetBufferCount() const { return buffer_count_; }
    uint64_t FrameContext::GetBufferIndex() const { return buffer_index_; }
    uint64_t FrameContext::GetTotalFrames() const { return total_frames_; }
    DXDevice& FrameContext::GetDevice() const { return device_; }

    void RenderContext::ReleaseBackBuffers() {
        for (auto* buf : buffers_) if (buf != nullptr) buf->Release();
        buffers_.clear();
    }

    RenderContext::RenderContext(FrameContext& frame_ctx, PersistResourceManager& mgr, ID3D12CommandQueue* queue_for_create, bool allow_vsync, const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn)
        : frame_ctx_(frame_ctx), queue_for_create_(queue_for_create), allow_vsync_(allow_vsync), mgr_(mgr) {
        RebuildSwapChain(desc_fill_fn);
    }

    PersistResourceHandle RenderContext::GetBackBuffer() const {
        return backbuffer_;
    }

    void RenderContext::RebuildSwapChain(const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn) {
        if (swapchain_ != nullptr && is_exclusive_fullscreen_) {
            swapchain_->SetFullscreenState(FALSE, nullptr);
            is_exclusive_fullscreen_ = false;
        }
        ReleaseBackBuffers();
        swapchain_.Reset();
        swapchain_desc_ = {};
        desc_fill_fn(swapchain_desc_);
        frame_ctx_.Reset(swapchain_desc_.BufferCount);
        auto& device = frame_ctx_.GetDevice();
        DXASSERT(device.GetFactory()->CreateSwapChain(queue_for_create_, &swapchain_desc_, &swapchain_));
        if (swapchain_desc_.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) {
            DXASSERT(device.GetFactory()->MakeWindowAssociation(swapchain_desc_.OutputWindow, DXGI_MWA_NO_ALT_ENTER));
        }
        buffers_.resize(swapchain_desc_.BufferCount);
        for (uint64_t i = 0; i < swapchain_desc_.BufferCount; ++i) {
            DXASSERT(swapchain_->GetBuffer(static_cast<UINT>(i), IID_PPV_ARGS(&buffers_[i])));
        }
        backbuffer_ = mgr_.CreateHostedResource("BackBuffer", UniResourceStates::COMMON, buffers_);
    }

    void RenderContext::SetFullscreenState(bool fullscreen) {
        if (swapchain_ == nullptr || is_exclusive_fullscreen_ == fullscreen) return;
        DXASSERT(swapchain_->SetFullscreenState(fullscreen ? TRUE : FALSE, nullptr));
        is_exclusive_fullscreen_ = fullscreen;
    }

    void RenderContext::Present() {
        const UINT sync_interval = allow_vsync_ ? 1u : 0u;
        const UINT flags = (!allow_vsync_ && !is_exclusive_fullscreen_ && (swapchain_desc_.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING))
            ? DXGI_PRESENT_ALLOW_TEARING : 0u;
        DXASSERT(swapchain_->Present(sync_interval, flags));
        frame_ctx_.AdvanceFrame();
    }

    uint64_t RenderContext::GetBufferCount() const { return frame_ctx_.GetBufferCount(); }
    uint64_t RenderContext::GetBufferIndex() const { return frame_ctx_.GetBufferIndex(); }
    uint64_t RenderContext::GetTotalFrames() const { return frame_ctx_.GetTotalFrames(); }
    DXDevice& RenderContext::GetDevice() const { return frame_ctx_.GetDevice(); }

    RenderContext::~RenderContext() {
        if (swapchain_ != nullptr && is_exclusive_fullscreen_) {
            swapchain_->SetFullscreenState(FALSE, nullptr);
            is_exclusive_fullscreen_ = false;
        }
        mgr_.DestroyPersistResource(backbuffer_);
        ReleaseBackBuffers();
    }

    bool CopyMaskX(copy_mask_t mask, uint64_t i) {
        return (mask & (1ull << i)) != 0;
    }

    uint64_t CopyMaskTotal(copy_mask_t mask) {
        return static_cast<uint64_t>(std::popcount(mask));
    }
}

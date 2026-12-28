#pragma once

#include <functional>
#include <vector>

#include "framework.h"
#include "../base.h"
#include "../types.h"

namespace Prism
{
    constexpr static uint32_t kMaxLayers = 3;

    class RenderContext {
        DXDevice& device_;
        ID3D12CommandQueue* queue_for_create_;
        DXGI_SWAP_CHAIN_DESC swapchain_desc_ {};
        ComPtr<IDXGISwapChain> swapchain_;
        std::atomic<uint64_t> buffer_count_ {};
        std::atomic<uint64_t> buffer_index_ {};
        std::atomic<uint64_t> total_frames_ {};
        std::vector<ID3D12Resource*> buffers_;
        bool allow_vsync_ { false };
        bool is_exclusive_fullscreen_ { false };

        void ReleaseBackBuffers() {
            for (auto* buf : buffers_) if (buf != nullptr) buf->Release();
            buffers_.clear();
        }
    public:
        RenderContext(DXDevice& device, ID3D12CommandQueue* queue_for_create, bool allow_vsync, const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn)
            : device_(device), queue_for_create_(queue_for_create), allow_vsync_(allow_vsync) {
            RebuildSwapChain(desc_fill_fn);
        }
        NO_COPY_MOVE(RenderContext);

        const std::vector<ID3D12Resource*>& GetBackBuffers() const {
            return buffers_;
        }

        void RebuildSwapChain(const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn) {
            if (swapchain_ != nullptr && is_exclusive_fullscreen_) {
                swapchain_->SetFullscreenState(FALSE, nullptr);
                is_exclusive_fullscreen_ = false;
            }
            ReleaseBackBuffers();
            swapchain_.Reset();
            swapchain_desc_ = {};
            desc_fill_fn(swapchain_desc_);
            buffer_count_ = swapchain_desc_.BufferCount;
            buffer_index_ = 0;
            DXASSERT(device_.GetFactory()->CreateSwapChain(queue_for_create_, &swapchain_desc_, &swapchain_));
            if (swapchain_desc_.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) {
                DXASSERT(device_.GetFactory()->MakeWindowAssociation(swapchain_desc_.OutputWindow, DXGI_MWA_NO_ALT_ENTER));
            }
            buffers_.resize(buffer_count_);
            for (uint64_t i = 0; i < buffer_count_; ++i) {
                DXASSERT(swapchain_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i])));
            }
        }

        void SetFullscreenState(bool fullscreen) {
            if (swapchain_ == nullptr || is_exclusive_fullscreen_ == fullscreen) return;
            DXASSERT(swapchain_->SetFullscreenState(fullscreen ? TRUE : FALSE, nullptr));
            is_exclusive_fullscreen_ = fullscreen;
        }

        void Present() {
            const UINT sync_interval = allow_vsync_ ? 1u : 0u;
            const UINT flags = (!allow_vsync_ && !is_exclusive_fullscreen_ && (swapchain_desc_.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING))
                ? DXGI_PRESENT_ALLOW_TEARING : 0u;
            DXASSERT(swapchain_->Present(sync_interval, flags));
            buffer_index_ = (buffer_index_ + 1) % buffer_count_;
            ++total_frames_;
        }

        uint64_t GetBufferCount() const {
            return buffer_count_;
        }

        uint64_t GetBufferIndex() const {
            return buffer_index_;
        }

        uint64_t GetTotalFrames() const {
            return total_frames_;
        }

        DXDevice& GetDevice() const {
            return device_;
        }

        ~RenderContext() {
            if (swapchain_ != nullptr && is_exclusive_fullscreen_) {
                swapchain_->SetFullscreenState(FALSE, nullptr);
                is_exclusive_fullscreen_ = false;
            }
            ReleaseBackBuffers();
        }
    };

    static bool CopyMaskX(copy_mask_t mask, uint64_t i) {
        return (mask & (1ull << i)) != 0;
    }

    static uint64_t CopyMaskTotal(copy_mask_t mask) {
        return static_cast<uint64_t>(std::popcount(mask));
    }

    template<typename Rp>
    requires (requires(const Rp& rp, uint64_t i)
    {
        rp(i);
    })
    static void ApplyCopyMask(copy_mask_t mask, const Rp& pred) {
        for (uint64_t i = 0; i < 64; ++i) {
            if (CopyMaskX(mask, i)) {
                pred(i);
            }
        }
    }
}
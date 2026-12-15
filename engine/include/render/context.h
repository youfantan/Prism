#pragma once

#include <functional>
#include <vector>

#include "framework.h"
#include "../base.h"

namespace Prism
{
    class RenderContext {
        DXDevice& device_;
        ID3D12CommandQueue* queue_for_create_;
        DXGI_SWAP_CHAIN_DESC swapchain_desc_ {};
        ComPtr<IDXGISwapChain> swapchain_;
        uint64_t buffer_count_ {};
        uint64_t buffer_index_ {};
        std::vector<ID3D12Resource*> buffers_;

        void ReleaseBackBuffers() {
            for (auto* buf : buffers_) if (buf != nullptr) buf->Release();
            buffers_.clear();
        }
    public:
        RenderContext(DXDevice& device, ID3D12CommandQueue* queue_for_create, const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn) : device_(device), queue_for_create_(queue_for_create) {
            RebuildSwapChain(desc_fill_fn);
        }
        NO_COPY_MOVE(RenderContext);

        const std::vector<ID3D12Resource*>& GetBackBuffers() const {
            return buffers_;
        }

        void RebuildSwapChain(const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn) {
            ReleaseBackBuffers();
            swapchain_.Reset();
            desc_fill_fn(swapchain_desc_);
            buffer_count_ = swapchain_desc_.BufferCount;
            buffer_index_ = 0;
            DXASSERT(device_.GetFactory()->CreateSwapChain(queue_for_create_, &swapchain_desc_, &swapchain_));
            buffers_.resize(buffer_count_);
            for (uint64_t i = 0; i < buffer_count_; ++i) {
                DXASSERT(swapchain_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i])));
            }
        }

        void Present() {
            const UINT flags = (swapchain_desc_.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) ? DXGI_PRESENT_ALLOW_TEARING : 0;
            DXASSERT(swapchain_->Present(0, flags));
            buffer_index_ = (buffer_index_ + 1) % buffer_count_;
        }

        uint64_t GetBufferCount() const {
            return buffer_count_;
        }

        uint64_t GetBufferIndex() const {
            return buffer_index_;
        }

        DXDevice& GetDevice() const {
            return device_;
        }

        ~RenderContext() {
            ReleaseBackBuffers();
        }
    };
}
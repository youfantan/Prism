#pragma once

#include <atomic>
#include <bit>
#include <functional>
#include <vector>

#include "framework.h"
#include "../base.h"
#include "../types.h"

namespace Prism
{
    class FrameContext {
        DXDevice& device_;
        std::atomic<uint64_t> buffer_count_ {};
        std::atomic<uint64_t> buffer_index_ {};
        std::atomic<uint64_t> total_frames_ {};
    public:
        FrameContext(DXDevice& device, uint64_t buffer_count = 1);
        NO_COPY_MOVE(FrameContext);

        void Reset(uint64_t buffer_count);
        void AdvanceFrame();
        uint64_t GetBufferCount() const;
        uint64_t GetBufferIndex() const;
        uint64_t GetTotalFrames() const;
        DXDevice& GetDevice() const;
    };

    class RenderContext {
        PersistResourceManager& mgr_;
        FrameContext& frame_ctx_;
        ID3D12CommandQueue* queue_for_create_;
        DXGI_SWAP_CHAIN_DESC swapchain_desc_ {};
        ComPtr<IDXGISwapChain> swapchain_;
        std::vector<ID3D12Resource*> buffers_;
        bool allow_vsync_ { false };
        bool is_exclusive_fullscreen_ { false };
        PersistResourceHandle backbuffer_;

        void ReleaseBackBuffers();
    public:
        RenderContext(FrameContext& frame_ctx, PersistResourceManager& mgr, ID3D12CommandQueue* queue_for_create, bool allow_vsync, const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn);
        NO_COPY_MOVE(RenderContext);

        PersistResourceHandle GetBackBuffer() const;
        void RebuildSwapChain(const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn);
        void SetFullscreenState(bool fullscreen);
        void Present();

        uint64_t GetBufferCount() const;
        uint64_t GetBufferIndex() const;
        uint64_t GetTotalFrames() const;
        DXDevice& GetDevice() const;
        ~RenderContext();
    };

    bool CopyMaskX(copy_mask_t mask, uint64_t i);
    uint64_t CopyMaskTotal(copy_mask_t mask);

    template<typename Rp>
    requires (requires(const Rp& rp, uint64_t i) { rp(i); })
    inline void ApplyCopyMask(copy_mask_t mask, const Rp& pred) {
        for (uint64_t i = 0; i < 64; ++i) {
            if (CopyMaskX(mask, i)) pred(i);
        }
    }
}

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

        void ReleaseBackBuffers();
    public:
        RenderContext(DXDevice& device, ID3D12CommandQueue* queue_for_create, bool allow_vsync, const std::function<void(DXGI_SWAP_CHAIN_DESC&)>& desc_fill_fn);
        NO_COPY_MOVE(RenderContext);

        const std::vector<ID3D12Resource*>& GetBackBuffers() const;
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
    requires (requires(const Rp& rp, uint64_t i)
    {
        rp(i);
    })
    inline void ApplyCopyMask(copy_mask_t mask, const Rp& pred) {
        for (uint64_t i = 0; i < 64; ++i) {
            if (CopyMaskX(mask, i)) pred(i);
        }
    }
}

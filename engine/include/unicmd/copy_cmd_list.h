#pragma once

#include "unicmds.h"

namespace Prism {
    struct UniCopyCommandList : UniCommandList {
        UniCopyCommandList(ByteBuffer::Allocator& allocator, std::map<VirtualResourceHandle, UniResourceStates>& begin) : UniCommandList(allocator, begin) {}
        UniCopyCommandList(const UniCopyCommandList&) = delete;
        UniCopyCommandList(UniCopyCommandList&& other) noexcept
            : UniCommandList(std::move(other)),
              ref_layer_masks_(std::move(other.ref_layer_masks_)) {}
        NO_COPY_MOVE_ASSIGNOP(UniCopyCommandList);

        void CopyBuffer(const UniBufferCopyRegion& region);
        void CopyTexture(const UniTextureCopyRegion& region);
        void Close();
    private:
        constexpr static uint64_t COPY_MASK_CURRENT_BIT = 1ull << 63;
        std::map<VirtualResourceHandle, uint64_t> ref_layer_masks_;

        template<typename, fixed_string_view> friend class UniCommandTranspiler;
        friend UniCopyCommandTranspilerD3D12;
        friend class RenderGraph;
    };
}
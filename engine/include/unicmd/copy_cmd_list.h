#pragma once

#include "unicmds.h"

namespace Prism {
    struct UniCopyCommandList : UniCommandList {
        UniCopyCommandList(ByteBuffer::Allocator& allocator) : UniCommandList(allocator) {}

        void CopyBuffer(const UniBufferCopyRegion& region);
        void CopyTexture(const UniTextureCopyRegion& region);
        void Close();
    private:


        template<typename, fixed_string_view> friend class UniCommandTranspiler;
        friend UniCopyCommandTranspilerD3D12;
        friend class RenderGraph;
    };
}
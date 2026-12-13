#pragma once

#include "../base.h"

namespace Prism
{
    class RenderContext {
        uint64_t buffer_count_;
        uint64_t buffer_index_;

    public:
        RenderContext() {

        }

        uint64_t GetBufferCount() const {
            return buffer_count_;
        }

        uint64_t GetBufferIndex() const {
            return buffer_index_;
        }
    };
}
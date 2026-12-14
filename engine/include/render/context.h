#pragma once

#include "framework.h"
#include "../base.h"

namespace Prism
{
    class RenderContext {
        DXDevice& device_;

        uint64_t buffer_count_;
        uint64_t buffer_index_;

    public:
        RenderContext(DXDevice& device) : device_(device) {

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
    };
}
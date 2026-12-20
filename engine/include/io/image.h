#pragma once

#include <cstdint>
#include "../types.h"
#include "buffer.h"

namespace Prism {
    enum class ColorSpace : uint8_t {
        REC709,
        DISPLAY_P3,
        BT2020,
    };

    enum class GammaCurve : uint8_t {
        LINEAR,
        sRGB,
        PQ,
    };

    struct RawPixels {
        uint32_t width {};
        uint32_t height {};
        uint8_t channels {};
        uint8_t bit_depth {};
        ColorSpace color_space { ColorSpace::REC709 };
        GammaCurve gamma_curve { GammaCurve::sRGB };
        ByteBuffer pixels;
    };

    struct EncodedPixels {
        UniDataFormat format { UniDataFormat::BC7_UNORM_SRGB };
        ColorSpace color_space { ColorSpace::REC709 };
        GammaCurve gamma_curve { GammaCurve::sRGB };
        uint32_t width {};
        uint32_t height {};
        uint32_t mip_count { 1 };
        ByteBuffer pixels;
    };

    RawPixels DecompressJPG(TLSFAllocator<HeapAllocator>& allocator, ByteBuffer&& jpg, bool colored);
    RawPixels DecompressPNG(TLSFAllocator<HeapAllocator>& allocator, ByteBuffer&& png_buf, bool colored);
    EncodedPixels EncodeBC4(TLSFAllocator<HeapAllocator>& allocator, RawPixels&& raw);
    EncodedPixels EncodeBC5(TLSFAllocator<HeapAllocator>& allocator, RawPixels&& raw);
    EncodedPixels EncodeBC7(TLSFAllocator<HeapAllocator>& allocator, RawPixels&& raw, bool srgb);
    EncodedPixels EncodeRGBA16F(TLSFAllocator<HeapAllocator>& allocator, RawPixels&& raw);
}

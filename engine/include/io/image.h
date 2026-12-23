#pragma once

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
        FixedByteBuffer pixels;
    };

    struct EncodedPixels {
        UniDataFormat format { UniDataFormat::BC7_UNORM_SRGB };
        ColorSpace color_space { ColorSpace::REC709 };
        GammaCurve gamma_curve { GammaCurve::sRGB };
        uint16_t mip_count {};
        uint32_t width {};
        uint32_t height {};
        FixedByteBuffer pixels;
    };

    RawPixels DecompressJPG(FixedByteBuffer&& jpg, GammaCurve gamma = GammaCurve::sRGB);
    RawPixels DecompressPNG(FixedByteBuffer&& png_buf, GammaCurve gamma = GammaCurve::sRGB);
    EncodedPixels EncodeBC4(RawPixels&& raw);
    EncodedPixels EncodeBC5(RawPixels&& raw);
    EncodedPixels EncodeBC7(RawPixels&& raw);
    EncodedPixels EncodeRGBA16F(RawPixels&& raw);

}

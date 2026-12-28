#include "../../include/io/image.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>
#include <d3d11.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>
#include <DirectXTex.h>
#include <png.h>
#include <turbojpeg.h>

using namespace Prism;

    struct TjHandleGuard { void operator()(tjhandle h) const noexcept { if (h) tjDestroy(h); } };
    struct PNGPixels { const uint8_t* data; size_t size; size_t offset; };

    void ReadPngFromMemory(png_structp png, png_bytep out, png_size_t len) {
        auto* r = static_cast<PNGPixels*>(png_get_io_ptr(png));
        if (r->offset + len > r->size) png_error(png, "Unexpected EOF");
        std::memcpy(out, r->data + r->offset, len);
        r->offset += len;
    }

    float ToLinear(float v, GammaCurve curve) {
        if (curve == GammaCurve::sRGB) {
            return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
        }
        if (curve == GammaCurve::PQ) {
            constexpr float m1 = 2610.0f / 16384.0f;
            constexpr float m2 = (2523.0f / 4096.0f) * 128.0f;
            constexpr float c1 = 3424.0f / 4096.0f;
            constexpr float c2 = (2413.0f / 4096.0f) * 32.0f;
            constexpr float c3 = (2392.0f / 4096.0f) * 32.0f;
            const float p = std::pow(std::max(v, 0.0f), 1.0f / m2);
            const float num = std::max(p - c1, 0.0f);
            const float den = c2 - c3 * p;
            return std::pow(num / std::max(den, 1e-6f), 1.0f / m1);
        }
        return v;
    }

    DXGI_FORMAT GetRawDxgiFormat(const RawPixels& raw, bool srgb) {
        RUNTIME_ASSERT(raw.bit_depth == 8 || raw.bit_depth == 16);
        if (raw.channels == 1) return raw.bit_depth == 16 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
        if (raw.channels == 2) return raw.bit_depth == 16 ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM;
        RUNTIME_ASSERT(raw.channels == 4);
        if (raw.bit_depth == 16) return DXGI_FORMAT_R16G16B16A16_UNORM;
        return srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    }

    uint32_t Align4(uint32_t d) { return std::max(4u, (d + 2u) & ~3u); }

    ID3D11Device* GetBC7ComputeDevice() {
        static Microsoft::WRL::ComPtr<ID3D11Device> device = [] {
            Microsoft::WRL::ComPtr<ID3D11Device> dev;
            constexpr D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
            if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &fl, 1, D3D11_SDK_VERSION, &dev, nullptr, nullptr))) {
                LDEBUG("CompressBC: initialized D3D11 hardware device for GPU BC7 compression");
            } else {
                LWARN("CompressBC: failed to create D3D11 hardware device, falling back to CPU compression");
            }
            return dev;
        }();
        return device.Get();
    }

    EncodedPixels CompressBC(BufferAllocator& allocator, RawPixels&& raw_in,
        DXGI_FORMAT dst_fmt, UniDataFormat out_fmt, bool srgb) {
        RawPixels raw(std::move(raw_in));
        const DXGI_FORMAT src_fmt = GetRawDxgiFormat(raw, srgb);
        const size_t row_pitch = static_cast<size_t>(raw.width) * raw.channels * (raw.bit_depth / 8);
        const DirectX::Image src {
            .width = raw.width,
            .height = raw.height,
            .format = src_fmt,
            .rowPitch = row_pitch,
            .slicePitch = row_pitch * raw.height,
            .pixels = const_cast<uint8_t*>(raw.pixels.Data()),
        };
        const uint32_t target_w = Align4(raw.width);
        const uint32_t target_h = Align4(raw.height);
        const auto filter = DirectX::TEX_FILTER_DEFAULT | DirectX::TEX_FILTER_FORCE_NON_WIC |
            (srgb ? DirectX::TEX_FILTER_SRGB : DirectX::TEX_FILTER_DEFAULT);
        DirectX::ScratchImage resized;
        const DirectX::Image* base = &src;
        if (target_w != raw.width || target_h != raw.height) {
            if (FAILED(DirectX::Resize(src, target_w, target_h, filter, resized))) {
                LFATAL("CompressBC: DirectXTex resize failed ({}x{} -> {}x{})", raw.width, raw.height, target_w, target_h);
            }
            base = resized.GetImage(0, 0, 0);
        }
        DirectX::ScratchImage mip_chain;
        if (FAILED(DirectX::GenerateMipMaps(*base, filter, 0, mip_chain))) {
            LFATAL("CompressBC: DirectXTex mipmap generation failed ({}x{})", target_w, target_h);
        }
        const bool is_bc7 = dst_fmt == DXGI_FORMAT_BC7_UNORM || dst_fmt == DXGI_FORMAT_BC7_UNORM_SRGB;
        DirectX::ScratchImage compressed;
        HRESULT hr = E_FAIL;
        if (is_bc7) {
            if (ID3D11Device* gpu = GetBC7ComputeDevice()) {
                const auto gpu_flags = srgb ? DirectX::TEX_COMPRESS_SRGB : DirectX::TEX_COMPRESS_DEFAULT;
                hr = DirectX::Compress(gpu, mip_chain.GetImages(), mip_chain.GetImageCount(), mip_chain.GetMetadata(),
                    dst_fmt, gpu_flags, DirectX::TEX_ALPHA_WEIGHT_DEFAULT, compressed);
                if (FAILED(hr)) LWARN("CompressBC: GPU BC7 compression failed (hr=0x{:08X}), falling back to CPU", static_cast<uint32_t>(hr));
            }
        }
        if (FAILED(hr)) {
            const auto cpu_flags = DirectX::TEX_COMPRESS_PARALLEL | (srgb ? DirectX::TEX_COMPRESS_SRGB : DirectX::TEX_COMPRESS_DEFAULT);
            hr = DirectX::Compress(mip_chain.GetImages(), mip_chain.GetImageCount(), mip_chain.GetMetadata(),
                dst_fmt, cpu_flags, DirectX::TEX_THRESHOLD_DEFAULT, compressed);
            if (FAILED(hr)) LFATAL("CompressBC: DirectXTex compression failed (dst_fmt={})", static_cast<uint32_t>(dst_fmt));
        }
        const size_t out_size = compressed.GetPixelsSize();
        FixedByteBuffer pixels(allocator, out_size);
        std::memcpy(pixels.Data(), compressed.GetPixels(), out_size);
        return {
            .format = out_fmt,
            .color_space = raw.color_space,
            .gamma_curve = srgb ? GammaCurve::sRGB : GammaCurve::LINEAR,
            .mip_count = static_cast<uint16_t>(compressed.GetMetadata().mipLevels),
            .width = target_w,
            .height = target_h,
            .pixels = std::move(pixels),
        };
    }

namespace Prism {
    RawPixels DecompressJPG(FixedByteBuffer&& jpg_in, GammaCurve gamma) {
        FixedByteBuffer jpg(std::move(jpg_in));
        std::unique_ptr<void, TjHandleGuard> handle(tjInitDecompress());
        if (!handle) LFATAL("DecompressJPG: failed to initialize TurboJPEG decompressor");
        int width {}, height {}, sub_sample {}, tj_cs {};
        const auto jpg_size = static_cast<unsigned long>(jpg.GetReadLimit());
        if (tjDecompressHeader3(handle.get(), jpg.Data(), jpg_size, &width, &height, &sub_sample, &tj_cs) != 0) {
            LFATAL("DecompressJPG: failed to parse header: {}", tjGetErrorStr2(handle.get()));
        }
        FixedByteBuffer pixels(jpg.GetAllocator(), static_cast<uint64_t>(width) * height * 4);
        if (tjDecompress2(handle.get(), jpg.Data(), jpg_size, pixels.Data(), width, 0, height, TJPF_RGBA, TJFLAG_FASTDCT) != 0) {
            LFATAL("DecompressJPG: failed to decompress: {}", tjGetErrorStr2(handle.get()));
        }
        return {
            .width = static_cast<uint32_t>(width),
            .height = static_cast<uint32_t>(height),
            .channels = 4,
            .bit_depth = 8,
            .color_space = ColorSpace::REC709,
            .gamma_curve = gamma,
            .pixels = std::move(pixels),
        };
    }

    RawPixels DecompressPNG(FixedByteBuffer&& png_in, GammaCurve gamma) {
        FixedByteBuffer png_buf(std::move(png_in));
        if (png_buf.GetReadLimit() < 8 || png_sig_cmp(png_buf.Data(), 0, 8) != 0) {
            LFATAL("DecompressPNG: invalid PNG signature");
        }
        png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
        if (!png) LFATAL("DecompressPNG: png_create_read_struct failed");
        png_infop info = png_create_info_struct(png);
        if (!info) {
            png_destroy_read_struct(&png, nullptr, nullptr);
            LFATAL("DecompressPNG: png_create_info_struct failed");
        }
        struct Guard {
            png_structp& p; png_infop& i;
            ~Guard() { png_destroy_read_struct(&p, &i, nullptr); }
        } guard { png, info };

        std::vector<png_bytep> row_ptrs;
        std::optional<FixedByteBuffer> pixels;
        if (setjmp(png_jmpbuf(png))) LFATAL("DecompressPNG: libpng decode error");

        PNGPixels reader { png_buf.Data(), static_cast<size_t>(png_buf.GetReadLimit()), 8 };
        png_set_read_fn(png, &reader, ReadPngFromMemory);
        png_set_sig_bytes(png, 8);
        png_read_info(png, info);

        const auto width = static_cast<uint32_t>(png_get_image_width(png, info));
        const auto height = static_cast<uint32_t>(png_get_image_height(png, info));
        const png_byte color_type = png_get_color_type(png, info);
        const png_byte bit_depth = png_get_bit_depth(png, info);
        const bool has_trns = png_get_valid(png, info, PNG_INFO_tRNS) != 0;

        if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
        if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png);
        if (has_trns) png_set_tRNS_to_alpha(png);
        if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);

        const uint8_t out_bit_depth = (bit_depth == 16) ? 16 : 8;
        if (out_bit_depth == 16) png_set_swap(png);
        if (!has_trns && (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_PALETTE)) {
            png_set_filler(png, out_bit_depth == 16 ? 0xFFFF : 0xFF, PNG_FILLER_AFTER);
        }

        png_read_update_info(png, info);
        RUNTIME_ASSERT(png_get_channels(png, info) == 4);
        const uint64_t row_bytes = static_cast<uint64_t>(width) * 4 * (out_bit_depth / 8);
        pixels.emplace(png_buf.GetAllocator(), row_bytes * height);
        row_ptrs.resize(height);
        for (uint32_t y = 0; y < height; ++y) row_ptrs[y] = pixels->Data() + static_cast<uint64_t>(y) * row_bytes;

        png_read_image(png, row_ptrs.data());
        png_read_end(png, nullptr);
        return {
            .width = width,
            .height = height,
            .channels = 4,
            .bit_depth = out_bit_depth,
            .color_space = ColorSpace::REC709,
            .gamma_curve = gamma,
            .pixels = std::move(*pixels),
        };
    }

    EncodedPixels EncodeBC4(RawPixels&& raw) {
        auto& alloc = raw.pixels.GetAllocator();
        return CompressBC(alloc, std::move(raw), DXGI_FORMAT_BC4_UNORM, UniDataFormat::BC4_UNORM, false);
    }

    EncodedPixels EncodeBC5(RawPixels&& raw) {
        auto& alloc = raw.pixels.GetAllocator();
        return CompressBC(alloc, std::move(raw), DXGI_FORMAT_BC5_UNORM, UniDataFormat::BC5_UNORM, false);
    }

    EncodedPixels EncodeBC7(RawPixels&& raw) {
        const bool srgb = raw.gamma_curve == GammaCurve::sRGB;
        const DXGI_FORMAT dst_fmt = srgb ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM;
        const UniDataFormat out_fmt = srgb ? UniDataFormat::BC7_UNORM_SRGB : UniDataFormat::BC7_UNORM;
        auto& alloc = raw.pixels.GetAllocator();
        return CompressBC(alloc, std::move(raw), dst_fmt, out_fmt, srgb);
    }

    EncodedPixels EncodeRGBA16F(RawPixels&& raw_in) {
        RawPixels raw(std::move(raw_in));
        DirectX::ScratchImage base;
        if (FAILED(base.Initialize2D(DXGI_FORMAT_R16G16B16A16_FLOAT, raw.width, raw.height, 1, 1))) {
            LFATAL("EncodeRGBA16F: failed to initialize ScratchImage ({}x{})", raw.width, raw.height);
        }
        const size_t pixel_count = static_cast<size_t>(raw.width) * raw.height;
        auto* dst = reinterpret_cast<uint16_t*>(base.GetPixels());
        const bool is16 = raw.bit_depth == 16;
        const uint8_t* src8 = raw.pixels.Data();
        const auto* src16 = reinterpret_cast<const uint16_t*>(src8);
        const float inv = is16 ? (1.0f / 65535.0f) : (1.0f / 255.0f);

        for (size_t i = 0; i < pixel_count; ++i) {
            const size_t s = i * raw.channels;
            float r = (is16 ? src16[s] : src8[s]) * inv;
            float g = r, b = r, a = 1.0f;
            if (raw.channels == 2) {
                g = (is16 ? src16[s + 1] : src8[s + 1]) * inv;
                b = 0.0f;
            } else if (raw.channels == 4) {
                g = (is16 ? src16[s + 1] : src8[s + 1]) * inv;
                b = (is16 ? src16[s + 2] : src8[s + 2]) * inv;
                a = (is16 ? src16[s + 3] : src8[s + 3]) * inv;
            }
            dst[i * 4 + 0] = DirectX::PackedVector::XMConvertFloatToHalf(ToLinear(r, raw.gamma_curve));
            dst[i * 4 + 1] = DirectX::PackedVector::XMConvertFloatToHalf(ToLinear(g, raw.gamma_curve));
            dst[i * 4 + 2] = DirectX::PackedVector::XMConvertFloatToHalf(ToLinear(b, raw.gamma_curve));
            dst[i * 4 + 3] = DirectX::PackedVector::XMConvertFloatToHalf(a);
        }

        DirectX::ScratchImage mip_chain;
        const DirectX::ScratchImage* result = &base;
        if (raw.width > 1 || raw.height > 1) {
            constexpr auto filter = DirectX::TEX_FILTER_DEFAULT | DirectX::TEX_FILTER_FORCE_NON_WIC;
            if (FAILED(DirectX::GenerateMipMaps(*base.GetImage(0, 0, 0), filter, 0, mip_chain))) {
                LFATAL("EncodeRGBA16F: DirectXTex mipmap generation failed ({}x{})", raw.width, raw.height);
            }
            result = &mip_chain;
        }
        const size_t out_size = result->GetPixelsSize();
        FixedByteBuffer pixels(raw.pixels.GetAllocator(), out_size);
        std::memcpy(pixels.Data(), result->GetPixels(), out_size);
        return {
            .format = UniDataFormat::R16G16B16A16_FLOAT,
            .color_space = raw.color_space,
            .gamma_curve = GammaCurve::LINEAR,
            .mip_count = static_cast<uint16_t>(result->GetMetadata().mipLevels),
            .width = raw.width,
            .height = raw.height,
            .pixels = std::move(pixels),
        };
    }
}

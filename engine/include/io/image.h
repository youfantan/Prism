#pragma once

#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>
#include <png.h>
#include <turbojpeg.h>
#include "buffer.h"
#include "../render/resource.h"
#include "../unicmd/unicmd_types_transpiler_d3d12.h"

namespace Prism {
    struct Image {
        uint32_t width;
        uint32_t height;
        uint32_t components;
        uint32_t row_pitch;
        UniDataFormat format;

        Image(uint32_t width, uint32_t height, uint32_t components, uint32_t row_pitch, UniDataFormat format, ByteBuffer storage)
            : width(width), height(height), components(components), row_pitch(row_pitch), format(format), storage_(std::move(storage)) {}

        uint8_t* Data() noexcept { return storage_.Data(); }
        const uint8_t* Data() const noexcept { return storage_.Data(); }
        uint64_t Size() const noexcept { return storage_.GetLimit(); }
        ByteBuffer TakeBuffer() noexcept { return std::move(storage_); }
    private:
        ByteBuffer storage_;
    };

    class ImageLoader {
        DXDevice& device_;
        TLSFAllocator<HeapAllocator>& allocator_;
        tjhandle tj_compress_handle_;
        tjhandle tj_decompress_handle_;

        struct PngMemReader {
            const uint8_t* data;
            uint64_t size;
            uint64_t offset;
        };

        static void PngReadCallback(png_structp png_ptr, png_bytep out, png_size_t len) {
            auto* reader = static_cast<PngMemReader*>(png_get_io_ptr(png_ptr));
            if (reader->offset + len > reader->size) png_error(png_ptr, "unexpected EOF while reading PNG memory stream");
            std::memcpy(out, reader->data + reader->offset, len);
            reader->offset += len;
        }

        static void PngErrorCallback(png_structp, png_const_charp msg) {
            LFATAL("libpng fatal error: {}", msg ? msg : "unknown");
        }

        static void PngWarnCallback(png_structp, png_const_charp msg) {
            LWARN("libpng warning: {}", msg ? msg : "unknown");
        }

    public:
        ImageLoader(TLSFAllocator<HeapAllocator>& allocator, DXDevice& device)
            : device_(device), allocator_(allocator), tj_compress_handle_(tj3Init(TJINIT_COMPRESS)), tj_decompress_handle_(tj3Init(TJINIT_DECOMPRESS)) {}

        NO_COPY_MOVE(ImageLoader)

        ~ImageLoader() {
            tj3Destroy(tj_compress_handle_);
            tj3Destroy(tj_decompress_handle_);
        }

        Image LoadJPEGFromMemory(const uint8_t* data, uint64_t size, UniDataFormat format = UniDataFormat::R8G8B8A8_UNORM) {
            if (tj3DecompressHeader(tj_decompress_handle_, data, size) < 0)
                LFATAL("Cannot decode JPEG header from memory: {}", tj3GetErrorStr(tj_decompress_handle_));
            int width = tj3Get(tj_decompress_handle_, TJPARAM_JPEGWIDTH);
            int height = tj3Get(tj_decompress_handle_, TJPARAM_JPEGHEIGHT);
            auto texture_desc = ResourceManager::Texture2DDesc(width, height, GetUniDataFormatD3D12(format));
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
            uint64_t total {};
            device_->GetCopyableFootprints(&texture_desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
            ByteBuffer pixels(allocator_, total, total);
            if (tj3Decompress8(tj_decompress_handle_, data, size, pixels.Data(), static_cast<int>(footprint.Footprint.RowPitch), TJPF_RGBA) < 0) {
                if (tj3GetErrorCode(tj_decompress_handle_) == TJERR_FATAL)
                    LFATAL("Cannot decode JPEG pixels from memory: {}", tj3GetErrorStr(tj_decompress_handle_));
            }
            return { static_cast<uint32_t>(width), static_cast<uint32_t>(height), 4, footprint.Footprint.RowPitch, format, std::move(pixels) };
        }

        Image LoadJPEGFromDisk(const std::string& path, UniDataFormat format = UniDataFormat::R8G8B8A8_UNORM) {
            auto buffer = ReadFileIntoBuffer(allocator_, path);
            if (!buffer) LFATAL("Cannot Load JPEG from disk: required file {} not exists", path);
            return LoadJPEGFromMemory(buffer->Data(), buffer->GetLimit(), format);
        }

        Image LoadPNGFromMemory(const uint8_t* data, uint64_t size, UniDataFormat format = UniDataFormat::R8G8B8A8_UNORM) {
            if (size < 8 || png_sig_cmp(data, 0, 8) != 0) LFATAL("Cannot decode PNG from memory: invalid PNG signature");
            png_structp png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, &PngErrorCallback, &PngWarnCallback);
            if (!png_ptr) LFATAL("Cannot decode PNG from memory: png_create_read_struct failed");
            png_infop info_ptr = png_create_info_struct(png_ptr);
            if (!info_ptr) {
                png_destroy_read_struct(&png_ptr, nullptr, nullptr);
                LFATAL("Cannot decode PNG from memory: png_create_info_struct failed");
            }
            struct PngGuard {
                png_structp& p;
                png_infop& i;
                ~PngGuard() { png_destroy_read_struct(&p, &i, nullptr); }
            } guard { png_ptr, info_ptr };

            PngMemReader reader { data, size, 0 };
            png_set_read_fn(png_ptr, &reader, &PngReadCallback);
            png_read_info(png_ptr, info_ptr);

            const uint32_t width = png_get_image_width(png_ptr, info_ptr);
            const uint32_t height = png_get_image_height(png_ptr, info_ptr);
            const png_byte color_type = png_get_color_type(png_ptr, info_ptr);
            const png_byte bit_depth = png_get_bit_depth(png_ptr, info_ptr);

            if (bit_depth == 16) png_set_strip_16(png_ptr);
            if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png_ptr);
            if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png_ptr);
            if (png_get_valid(png_ptr, info_ptr, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png_ptr);
            if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_PALETTE)
                png_set_filler(png_ptr, 0xFF, PNG_FILLER_AFTER);
            if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
                png_set_gray_to_rgb(png_ptr);
            png_read_update_info(png_ptr, info_ptr);

            auto texture_desc = ResourceManager::Texture2DDesc(width, height, GetUniDataFormatD3D12(format));
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
            uint64_t total {};
            device_->GetCopyableFootprints(&texture_desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
            ByteBuffer pixels(allocator_, total, total);
            std::vector<png_bytep> rows(height);
            for (uint32_t y = 0; y < height; ++y) rows[y] = pixels.Data() + static_cast<uint64_t>(y) * footprint.Footprint.RowPitch;
            png_read_image(png_ptr, rows.data());
            png_read_end(png_ptr, nullptr);

            return { width, height, 4, footprint.Footprint.RowPitch, format, std::move(pixels) };
        }

        Image LoadPNGFromDisk(const std::string& path, UniDataFormat format = UniDataFormat::R8G8B8A8_UNORM) {
            auto buffer = ReadFileIntoBuffer(allocator_, path);
            if (!buffer) LFATAL("Cannot Load PNG from disk: required file {} not exists", path);
            return LoadPNGFromMemory(buffer->Data(), buffer->GetLimit(), format);
        }
    };
}

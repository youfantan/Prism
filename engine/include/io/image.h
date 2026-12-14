#pragma once

#include <cstdint>
#include <fstream>
#include <turbojpeg.h>
#include "../unicmd/unicmds.h"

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
    private:
        ByteBuffer storage_;
    };

    class ImageLoader {
        DXDevice& device_;
        TLSFAllocator<HeapAllocator> allocator_;
        tjhandle tj_compress_handle_;
        tjhandle tj_decompress_handle_;

    public:
        ImageLoader(const TLSFAllocatorProfile& profile, DXDevice& device)
            : device_(device), allocator_(profile), tj_compress_handle_(tj3Init(TJINIT_COMPRESS)), tj_decompress_handle_(tj3Init(TJINIT_DECOMPRESS)) {
        }

        NO_COPY_MOVE(ImageLoader)

        ~ImageLoader() {
            tj3Destroy(tj_compress_handle_);
            tj3Destroy(tj_decompress_handle_);
        }

        /* For JPEG file, it will always transform to R8G8B8A8_UINT format */
        Image LoadJPEGFromDisk(const std::string &path) {
            auto buffer = ReadFileIntoBuffer(allocator_, path);
            if (!buffer) LFATAL("Cannot Load JPEG from disk: required file {} not exists", path);
            if (tj3DecompressHeader(tj_decompress_handle_, buffer->Data(), buffer->GetLimit()) < 0)
                LFATAL("Cannot Load JPEG from disk while decompressing file {} header: {}", path, tj3GetErrorStr(tj_decompress_handle_));
            int width = tj3Get(tj_decompress_handle_, TJPARAM_JPEGWIDTH);
            int height = tj3Get(tj_decompress_handle_, TJPARAM_JPEGHEIGHT);
            auto texture_desc = ResourceManager::Texture2DDesc(width, height, GetUniDataFormatD3D12(UniDataFormat::R8G8B8A8_UINT));
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
            uint64_t total;
            device_->GetCopyableFootprints(&texture_desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
            ByteBuffer pixels(allocator_, total, total);
            if (tj3Decompress8(tj_decompress_handle_, buffer->Data(), buffer->GetLimit(), pixels.Data(), static_cast<int>(footprint.Footprint.RowPitch), TJPF_RGBA) < 0)
                if (tj3GetErrorCode(tj_decompress_handle_) == TJERR_FATAL)
                    LFATAL("Cannot Load JPEG from disk while decompressing file {}: {}", path, tj3GetErrorStr(tj_decompress_handle_));
            return { static_cast<uint32_t>(width), static_cast<uint32_t>(height), 4, footprint.Footprint.RowPitch, UniDataFormat::R8G8B8A8_UINT, std::move(pixels) };
        }
    };
}

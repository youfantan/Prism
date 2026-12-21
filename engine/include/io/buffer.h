#pragma once

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include "alloc.h"
#include "../utils.h"

namespace Prism {
    class ByteBuffer {
    public:
        using Allocator = TLSFAllocator<HeapAllocator>;
        constexpr static uint64_t SingleExpandSize = 1024;
        constexpr static bool Expandable = true;

    private:
        Allocator& allocator_;
        uint64_t capacity_;
        uint64_t limit_;
        uint8_t* data_;

        ByteBuffer(Allocator& allocator, uint8_t* data, uint64_t capacity, uint64_t limit)
            : allocator_(allocator), capacity_(capacity), limit_(limit), data_(data) {}

        constexpr static uint64_t Ceil(uint64_t size) noexcept {
            return (size + SingleExpandSize - 1) / SingleExpandSize * SingleExpandSize;
        }

    public:
        ByteBuffer(Allocator& allocator, uint64_t capacity, uint64_t limit)
            : allocator_(allocator), capacity_(Ceil(capacity)), limit_(limit),
              data_(static_cast<uint8_t*>(allocator_.Allocate(capacity_))) {}

        ByteBuffer(Allocator& allocator, uint64_t capacity)
            : ByteBuffer(allocator, capacity, capacity) {}

        ByteBuffer(const ByteBuffer& other)
            : allocator_(other.allocator_), capacity_(other.capacity_), limit_(other.limit_),
              data_(static_cast<uint8_t*>(allocator_.Allocate(other.capacity_))) {
            std::memcpy(data_, other.data_, capacity_);
        }

        ByteBuffer(ByteBuffer&& other) noexcept
            : allocator_(other.allocator_),
              capacity_(std::exchange(other.capacity_, 0)),
              limit_(std::exchange(other.limit_, 0)),
              data_(std::exchange(other.data_, nullptr)) {}

        ByteBuffer& operator=(const ByteBuffer&) = delete;
        ByteBuffer& operator=(ByteBuffer&&) = delete;

        ~ByteBuffer() {
            if (data_ != nullptr) {
                allocator_.Reclaim(data_, capacity_);
            }
        }

        ByteBuffer Clone() const {
            auto* data = static_cast<uint8_t*>(allocator_.Allocate(capacity_));
            std::memcpy(data, data_, capacity_);
            return { allocator_, data, capacity_, limit_ };
        }

        void Expand(uint64_t new_capacity) {
            if (new_capacity <= capacity_) return;
            new_capacity = Ceil(new_capacity);
            auto* nptr = static_cast<uint8_t*>(allocator_.Allocate(new_capacity));
            if (data_ != nullptr) {
                std::memcpy(nptr, data_, capacity_);
                allocator_.Reclaim(data_, capacity_);
            }
            data_ = nptr;
            capacity_ = new_capacity;
        }

        uint8_t* Data() noexcept { return data_; }
        const uint8_t* Data() const noexcept { return data_; }
        uint64_t& GetLimit() noexcept { return limit_; }
        uint64_t GetLimit() const noexcept { return limit_; }
        uint64_t GetCapacity() const noexcept { return capacity_; }
        Allocator& GetAllocator() const noexcept { return allocator_; }
    };

    template<typename T, typename Buf = ByteBuffer>
    class ByteBufferArrayView {
        Buf& buffer_;
        uint64_t offset_;
        uint64_t limit_;

    public:
        ByteBufferArrayView(Buf& ref_buffer, uint64_t offset_bytes, uint64_t limit_bytes)
            : buffer_(ref_buffer), offset_(offset_bytes), limit_(limit_bytes) {}

        ByteBufferArrayView(const ByteBufferArrayView&) = delete;
        ByteBufferArrayView(ByteBufferArrayView&& other) noexcept
            : buffer_(other.buffer_), offset_(other.offset_), limit_(other.limit_) {}
        ByteBufferArrayView& operator=(const ByteBufferArrayView&) = delete;
        ByteBufferArrayView& operator=(ByteBufferArrayView&&) = delete;
        ~ByteBufferArrayView() = default;

        Buf& GetBuffer() const noexcept { return buffer_; }
        uint64_t& GetOffset() noexcept { return offset_; }
        uint64_t& GetLimit() noexcept { return limit_; }
        uint64_t GetLength() const noexcept { return (limit_ - offset_) / sizeof(T); }

        T& operator[](uint64_t index) {
            return *reinterpret_cast<T*>(&buffer_.Data()[offset_ + index * sizeof(T)]);
        }

        const T& operator[](uint64_t index) const {
            return *reinterpret_cast<const T*>(&buffer_.Data()[offset_ + index * sizeof(T)]);
        }
    };

    template<typename Buf>
    class ByteBufferInputStreamView {
        Buf& buffer_;
        uint64_t self_limit_;
        uint64_t& limit_;
        uint64_t read_pos_;

    public:
        ByteBufferInputStreamView(Buf& buffer, uint64_t limit = std::numeric_limits<uint64_t>::max(), uint64_t read_offset = 0)
            : buffer_(buffer), self_limit_(limit),
              limit_(limit == std::numeric_limits<uint64_t>::max() ? buffer_.GetLimit() : self_limit_),
              read_pos_(read_offset) {}

        ByteBufferInputStreamView(const ByteBufferInputStreamView&) = delete;
        ByteBufferInputStreamView(ByteBufferInputStreamView&& other) noexcept
            : buffer_(other.buffer_), self_limit_(other.self_limit_),
              limit_(other.self_limit_ == std::numeric_limits<uint64_t>::max() ? buffer_.GetLimit() : self_limit_),
              read_pos_(other.read_pos_) {}
        NO_COPY_MOVE_ASSIGNOP(ByteBufferInputStreamView)
        ~ByteBufferInputStreamView() = default;

        Buf& GetBuffer() const noexcept { return buffer_; }
        uint64_t& GetLimit() noexcept { return limit_; }
        uint64_t GetLimit() const noexcept { return limit_; }

        template<typename T>
        std::unique_ptr<T> Fetch() {
            constexpr uint64_t size = sizeof(T);
            if (read_pos_ + size > limit_ || read_pos_ + size > buffer_.GetCapacity()) return nullptr;
            auto copied = std::make_unique<T>();
            std::memcpy(copied.get(), &buffer_.Data()[read_pos_], size);
            read_pos_ += size;
            return copied;
        }

        template<typename T>
        bool Fetch(T& t) {
            constexpr uint64_t size = sizeof(T);
            if (read_pos_ + size > limit_ || read_pos_ + size > buffer_.GetCapacity()) return false;
            std::memcpy(&t, &buffer_.Data()[read_pos_], size);
            read_pos_ += size;
            return true;
        }

        std::unique_ptr<uint8_t[]> Fetch(uint64_t size) {
            if (read_pos_ + size > limit_ || read_pos_ + size > buffer_.GetCapacity()) return nullptr;
            auto copied = std::make_unique<uint8_t[]>(size);
            std::memcpy(copied.get(), &buffer_.Data()[read_pos_], size);
            read_pos_ += size;
            return copied;
        }

        bool Read(void* dest, uint64_t size, uint64_t offset) const {
            if (offset + size > limit_ || offset + size > buffer_.GetCapacity()) return false;
            std::memcpy(dest, &buffer_.Data()[offset], size);
            return true;
        }

        uint8_t& operator[](uint64_t i) {
            return buffer_.Data()[i];
        }

        const uint8_t& operator[](uint64_t i) const {
            return buffer_.Data()[i];
        }

        uint8_t& AtRead() const noexcept { return buffer_.Data()[read_pos_]; }
        uint64_t& ReadPosition() noexcept { return read_pos_; }
    };

    template<typename Buf>
    class ByteBufferStreamView {
        Buf& buffer_;
        uint64_t read_pos_;
        uint64_t write_pos_;

    public:
        ByteBufferStreamView(Buf& buf, uint64_t read_offset = 0, uint64_t write_offset = 0)
            : buffer_(buf), read_pos_(read_offset), write_pos_(write_offset) {}

        ByteBufferStreamView(const ByteBufferStreamView&) = delete;
        ByteBufferStreamView(ByteBufferStreamView&& other) noexcept
            : buffer_(other.buffer_), read_pos_(other.read_pos_), write_pos_(other.write_pos_) {}
        ByteBufferStreamView& operator=(const ByteBufferStreamView&) = delete;
        ByteBufferStreamView& operator=(ByteBufferStreamView&&) = delete;
        ~ByteBufferStreamView() = default;

        Buf& GetBuffer() const noexcept { return buffer_; }

        template<typename T>
        bool Append(const T& t) {
            constexpr uint64_t size = sizeof(T);
            if (write_pos_ + size > buffer_.GetLimit()) return false;
            if (write_pos_ + size > buffer_.GetCapacity()) {
                if constexpr (Buf::Expandable) buffer_.Expand(write_pos_ + size);
                else return false;
            }
            std::memcpy(&buffer_.Data()[write_pos_], &t, size);
            write_pos_ += size;
            return true;
        }

        bool Append(const void* data, uint64_t size) {
            if (write_pos_ + size > buffer_.GetLimit()) return false;
            if (write_pos_ + size > buffer_.GetCapacity()) {
                if constexpr (Buf::Expandable) buffer_.Expand(write_pos_ + size);
                else return false;
            }
            std::memcpy(&buffer_.Data()[write_pos_], data, size);
            write_pos_ += size;
            return true;
        }

        template<typename T>
        std::unique_ptr<T> Fetch() {
            constexpr uint64_t size = sizeof(T);
            if (read_pos_ + size > buffer_.GetLimit() || read_pos_ + size > write_pos_) return nullptr;
            auto copied = std::make_unique<T>();
            std::memcpy(copied.get(), &buffer_.Data()[read_pos_], size);
            read_pos_ += size;
            return copied;
        }

        template<typename T>
        bool Fetch(T& t) {
            constexpr uint64_t size = sizeof(T);
            if (read_pos_ + size > buffer_.GetLimit() || read_pos_ + size > write_pos_) return false;
            std::memcpy(&t, &buffer_.Data()[read_pos_], size);
            read_pos_ += size;
            return true;
        }

        std::unique_ptr<uint8_t[]> Fetch(uint64_t size) {
            if (read_pos_ + size > buffer_.GetLimit() || read_pos_ + size > write_pos_) return nullptr;
            auto copied = std::make_unique<uint8_t[]>(size);
            std::memcpy(copied.get(), &buffer_.Data()[read_pos_], size);
            read_pos_ += size;
            return copied;
        }

        bool Write(const void* data, uint64_t size, uint64_t offset) const {
            if (offset + size > buffer_.GetLimit()) return false;
            if (offset + size > buffer_.GetCapacity()) {
                if constexpr (Buf::Expandable) buffer_.Expand(offset + size);
                else return false;
            }
            std::memcpy(&buffer_.Data()[offset], data, size);
            return true;
        }

        bool Read(void* dest, uint64_t size, uint64_t offset) const {
            if (offset + size > buffer_.GetLimit() || offset + size > buffer_.GetCapacity()) return false;
            std::memcpy(dest, &buffer_.Data()[offset], size);
            return true;
        }

        uint8_t& AtWrite() const noexcept { return buffer_.Data()[write_pos_]; }
        uint8_t& AtRead() const noexcept { return buffer_.Data()[read_pos_]; }
        uint64_t& WritePosition() noexcept { return write_pos_; }
        uint64_t& ReadPosition() noexcept { return read_pos_; }

        bool Reserve(uint64_t nbytes) {
            if (write_pos_ + nbytes > buffer_.GetLimit()) return false;
            if (write_pos_ + nbytes > buffer_.GetCapacity()) {
                if constexpr (Buf::Expandable) buffer_.Expand(write_pos_ + nbytes);
                else return false;
            }
            return true;
        }
    };

    static uint64_t ReadFileLength(std::ifstream& fin) {
        uint64_t now = fin.tellg();
        fin.seekg(0, std::ios::end);
        uint64_t len = fin.tellg();
        fin.seekg(now, std::ios::beg);
        return len;
    }

    template<typename Allocator>
    static std::optional<Prism::ByteBuffer> ReadFileIntoBuffer(Allocator& alloc, const std::string& path) {
        std::ifstream in(path, std::ios::in | std::ios::binary);
        if (!in) return std::nullopt;
        auto len = ReadFileLength(in);
        Prism::ByteBuffer buffer(alloc, len, len);
        in.read(reinterpret_cast<char*>(buffer.Data()), static_cast<std::streamsize>(len));
        return buffer;
    }

    static bool WriteBufferIntoFile(const ByteBuffer& buffer, const std::string& path) {
        std::ofstream out(path, std::ios::out | std::ios::binary);
        if (!out) return false;
        out.write(reinterpret_cast<const char *>(buffer.Data()), static_cast<long long>(buffer.GetLimit()));
        return true;
    }
}

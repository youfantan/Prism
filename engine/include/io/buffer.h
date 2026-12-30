#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <mutex>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include "ram_alloc.h"
#include "../utils.h"

namespace Prism {
    class BufferAllocator {
    public:
        virtual void* Allocate(uint64_t size) = 0;
        virtual void Reclaim(void* ptr, uint64_t size) = 0;
        virtual ~BufferAllocator() = default;
    };

    template<typename Alloc>
    class BufferAllocatorAdapter final : public BufferAllocator {
        Alloc& alloc_;
    public:
        explicit BufferAllocatorAdapter(Alloc& alloc) noexcept : alloc_(alloc) {}
        void* Allocate(uint64_t size) override { return alloc_.Allocate(size); }
        void Reclaim(void* ptr, uint64_t size) override { alloc_.Reclaim(ptr, size); }
    };

    template<typename Alloc>
    class LockedBufferAllocatorAdapter final : public BufferAllocator {
        Alloc& alloc_;
        std::mutex mtx_;
    public:
        explicit LockedBufferAllocatorAdapter(Alloc& alloc) noexcept : alloc_(alloc) {}
        void* Allocate(uint64_t size) override { std::lock_guard lock(mtx_); return alloc_.Allocate(size); }
        void Reclaim(void* ptr, uint64_t size) override { if (ptr == nullptr) return; std::lock_guard lock(mtx_); alloc_.Reclaim(ptr, size); }
    };

    class FlexibleByteBuffer;
    class ByteBufferOutputStream;

    class FixedByteBuffer {
        friend class FlexibleByteBuffer;
        friend class ByteBufferOutputStream;

        BufferAllocator& allocator_;
        uint8_t* ptr_ {};
        uint64_t read_limit_ {};
        uint64_t write_limit_ {};
        uint64_t capacity_ {};

        FixedByteBuffer(BufferAllocator& allocator, uint8_t* ptr, uint64_t capacity, uint64_t read_limit, uint64_t write_limit) noexcept
            : allocator_(allocator), ptr_(ptr), read_limit_(read_limit), write_limit_(write_limit), capacity_(capacity) {}

    public:
        FixedByteBuffer(BufferAllocator& allocator, uint64_t capacity, uint64_t read_limit, uint64_t write_limit)
            : allocator_(allocator), read_limit_(read_limit), write_limit_(write_limit), capacity_(capacity) {
            RUNTIME_ASSERT(read_limit_ <= capacity_ && write_limit_ <= capacity_);
            if (capacity_ > 0) ptr_ = static_cast<uint8_t*>(allocator_.Allocate(capacity_));
        }

        FixedByteBuffer(BufferAllocator& allocator, uint64_t capacity, uint64_t read_limit)
            : FixedByteBuffer(allocator, capacity, read_limit, capacity) {}

        FixedByteBuffer(BufferAllocator& allocator, uint64_t capacity)
            : FixedByteBuffer(allocator, capacity, capacity, capacity) {}

        FixedByteBuffer(const FixedByteBuffer&) = delete;
        FixedByteBuffer(FixedByteBuffer&& other) noexcept
            : allocator_(other.allocator_),
              ptr_(std::exchange(other.ptr_, nullptr)),
              read_limit_(std::exchange(other.read_limit_, 0)),
              write_limit_(std::exchange(other.write_limit_, 0)),
              capacity_(std::exchange(other.capacity_, 0)) {}
        NO_COPY_MOVE_ASSIGNOP(FixedByteBuffer)

        ~FixedByteBuffer() {
            if (ptr_ != nullptr) allocator_.Reclaim(ptr_, capacity_);
        }

        FixedByteBuffer Clone() const {
            uint8_t* copied = nullptr;
            if (capacity_ > 0) {
                copied = static_cast<uint8_t*>(allocator_.Allocate(capacity_));
                std::memcpy(copied, ptr_, capacity_);
            }
            return { allocator_, copied, capacity_, read_limit_, write_limit_ };
        }

        void Zero() noexcept {
            if (ptr_ != nullptr) std::memset(ptr_, 0, capacity_);
        }

        uint8_t* Data() noexcept { return ptr_; }
        const uint8_t* Data() const noexcept { return ptr_; }
        uint64_t GetCapacity() const noexcept { return capacity_; }
        const uint64_t& GetReadLimit() const noexcept { return read_limit_; }
        const uint64_t& GetWriteLimit() const noexcept { return write_limit_; }
        BufferAllocator& GetAllocator() const noexcept { return allocator_; }

        void SetReadLimit(uint64_t limit) {
            RUNTIME_ASSERT(limit <= capacity_);
            read_limit_ = limit;
        }

        void SetWriteLimit(uint64_t limit) {
            RUNTIME_ASSERT(limit <= capacity_);
            write_limit_ = limit;
        }
    };

    class FlexibleByteBuffer {
        friend class ByteBufferOutputStream;

        BufferAllocator& allocator_;
        uint8_t* ptr_ {};
        uint64_t read_limit_ {};
        uint64_t write_limit_ {};
        uint64_t capacity_ {};
        uint64_t max_capacity_ {};

    public:
        FlexibleByteBuffer(BufferAllocator& allocator, uint64_t init_capacity, uint64_t max_capacity, uint64_t write_limit)
            : allocator_(allocator), read_limit_(0), write_limit_(write_limit), capacity_(init_capacity), max_capacity_(max_capacity) {
            RUNTIME_ASSERT(init_capacity <= max_capacity_ && write_limit_ <= max_capacity_);
            if (capacity_ > 0) ptr_ = static_cast<uint8_t*>(allocator_.Allocate(capacity_));
        }

        FlexibleByteBuffer(BufferAllocator& allocator, uint64_t init_capacity, uint64_t max_capacity = std::numeric_limits<uint64_t>::max())
            : FlexibleByteBuffer(allocator, init_capacity, max_capacity, max_capacity) {}

        explicit FlexibleByteBuffer(FixedByteBuffer&& fixed, uint64_t max_capacity = std::numeric_limits<uint64_t>::max())
            : allocator_(fixed.allocator_),
              ptr_(std::exchange(fixed.ptr_, nullptr)),
              read_limit_(std::exchange(fixed.read_limit_, 0)),
              write_limit_(max_capacity),
              capacity_(std::exchange(fixed.capacity_, 0)),
              max_capacity_(max_capacity) {
            fixed.write_limit_ = 0;
            RUNTIME_ASSERT(capacity_ <= max_capacity_);
        }

        FlexibleByteBuffer(const FlexibleByteBuffer&) = delete;
        FlexibleByteBuffer(FlexibleByteBuffer&& other) noexcept
            : allocator_(other.allocator_),
              ptr_(std::exchange(other.ptr_, nullptr)),
              read_limit_(std::exchange(other.read_limit_, 0)),
              write_limit_(std::exchange(other.write_limit_, 0)),
              capacity_(std::exchange(other.capacity_, 0)),
              max_capacity_(std::exchange(other.max_capacity_, 0)) {}
        NO_COPY_MOVE_ASSIGNOP(FlexibleByteBuffer)

        ~FlexibleByteBuffer() {
            if (ptr_ != nullptr) allocator_.Reclaim(ptr_, capacity_);
        }

        bool Expand(uint64_t min_capacity) {
            if (min_capacity <= capacity_) return true;
            if (min_capacity > max_capacity_) return false;
            uint64_t new_cap = capacity_ > 0 ? capacity_ : 64;
            while (new_cap < min_capacity) {
                if (new_cap > max_capacity_ / 2) {
                    new_cap = max_capacity_;
                    break;
                }
                new_cap *= 2;
            }
            if (new_cap > max_capacity_) new_cap = max_capacity_;
            auto* new_ptr = static_cast<uint8_t*>(allocator_.Allocate(new_cap));
            if (ptr_ != nullptr) {
                if (read_limit_ > 0) std::memcpy(new_ptr, ptr_, read_limit_);
                allocator_.Reclaim(ptr_, capacity_);
            }
            ptr_ = new_ptr;
            capacity_ = new_cap;
            return true;
        }

        FixedByteBuffer Freeze(bool shrink_to_fit = false) && {
            if (shrink_to_fit && read_limit_ < capacity_) {
                uint8_t* shrunk = nullptr;
                if (read_limit_ > 0) {
                    shrunk = static_cast<uint8_t*>(allocator_.Allocate(read_limit_));
                    std::memcpy(shrunk, ptr_, read_limit_);
                }
                if (ptr_ != nullptr) allocator_.Reclaim(ptr_, capacity_);
                ptr_ = nullptr;
                const uint64_t len = std::exchange(read_limit_, 0);
                write_limit_ = 0;
                capacity_ = 0;
                max_capacity_ = 0;
                return { allocator_, shrunk, len, len, len };
            }
            const uint64_t cap = std::exchange(capacity_, 0);
            const uint64_t rlim = std::exchange(read_limit_, 0);
            const uint64_t wlim = std::min(std::exchange(write_limit_, 0), cap);
            max_capacity_ = 0;
            return { allocator_, std::exchange(ptr_, nullptr), cap, rlim, wlim };
        }

        void Reset() noexcept { read_limit_ = 0; }

        uint64_t GetCapacity() const noexcept { return capacity_; }
        uint64_t GetMaxCapacity() const noexcept { return max_capacity_; }
        const uint64_t& GetReadLimit() const noexcept { return read_limit_; }
        const uint64_t& GetWriteLimit() const noexcept { return write_limit_; }
        BufferAllocator& GetAllocator() const noexcept { return allocator_; }

        void SetReadLimit(uint64_t limit) {
            RUNTIME_ASSERT(limit <= capacity_);
            read_limit_ = limit;
        }

        void SetWriteLimit(uint64_t limit) {
            RUNTIME_ASSERT(limit <= max_capacity_);
            write_limit_ = limit;
        }
    };

    class ByteBufferSpanView {
        uint8_t* ptr_ {};
        uint64_t size_ {};

        ByteBufferSpanView(uint8_t* ptr, uint64_t size) noexcept : ptr_(ptr), size_(size) {}

    public:
        ByteBufferSpanView() noexcept = default;
        explicit ByteBufferSpanView(FixedByteBuffer& buffer) noexcept
            : ptr_(buffer.Data()), size_(buffer.GetReadLimit()) {}

        ByteBufferSpanView(FixedByteBuffer& buffer, uint64_t offset, uint64_t size)
            : ptr_(buffer.Data() + offset), size_(size) {
            RUNTIME_ASSERT(offset <= buffer.GetCapacity() && size <= buffer.GetCapacity() - offset);
        }

        ByteBufferSpanView(const ByteBufferSpanView&) noexcept = default;
        ByteBufferSpanView(ByteBufferSpanView&&) noexcept = default;
        ByteBufferSpanView& operator=(const ByteBufferSpanView&) noexcept = default;
        ByteBufferSpanView& operator=(ByteBufferSpanView&&) noexcept = default;

        ByteBufferSpanView Subspan(uint64_t offset, uint64_t size) const {
            RUNTIME_ASSERT(offset <= size_ && size <= size_ - offset);
            return { ptr_ + offset, size };
        }

        uint8_t* Data() noexcept { return ptr_; }
        const uint8_t* Data() const noexcept { return ptr_; }
        uint64_t Size() const noexcept { return size_; }
        bool Empty() const noexcept { return size_ == 0; }

        uint8_t& operator[](uint64_t index) noexcept { return ptr_[index]; }
        const uint8_t& operator[](uint64_t index) const noexcept { return ptr_[index]; }

        uint8_t* begin() noexcept { return ptr_; }
        uint8_t* end() noexcept { return ptr_ + size_; }
        const uint8_t* begin() const noexcept { return ptr_; }
        const uint8_t* end() const noexcept { return ptr_ + size_; }
    };

    template<typename T>
    requires (!std::is_reference_v<T> && !std::is_void_v<T> && std::is_trivially_copyable_v<T>)
    class ByteBufferStructuredView {
    public:
        using BufferType = std::conditional_t<std::is_const_v<T>, const FixedByteBuffer, FixedByteBuffer>;

    private:
        T* ptr_ {};

    public:
        ByteBufferStructuredView() noexcept = default;
        explicit ByteBufferStructuredView(BufferType& buffer, uint64_t offset = 0) {
            RUNTIME_ASSERT(offset <= buffer.GetCapacity() && sizeof(T) <= buffer.GetCapacity() - offset);
            ptr_ = reinterpret_cast<T*>(buffer.Data() + offset);
            RUNTIME_ASSERT(reinterpret_cast<uintptr_t>(ptr_) % alignof(T) == 0);
        }

        ByteBufferStructuredView(const ByteBufferStructuredView&) noexcept = default;
        ByteBufferStructuredView(ByteBufferStructuredView&&) noexcept = default;
        ByteBufferStructuredView& operator=(const ByteBufferStructuredView&) noexcept = default;
        ByteBufferStructuredView& operator=(ByteBufferStructuredView&&) noexcept = default;

        T* Get() noexcept { return ptr_; }
        const T* Get() const noexcept { return ptr_; }
        T& Value() noexcept { return *ptr_; }
        const T& Value() const noexcept { return *ptr_; }
        T& operator*() noexcept { return *ptr_; }
        const T& operator*() const noexcept { return *ptr_; }
        T* operator->() noexcept { return ptr_; }
        const T* operator->() const noexcept { return ptr_; }
        explicit operator bool() const noexcept { return ptr_ != nullptr; }
    };

    template<typename T>
    requires (!std::is_reference_v<T> && !std::is_void_v<T> && std::is_trivially_copyable_v<T>)
    class ByteBufferArrayView {
    public:
        using BufferType = std::conditional_t<std::is_const_v<T>, const FixedByteBuffer, FixedByteBuffer>;

    private:
        T* ptr_ {};
        uint64_t count_ {};

        ByteBufferArrayView(T* ptr, uint64_t count) noexcept : ptr_(ptr), count_(count) {}

    public:
        ByteBufferArrayView() noexcept = default;

        explicit ByteBufferArrayView(BufferType& buffer)
            : ptr_(reinterpret_cast<T*>(buffer.Data())), count_(buffer.GetReadLimit() / sizeof(T)) {
            if (count_ > 0) RUNTIME_ASSERT(reinterpret_cast<uintptr_t>(ptr_) % alignof(T) == 0);
        }

        ByteBufferArrayView(BufferType& buffer, uint64_t offset_bytes, uint64_t count) {
            RUNTIME_ASSERT(offset_bytes <= buffer.GetCapacity() && count <= (buffer.GetCapacity() - offset_bytes) / sizeof(T));
            ptr_ = reinterpret_cast<T*>(buffer.Data() + offset_bytes);
            count_ = count;
            if (count_ > 0) RUNTIME_ASSERT(reinterpret_cast<uintptr_t>(ptr_) % alignof(T) == 0);
        }

        ByteBufferArrayView(const ByteBufferArrayView&) noexcept = default;
        ByteBufferArrayView(ByteBufferArrayView&&) noexcept = default;
        ByteBufferArrayView& operator=(const ByteBufferArrayView&) noexcept = default;
        ByteBufferArrayView& operator=(ByteBufferArrayView&&) noexcept = default;

        ByteBufferArrayView Slice(uint64_t index, uint64_t count) const {
            RUNTIME_ASSERT(index <= count_ && count <= count_ - index);
            return { ptr_ + index, count };
        }

        T* Data() noexcept { return ptr_; }
        const T* Data() const noexcept { return ptr_; }
        uint64_t GetLength() const noexcept { return count_; }
        uint64_t ByteSize() const noexcept { return count_ * sizeof(T); }
        bool Empty() const noexcept { return count_ == 0; }

        T& operator[](uint64_t index) noexcept { return ptr_[index]; }
        const T& operator[](uint64_t index) const noexcept { return ptr_[index]; }

        T* begin() noexcept { return ptr_; }
        T* end() noexcept { return ptr_ + count_; }
        const T* begin() const noexcept { return ptr_; }
        const T* end() const noexcept { return ptr_ + count_; }
    };

    class ByteBufferInputStream {
        const uint8_t* ptr_;
        uint64_t self_limit_;
        const uint64_t& limit_;
        uint64_t read_pos_;
        uint64_t capacity_;
        std::string_view debug_name_;

        [[noreturn]] void AbortOutOfBounds(const char* op, uint64_t pos, uint64_t size, uint64_t lim, const std::source_location& loc) const {
            if (debug_name_.empty()) {
                microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                    loc, "ByteBufferInputStream::{} out of bounds (offset: {}, size: {}, limit: {})", op, pos, size, lim);
            } else {
                microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                    loc, "ByteBufferInputStream('{}')::{} out of bounds (offset: {}, size: {}, limit: {})", debug_name_, op, pos, size, lim);
            }
            std::abort();
        }

    public:
        explicit ByteBufferInputStream(const FixedByteBuffer& buffer, uint64_t offset = 0, std::string_view debug_name = {})
            : ptr_(buffer.Data()), self_limit_(0), limit_(buffer.GetReadLimit()), read_pos_(offset), capacity_(buffer.GetCapacity()), debug_name_(debug_name) {
            RUNTIME_ASSERT(offset <= capacity_);
        }

        ByteBufferInputStream(const FixedByteBuffer& buffer, uint64_t offset, uint64_t self_limit, std::string_view debug_name = {})
            : ptr_(buffer.Data()), self_limit_(self_limit), limit_(self_limit_), read_pos_(offset), capacity_(buffer.GetCapacity()), debug_name_(debug_name) {
            RUNTIME_ASSERT(self_limit_ <= capacity_ && offset <= self_limit_);
        }

        ByteBufferInputStream(const ByteBufferInputStream&) = delete;
        ByteBufferInputStream(ByteBufferInputStream&& other) noexcept
            : ptr_(other.ptr_),
              self_limit_(other.self_limit_),
              limit_(&other.limit_ == &other.self_limit_ ? self_limit_ : other.limit_),
              read_pos_(other.read_pos_),
              capacity_(other.capacity_),
              debug_name_(other.debug_name_) {}
        NO_COPY_MOVE_ASSIGNOP(ByteBufferInputStream)

        uint64_t GetLimit() const noexcept { return std::min(limit_, capacity_); }
        uint64_t GetReadPosition() const noexcept { return read_pos_; }
        uint64_t& ReadPosition() noexcept { return read_pos_; }
        const uint8_t* CurrentData() const noexcept { return ptr_ + read_pos_; }
        bool IsFollowingBufferLimit() const noexcept { return &limit_ != &self_limit_; }
        std::string_view GetDebugName() const noexcept { return debug_name_; }
        void SetDebugName(std::string_view name) noexcept { debug_name_ = name; }

        uint64_t Remaining() const noexcept {
            const uint64_t lim = GetLimit();
            return read_pos_ < lim ? lim - read_pos_ : 0;
        }

        bool Eof() const noexcept { return read_pos_ >= GetLimit(); }

        void SetSelfLimit(uint64_t limit) {
            RUNTIME_ASSERT(&limit_ == &self_limit_ && limit <= capacity_);
            self_limit_ = limit;
        }

        bool TryFetch(void* dst, uint64_t size) noexcept {
            const uint64_t lim = GetLimit();
            if (read_pos_ > lim || size > lim - read_pos_) return false;
            if (size > 0) std::memcpy(dst, ptr_ + read_pos_, size);
            read_pos_ += size;
            return true;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        bool TryFetch(T& out) noexcept {
            return TryFetch(&out, sizeof(T));
        }

        template<typename T>
        requires (std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T>)
        std::optional<T> TryFetch() noexcept {
            T out {};
            if (!TryFetch(&out, sizeof(T))) return std::nullopt;
            return out;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        bool TryFetchArray(T* dst, uint64_t count) noexcept {
            const uint64_t lim = GetLimit();
            if (read_pos_ > lim || count > (lim - read_pos_) / sizeof(T)) return false;
            const uint64_t bytes = count * sizeof(T);
            if (bytes > 0) std::memcpy(dst, ptr_ + read_pos_, bytes);
            read_pos_ += bytes;
            return true;
        }

        void Fetch(void* dst, uint64_t size, const std::source_location& loc = std::source_location::current()) {
            if (!TryFetch(dst, size)) AbortOutOfBounds("Fetch", read_pos_, size, GetLimit(), loc);
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        void Fetch(T& out, const std::source_location& loc = std::source_location::current()) {
            Fetch(&out, sizeof(T), loc);
        }

        template<typename T>
        requires (std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T>)
        T Fetch(const std::source_location& loc = std::source_location::current()) {
            T out {};
            Fetch(&out, sizeof(T), loc);
            return out;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        void FetchArray(T* dst, uint64_t count, const std::source_location& loc = std::source_location::current()) {
            if (!TryFetchArray(dst, count)) {
                const uint64_t req = count <= std::numeric_limits<uint64_t>::max() / sizeof(T) ? count * sizeof(T) : std::numeric_limits<uint64_t>::max();
                AbortOutOfBounds("FetchArray", read_pos_, req, GetLimit(), loc);
            }
        }

        template<typename T>
        requires (std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T>)
        std::vector<T> FetchVector(uint64_t count, const std::source_location& loc = std::source_location::current()) {
            const uint64_t lim = GetLimit();
            if (read_pos_ > lim || count > (lim - read_pos_) / sizeof(T)) {
                const uint64_t req = count <= std::numeric_limits<uint64_t>::max() / sizeof(T) ? count * sizeof(T) : std::numeric_limits<uint64_t>::max();
                AbortOutOfBounds("FetchVector", read_pos_, req, lim, loc);
            }
            std::vector<T> vec(static_cast<size_t>(count));
            const uint64_t bytes = count * sizeof(T);
            if (bytes > 0) std::memcpy(vec.data(), ptr_ + read_pos_, bytes);
            read_pos_ += bytes;
            return vec;
        }

        bool TryPeek(void* dst, uint64_t size) const noexcept {
            const uint64_t lim = GetLimit();
            if (read_pos_ > lim || size > lim - read_pos_) return false;
            if (size > 0) std::memcpy(dst, ptr_ + read_pos_, size);
            return true;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        bool TryPeek(T& out) const noexcept {
            return TryPeek(&out, sizeof(T));
        }

        template<typename T>
        requires (std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T>)
        std::optional<T> TryPeek() const noexcept {
            T out {};
            if (!TryPeek(&out, sizeof(T))) return std::nullopt;
            return out;
        }

        void Peek(void* dst, uint64_t size, const std::source_location& loc = std::source_location::current()) const {
            if (!TryPeek(dst, size)) AbortOutOfBounds("Peek", read_pos_, size, GetLimit(), loc);
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        void Peek(T& out, const std::source_location& loc = std::source_location::current()) const {
            Peek(&out, sizeof(T), loc);
        }

        template<typename T>
        requires (std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T>)
        T Peek(const std::source_location& loc = std::source_location::current()) const {
            T out {};
            Peek(&out, sizeof(T), loc);
            return out;
        }

        bool TryReadAt(void* dst, uint64_t size, uint64_t offset) const noexcept {
            const uint64_t lim = GetLimit();
            if (offset > lim || size > lim - offset) return false;
            if (size > 0) std::memcpy(dst, ptr_ + offset, size);
            return true;
        }

        void ReadAt(void* dst, uint64_t size, uint64_t offset, const std::source_location& loc = std::source_location::current()) const {
            if (!TryReadAt(dst, size, offset)) AbortOutOfBounds("ReadAt", offset, size, GetLimit(), loc);
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        void ReadAt(T& out, uint64_t offset, const std::source_location& loc = std::source_location::current()) const {
            ReadAt(&out, sizeof(T), offset, loc);
        }

        template<typename T>
        requires (std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T>)
        T ReadAt(uint64_t offset, const std::source_location& loc = std::source_location::current()) const {
            T out {};
            ReadAt(&out, sizeof(T), offset, loc);
            return out;
        }

        bool TrySkip(uint64_t size) noexcept {
            const uint64_t lim = GetLimit();
            if (read_pos_ > lim || size > lim - read_pos_) return false;
            read_pos_ += size;
            return true;
        }

        void Skip(uint64_t size, const std::source_location& loc = std::source_location::current()) {
            if (!TrySkip(size)) AbortOutOfBounds("Skip", read_pos_, size, GetLimit(), loc);
        }
    };

    class ByteBufferOutputStream {
        FlexibleByteBuffer* flex_buf_ {};
        uint8_t** pptr_;
        uint64_t* pcapacity_;
        uint64_t* pread_limit_;
        uint64_t self_limit_;
        const uint64_t& limit_;
        uint64_t write_pos_;
        std::string_view debug_name_;

        bool TryEnsureRange(uint64_t pos, uint64_t size) {
            if (pos > limit_ || size > limit_ - pos) return false;
            const uint64_t end = pos + size;
            if (end > *pcapacity_) {
                if (flex_buf_ == nullptr) return false;
                if (!flex_buf_->Expand(end)) return false;
            }
            return true;
        }

        void EnsureRange(uint64_t pos, uint64_t size, const std::source_location& loc) {
            if (pos > limit_ || size > limit_ - pos) {
                if (debug_name_.empty()) {
                    microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                        loc, "ByteBufferOutputStream write exceeded limit (offset: {}, size: {}, limit: {})", pos, size, limit_);
                } else {
                    microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                        loc, "ByteBufferOutputStream('{}') write exceeded limit (offset: {}, size: {}, limit: {})", debug_name_, pos, size, limit_);
                }
                std::abort();
            }
            const uint64_t end = pos + size;
            if (end > *pcapacity_) {
                if (flex_buf_ == nullptr) {
                    if (debug_name_.empty()) {
                        microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                            loc, "ByteBufferOutputStream cannot expand FixedByteBuffer (required: {}, capacity: {})", end, *pcapacity_);
                    } else {
                        microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                            loc, "ByteBufferOutputStream('{}') cannot expand FixedByteBuffer (required: {}, capacity: {})", debug_name_, end, *pcapacity_);
                    }
                    std::abort();
                }
                if (!flex_buf_->Expand(end)) {
                    if (debug_name_.empty()) {
                        microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                            loc, "ByteBufferOutputStream failed to expand FlexibleByteBuffer (required: {}, max_capacity: {})", end, flex_buf_->GetMaxCapacity());
                    } else {
                        microtrace::basic_logger::output<microtrace::log_level::FATAL>(
                            loc, "ByteBufferOutputStream('{}') failed to expand FlexibleByteBuffer (required: {}, max_capacity: {})", debug_name_, end, flex_buf_->GetMaxCapacity());
                    }
                    std::abort();
                }
            }
        }

    public:
        explicit ByteBufferOutputStream(FixedByteBuffer& buffer, uint64_t offset = 0, std::string_view debug_name = {})
            : flex_buf_(nullptr), pptr_(&buffer.ptr_), pcapacity_(&buffer.capacity_), pread_limit_(&buffer.read_limit_),
              self_limit_(0), limit_(buffer.write_limit_), write_pos_(offset), debug_name_(debug_name) {
            RUNTIME_ASSERT(offset <= buffer.write_limit_);
        }

        ByteBufferOutputStream(FixedByteBuffer& buffer, uint64_t offset, uint64_t self_limit, std::string_view debug_name = {})
            : flex_buf_(nullptr), pptr_(&buffer.ptr_), pcapacity_(&buffer.capacity_), pread_limit_(&buffer.read_limit_),
              self_limit_(self_limit), limit_(self_limit_), write_pos_(offset), debug_name_(debug_name) {
            RUNTIME_ASSERT(offset <= self_limit_);
        }

        explicit ByteBufferOutputStream(FlexibleByteBuffer& buffer, uint64_t offset = 0, std::string_view debug_name = {})
            : flex_buf_(&buffer), pptr_(&buffer.ptr_), pcapacity_(&buffer.capacity_), pread_limit_(&buffer.read_limit_),
              self_limit_(0), limit_(buffer.write_limit_), write_pos_(offset), debug_name_(debug_name) {
            RUNTIME_ASSERT(offset <= buffer.write_limit_);
        }

        ByteBufferOutputStream(FlexibleByteBuffer& buffer, uint64_t offset, uint64_t self_limit, std::string_view debug_name = {})
            : flex_buf_(&buffer), pptr_(&buffer.ptr_), pcapacity_(&buffer.capacity_), pread_limit_(&buffer.read_limit_),
              self_limit_(self_limit), limit_(self_limit_), write_pos_(offset), debug_name_(debug_name) {
            RUNTIME_ASSERT(offset <= self_limit_);
        }

        ByteBufferOutputStream(const ByteBufferOutputStream&) = delete;
        ByteBufferOutputStream(ByteBufferOutputStream&& other) noexcept
            : flex_buf_(other.flex_buf_),
              pptr_(other.pptr_),
              pcapacity_(other.pcapacity_),
              pread_limit_(other.pread_limit_),
              self_limit_(other.self_limit_),
              limit_(&other.limit_ == &other.self_limit_ ? self_limit_ : other.limit_),
              write_pos_(other.write_pos_),
              debug_name_(other.debug_name_) {}
        NO_COPY_MOVE_ASSIGNOP(ByteBufferOutputStream)

        uint64_t GetLimit() const noexcept { return limit_; }
        uint64_t GetWritePosition() const noexcept { return write_pos_; }
        uint64_t& WritePosition() noexcept { return write_pos_; }
        bool IsFlexibleTarget() const noexcept { return flex_buf_ != nullptr; }
        bool IsFollowingBufferLimit() const noexcept { return &limit_ != &self_limit_; }
        std::string_view GetDebugName() const noexcept { return debug_name_; }
        void SetDebugName(std::string_view name) noexcept { debug_name_ = name; }

        void SetSelfLimit(uint64_t limit) {
            RUNTIME_ASSERT(&limit_ == &self_limit_);
            self_limit_ = limit;
        }

        void SyncReadLimitToPosition() {
            RUNTIME_ASSERT(write_pos_ <= *pcapacity_);
            *pread_limit_ = write_pos_;
        }

        void Reserve(uint64_t nbytes, const std::source_location& loc = std::source_location::current()) {
            EnsureRange(write_pos_, nbytes, loc);
        }

        bool TryReserve(uint64_t nbytes) {
            return TryEnsureRange(write_pos_, nbytes);
        }

        void Append(const void* data, uint64_t size, const std::source_location& loc = std::source_location::current()) {
            EnsureRange(write_pos_, size, loc);
            if (size > 0) std::memcpy(*pptr_ + write_pos_, data, size);
            write_pos_ += size;
            if (write_pos_ > *pread_limit_) *pread_limit_ = write_pos_;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        void Append(const T& val, const std::source_location& loc = std::source_location::current()) {
            Append(&val, sizeof(T), loc);
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        void AppendArray(const T* src, uint64_t count, const std::source_location& loc = std::source_location::current()) {
            if (count > std::numeric_limits<uint64_t>::max() / sizeof(T)) {
                EnsureRange(write_pos_, std::numeric_limits<uint64_t>::max(), loc);
            }
            Append(src, count * sizeof(T), loc);
        }

        bool TryAppend(const void* data, uint64_t size) {
            if (!TryEnsureRange(write_pos_, size)) return false;
            if (size > 0) std::memcpy(*pptr_ + write_pos_, data, size);
            write_pos_ += size;
            if (write_pos_ > *pread_limit_) *pread_limit_ = write_pos_;
            return true;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        bool TryAppend(const T& val) {
            return TryAppend(&val, sizeof(T));
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        bool TryAppendArray(const T* src, uint64_t count) {
            if (count > std::numeric_limits<uint64_t>::max() / sizeof(T)) return false;
            return TryAppend(src, count * sizeof(T));
        }

        void AppendZeros(uint64_t size, const std::source_location& loc = std::source_location::current()) {
            EnsureRange(write_pos_, size, loc);
            if (size > 0) std::memset(*pptr_ + write_pos_, 0, size);
            write_pos_ += size;
            if (write_pos_ > *pread_limit_) *pread_limit_ = write_pos_;
        }

        void WriteAt(const void* data, uint64_t size, uint64_t offset, const std::source_location& loc = std::source_location::current()) {
            EnsureRange(offset, size, loc);
            if (size > 0) std::memcpy(*pptr_ + offset, data, size);
            const uint64_t end = offset + size;
            if (end > *pread_limit_) *pread_limit_ = end;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        void WriteAt(const T& val, uint64_t offset, const std::source_location& loc = std::source_location::current()) {
            WriteAt(&val, sizeof(T), offset, loc);
        }

        bool TryWriteAt(const void* data, uint64_t size, uint64_t offset) {
            if (!TryEnsureRange(offset, size)) return false;
            if (size > 0) std::memcpy(*pptr_ + offset, data, size);
            const uint64_t end = offset + size;
            if (end > *pread_limit_) *pread_limit_ = end;
            return true;
        }

        template<typename T>
        requires std::is_trivially_copyable_v<T>
        bool TryWriteAt(const T& val, uint64_t offset) {
            return TryWriteAt(&val, sizeof(T), offset);
        }
    };

    inline std::optional<FixedByteBuffer> ReadFileIntoBuffer(BufferAllocator& alloc, const std::string& path) {
        std::ifstream in(path, std::ios::in | std::ios::binary | std::ios::ate);
        if (!in) return std::nullopt;
        const auto end_pos = in.tellg();
        if (end_pos < 0) return std::nullopt;
        const auto len = static_cast<uint64_t>(end_pos);
        in.seekg(0, std::ios::beg);
        FixedByteBuffer buffer(alloc, len);
        if (len > 0 && !in.read(reinterpret_cast<char*>(buffer.Data()), static_cast<std::streamsize>(len))) return std::nullopt;
        buffer.SetReadLimit(len);
        buffer.SetWriteLimit(len);
        return buffer;
    }

    inline bool WriteBufferIntoFile(const FixedByteBuffer& buffer, const std::string& path) {
        std::ofstream out(path, std::ios::out | std::ios::binary);
        if (!out) return false;
        const uint64_t len = buffer.GetReadLimit();
        if (len > 0) out.write(reinterpret_cast<const char*>(buffer.Data()), static_cast<std::streamsize>(len));
        return static_cast<bool>(out);
    }
}

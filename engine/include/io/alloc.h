#pragma once
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <typeinfo>
#include <utility>

#include "../utils.h"
#include "../render/framework.h"

namespace Prism {
    struct HeapAllocator {
        HeapAllocator() = default;
        HeapAllocator(const HeapAllocator&) = default;
        HeapAllocator(HeapAllocator&&) = default;
        HeapAllocator& operator=(const HeapAllocator&) = default;
        HeapAllocator& operator=(HeapAllocator&&) = default;

        void* Allocate(size_t bytes) {
            auto* data = malloc(bytes);
            if (data == nullptr) {
                LFATAL("call malloc() returned nullptr, out of memory");
            }
            return data;
        }

        void Reclaim(void* ptr, size_t bytes) {
            return free(ptr);
        }
    };

    template<typename UpperAlloc, typename T, size_t Size, size_t Alignment = alignof(T)>
    class FixedPoolAllocator {
        static_assert(Size > 0, "FixedPoolAllocator Size must be greater than 0");
        static_assert(Alignment > 0 && (Alignment & (Alignment - 1)) == 0, "Alignment must be a power of 2");

        constexpr static size_t SlotAlign = std::max({ Alignment, alignof(T), alignof(void*) });
        constexpr static size_t SlotSize = (std::max(sizeof(T), sizeof(void*)) + SlotAlign - 1) & ~(SlotAlign - 1);
        constexpr static size_t PoolBytes = SlotSize * Size + SlotAlign;
        constexpr static size_t FallbackBytes = sizeof(T) + SlotAlign + sizeof(void*);

        UpperAlloc upper_alloc_;
        void* ptr_ {};
        uint8_t* pool_begin_ {};
        uint8_t* pool_end_ {};
        void* free_list_ {};
    public:
        explicit FixedPoolAllocator(UpperAlloc&& upper_alloc = UpperAlloc{}) : upper_alloc_(std::move(upper_alloc)) {
            ptr_ = upper_alloc_.Allocate(PoolBytes);
            const auto base = (reinterpret_cast<uintptr_t>(ptr_) + SlotAlign - 1) & ~(SlotAlign - 1);
            pool_begin_ = reinterpret_cast<uint8_t*>(base);
            pool_end_ = pool_begin_ + SlotSize * Size;
            free_list_ = pool_begin_;
            for (size_t i = 0; i + 1 < Size; ++i) {
                *reinterpret_cast<void**>(pool_begin_ + i * SlotSize) = pool_begin_ + (i + 1) * SlotSize;
            }
            *reinterpret_cast<void**>(pool_begin_ + (Size - 1) * SlotSize) = nullptr;
        }

        ~FixedPoolAllocator() {
            if (ptr_ != nullptr) {
                upper_alloc_.Reclaim(ptr_, PoolBytes);
            }
        }
        FixedPoolAllocator(const FixedPoolAllocator&) = delete;
        FixedPoolAllocator& operator=(const FixedPoolAllocator&) = delete;

        FixedPoolAllocator(FixedPoolAllocator&& other) noexcept
            : upper_alloc_(std::move(other.upper_alloc_)),
              ptr_(std::exchange(other.ptr_, nullptr)),
              pool_begin_(std::exchange(other.pool_begin_, nullptr)),
              pool_end_(std::exchange(other.pool_end_, nullptr)),
              free_list_(std::exchange(other.free_list_, nullptr)) {
        }

        FixedPoolAllocator& operator=(FixedPoolAllocator&& other) noexcept {
            if (this != &other) {
                if (ptr_ != nullptr) {
                    upper_alloc_.Reclaim(ptr_, PoolBytes);
                }
                upper_alloc_ = std::move(other.upper_alloc_);
                ptr_ = std::exchange(other.ptr_, nullptr);
                pool_begin_ = std::exchange(other.pool_begin_, nullptr);
                pool_end_ = std::exchange(other.pool_end_, nullptr);
                free_list_ = std::exchange(other.free_list_, nullptr);
            }
            return *this;
        }

        T* Allocate() {
            if (free_list_ != nullptr) {
                void* slot = free_list_;
                free_list_ = *reinterpret_cast<void**>(slot);
                return static_cast<T*>(slot);
            }
            LWARN("FixedPoolAllocator<{}> capacity ({}) exhausted, falling back to upper allocator", typeid(T).name(), Size);
            if constexpr (SlotAlign <= alignof(std::max_align_t)) {
                return static_cast<T*>(upper_alloc_.Allocate(sizeof(T)));
            } else {
                void* raw = upper_alloc_.Allocate(FallbackBytes);
                const auto aligned = (reinterpret_cast<uintptr_t>(raw) + sizeof(void*) + SlotAlign - 1) & ~(SlotAlign - 1);
                reinterpret_cast<void**>(aligned)[-1] = raw;
                return reinterpret_cast<T*>(aligned);
            }
        }

        void Reclaim(T* ptr) {
            if (ptr == nullptr) return;
            const auto addr = reinterpret_cast<uintptr_t>(ptr);
            if (addr >= reinterpret_cast<uintptr_t>(pool_begin_) && addr < reinterpret_cast<uintptr_t>(pool_end_)) {
                *reinterpret_cast<void**>(ptr) = free_list_;
                free_list_ = ptr;
                return;
            }
            if constexpr (SlotAlign <= alignof(std::max_align_t)) {
                upper_alloc_.Reclaim(ptr, sizeof(T));
            } else {
                upper_alloc_.Reclaim(reinterpret_cast<void**>(ptr)[-1], FallbackBytes);
            }
        }

        template<typename... Args>
        T* Construct(Args&&... args) {
            auto* allocated = Allocate();
            auto* t = new (allocated) T(std::forward<Args>(args)...);
            return t;
        }

        void Deconstruct(T* t) {
            t->~T();
            Reclaim(t);
        }
    };

    struct TLSFAllocatorProfile {
        size_t Total;
        size_t Alignment = alignof(std::max_align_t);
        size_t SecondLevelLog2 = 5;
    };

    template<typename UpperAlloc>
    class TLSFAllocator {
        struct BlockHeader {
            BlockHeader* prev_phys;
            size_t size; // payload size (multiple of align_) | FreeBit
            BlockHeader* next_free;
            BlockHeader* prev_free;
        };

        struct FallbackHeader {
            void* raw;
            size_t bytes;
        };

        constexpr static size_t FreeBit = 1;

        constexpr static size_t AlignUp(size_t value, size_t align) noexcept {
            return (value + align - 1) & ~(align - 1);
        }

        UpperAlloc upper_alloc_;
        size_t total_ {};
        size_t align_ {};
        uint32_t align_log2_ {};
        size_t header_size_ {};
        size_t min_block_size_ {};
        size_t initial_payload_size_ {};
        uint32_t sl_log2_ {};
        uint32_t sl_count_ {};
        uint32_t fl_index_shift_ {};
        size_t small_block_size_ {};
        uint32_t fl_count_ {};

        size_t alloc_bytes_ {};
        void* ptr_ {};
        BlockHeader** blocks_ {};
        uint32_t* sl_bitmap_ {};
        uint8_t* pool_begin_ {};
        uint8_t* pool_end_ {};
        uint64_t fl_bitmap_ {};

        static size_t BlockSize(const BlockHeader* block) noexcept { return block->size & ~FreeBit; }
        static bool IsFree(const BlockHeader* block) noexcept { return (block->size & FreeBit) != 0; }
        static void SetFree(BlockHeader* block) noexcept { block->size |= FreeBit; }
        static void SetUsed(BlockHeader* block) noexcept { block->size &= ~FreeBit; }
        static void SetSize(BlockHeader* block, size_t size, bool free) noexcept { block->size = size | (free ? FreeBit : 0); }

        void* BlockToPayload(BlockHeader* block) const noexcept { return reinterpret_cast<uint8_t*>(block) + header_size_; }
        BlockHeader* PayloadToBlock(void* ptr) const noexcept { return reinterpret_cast<BlockHeader*>(reinterpret_cast<uint8_t*>(ptr) - header_size_); }
        BlockHeader* NextPhys(BlockHeader* block) const noexcept { return reinterpret_cast<BlockHeader*>(reinterpret_cast<uint8_t*>(block) + header_size_ + BlockSize(block)); }
        BlockHeader*& BlockHead(uint32_t fl, uint32_t sl) const noexcept { return blocks_[fl * sl_count_ + sl]; }

        std::pair<uint32_t, uint32_t> MappingInsert(size_t size) const noexcept {
            if (size < small_block_size_) {
                return { 0, static_cast<uint32_t>(size >> align_log2_) };
            }
            const uint32_t fl_raw = static_cast<uint32_t>(std::bit_width(size) - 1);
            const uint32_t sl = static_cast<uint32_t>((size >> (fl_raw - sl_log2_)) ^ sl_count_);
            return { fl_raw - fl_index_shift_ + 1, sl };
        }

        std::pair<uint32_t, uint32_t> MappingSearch(size_t size) const noexcept {
            if (size >= small_block_size_) {
                const uint32_t fl_raw = static_cast<uint32_t>(std::bit_width(size) - 1);
                size += (size_t{1} << (fl_raw - sl_log2_)) - 1;
            }
            return MappingInsert(size);
        }

        BlockHeader* FindSuitableBlock(uint32_t& fl, uint32_t& sl) const noexcept {
            if (fl >= fl_count_) return nullptr;
            uint32_t sl_map = sl_bitmap_[fl] & (~uint32_t{0} << sl);
            if (sl_map == 0) {
                uint64_t fl_map = fl_bitmap_ & (~uint64_t{0} << (fl + 1));
                if (fl_map == 0) return nullptr;
                fl = static_cast<uint32_t>(std::countr_zero(fl_map));
                sl_map = sl_bitmap_[fl];
            }
            sl = static_cast<uint32_t>(std::countr_zero(sl_map));
            return BlockHead(fl, sl);
        }

        void InsertFreeBlock(BlockHeader* block) noexcept {
            auto [fl, sl] = MappingInsert(BlockSize(block));
            BlockHeader*& head = BlockHead(fl, sl);
            block->prev_free = nullptr;
            block->next_free = head;
            if (head != nullptr) head->prev_free = block;
            head = block;
            fl_bitmap_ |= (uint64_t{1} << fl);
            sl_bitmap_[fl] |= (uint32_t{1} << sl);
        }

        void RemoveFreeBlock(BlockHeader* block) noexcept {
            auto [fl, sl] = MappingInsert(BlockSize(block));
            BlockHeader* prev = block->prev_free;
            BlockHeader* next = block->next_free;
            if (next != nullptr) next->prev_free = prev;
            if (prev != nullptr) {
                prev->next_free = next;
            } else {
                BlockHead(fl, sl) = next;
                if (next == nullptr) {
                    sl_bitmap_[fl] &= ~(uint32_t{1} << sl);
                    if (sl_bitmap_[fl] == 0) fl_bitmap_ &= ~(uint64_t{1} << fl);
                }
            }
        }

        void SplitAndInsertRemainder(BlockHeader* block, size_t size) noexcept {
            const size_t total_size = BlockSize(block);
            if (total_size < size + header_size_ + min_block_size_) return;
            const size_t rem_size = total_size - size - header_size_;
            SetSize(block, size, IsFree(block));
            BlockHeader* rem = NextPhys(block);
            rem->prev_phys = block;
            SetSize(rem, rem_size, true);
            NextPhys(rem)->prev_phys = rem;
            InsertFreeBlock(rem);
        }

        void* AllocateFallback(size_t bytes, size_t align) {
            LWARN("TLSFAllocator capacity ({}) exhausted or request ({}) too large, falling back to upper allocator", total_, bytes);
            const size_t total = bytes + align + sizeof(FallbackHeader);
            void* raw = upper_alloc_.Allocate(total);
            const auto aligned = AlignUp(reinterpret_cast<uintptr_t>(raw) + sizeof(FallbackHeader), align);
            reinterpret_cast<FallbackHeader*>(aligned)[-1] = FallbackHeader{ raw, total };
            return reinterpret_cast<void*>(aligned);
        }

        void MoveStateFrom(TLSFAllocator&& other) noexcept {
            total_ = other.total_;
            align_ = other.align_;
            align_log2_ = other.align_log2_;
            header_size_ = other.header_size_;
            min_block_size_ = other.min_block_size_;
            initial_payload_size_ = other.initial_payload_size_;
            sl_log2_ = other.sl_log2_;
            sl_count_ = other.sl_count_;
            fl_index_shift_ = other.fl_index_shift_;
            small_block_size_ = other.small_block_size_;
            fl_count_ = other.fl_count_;
            alloc_bytes_ = std::exchange(other.alloc_bytes_, 0);
            ptr_ = std::exchange(other.ptr_, nullptr);
            blocks_ = std::exchange(other.blocks_, nullptr);
            sl_bitmap_ = std::exchange(other.sl_bitmap_, nullptr);
            pool_begin_ = std::exchange(other.pool_begin_, nullptr);
            pool_end_ = std::exchange(other.pool_end_, nullptr);
            fl_bitmap_ = std::exchange(other.fl_bitmap_, 0);
        }

    public:
        explicit TLSFAllocator(TLSFAllocatorProfile profile, UpperAlloc&& upper_alloc = UpperAlloc{})
            : upper_alloc_(std::move(upper_alloc)), total_(profile.Total) {
            if (profile.Alignment == 0 || (profile.Alignment & (profile.Alignment - 1)) != 0) {
                LFATAL("TLSFAllocator Alignment ({}) must be a power of 2", profile.Alignment);
            }
            if (profile.SecondLevelLog2 < 1 || profile.SecondLevelLog2 > 5) {
                LFATAL("TLSFAllocator SecondLevelLog2 ({}) must be in [1, 5]", profile.SecondLevelLog2);
            }

            align_ = std::max(profile.Alignment, alignof(BlockHeader));
            align_log2_ = static_cast<uint32_t>(std::countr_zero(align_));
            header_size_ = AlignUp(offsetof(BlockHeader, next_free), align_);
            min_block_size_ = sizeof(BlockHeader) > header_size_
                ? AlignUp(std::max(sizeof(BlockHeader) - header_size_, align_), align_)
                : align_;

            const size_t usable_total = AlignUp(profile.Total, align_);
            if (usable_total < header_size_ * 2 + min_block_size_) {
                LFATAL("TLSFAllocator Total ({}) is too small (min {})", profile.Total, header_size_ * 2 + min_block_size_);
            }

            initial_payload_size_ = usable_total - header_size_ * 2;
            sl_log2_ = static_cast<uint32_t>(profile.SecondLevelLog2);
            sl_count_ = 1u << sl_log2_;
            fl_index_shift_ = sl_log2_ + align_log2_;
            small_block_size_ = size_t{1} << fl_index_shift_;
            const uint32_t max_fl_raw = static_cast<uint32_t>(std::bit_width(usable_total) - 1);
            fl_count_ = max_fl_raw < fl_index_shift_ ? 1u : (max_fl_raw - fl_index_shift_ + 2u);

            const size_t blocks_bytes = static_cast<size_t>(fl_count_) * sl_count_ * sizeof(BlockHeader*);
            const size_t sl_bitmap_bytes = static_cast<size_t>(fl_count_) * sizeof(uint32_t);
            alloc_bytes_ = alignof(BlockHeader*) + blocks_bytes + sl_bitmap_bytes + align_ + usable_total;

            ptr_ = upper_alloc_.Allocate(alloc_bytes_);
            const auto blocks_addr = AlignUp(reinterpret_cast<uintptr_t>(ptr_), alignof(BlockHeader*));
            blocks_ = reinterpret_cast<BlockHeader**>(blocks_addr);
            sl_bitmap_ = reinterpret_cast<uint32_t*>(blocks_addr + blocks_bytes);
            std::memset(blocks_, 0, blocks_bytes + sl_bitmap_bytes);

            pool_begin_ = reinterpret_cast<uint8_t*>(AlignUp(blocks_addr + blocks_bytes + sl_bitmap_bytes, align_));
            pool_end_ = pool_begin_ + usable_total;

            auto* first = reinterpret_cast<BlockHeader*>(pool_begin_);
            first->prev_phys = nullptr;
            SetSize(first, initial_payload_size_, true);

            BlockHeader* sentinel = NextPhys(first);
            sentinel->prev_phys = first;
            SetSize(sentinel, 0, false);

            InsertFreeBlock(first);
        }

        ~TLSFAllocator() {
            if (ptr_ != nullptr) {
                upper_alloc_.Reclaim(ptr_, alloc_bytes_);
            }
        }

        TLSFAllocator(const TLSFAllocator&) = delete;
        TLSFAllocator& operator=(const TLSFAllocator&) = delete;

        TLSFAllocator(TLSFAllocator&& other) noexcept : upper_alloc_(std::move(other.upper_alloc_)) {
            MoveStateFrom(std::move(other));
        }

        TLSFAllocator& operator=(TLSFAllocator&& other) noexcept {
            if (this != &other) {
                if (ptr_ != nullptr) upper_alloc_.Reclaim(ptr_, alloc_bytes_);
                upper_alloc_ = std::move(other.upper_alloc_);
                MoveStateFrom(std::move(other));
            }
            return *this;
        }

        void* Allocate(size_t bytes) { return Allocate(bytes, align_); }

        void* Allocate(size_t bytes, size_t alignment) {
            if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
                LFATAL("TLSFAllocator alignment ({}) must be a power of 2", alignment);
            }
            const size_t req_align = std::max(alignment, align_);
            if (bytes > initial_payload_size_) return AllocateFallback(bytes, req_align);

            const size_t req_size = std::max(AlignUp(bytes, align_), min_block_size_);
            const size_t extra = req_align > align_ ? (req_align + min_block_size_ + header_size_) : 0;
            if (req_size > initial_payload_size_ || extra > initial_payload_size_ - req_size) {
                return AllocateFallback(bytes, req_align);
            }

            auto [fl, sl] = MappingSearch(req_size + extra);
            BlockHeader* block = FindSuitableBlock(fl, sl);
            if (block == nullptr) return AllocateFallback(bytes, req_align);
            RemoveFreeBlock(block);

            if (req_align > align_) {
                const auto payload_addr = reinterpret_cast<uintptr_t>(BlockToPayload(block));
                if ((payload_addr & (req_align - 1)) != 0) {
                    const auto aligned_addr = AlignUp(payload_addr + min_block_size_ + header_size_, req_align);
                    const size_t gap_size = aligned_addr - header_size_ - payload_addr;
                    const size_t total_size = BlockSize(block);
                    auto* aligned_block = reinterpret_cast<BlockHeader*>(aligned_addr - header_size_);
                    SetSize(block, gap_size, true);
                    aligned_block->prev_phys = block;
                    SetSize(aligned_block, total_size - gap_size - header_size_, false);
                    NextPhys(aligned_block)->prev_phys = aligned_block;
                    InsertFreeBlock(block);
                    block = aligned_block;
                }
            }

            SetUsed(block);
            SplitAndInsertRemainder(block, req_size);
            return BlockToPayload(block);
        }

        void Reclaim(void* ptr, size_t = 0) {
            if (ptr == nullptr) return;
            const auto addr = reinterpret_cast<uintptr_t>(ptr);
            if (addr < reinterpret_cast<uintptr_t>(pool_begin_) || addr >= reinterpret_cast<uintptr_t>(pool_end_)) {
                const auto hdr = reinterpret_cast<FallbackHeader*>(ptr)[-1];
                upper_alloc_.Reclaim(hdr.raw, hdr.bytes);
                return;
            }
            BlockHeader* block = PayloadToBlock(ptr);
            SetFree(block);
            if (block->prev_phys != nullptr && IsFree(block->prev_phys)) {
                BlockHeader* prev = block->prev_phys;
                RemoveFreeBlock(prev);
                SetSize(prev, BlockSize(prev) + header_size_ + BlockSize(block), true);
                block = prev;
            }
            BlockHeader* next = NextPhys(block);
            if (IsFree(next)) {
                RemoveFreeBlock(next);
                SetSize(block, BlockSize(block) + header_size_ + BlockSize(next), true);
            }
            NextPhys(block)->prev_phys = block;
            InsertFreeBlock(block);
        }

        template<typename T, typename... Args>
        T* Construct(Args&&... args) {
            void* mem = Allocate(sizeof(T), alignof(T));
            return ::new (mem) T(std::forward<Args>(args)...);
        }

        template<typename T>
        void Deconstruct(T* ptr) {
            if (ptr == nullptr) return;
            ptr->~T();
            Reclaim(ptr);
        }
    };

    class CommonDXAllocator {
        DXDevice& device_;

        ID3D12Resource* AllocateCommitted(
            D3D12_HEAP_TYPE heap_type,
            const D3D12_RESOURCE_DESC& desc,
            D3D12_RESOURCE_STATES initial_state,
            const D3D12_CLEAR_VALUE* clear_value = nullptr
        ) {
            D3D12_HEAP_PROPERTIES heap_props {
                .Type = heap_type,
                .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
                .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
                .CreationNodeMask = 1,
                .VisibleNodeMask = 1
            };
            ID3D12Resource* resource = nullptr;
            DXASSERT(device_->CreateCommittedResource(
                &heap_props,
                D3D12_HEAP_FLAG_NONE,
                &desc,
                initial_state,
                clear_value,
                IID_PPV_ARGS(&resource)
            ));
            return resource;
        }
    public:
        explicit CommonDXAllocator(DXDevice& device) : device_(device) {

        }

        ID3D12Resource* AllocateUpload(const D3D12_RESOURCE_DESC& desc) {
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
                LFATAL("Upload heap resource must be a BUFFER, got dimension {}", static_cast<uint32_t>(desc.Dimension));
            }
            return AllocateCommitted(D3D12_HEAP_TYPE_UPLOAD, desc, D3D12_RESOURCE_STATE_GENERIC_READ);
        }

        ID3D12Resource* AllocateRemote(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES initial_state = D3D12_RESOURCE_STATE_COMMON, const D3D12_CLEAR_VALUE* clear_value = nullptr) {
            return AllocateCommitted(D3D12_HEAP_TYPE_DEFAULT, desc, initial_state, clear_value);
        }

        ID3D12Resource* AllocateReadback(const D3D12_RESOURCE_DESC& desc) {
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
                LFATAL("Readback heap resource must be a BUFFER, got dimension {}", static_cast<uint32_t>(desc.Dimension));
            }
            return AllocateCommitted(D3D12_HEAP_TYPE_READBACK, desc, D3D12_RESOURCE_STATE_COPY_DEST);
        }

        void ReclaimUpload(ID3D12Resource* resource) {
            if (resource != nullptr) {
                resource->Release();
            }
        }

        void ReclaimRemote(ID3D12Resource* resource) {
            if (resource != nullptr) {
                resource->Release();
            }
        }

        void ReclaimReadback(ID3D12Resource* resource) {
            if (resource != nullptr) {
                resource->Release();
            }
        }
    };
}

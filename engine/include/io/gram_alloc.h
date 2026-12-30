#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "../render/framework.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"

namespace Prism {

    class TopGRAMAllocator {
        DXDevice& device_;

        ID3D12Heap* CreateHeap(D3D12_HEAP_TYPE type, uint64_t size, D3D12_HEAP_FLAGS flags) {
            ID3D12Heap* heap;
            const D3D12_HEAP_DESC desc {
                .SizeInBytes = size,
                .Properties = {
                    .Type = type,
                    .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
                    .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
                    .CreationNodeMask = 1,
                    .VisibleNodeMask = 1
                },
                .Alignment = 0,
                .Flags = flags
            };
            DXASSERT(device_->CreateHeap(&desc, IID_PPV_ARGS(&heap)));
            return heap;
        }

        struct HeapAllocInfo {
            std::string alias;
            ID3D12Heap* heap;
        };

        std::vector<HeapAllocInfo> heaps_;

    public:
        explicit TopGRAMAllocator(DXDevice& device) : device_(device) {}
        NO_COPY_MOVE(TopGRAMAllocator);

        ID3D12Heap* AllocateHeap(const std::string& heap_alias, D3D12_HEAP_TYPE type, uint64_t size, D3D12_HEAP_FLAGS flags) {
            if (size == 0) return nullptr;
            auto& info = heaps_.emplace_back(heap_alias, CreateHeap(type, size, flags));
            LDEBUG("Create D3D12 Heap (alias '{}'): heap type {} | size {}", heap_alias, static_cast<uint32_t>(type), size);
            return info.heap;
        }

        void ReclaimHeap(ID3D12Heap* heap) {
            auto found = std::ranges::find(heaps_.begin(), heaps_.end(), heap, &HeapAllocInfo::heap);
            if (found == heaps_.end()) LFATAL("Cannot reclaim heap (local ptr {:#x})", reinterpret_cast<uint64_t>(heap));
            found->heap->Release();
            LDEBUG("D3D12 Heap (alias '{}') released", found->alias);
            heaps_.erase(found);
        }

        DXDevice& GetDevice() {
            return device_;
        }

        ~TopGRAMAllocator() {
            for (auto& info : heaps_) {
                LWARN("TopGRAMAllocator leaked D3D12 Heap (alias '{}'), releasing during destruction", info.alias);
                if (info.heap != nullptr) info.heap->Release();
            }
            heaps_.clear();
        }
    };

    // class BestFitHeapMap {
    // protected:
    //     constexpr static uint64_t kMinSliceSize = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    //
    //     struct FreeBlock {
    //         uint64_t offset;
    //         uint64_t size;
    //     };
    //
    //     DXDevice& device_;
    //     ID3D12Heap* heap_;
    //     uint64_t base_offset_;
    //     uint64_t capacity_;
    //     const char* map_name_;
    //     std::vector<FreeBlock> free_blocks_;
    //     std::map<ID3D12Resource*, FreeBlock> active_allocs_;
    //
    //     BestFitHeapMap(DXDevice& device, ID3D12Heap* heap, uint64_t base_offset, uint64_t capacity, const char* map_name)
    //         : device_(device), heap_(heap), base_offset_(base_offset), capacity_(capacity), map_name_(map_name) {
    //         if (capacity_ > 0) free_blocks_.emplace_back(base_offset_, capacity_);
    //     }
    //
    //     ID3D12Resource* AllocatePlaced(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE* clear_value) {
    //         const auto info = device_->GetResourceAllocationInfo(0, 1, &desc);
    //         if (info.SizeInBytes == UINT64_MAX) {
    //             LFATAL("{}: invalid D3D12_RESOURCE_DESC for GetResourceAllocationInfo", map_name_);
    //         }
    //         const uint64_t align = info.Alignment ? info.Alignment : D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    //         auto calc_aligned = [align, sz = info.SizeInBytes](uint64_t blk_offset) -> std::pair<uint64_t, uint64_t> {
    //             const uint64_t aligned_off = ((blk_offset + align - 1) / align) * align;
    //             return { aligned_off, (aligned_off - blk_offset) + sz };
    //         };
    //
    //         auto best_fit_it = free_blocks_.end();
    //         for (auto it = free_blocks_.begin(); it != free_blocks_.end(); ++it) {
    //             const auto [_, required] = calc_aligned(it->offset);
    //             if (required <= it->size) {
    //                 if (best_fit_it == free_blocks_.end() || best_fit_it->size > it->size) best_fit_it = it;
    //             }
    //         }
    //         if (best_fit_it == free_blocks_.end()) {
    //             LFATAL("{} out of GRAM (capacity {} bytes, requested {} bytes)", map_name_, capacity_, info.SizeInBytes);
    //         }
    //
    //         const uint64_t consumed_offset = best_fit_it->offset;
    //         const auto [aligned_off, required] = calc_aligned(consumed_offset);
    //         uint64_t consumed_size = best_fit_it->size;
    //         if (best_fit_it->size - required >= kMinSliceSize) {
    //             consumed_size = required;
    //             best_fit_it->offset = consumed_offset + required;
    //             best_fit_it->size -= required;
    //         } else {
    //             free_blocks_.erase(best_fit_it);
    //         }
    //
    //         ID3D12Resource* resource = nullptr;
    //         DXASSERT(device_->CreatePlacedResource(heap_, aligned_off, &desc, initial_state, clear_value, IID_PPV_ARGS(&resource)));
    //         active_allocs_.emplace(resource, FreeBlock { .offset = consumed_offset, .size = consumed_size });
    //         return resource;
    //     }
    //
    //     void FreeRange(uint64_t offset, uint64_t size) {
    //         auto next_it = std::ranges::lower_bound(free_blocks_, offset, {}, &FreeBlock::offset);
    //         const bool merge_prev = (next_it != free_blocks_.begin()) && (std::prev(next_it)->offset + std::prev(next_it)->size == offset);
    //         const bool merge_next = (next_it != free_blocks_.end()) && (offset + size == next_it->offset);
    //
    //         if (merge_prev && merge_next) {
    //             std::prev(next_it)->size += size + next_it->size;
    //             free_blocks_.erase(next_it);
    //         } else if (merge_prev) {
    //             std::prev(next_it)->size += size;
    //         } else if (merge_next) {
    //             next_it->offset = offset;
    //             next_it->size += size;
    //         } else {
    //             free_blocks_.insert(next_it, FreeBlock { .offset = offset, .size = size });
    //         }
    //     }
    // public:
    //     NO_COPY_MOVE(BestFitHeapMap);
    //
    //     void Reclaim(ID3D12Resource* resource) {
    //         if (resource == nullptr) return;
    //         auto it = active_allocs_.find(resource);
    //         if (it == active_allocs_.end()) LFATAL("{}: resource not found in active allocations", map_name_);
    //         const FreeBlock range = it->second;
    //         active_allocs_.erase(it);
    //         resource->Release();
    //         FreeRange(range.offset, range.size);
    //     }
    //
    //     uint64_t GetCapacity() const { return capacity_; }
    // };
    //
    // class BufferResourceMap : public BestFitHeapMap {
    // public:
    //     BufferResourceMap(DXDevice& device, ID3D12Heap* heap, uint64_t base_offset, uint64_t capacity, const char* map_name = "BufferResourceMap")
    //         : BestFitHeapMap(device, heap, base_offset, capacity, map_name) {}
    //
    //     ID3D12Resource* Allocate(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES initial_state) {
    //         if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
    //             LFATAL("{} only allocates BUFFER resources, got dimension {}", map_name_, static_cast<uint32_t>(desc.Dimension));
    //         }
    //         return AllocatePlaced(desc, initial_state, nullptr);
    //     }
    // };
    //
    // class TextureResourceMap : public BestFitHeapMap {
    // public:
    //     TextureResourceMap(DXDevice& device, ID3D12Heap* heap, uint64_t base_offset, uint64_t capacity, const char* map_name = "TextureResourceMap")
    //         : BestFitHeapMap(device, heap, base_offset, capacity, map_name) {}
    //
    //     ID3D12Resource* Allocate(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES initial_state = D3D12_RESOURCE_STATE_COMMON, const D3D12_CLEAR_VALUE* clear_value = nullptr) {
    //         if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
    //             LFATAL("{} cannot allocate BUFFER resources", map_name_);
    //         }
    //         return AllocatePlaced(desc, initial_state, clear_value);
    //     }
    // };


    class NonIntrusiveVirtualTLSFAllocator {
        uint64_t capacity_;
        uint64_t min_slice_;
        uint64_t used_ {};

        uint64_t fl_begin_;
        uint64_t fl_end_;
        uint64_t sl_;

        uint64_t fl_bitmap_ = 0;
        uint32_t sl_bitmap_[48]{};

        struct Bucket {
            uint64_t offset;
            uint64_t size;
            bool is_free;
            std::list<std::list<Bucket>::iterator>::iterator free_it;
        };
        std::list<Bucket> all_;
        std::list<std::list<Bucket>::iterator> free_buckets_[48][32];
    public:
        NonIntrusiveVirtualTLSFAllocator(uint64_t capacity, uint64_t min_slice, uint64_t sl) : capacity_(capacity), min_slice_(min_slice), sl_(sl) {
            fl_begin_ = std::bit_width(min_slice_) + sl_;
            fl_end_ = std::bit_width(capacity_) - 1;
            Reset();
        }

        void Reset() {
            used_ = 0;
            while (fl_bitmap_ != 0) {
                uint64_t fl = std::countr_zero(fl_bitmap_);
                uint32_t sl_map = sl_bitmap_[fl];
                while (sl_map != 0) {
                    uint64_t sl = std::countr_zero(sl_map);
                    free_buckets_[fl][sl].clear();
                    sl_map &= ~(1u << sl);
                }
                sl_bitmap_[fl] = 0;
                fl_bitmap_ &= ~(1ULL << fl);
            }
            all_.clear();

            auto init_it = all_.insert(all_.end(), { .offset = 0, .size = capacity_, .is_free = true });
            uint64_t fl = std::bit_width(capacity_) - 1;
            uint64_t sk = 1ULL << fl;
            uint64_t sl_idx = (capacity_ - sk) / (sk >> sl_);
            auto& buckets = free_buckets_[fl][sl_idx];
            buckets.push_front(init_it);
            init_it->free_it = buckets.begin();
            sl_bitmap_[fl] |= (1u << sl_idx);
            fl_bitmap_ |= (1ULL << fl);
        }

        struct AllocInfo {
            std::list<Bucket>::iterator handle;

            uint64_t GetOffset() const {
                return handle->offset;
            }

            uint64_t GetSize() const {
                return handle->size;
            }
        };

        std::optional<AllocInfo> Allocate(uint64_t alignment, uint64_t size) {
            if (size == 0) return std::nullopt;
            if (alignment < min_slice_) alignment = min_slice_;
            uint64_t alloc_size = (size + min_slice_ - 1) / min_slice_ * min_slice_;
            uint64_t aligned = alloc_size + (alignment - min_slice_);
            uint64_t req_fl = std::bit_width(aligned) - 1;
            if (req_fl > fl_end_) return std::nullopt;
            uint64_t k = 1ULL << req_fl;
            uint64_t slice = k >> sl_;
            uint64_t req_sl = (aligned - k + slice - 1) / slice;
            if (req_sl == (1ULL << sl_)) {
                req_fl++;
                req_sl = 0;
                if (req_fl > fl_end_) return std::nullopt;
            }

            uint64_t match_fl = req_fl;
            uint32_t sl_mask = sl_bitmap_[req_fl] >> req_sl;
            uint64_t match_sl = 0;
            if (sl_mask != 0) {
                match_sl = std::countr_zero(sl_mask) + req_sl;
            } else {
                if (req_fl + 1 > fl_end_) return std::nullopt;
                uint64_t fl_mask = fl_bitmap_ >> (req_fl + 1);
                if (fl_mask == 0) return std::nullopt;
                match_fl = std::countr_zero(fl_mask) + (req_fl + 1);
                if (match_fl > fl_end_) return std::nullopt;
                match_sl = std::countr_zero(sl_bitmap_[match_fl]);
            }
            auto& buckets = free_buckets_[match_fl][match_sl];
            auto alloc_it = buckets.front();
            buckets.pop_front();
            alloc_it->is_free = false;
            if (buckets.empty()) {
                sl_bitmap_[match_fl] &= ~(1u << match_sl);
                if (sl_bitmap_[match_fl] == 0) {
                    fl_bitmap_ &= ~(1ULL << match_fl);
                }
            }
            uint64_t aligned_offset = (alloc_it->offset + alignment - 1) / alignment * alignment;
            uint64_t prev = aligned_offset - alloc_it->offset, after = alloc_it->size - prev - alloc_size;
            if (prev != 0) {
                uint64_t save_fl = std::bit_width(prev) - 1;
                uint64_t sk = 1ULL << save_fl;
                uint64_t save_slice = sk >> sl_;
                uint64_t save_sl = (prev - sk) / save_slice;
                auto prev_it = all_.insert(alloc_it, { .offset = alloc_it->offset, .size = prev, .is_free = true });
                free_buckets_[save_fl][save_sl].push_front(prev_it);
                prev_it->free_it = free_buckets_[save_fl][save_sl].begin();
                sl_bitmap_[save_fl] |= (1u << save_sl);
                fl_bitmap_ |= (1ULL << save_fl);
            }

            if (after != 0) {
                uint64_t save_fl = std::bit_width(after) - 1;
                uint64_t sk = 1ULL << save_fl;
                uint64_t save_slice = sk >> sl_;
                uint64_t save_sl = (after - sk) / save_slice;
                auto after_it = all_.insert(std::next(alloc_it), { .offset = alloc_it->offset + prev + alloc_size, .size = after, .is_free = true });
                free_buckets_[save_fl][save_sl].push_front(after_it);
                after_it->free_it = free_buckets_[save_fl][save_sl].begin();
                sl_bitmap_[save_fl] |= (1u << save_sl);
                fl_bitmap_ |= (1ULL << save_fl);
            }
            alloc_it->offset = aligned_offset;
            alloc_it->size = alloc_size;
            used_ += alloc_size;
            return AllocInfo { alloc_it };
        }

        void Reclaim(const AllocInfo& ai) {
            used_ = used_ >= ai.handle->size ? (used_ - ai.handle->size) : 0;
            auto remove_free = [&](const auto it) {
                uint64_t fl = std::bit_width(it->size) - 1;
                uint64_t sk = 1ULL << fl;
                uint64_t sl = (it->size - sk) / (sk >> sl_);

                auto& buckets = free_buckets_[fl][sl];
                buckets.erase(it->free_it);
                it->is_free = false;

                if (buckets.empty()) {
                    sl_bitmap_[fl] &= ~(1u << sl);
                    if (sl_bitmap_[fl] == 0) {
                        fl_bitmap_ &= ~(1ULL << fl);
                    }
                }
            };

            if (ai.handle != all_.begin()) {
                auto prev_it = std::prev(ai.handle);
                if (prev_it->is_free) {
                    remove_free(prev_it);
                    ai.handle->offset = prev_it->offset;
                    ai.handle->size += prev_it->size;
                    all_.erase(prev_it);
                }
            }
            if (auto next_it = std::next(ai.handle); next_it != all_.end()) {
                if (next_it->is_free) {
                    remove_free(next_it);
                    ai.handle->size += next_it->size;
                    all_.erase(next_it);
                }
            }

            uint64_t fl = std::bit_width(ai.handle->size) - 1;
            uint64_t sk = 1ULL << fl;
            uint64_t sl = (ai.handle->size - sk) / (sk >> sl_);

            auto& buckets = free_buckets_[fl][sl];
            buckets.push_front(ai.handle);
            ai.handle->is_free = true;
            ai.handle->free_it = buckets.begin();

            sl_bitmap_[fl] |= (1u << sl);
            fl_bitmap_ |= (1ULL << fl);
        }

        uint64_t GetCapacity() const noexcept { return capacity_; }
        uint64_t GetUsed() const noexcept { return used_; }
        uint64_t GetAvailable() const noexcept { return capacity_ - used_; }
    };


    class VirtualLinearAllocator {
        uint64_t capacity_;
        uint64_t alloc_index_ {};
    public:
        VirtualLinearAllocator(uint64_t capacity) : capacity_(capacity) {}
        VirtualLinearAllocator(const VirtualLinearAllocator&) = delete;
        VirtualLinearAllocator(VirtualLinearAllocator&& other) noexcept : capacity_(other.capacity_), alloc_index_(other.alloc_index_) {}
        NO_COPY_MOVE_ASSIGNOP(VirtualLinearAllocator);

        struct AllocInfo {
            uint64_t offset;
            uint64_t size;

            uint64_t GetOffset() const {
                return offset;
            }

            uint64_t GetSize() const {
                return size;
            }
        };

        AllocInfo Allocate(uint64_t alignment, uint64_t size) {
            uint64_t aligned_offset = (alloc_index_ + alignment - 1) / alignment * alignment;
            if (aligned_offset + size > capacity_) return { .offset = 0, .size = 0 };
            AllocInfo result { .offset = aligned_offset, .size = size };
            alloc_index_ = aligned_offset + size;
            return result;
        }

        void Reclaim(const AllocInfo& ai) {}

        void Reset() {
            alloc_index_ = 0;
        }
    };

    class VirtualRingBufferAllocator {
        uint64_t capacity_;
        uint64_t head_ {};
        uint64_t tail_ {};
        uint64_t used_ {};
    public:
        explicit VirtualRingBufferAllocator(uint64_t capacity) : capacity_(capacity) {}
        VirtualRingBufferAllocator(const VirtualRingBufferAllocator&) = delete;
        VirtualRingBufferAllocator(VirtualRingBufferAllocator&& other) noexcept
            : capacity_(other.capacity_),
              head_(std::exchange(other.head_, 0)),
              tail_(std::exchange(other.tail_, 0)),
              used_(std::exchange(other.used_, 0)) {}
        NO_COPY_MOVE_ASSIGNOP(VirtualRingBufferAllocator);

        struct AllocInfo {
            uint64_t offset {};
            uint64_t size {};
            uint64_t consumed {};

            uint64_t GetOffset() const { return offset; }
            uint64_t GetSize() const { return size; }
            uint64_t GetConsumed() const { return consumed; }
            bool Valid() const { return size != 0; }
        };

        AllocInfo Allocate(uint64_t alignment, uint64_t size) {
            if (size == 0 || size > capacity_) return {};
            if (used_ == 0) head_ = tail_ = 0;

            const uint64_t aligned_tail = (tail_ + alignment - 1) / alignment * alignment;
            if (aligned_tail + size <= capacity_) {
                const uint64_t consumed = (aligned_tail - tail_) + size;
                if (used_ + consumed > capacity_) return {};
                tail_ = (aligned_tail + size) % capacity_;
                used_ += consumed;
                return { .offset = aligned_tail, .size = size, .consumed = consumed };
            }

            const uint64_t consumed = (capacity_ - tail_) + size;
            if (used_ + consumed > capacity_) return {};
            tail_ = size % capacity_;
            used_ += consumed;
            return { .offset = 0, .size = size, .consumed = consumed };
        }

        void Reclaim(const AllocInfo& ai) {
            if (ai.consumed == 0) return;
            head_ = (head_ + ai.consumed) % capacity_;
            used_ = (used_ >= ai.consumed) ? (used_ - ai.consumed) : 0;
            if (used_ == 0) head_ = tail_ = 0;
        }

        void Reset() { head_ = tail_ = used_ = 0; }
        uint64_t Used() const { return used_; }
        uint64_t Available() const { return capacity_ - used_; }
        uint64_t Capacity() const { return capacity_; }
    };



}

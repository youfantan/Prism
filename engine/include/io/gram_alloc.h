#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "../render/framework.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"

namespace Prism {
    struct TopGRAMProfile {
        uint64_t persist_buffer_size;
        uint64_t persist_texture_size;
        uint64_t per_frame_transient_size;
        uint64_t upload_size;
        uint64_t readback_size;
        uint64_t buffer_count;
    };

    class TopGRAMAllocator {
        DXDevice& device_;
        TopGRAMProfile profile_;
        ComPtr<ID3D12Heap> persist_buffer_heap_;
        ComPtr<ID3D12Heap> persist_texture_heap_;
        std::vector<ComPtr<ID3D12Heap>> transient_heaps_;
        ComPtr<ID3D12Heap> upload_heap_;
        ComPtr<ID3D12Heap> readback_heap_;

        ComPtr<ID3D12Heap> CreateHeap(D3D12_HEAP_TYPE type, uint64_t size, D3D12_HEAP_FLAGS flags) {
            ComPtr<ID3D12Heap> heap;
            if (size == 0) return heap;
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
    public:
        TopGRAMAllocator(DXDevice& device, const TopGRAMProfile& profile)
            : device_(device), profile_(profile) {
            D3D12_FEATURE_DATA_D3D12_OPTIONS options {};
            DXASSERT(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options)));
            if (options.ResourceHeapTier < D3D12_RESOURCE_HEAP_TIER_2) {
                LFATAL("TopGRAMAllocator requires D3D12_RESOURCE_HEAP_TIER_2");
            }
            persist_buffer_heap_ = CreateHeap(D3D12_HEAP_TYPE_DEFAULT, profile_.persist_buffer_size, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS);
            persist_texture_heap_ = CreateHeap(D3D12_HEAP_TYPE_DEFAULT, profile_.persist_texture_size, D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES);
            upload_heap_ = CreateHeap(D3D12_HEAP_TYPE_UPLOAD, profile_.upload_size, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS);
            readback_heap_ = CreateHeap(D3D12_HEAP_TYPE_READBACK, profile_.readback_size, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS);
            transient_heaps_.reserve(profile.buffer_count);
            for (uint32_t i = 0; i < profile.buffer_count; ++i) {
                transient_heaps_.push_back(CreateHeap(D3D12_HEAP_TYPE_DEFAULT, profile_.per_frame_transient_size, D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES));
            }
        }
        NO_COPY_MOVE(TopGRAMAllocator);

        DXDevice& GetDevice() const { return device_; }
        const TopGRAMProfile& GetProfile() const { return profile_; }

        ID3D12Heap* GetPersistBufferHeap() const { return persist_buffer_heap_.Get(); }
        ID3D12Heap* GetPersistTextureHeap() const { return persist_texture_heap_.Get(); }
        ID3D12Heap* GetUploadHeap() const { return upload_heap_.Get(); }
        ID3D12Heap* GetReadbackHeap() const { return readback_heap_.Get(); }
        ID3D12Heap* GetTransientHeap(uint64_t buffer_idx) const { return transient_heaps_[buffer_idx].Get(); }
        uint64_t GetTransientHeapCount() const { return transient_heaps_.size(); }
    };

    class BestFitHeapMap {
    protected:
        constexpr static uint64_t kMinSliceSize = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;

        struct FreeBlock {
            uint64_t offset;
            uint64_t size;
        };

        DXDevice& device_;
        ID3D12Heap* heap_;
        uint64_t base_offset_;
        uint64_t capacity_;
        const char* map_name_;
        std::vector<FreeBlock> free_blocks_;
        std::map<ID3D12Resource*, FreeBlock> active_allocs_;

        BestFitHeapMap(DXDevice& device, ID3D12Heap* heap, uint64_t base_offset, uint64_t capacity, const char* map_name)
            : device_(device), heap_(heap), base_offset_(base_offset), capacity_(capacity), map_name_(map_name) {
            if (capacity_ > 0) free_blocks_.emplace_back(base_offset_, capacity_);
        }

        ID3D12Resource* AllocatePlaced(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE* clear_value) {
            const auto info = device_->GetResourceAllocationInfo(0, 1, &desc);
            if (info.SizeInBytes == UINT64_MAX) {
                LFATAL("{}: invalid D3D12_RESOURCE_DESC for GetResourceAllocationInfo", map_name_);
            }
            const uint64_t align = info.Alignment ? info.Alignment : D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
            auto calc_aligned = [align, sz = info.SizeInBytes](uint64_t blk_offset) -> std::pair<uint64_t, uint64_t> {
                const uint64_t aligned_off = ((blk_offset + align - 1) / align) * align;
                return { aligned_off, (aligned_off - blk_offset) + sz };
            };

            auto best_fit_it = free_blocks_.end();
            for (auto it = free_blocks_.begin(); it != free_blocks_.end(); ++it) {
                const auto [_, required] = calc_aligned(it->offset);
                if (required <= it->size) {
                    if (best_fit_it == free_blocks_.end() || best_fit_it->size > it->size) best_fit_it = it;
                }
            }
            if (best_fit_it == free_blocks_.end()) {
                LFATAL("{} out of GRAM (capacity {} bytes, requested {} bytes)", map_name_, capacity_, info.SizeInBytes);
            }

            const uint64_t consumed_offset = best_fit_it->offset;
            const auto [aligned_off, required] = calc_aligned(consumed_offset);
            uint64_t consumed_size = best_fit_it->size;
            if (best_fit_it->size - required >= kMinSliceSize) {
                consumed_size = required;
                best_fit_it->offset = consumed_offset + required;
                best_fit_it->size -= required;
            } else {
                free_blocks_.erase(best_fit_it);
            }

            ID3D12Resource* resource = nullptr;
            DXASSERT(device_->CreatePlacedResource(heap_, aligned_off, &desc, initial_state, clear_value, IID_PPV_ARGS(&resource)));
            active_allocs_.emplace(resource, FreeBlock { .offset = consumed_offset, .size = consumed_size });
            return resource;
        }

        void FreeRange(uint64_t offset, uint64_t size) {
            auto next_it = std::ranges::lower_bound(free_blocks_, offset, {}, &FreeBlock::offset);
            const bool merge_prev = (next_it != free_blocks_.begin()) && (std::prev(next_it)->offset + std::prev(next_it)->size == offset);
            const bool merge_next = (next_it != free_blocks_.end()) && (offset + size == next_it->offset);

            if (merge_prev && merge_next) {
                std::prev(next_it)->size += size + next_it->size;
                free_blocks_.erase(next_it);
            } else if (merge_prev) {
                std::prev(next_it)->size += size;
            } else if (merge_next) {
                next_it->offset = offset;
                next_it->size += size;
            } else {
                free_blocks_.insert(next_it, FreeBlock { .offset = offset, .size = size });
            }
        }
    public:
        NO_COPY_MOVE(BestFitHeapMap);

        void Reclaim(ID3D12Resource* resource) {
            if (resource == nullptr) return;
            auto it = active_allocs_.find(resource);
            if (it == active_allocs_.end()) LFATAL("{}: resource not found in active allocations", map_name_);
            const FreeBlock range = it->second;
            active_allocs_.erase(it);
            resource->Release();
            FreeRange(range.offset, range.size);
        }

        uint64_t GetCapacity() const { return capacity_; }
    };

    class BufferResourceMap : public BestFitHeapMap {
    public:
        BufferResourceMap(DXDevice& device, ID3D12Heap* heap, uint64_t base_offset, uint64_t capacity, const char* map_name = "BufferResourceMap")
            : BestFitHeapMap(device, heap, base_offset, capacity, map_name) {}

        ID3D12Resource* Allocate(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES initial_state) {
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
                LFATAL("{} only allocates BUFFER resources, got dimension {}", map_name_, static_cast<uint32_t>(desc.Dimension));
            }
            return AllocatePlaced(desc, initial_state, nullptr);
        }
    };

    class TextureResourceMap : public BestFitHeapMap {
    public:
        TextureResourceMap(DXDevice& device, ID3D12Heap* heap, uint64_t base_offset, uint64_t capacity, const char* map_name = "TextureResourceMap")
            : BestFitHeapMap(device, heap, base_offset, capacity, map_name) {}

        ID3D12Resource* Allocate(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES initial_state = D3D12_RESOURCE_STATE_COMMON, const D3D12_CLEAR_VALUE* clear_value = nullptr) {
            if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
                LFATAL("{} cannot allocate BUFFER resources", map_name_);
            }
            return AllocatePlaced(desc, initial_state, clear_value);
        }
    };
}

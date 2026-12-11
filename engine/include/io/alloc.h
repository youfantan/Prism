#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <typeinfo>
#include <utility>

#include "../utils.h"
#include "../render/framework.h"

namespace Prism {
    struct HeapAllocator {
        HeapAllocator() = default;
        HeapAllocator(const HeapAllocator&) = default;
        HeapAllocator(HeapAllocator&&) = default;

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

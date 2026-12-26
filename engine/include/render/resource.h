#pragma once

#include <bitset>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "context.h"
#include "sync.h"
#include "../types.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"
#include "../io/alloc.h"
#include "../unicmd/unicmds.h"
#include "../unicmd/unicmd_types_transpiler_d3d12.h"

namespace Prism
{
    enum class ResourceMemoryType {
        UPLOAD,
        REMOTE,
        READBACK,
        HOSTED_UPLOAD,
        HOSTED_REMOTE,
        HOSTED_READBACK,
    };

    constexpr bool IsRemoteMemory(ResourceMemoryType mt) noexcept {
        return mt == ResourceMemoryType::REMOTE || mt == ResourceMemoryType::HOSTED_REMOTE;
    }

    enum class ResourceLifetimeType : uint8_t {
        PERSIST,
        TRANSIENT,
    };

    enum class UniResourceAccess : uint8_t {
        NONE,
        READ,
        WRITE,
        READWRITE
    };

    enum class CopyType : uint8_t {
        UPLOAD,
        COPY,
        READBACK
    };

    struct VirtualResource {
        const std::string alias;
        const D3D12_RESOURCE_DESC desc;
        const ResourceLifetimeType lifetime_type;
        const ResourceMemoryType mem_type;
        const std::optional<D3D12_CLEAR_VALUE> clear_value;
        const uint32_t layers;
        UniResourceStates init_state;
        std::array<UniResourceStates, kMaxLayers> track_states;
        std::array<ID3D12Resource*, kMaxLayers> d3d12_resources;

        VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type, uint32_t layers, UniResourceStates initial_states = UniResourceStates::COMMON, std::optional<D3D12_CLEAR_VALUE>&& clear_value = std::nullopt);
        VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type, uint32_t layers, UniResourceStates initial_states, const std::vector<ID3D12Resource*>& resources);
        VirtualResource(const std::string& alias);

        NO_COPY_MOVE(VirtualResource);
        UniResourceStates& GetTrackStates(uint32_t i);
        const UniResourceStates& GetTrackStates(uint32_t i) const;
        uint64_t GetGraphicsFenceValue(uint32_t i) const;
        uint64_t GetCopyFenceValue(uint32_t i) const;
        uint64_t GetComputeFenceValue(uint32_t i) const;
        void SetGraphicsFenceValue(uint64_t val, uint32_t i);
        void SetCopyFenceValue(uint64_t val, uint32_t i);
        void SetComputeFenceValue(uint64_t val, uint32_t i);
        ID3D12Resource* GetResourcePtr(uint32_t layer);
        const ID3D12Resource* GetResourcePtr(uint32_t layer) const;
        void* GetMapped(uint32_t layer) const;
        bool Instanced() const;
        operator bool() const;
        bool operator==(const VirtualResource& other) const;
    private:
        bool instanced;
        std::array<void*, kMaxLayers> mapped {};
        std::array<std::atomic<uint64_t>, kMaxLayers> graphics_fence_values;
        std::array<std::atomic<uint64_t>, kMaxLayers> copy_fence_values;
        std::array<std::atomic<uint64_t>, kMaxLayers> compute_fence_values;
        friend class TransientResourceMap;
        friend class ResourceManager;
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
        explicit CommonDXAllocator(DXDevice& device) : device_(device) {}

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

        void ReclaimUpload(ID3D12Resource* resource) { if (resource != nullptr) resource->Release(); }
        void ReclaimRemote(ID3D12Resource* resource) { if (resource != nullptr) resource->Release(); }
        void ReclaimReadback(ID3D12Resource* resource) { if (resource != nullptr) resource->Release(); }
    };

    constexpr static uint64_t ResourcesCountHint = 128;

    class ResourceManager {
    public:
        using RAMAllocator = FixedPoolAllocator<HeapAllocator, VirtualResource, ResourcesCountHint>;
        using ResAllocator = CommonDXAllocator;
    private:
        FenceSet& fences_;
        RenderContext& rctx_;
        RAMAllocator ram_allocator_;
        ResAllocator res_allocator_;
        std::deque<VirtualResourceHandle> resource_handles_;
        std::deque<VirtualResourceHandle> dying_resources_;
        std::mutex mtx_;

        void CleanResourceUnlocked();

    public:
        ResourceManager(FenceSet& fences, RenderContext& rctx, RAMAllocator&& ram_alloc, ResAllocator&& res_alloc);
        NO_COPY_MOVE(ResourceManager);

        static D3D12_RESOURCE_DESC BufferDesc(uint64_t bytes, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);
        static D3D12_RESOURCE_DESC Texture2DDesc(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t mip_levels = 1, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);

        VirtualResourceHandle HostResource(const std::string& alias,
            const std::vector<ID3D12Resource*>& resources, UniResourceStates initial_states,
            ResourceMemoryType mem_type, ResourceLifetimeType lifetime_type = ResourceLifetimeType::PERSIST);
        VirtualResourceHandle DeclareResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type,
            uint32_t layers, UniResourceStates initial_states = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE>&& clear_value = std::nullopt);
        std::optional<VirtualResourceHandle> FindResourceByAlias(const std::string& alias);
        VirtualResourceHandle InstancingResource(VirtualResourceHandle res);
        bool IsResourceIdle(VirtualResourceHandle handle) const;
        uint64_t CalcResourceSize(const D3D12_RESOURCE_DESC& desc, uint32_t layers = 1) const;
        void DestroyResource(VirtualResourceHandle res);
        void CleanResource();
        RAMAllocator& GetRAMAllocator();
        ResAllocator& GetGRAMAllocator();
        ~ResourceManager();

        friend UploadRingBuffer;
        friend ResidencyManager;
    };

    constexpr static uint64_t kTransientResourceMapBlockSizeHint = 1024;

    class TransientResourceMap {
    public:
        constexpr static uint64_t kMinSliceSize = 64 * 1024;

        struct TransientUsage {
            uint64_t size;
            uint64_t alignment;
            uint64_t first_pass;
            uint64_t last_pass;
            VirtualResourceHandle resource;
        };

        struct TransientAllocateInfo {
            uint64_t begin_pass;
            uint64_t end_pass;
            uint64_t offset;
            uint64_t size;
            VirtualResourceHandle resource;
            std::vector<UniResourceAliasingBarrier> aliasing_barriers {};
        };
    private:
        DXDevice& device_;
        uint64_t capacity_;
        ComPtr<ID3D12Heap> heap_;

        struct FreeBlock {
            uint64_t offset;
            uint64_t size;
        };

        struct DeadBlock {
            uint64_t beg;
            uint64_t end;
            VirtualResourceHandle owner;
        };

        std::vector<FreeBlock> free_blocks_;
        std::vector<DeadBlock> dead_blocks_;
        std::map<VirtualResourceHandle, TransientUsage> usages_;
        std::vector<TransientAllocateInfo> alloc_infos_;

    public:
        TransientResourceMap(DXDevice& device, uint64_t capacity);
        TransientResourceMap(const TransientResourceMap&) = delete;
        TransientResourceMap(TransientResourceMap&& other) noexcept;
        NO_COPY_MOVE_ASSIGNOP(TransientResourceMap);

        void UpdatePassUsage(VirtualResourceHandle h, uint64_t pass_id);
        const std::vector<TransientAllocateInfo>& GetAllocateInfos() const;
        void Reset();
        std::string OutputDebugMap(uint64_t passes) const;
        ID3D12Resource* CreatePlacedResource(const TransientAllocateInfo& ai);
        ID3D12Heap* GetHeap() const;
        void Build(uint64_t passes);
    };

    class BindlessHeap {
        DXDevice& device_;
        ComPtr<ID3D12DescriptorHeap> heap_;
        uint32_t total_;
        uint32_t increment_;
        uint32_t alloc_index_ {};
        mutable std::mutex mtx_;

        enum class HandleState {
            Unbound,
            Bound,
        };

        struct PlacedHandle {
            HandleState state { HandleState::Unbound };
            VirtualResourceHandle res {};
            uint64_t heap_offset_ { kInvalidU64 };
        };

        std::vector<PlacedHandle> handles_;

    public:
        using Handle = uint64_t;

        BindlessHeap(DXDevice& device, uint32_t size);
        Handle AllocateHandle(VirtualResourceHandle res);
        Handle AllocateRange(uint32_t count);
        Handle BindHandle(Handle h, VirtualResourceHandle res);
        void EvictHandle(Handle h);
        VirtualResourceHandle GetResourceHandle(Handle h) const;
        uint32_t GetDescriptorIndex(Handle h, uint32_t layer = 0) const;
        ID3D12DescriptorHeap* operator->() const;
        operator ID3D12DescriptorHeap*() const;
        std::optional<D3D12_CPU_DESCRIPTOR_HANDLE> GetCPUHandle(Handle h, uint64_t i);
        std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> GetGPUHandle(Handle h, uint64_t i) const;
        ~BindlessHeap() = default;
    };

    template<D3D12_DESCRIPTOR_HEAP_TYPE Type>
    class DescriptorsHeap {
        DXDevice& device_;
        RenderContext& ctx_;
        ComPtr<ID3D12DescriptorHeap> heap_;
        uint64_t size_;
        uint64_t increment_;
        uint64_t alloc_index_;
        struct InternalHandle {
            VirtualResourceHandle vrs;
            uint64_t real_offset;
            ID3D12Resource* instanced_ptr { nullptr };
        };
        std::vector<InternalHandle> handles_;
    public:
        using Handle = uint64_t;

        DescriptorsHeap(DXDevice& device, RenderContext& ctx, uint64_t size)
        : device_(device), ctx_(ctx), size_(size), alloc_index_() {
            D3D12_DESCRIPTOR_HEAP_DESC desc {
                .Type = Type,
                .NumDescriptors = static_cast<uint32_t>(size),
                .Flags = (Type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || Type == D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER)
                    ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
                    : D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
                .NodeMask = 0
            };
            DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
            increment_ = device_->GetDescriptorHandleIncrementSize(Type);
        }

        Handle BindHandle(VirtualResourceHandle handle) {
            handles_.push_back({ handle, alloc_index_, nullptr });
            alloc_index_ += handle->layers;
            return handles_.size() - 1;
        }

        void InstancingHandle(const std::vector<Handle>& handles) {
            for (auto handle : handles) {
                auto& ih = handles_[handle];
                if (ih.vrs == nullptr) {
                    LFATAL("cannot instancing descriptor because its virtual resource handle is null");
                }
                if (!ih.vrs->Instanced()) {
                    LFATAL("cannot instancing descriptor(resource aliasing '{}') because its real handle not instanced yet", ih.vrs->alias);
                }
                if (ih.instanced_ptr == ih.vrs->GetResourcePtr(0)) continue;
                D3D12_CPU_DESCRIPTOR_HANDLE ch = heap_->GetCPUDescriptorHandleForHeapStart();
                ch.ptr += ih.real_offset * increment_;
                for (uint32_t i = 0; i < ih.vrs->layers; ++i, ch.ptr += increment_) {
                    if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) {
                        device_->CreateShaderResourceView(ih.vrs->GetResourcePtr(i), nullptr, ch);
                    } else if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) {
                        device_->CreateRenderTargetView(ih.vrs->GetResourcePtr(i), nullptr, ch);
                    } else if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV) {
                        device_->CreateDepthStencilView(ih.vrs->GetResourcePtr(i), nullptr, ch);
                    } else {
                        static_assert(Type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
                            || Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV
                            || Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
                            "unsupported descriptor heap type for InstancingHandle");
                    }
                }
                ih.instanced_ptr = ih.vrs->GetResourcePtr(0);
            }
        }

        uint32_t GetDescriptorIndex(Handle handle, uint64_t n = std::numeric_limits<uint64_t>::max()) const {
            const InternalHandle& ih = handles_[handle];
            uint64_t real_offset = ih.real_offset;
            if (ih.vrs->layers > 1) {
                real_offset += (n == std::numeric_limits<uint64_t>::max()) ? ctx_.GetBufferIndex() : n;
            }
            return static_cast<uint32_t>(real_offset);
        }

        D3D12_CPU_DESCRIPTOR_HANDLE GetCPUHandle(Handle handle, uint64_t n = std::numeric_limits<uint64_t>::max()) const {
            auto h = heap_->GetCPUDescriptorHandleForHeapStart();
            h.ptr += increment_ * GetDescriptorIndex(handle, n);
            return h;
        }

        D3D12_GPU_DESCRIPTOR_HANDLE GetGPUHandle(Handle handle, uint64_t n = std::numeric_limits<uint64_t>::max()) const {
            auto h = heap_->GetGPUDescriptorHandleForHeapStart();
            h.ptr += increment_ * GetDescriptorIndex(handle, n);
            return h;
        }

        VirtualResourceHandle GetResourceHandle(Handle h) {
            return handles_[h].vrs;
        }

        ID3D12DescriptorHeap* operator->() const {
            return heap_.Get();
        }

        operator ID3D12DescriptorHeap*() const {
            return heap_.Get();
        }
    };
}

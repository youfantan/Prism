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
#include "../io/gram_alloc.h"
#include "sync.h"
#include "../types.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"
#include "../io/ram_alloc.h"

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
        RESIDENCY,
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

    constexpr static uint64_t ResourcesCountHint = 128;

    class ResourceManager {
    public:
        using RAMAllocator = FixedPoolAllocator<HeapAllocator, VirtualResource>;
    private:
        class GCWorker {
            ResourceManager& mgr_;
        public:
            explicit GCWorker(ResourceManager& mgr) : mgr_(mgr) {}
            GCWorker(const GCWorker&) = delete;
            GCWorker(GCWorker&& other) noexcept : mgr_(other.mgr_) {}
            NO_COPY_MOVE_ASSIGNOP(GCWorker);
            void Dispatch();
            ~GCWorker() = default;
        };

        FenceSet& fences_;
        RenderContext& rctx_;
        TopGRAMAllocator& top_gram_;
        WorkerGroup& wg_;
        RAMAllocator ram_allocator_;
        BufferResourceMap persist_buffer_map_;
        TextureResourceMap persist_texture_map_;
        BufferResourceMap residency_buffer_map_;
        TextureResourceMap residency_texture_map_;
        BufferResourceMap upload_buffer_map_;
        BufferResourceMap readback_buffer_map_;
        std::deque<VirtualResourceHandle> resource_handles_;
        std::deque<VirtualResourceHandle> dying_resources_;
        std::mutex mtx_;
        WorkerGroup::DispatchableHandle<GCWorker> gc_handle_;

        void CleanResourceUnlocked();

    public:
        ResourceManager(FenceSet& fences, RenderContext& rctx, TopGRAMAllocator& top_gram, WorkerGroup& wg, uint64_t resources_hint,
            uint64_t persist_buffer_size, uint64_t persist_texture_size,
            uint64_t residency_buffer_size, uint64_t residency_texture_size);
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
        TopGRAMAllocator& GetTopGRAMAllocator() const;
        uint64_t GetPersistBufferBudget() const;
        uint64_t GetPersistTextureBudget() const;
        uint64_t GetResidencyBufferBudget() const;
        uint64_t GetResidencyTextureBudget() const;
        ~ResourceManager();

        friend UploadRingBuffer;
        friend ResidencyManager;
    };


    class ConstantResourceMap {
        ResourceManager& res_mgr_;
        uint64_t capacity_;
        VirtualResourceHandle buffer_res_ { nullptr };
        uint8_t* mapped_ptr_ { nullptr };
        uint64_t cursor_ { 0 };
    public:
        struct Allocation {
            VirtualResourceHandle resource;
            uint64_t offset;
            void* ptr;
        };

        ConstantResourceMap(ResourceManager& res_mgr, const std::string& alias, uint64_t capacity);
        ConstantResourceMap(const ConstantResourceMap&) = delete;
        ConstantResourceMap(ConstantResourceMap&& other) noexcept;
        NO_COPY_MOVE_ASSIGNOP(ConstantResourceMap);

        Allocation Allocate(uint64_t bytes, uint64_t alignment = 256);
        void Reset();
        uint64_t Used() const;
        uint64_t Capacity() const;
        ~ConstantResourceMap();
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
        ID3D12Heap* heap_;
        uint64_t capacity_;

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
        TransientResourceMap(DXDevice& device, ID3D12Heap* heap, uint64_t capacity);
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

    constexpr DXGI_FORMAT ToDSVFormat(DXGI_FORMAT fmt) noexcept {
        switch (fmt) {
            case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_D32_FLOAT;
            case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_D16_UNORM;
            case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_D24_UNORM_S8_UINT;
            case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            default: return fmt;
        }
    }

    constexpr DXGI_FORMAT ToDepthSRVFormat(DXGI_FORMAT fmt) noexcept {
        switch (fmt) {
            case DXGI_FORMAT_R32_TYPELESS:
            case DXGI_FORMAT_D32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_R16_TYPELESS:
            case DXGI_FORMAT_D16_UNORM: return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_R24G8_TYPELESS:
            case DXGI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_R32G8X24_TYPELESS:
            case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default: return fmt;
        }
    }

    class BindlessHeap {
        DXDevice& device_;
        RenderContext& ctx_;
        ComPtr<ID3D12DescriptorHeap> heap_;
        uint32_t total_;
        uint32_t reserved_for_transient_srv_;
        uint32_t reserved_for_transient_uav_;
        uint32_t persist_srv_limit_;
        uint32_t transient_srv_base_;
        uint32_t uav_base_;
        uint32_t persist_uav_limit_;
        uint32_t transient_uav_base_;
        uint32_t increment_;
        uint32_t srv_alloc_index_ {};
        uint32_t uav_alloc_index_ {};
        std::array<uint32_t, kMaxLayers> transient_srv_alloc_indices_ {};
        std::array<uint32_t, kMaxLayers> transient_uav_alloc_indices_ {};
        mutable std::mutex mtx_;

        enum class HandleState {
            Unbound,
            Bound,
            TransientPending,
        };

        struct PlacedHandle {
            HandleState state { HandleState::Unbound };
            VirtualResourceHandle res {};
            uint64_t heap_offset_ { kInvalidU64 };
        };

        std::vector<PlacedHandle> handles_;

    public:
        using Handle = uint64_t;
        using DescType = D3D12_SHADER_RESOURCE_VIEW_DESC;
        using SRVDescType = D3D12_SHADER_RESOURCE_VIEW_DESC;
        using UAVDescType = D3D12_UNORDERED_ACCESS_VIEW_DESC;

        static D3D12_SHADER_RESOURCE_VIEW_DESC MakeDefaultSRVDesc(const D3D12_RESOURCE_DESC& rdesc);
        static D3D12_UNORDERED_ACCESS_VIEW_DESC MakeDefaultUAVDesc(const D3D12_RESOURCE_DESC& rdesc);

        BindlessHeap(DXDevice& device, RenderContext& ctx, uint32_t persist_srv_size, uint32_t persist_uav_size, uint32_t transient_srv_size, uint32_t transient_uav_size);
        Handle AllocateSRVHandle(VirtualResourceHandle res);
        Handle AllocateUAVHandle(VirtualResourceHandle res);
        Handle AllocateRange(uint32_t count);
        Handle BindSRVHandle(Handle h, VirtualResourceHandle res, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc = nullptr);
        template<std::invocable<D3D12_SHADER_RESOURCE_VIEW_DESC&> Fn>
        Handle BindSRVHandle(Handle h, VirtualResourceHandle res, Fn&& pred) {
            RUNTIME_ASSERT(res != nullptr && res->Instanced());
            auto desc = MakeDefaultSRVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindSRVHandle(h, res, &desc);
        }
        Handle BindUAVHandle(Handle h, VirtualResourceHandle res, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc = nullptr);
        template<std::invocable<D3D12_UNORDERED_ACCESS_VIEW_DESC&> Fn>
        Handle BindUAVHandle(Handle h, VirtualResourceHandle res, Fn&& pred) {
            RUNTIME_ASSERT(res != nullptr && res->Instanced());
            auto desc = MakeDefaultUAVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindUAVHandle(h, res, &desc);
        }
        Handle AllocateTransientSRVHandle(VirtualResourceHandle res);
        void BindTransientSRVHandle(Handle h, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc = nullptr);
        Handle AllocateTransientUAVHandle(VirtualResourceHandle res);
        void BindTransientUAVHandle(Handle h, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc = nullptr);
        void ResetTransient(uint32_t frame_idx);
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
    requires (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV || Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV)
    class DescriptorsHeap {
    public:
        using DescType = std::conditional_t<Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
            D3D12_RENDER_TARGET_VIEW_DESC, D3D12_DEPTH_STENCIL_VIEW_DESC>;

        struct Handle {
            VirtualResourceHandle res {};
            uint32_t offset {};
            uint32_t n {};
        };

        static DescType MakeDefaultDesc(const D3D12_RESOURCE_DESC& rdesc) {
            DescType desc {};
            if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) {
                desc.Format = rdesc.Format;
                if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                    if (rdesc.SampleDesc.Count > 1) {
                        desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY : D3D12_RTV_DIMENSION_TEXTURE2DMS;
                        if (rdesc.DepthOrArraySize > 1) desc.Texture2DMSArray.ArraySize = rdesc.DepthOrArraySize;
                    } else if (rdesc.DepthOrArraySize > 1) {
                        desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                        desc.Texture2DArray.ArraySize = rdesc.DepthOrArraySize;
                    } else {
                        desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                    }
                } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
                    desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE3D;
                    desc.Texture3D.WSize = rdesc.DepthOrArraySize;
                } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D) {
                    desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_RTV_DIMENSION_TEXTURE1DARRAY : D3D12_RTV_DIMENSION_TEXTURE1D;
                    if (rdesc.DepthOrArraySize > 1) desc.Texture1DArray.ArraySize = rdesc.DepthOrArraySize;
                } else {
                    desc.ViewDimension = D3D12_RTV_DIMENSION_BUFFER;
                }
            } else {
                desc.Format = ToDSVFormat(rdesc.Format);
                desc.Flags = D3D12_DSV_FLAG_NONE;
                if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                    if (rdesc.SampleDesc.Count > 1) {
                        desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY : D3D12_DSV_DIMENSION_TEXTURE2DMS;
                        if (rdesc.DepthOrArraySize > 1) desc.Texture2DMSArray.ArraySize = rdesc.DepthOrArraySize;
                    } else if (rdesc.DepthOrArraySize > 1) {
                        desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
                        desc.Texture2DArray.ArraySize = rdesc.DepthOrArraySize;
                    } else {
                        desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
                    }
                } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D) {
                    desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_DSV_DIMENSION_TEXTURE1DARRAY : D3D12_DSV_DIMENSION_TEXTURE1D;
                    if (rdesc.DepthOrArraySize > 1) desc.Texture1DArray.ArraySize = rdesc.DepthOrArraySize;
                }
            }
            return desc;
        }

    private:
        DXDevice& device_;
        RenderContext& ctx_;
        ComPtr<ID3D12DescriptorHeap> heap_;
        uint32_t size_;
        uint32_t reserved_for_transient_;
        uint32_t persist_limit_;
        uint64_t increment_;
        uint32_t alloc_index_ {};
        std::array<uint32_t, kMaxLayers> transient_alloc_indices_ {};

        void CreateView(ID3D12Resource* res, const D3D12_RESOURCE_DESC& rdesc, const DescType* desc, D3D12_CPU_DESCRIPTOR_HANDLE h) {
            if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) {
                device_->CreateRenderTargetView(res, desc, h);
            } else {
                DescType fallback_desc {};
                if (desc == nullptr && ToDSVFormat(rdesc.Format) != rdesc.Format) {
                    fallback_desc = MakeDefaultDesc(rdesc);
                    desc = &fallback_desc;
                }
                device_->CreateDepthStencilView(res, desc, h);
            }
        }

    public:
        DescriptorsHeap(DXDevice& device, RenderContext& ctx, uint32_t size, uint32_t reserved_for_transient)
        : device_(device), ctx_(ctx), size_(size), reserved_for_transient_(reserved_for_transient) {
            const uint64_t total_transient = static_cast<uint64_t>(reserved_for_transient_) * ctx_.GetBufferCount();
            if (total_transient > size_) {
                LFATAL("DescriptorsHeap transient reservation ({} * {} = {}) exceeds total size ({})",
                    reserved_for_transient_, ctx_.GetBufferCount(), total_transient, size_);
            }
            persist_limit_ = size_ - static_cast<uint32_t>(total_transient);
            D3D12_DESCRIPTOR_HEAP_DESC desc {
                .Type = Type,
                .NumDescriptors = size_,
                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
                .NodeMask = 0
            };
            DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
            increment_ = device_->GetDescriptorHandleIncrementSize(Type);
        }

        Handle BindHandle(VirtualResourceHandle handle, const DescType* desc = nullptr) {
            RUNTIME_ASSERT(handle != nullptr && handle->Instanced());
            if (alloc_index_ + handle->layers > persist_limit_) {
                LFATAL("Cannot bind handle for resource(alias '{}') because persist heap region is out of range. Required {} / Persist Limit {}",
                    handle->alias, alloc_index_ + handle->layers, persist_limit_);
            }
            const auto result = alloc_index_;
            D3D12_CPU_DESCRIPTOR_HANDLE h = heap_->GetCPUDescriptorHandleForHeapStart();
            h.ptr += result * increment_;
            for (uint32_t i = 0; i < handle->layers; ++i, h.ptr += increment_) {
                CreateView(handle->d3d12_resources[i], handle->desc, desc, h);
            }
            alloc_index_ += handle->layers;
            return { handle, result, handle->layers };
        }

        template<std::invocable<DescType&> Fn>
        Handle BindHandle(VirtualResourceHandle handle, Fn&& pred) {
            RUNTIME_ASSERT(handle != nullptr && handle->Instanced());
            auto desc = MakeDefaultDesc(handle->desc);
            std::forward<Fn>(pred)(desc);
            return BindHandle(handle, &desc);
        }

        Handle AllocateTransientHandle(VirtualResourceHandle handle) {
            RUNTIME_ASSERT(handle != nullptr);
            const uint32_t frame_idx = static_cast<uint32_t>(ctx_.GetBufferIndex());
            auto& used = transient_alloc_indices_[frame_idx];
            if (used >= reserved_for_transient_) {
                LFATAL("Cannot allocate transient handle for resource(alias '{}'): frame {} out of range ({}/{})",
                    handle->alias, frame_idx, used, reserved_for_transient_);
            }
            const uint32_t slot = persist_limit_ + frame_idx * reserved_for_transient_ + used++;
            return { handle, slot, 1 };
        }

        void BindTransientHandle(Handle handle, const DescType* desc = nullptr) {
            RUNTIME_ASSERT(handle.res != nullptr && handle.res->Instanced());
            if (handle.offset < persist_limit_ || handle.offset >= size_) {
                LFATAL("Cannot bind transient handle at slot {} (alias '{}'): out of transient range [{}, {})",
                    handle.offset, handle.res->alias, persist_limit_, size_);
            }
            D3D12_CPU_DESCRIPTOR_HANDLE h = heap_->GetCPUDescriptorHandleForHeapStart();
            h.ptr += handle.offset * increment_;
            const uint32_t layer = handle.res->layers == 1 ? 0 : static_cast<uint32_t>(ctx_.GetBufferIndex());
            CreateView(handle.res->GetResourcePtr(layer), handle.res->desc, desc, h);
        }

        void ResetTransient(uint32_t frame_idx) {
            transient_alloc_indices_[frame_idx] = 0;
        }

        uint32_t GetDescriptorIndex(Handle handle, uint64_t n = std::numeric_limits<uint64_t>::max()) const {
            if (handle.n == 1) return handle.offset;
            return handle.offset + static_cast<uint32_t>(n == std::numeric_limits<uint64_t>::max() ? ctx_.GetBufferIndex() : n);
        }

        D3D12_CPU_DESCRIPTOR_HANDLE GetCPUHandle(Handle handle, uint64_t n = std::numeric_limits<uint64_t>::max()) const {
            auto h = heap_->GetCPUDescriptorHandleForHeapStart();
            h.ptr += increment_ * GetDescriptorIndex(handle, n);
            return h;
        }

        ID3D12DescriptorHeap* operator->() const {
            return heap_.Get();
        }

        operator ID3D12DescriptorHeap*() const {
            return heap_.Get();
        }
    };
}

#pragma once

#include <array>
#include <atomic>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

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

        friend class PersistResourceManager;
        friend class TransientResourceManager;
        friend class ResidentResourceManager;
    };

    struct PersistResource : VirtualResource {
        using VirtualResource::VirtualResource;

        std::array<NonIntrusiveVirtualTLSFAllocator::AllocInfo, kMaxLayers> alloc_infos {};
    };

    struct TransientResource : VirtualResource {
        using VirtualResource::VirtualResource;

        uint64_t first_pass { std::numeric_limits<uint64_t>::max() };
        uint64_t last_pass { std::numeric_limits<uint64_t>::max() };
        uint64_t offset {};
        uint64_t size {};

        void UpdatePassID(uint64_t pass_id);
        uint64_t& Offset();
        uint64_t& Size();
    };

    struct ResidentResource : VirtualResource {
        using VirtualResource::VirtualResource;

        std::array<NonIntrusiveVirtualTLSFAllocator::AllocInfo, kMaxLayers> alloc_infos {};
        uint64_t alloc_bytes {};
    };

    struct ResourceDescHelper {
        static D3D12_RESOURCE_DESC Buffer(uint64_t size, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);
        static D3D12_RESOURCE_DESC Texture2D(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t mip_levels = 1, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);
        static D3D12_RESOURCE_DESC TextureCube(uint32_t size, DXGI_FORMAT format, uint16_t mip_levels = 1, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);
    };

    class PersistResourceManager {
        FixedPoolAllocator<HeapAllocator, PersistResource> handle_allocator_;
        std::deque<PersistResourceHandle> resource_handles_;
        TopGRAMAllocator& top_alloc_;
        FenceSet& fences_;
        ID3D12Heap* persist_remote_heap_;
        NonIntrusiveVirtualTLSFAllocator v_tlsf_alloc_;
        WorkerGroup& wg_;
        std::mutex mtx_;

        std::pair<ID3D12Resource*, NonIntrusiveVirtualTLSFAllocator::AllocInfo> AllocateD3D12Resource(
            const std::string& alias, uint32_t layer, const D3D12_RESOURCE_DESC& desc,
            D3D12_RESOURCE_STATES initial_states, const std::optional<D3D12_CLEAR_VALUE>& val);

        struct GCWorker {
            PersistResourceManager& self_;
            std::deque<PersistResourceHandle> dying_handles_;

            explicit GCWorker(PersistResourceManager* self);
            GCWorker(const GCWorker&) = delete;
            GCWorker(GCWorker&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(GCWorker);
            void Dispatch();
        };

        WorkerGroup::DispatchableHandle<GCWorker> gc_handle_;

        PersistResourceHandle CreatePersistResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc,
            uint32_t layers = 1,
            UniResourceStates initial_state = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt);
        PersistResourceHandle CreateHostedResource(const std::string& alias, UniResourceStates initial_states, const std::vector<ID3D12Resource*>& resources);
        void DestroyPersistResource(PersistResourceHandle h);

        friend class RenderGraph;
        friend class StreamingAssetsManager;
        friend class RenderContext;

    public:
        PersistResourceManager(const CoreBootstrapParameters& params, TopGRAMAllocator& top_gram_allocator, FenceSet& fences, WorkerGroup& wg);
        NO_COPY_MOVE(PersistResourceManager);
        ~PersistResourceManager();
    };

    class TransientResourceManager {
        FixedPoolAllocator<HeapAllocator, TransientResource> handle_allocator_;
        std::deque<TransientResourceHandle> resource_handles_;
        TopGRAMAllocator& top_alloc_;
        ID3D12Heap* transient_remote_heap_;
        ID3D12Heap* transient_upload_heap_;
        ID3D12Heap* transient_readback_heap_;

        ID3D12Resource* transient_upload_buffer_ {};
        ID3D12Resource* transient_readback_buffer_ {};
        uint8_t* upload_mapped_ptr_ {};
        uint8_t* readback_mapped_ptr_ {};
        NonIntrusiveVirtualTLSFAllocator v_tlsf_alloc_;
        VirtualLinearAllocator v_linear_alloc_upload_;
        VirtualLinearAllocator v_linear_alloc_readback_;
        std::vector<std::vector<UniResourceAliasingBarrier>> pass_aliasing_barriers_;
        std::vector<std::vector<TransientResourceHandle>> pass_instancing_resources_;

        std::tuple<uint64_t, uint64_t> AllocateD3D12UploadResource(const D3D12_RESOURCE_DESC& desc);
        std::tuple<uint64_t, uint64_t> AllocateD3D12ReadbackResource(const D3D12_RESOURCE_DESC& desc);

        TransientResourceHandle CreateTransientRemoteResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc,
            UniResourceStates initial_state = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt);
        TransientResourceHandle CreateTransientUploadResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc);
        TransientResourceHandle CreateTransientReadbackResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc);
        TransientResourceHandle InstancingRemoteResource(TransientResourceHandle h) const;

        friend class RenderGraph;

    public:
        TransientResourceManager(const CoreBootstrapParameters& params, TopGRAMAllocator& top_gram_allocator);
        NO_COPY_MOVE(TransientResourceManager);

        void Reset();
        const std::vector<UniResourceAliasingBarrier>& GetPassAliasingBarriers(uint64_t pass_id) const;
        const std::vector<TransientResourceHandle>& GetPassInstancingResources(uint64_t pass_id) const;
        void Build(uint64_t max_pass);
        ~TransientResourceManager();
    };

    class ResidentResourceManager {
        FixedPoolAllocator<HeapAllocator, ResidentResource> handle_allocator_;
        std::deque<ResidentResourceHandle> resource_handles_;
        TopGRAMAllocator& top_alloc_;
        FenceSet& fences_;
        ID3D12Heap* resident_remote_heap_;
        NonIntrusiveVirtualTLSFAllocator v_tlsf_alloc_;
        WorkerGroup& wg_;
        mutable std::mutex mtx_;
        std::atomic<uint64_t> pending_evict_bytes_ { 0 };

        struct EvictEntry {
            ID3D12Resource* res;
            NonIntrusiveVirtualTLSFAllocator::AllocInfo alloc_info;
            uint64_t graphics_fv;
            uint64_t copy_fv;
            uint64_t compute_fv;
        };

        struct GCWorker {
            ResidentResourceManager& self_;
            std::deque<EvictEntry> dying_entries_;

            explicit GCWorker(ResidentResourceManager* self);
            GCWorker(const GCWorker&) = delete;
            GCWorker(GCWorker&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(GCWorker);
            void Dispatch();
        };

        WorkerGroup::DispatchableHandle<GCWorker> gc_handle_;

        ResidentResourceHandle DeclareResidentResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc,
            uint32_t layers = 1,
            UniResourceStates initial_state = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt);
        bool MakeResidentInstanced(ResidentResourceHandle h);
        void MakeResidentEvicted(ResidentResourceHandle h);

        friend class RenderGraph;
        friend class StreamingAssetsManager;

    public:
        ResidentResourceManager(const CoreBootstrapParameters& params, TopGRAMAllocator& top_gram_allocator, FenceSet& fences, WorkerGroup& wg);
        NO_COPY_MOVE(ResidentResourceManager);

        uint64_t CalcResourceSize(const D3D12_RESOURCE_DESC& desc, uint32_t layers = 1) const;
        uint64_t GetCapacity() const;
        uint64_t GetUsedBytes() const;
        uint64_t GetAvailableBytes() const;
        uint64_t GetPendingEvictBytes() const noexcept;
        void TryReclaim();
        ~ResidentResourceManager();
    };

    template<typename T>
    requires std::is_trivially_copyable_v<T>
    class StructuredConstantBufferView {
        TransientResourceHandle handle_;
        T* mapped_;
    public:
        explicit StructuredConstantBufferView(TransientResourceHandle h)
            : handle_(h), mapped_(static_cast<T*>(h->GetMapped(0))) {}

        T* operator->() { return mapped_; }
        const T* operator->() const { return mapped_; }
        T& operator*() { return *mapped_; }
        const T& operator*() const { return *mapped_; }
        TransientResourceHandle GetResource() const { return handle_; }
        uint64_t GetOffset() const { return handle_->offset; }
    };

    template<typename T>
    requires std::is_trivially_copyable_v<T>
    class StructuredUploadArrayView {
        TransientResourceHandle handle_;
        T* mapped_;
        uint32_t count_;
    public:
        StructuredUploadArrayView(TransientResourceHandle h, uint32_t count)
            : handle_(h), mapped_(static_cast<T*>(h->GetMapped(0))), count_(count) {}

        T& operator[](uint32_t index) { return mapped_[index]; }
        const T& operator[](uint32_t index) const { return mapped_[index]; }
        T* Data() { return mapped_; }
        const T* Data() const { return mapped_; }
        uint32_t Count() const { return count_; }
        T* begin() { return mapped_; }
        T* end() { return mapped_ + count_; }
        const T* begin() const { return mapped_; }
        const T* end() const { return mapped_ + count_; }
        TransientResourceHandle GetResource() const { return handle_; }
        uint64_t GetOffset() const { return handle_->offset; }
    };
}

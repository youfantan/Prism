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
#include "framework.h"
#include "sync.h"
#include "../types.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"
#include "../io/alloc.h"

namespace Prism
{
    class Resource {
        D3D12_RESOURCE_DESC create_desc;
        ResourceMemoryType mem_type;
        std::vector<ID3D12Resource*> resource_handles;
        uint32_t layers;
        std::vector<std::atomic<uint64_t>> render_fence_value {};
        std::vector<std::atomic<uint64_t>> compute_fence_value {};
        std::vector<std::atomic<uint64_t>> copy_fence_value {};
        std::string alias;
        D3D12_RESOURCE_STATES state { D3D12_RESOURCE_STATE_COMMON };
        std::vector<void*> mapped {};

        Resource(std::string&& alias) : alias(std::move(alias)), create_desc(), mem_type(), layers(),
        render_fence_value(layers), compute_fence_value(layers), copy_fence_value(layers) {}

        void SetD3D12Alias() {
            for (uint64_t i = 0; i < resource_handles.size(); ++i) {
                std::wstring name = std::format(L"{} #{}", StringToWString(alias), i);
                DXASSERT(resource_handles[i]->SetName(name.c_str()));
            }
        }
    public:
        Resource(const D3D12_RESOURCE_DESC& desc, ResourceMemoryType mem_type,
            const std::vector<ID3D12Resource*>& handles, std::string&& alias) :
        create_desc(desc), mem_type(mem_type), resource_handles(std::move(handles)),
        layers(static_cast<uint32_t>(resource_handles.size())),
        render_fence_value(layers), compute_fence_value(layers), copy_fence_value(layers),
        alias(std::move(alias)), mapped(layers) {
            SetD3D12Alias();
            if (mem_type == ResourceMemoryType::UPLOAD || mem_type == ResourceMemoryType::READBACK) {
                for (uint64_t i = 0; i < layers; ++i) {
                    DXASSERT(resource_handles[i]->Map(0, nullptr, &mapped[i]));
                }
            }
        }

        Resource(const std::string& alias, const std::vector<ID3D12Resource*>& handles, ResourceMemoryType mem_type)
        : mem_type(mem_type), resource_handles(handles), layers(static_cast<uint32_t>(resource_handles.size())),
        render_fence_value(layers), compute_fence_value(layers), copy_fence_value(layers), alias(alias) {
            SetD3D12Alias();
            create_desc = resource_handles[0]->GetDesc();
        }

        Resource(const Resource& other) = delete;
        Resource(Resource&& other) noexcept : create_desc(other.create_desc), mem_type(other.mem_type),
        resource_handles(std::move(other.resource_handles)), layers(other.layers),
        render_fence_value(other.layers), compute_fence_value(other.layers), copy_fence_value(other.layers),
        alias(std::move(other.alias)), mapped(std::move(other.mapped)) {
            for (size_t i = 0; i < render_fence_value.size(); ++i) {
                render_fence_value[i].store(other.render_fence_value[i].load());
                compute_fence_value[i].store(other.compute_fence_value[i].load());
                copy_fence_value[i].store(other.copy_fence_value[i].load());
            }
        }
        Resource& operator=(const Resource&) = delete;
        Resource& operator=(Resource&& other) noexcept {
            if (this == &other) return *this;
            create_desc = other.create_desc;
            mem_type = other.mem_type;
            resource_handles = std::move(other.resource_handles);
            layers = other.layers;
            render_fence_value = std::vector<std::atomic<uint64_t>>(layers);
            compute_fence_value = std::vector<std::atomic<uint64_t>>(layers);
            copy_fence_value = std::vector<std::atomic<uint64_t>>(layers);
            for (size_t i = 0; i < render_fence_value.size(); ++i) {
                render_fence_value[i].store(other.render_fence_value[i].load());
                compute_fence_value[i].store(other.compute_fence_value[i].load());
                copy_fence_value[i].store(other.copy_fence_value[i].load());
            }
            alias = std::move(other.alias);
            mapped = std::move(other.mapped);
            return *this;
        }

        const std::string& GetAlias() const {
            return alias;
        }

        ResourceMemoryType GetMemoryType() const {
            return mem_type;
        }

        bool Invalid() const {
            return resource_handles.empty();
        }

        uint64_t GetLayers() const {
            return layers;
        }

        D3D12_RESOURCE_DESC GetDesc() const {
            return create_desc;
        }

        ID3D12Resource* operator[](uint64_t i) {
            if (i >= resource_handles.size()) {
                LFATAL("cannot get the resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            return resource_handles[i];
        }

        void* GetMapped(uint64_t i) {
            if (IsRemoteMemory(mem_type)) {
                LFATAL("cannot get the mapping of resource (alias '{}'): REMOTE resource couldn't mapped", alias);
            }
            if (i >= resource_handles.size()) {
                LFATAL("cannot get the mapping of resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            return mapped[i];
        }

        uint64_t GetRenderFenceValue(uint64_t i) {
            if (i >= render_fence_value.size()) {
                LFATAL("cannot get the render fence value of resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            return render_fence_value[i].load();
        }

        uint64_t GetCopyFenceValue(uint64_t i) {
            if (i >= copy_fence_value.size()) {
                LFATAL("cannot get the copy fence value of resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            return copy_fence_value[i].load();
        }

        uint64_t GetComputeFenceValue(uint64_t i) {
            if (i >= compute_fence_value.size()) {
                LFATAL("cannot get the compute fence value of resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            return compute_fence_value[i].load();
        }

        void SetRenderFenceValue(uint64_t v, uint64_t i) {
            if (i >= render_fence_value.size()) {
                LFATAL("cannot set the render fence value of resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            render_fence_value[i].store(v);
        }

        void SetCopyFenceValue(uint64_t v, uint64_t i) {
            if (i >= copy_fence_value.size()) {
                LFATAL("cannot set the copy fence value of resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            copy_fence_value[i].store(v);
        }

        void SetComputeFenceValue(uint64_t v, uint64_t i) {
            if (i >= compute_fence_value.size()) {
                LFATAL("cannot set the compute fence value of resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            compute_fence_value[i].store(v);
        }

        bool operator==(const Resource& other) const {
            return alias == other.alias;
        }

        ~Resource() = default;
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
        using RAMAllocator = FixedPoolAllocator<HeapAllocator, Resource, sizeof(Resource) * ResourcesCountHint>;
        using ResAllocator = CommonDXAllocator;

        FenceSet& fences_;
        RenderContext& rctx_;
        RAMAllocator ram_allocator_;
        ResAllocator res_allocator_;
        std::deque<ResourceHandle> resource_handles_;
        std::deque<ResourceHandle> dying_resources_;
        std::mutex mtx_;

        void CleanResourceUnlocked() {
            std::erase_if(dying_resources_, [this](ResourceHandle handle) {
                for (uint64_t i = 0; i < handle->GetLayers(); ++i) {
                    if (!fences_.GetRenderFence().IsCompleted(handle->GetRenderFenceValue(i)) ||
                        !fences_.GetCopyFence().IsCompleted(handle->GetCopyFenceValue(i)) ||
                        !fences_.GetComputeFence().IsCompleted(handle->GetComputeFenceValue(i))) {
                        return false;
                    }
                }
                if (handle->GetMemoryType() == ResourceMemoryType::UPLOAD) {
                    for (uint64_t i = 0; i < handle->GetLayers(); ++i) res_allocator_.ReclaimUpload((*handle)[i]);
                } else if (handle->GetMemoryType() == ResourceMemoryType::REMOTE) {
                    for (uint64_t i = 0; i < handle->GetLayers(); ++i) res_allocator_.ReclaimRemote((*handle)[i]);
                } else if (handle->GetMemoryType() == ResourceMemoryType::READBACK) {
                    for (uint64_t i = 0; i < handle->GetLayers(); ++i) res_allocator_.ReclaimReadback((*handle)[i]);
                } else if (handle->GetMemoryType() == ResourceMemoryType::HOSTED_REMOTE) {
                    
                }
                LDEBUG("Destroyed a virtual resource: alias '{}' with {} layers", handle->GetAlias(), handle->GetLayers());
                ram_allocator_.Deconstruct(handle);
                return true;
            });
        }

    public:
        ResourceManager(FenceSet& fences, RenderContext& rctx, RAMAllocator&& ram_alloc, ResAllocator&& res_alloc)
            : fences_(fences), rctx_(rctx), ram_allocator_(std::move(ram_alloc)), res_allocator_(std::move(res_alloc)) {}

        NO_COPY_MOVE(ResourceManager);

        static D3D12_RESOURCE_DESC BufferDesc(uint64_t bytes, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
            D3D12_RESOURCE_DESC desc {
                .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                .Alignment = 0,
                .Width = bytes,
                .Height = 1,
                .DepthOrArraySize = 1,
                .MipLevels = 1,
                .Format = DXGI_FORMAT_UNKNOWN,
                .SampleDesc = {
                    .Count = 1,
                    .Quality = 0
                },
                .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                .Flags = flags
            };
            return desc;
        }

        static D3D12_RESOURCE_DESC Texture2DDesc(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t mip_levels = 1, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
            D3D12_RESOURCE_DESC desc {
                .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                .Alignment = 0,
                .Width = width,
                .Height = height,
                .DepthOrArraySize = 1,
                .MipLevels = mip_levels,
                .Format = format,
                .SampleDesc = {
                    .Count = 1,
                    .Quality = 0
                },
                .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
                .Flags = flags
            };
            return desc;
        }

        ResourceHandle CreateExistedResource(const std::string& alias, const std::vector<ID3D12Resource*>& res, ResourceMemoryType mem_type) {
            std::lock_guard lock(mtx_);
            auto* t = ram_allocator_.Construct(alias, res, mem_type);
            LDEBUG("Instanced a existed resource: alias '{}' with {} layers", t->GetAlias(), t->GetLayers());
            resource_handles_.push_back(t);
            return t;
        }

        ResourceHandle InstancingResource(VirtualResourceHandle res) {
            if (res->layers != 1 && res->layers != rctx_.GetBufferCount()) {
                LFATAL("invalid resource(alias '{}', layers {}) layers count, layers must equals to 1 or buffer count", res->alias, res->layers);
            }
            std::lock_guard lock(mtx_);
            std::vector<ID3D12Resource*> res_ptrs(res->layers);
            if (res->mem_type == ResourceMemoryType::UPLOAD) {
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateUpload(res->desc);
            } else if (res->mem_type == ResourceMemoryType::REMOTE) {
                const D3D12_CLEAR_VALUE* cv = res->clear_value.has_value() ? &res->clear_value.value() : nullptr;
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateRemote(res->desc, D3D12_RESOURCE_STATE_COMMON, cv);
            } else if (res->mem_type == ResourceMemoryType::READBACK) {
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateReadback(res->desc);
            } else {
                LFATAL("Cannot instance HOSTED_REMOTE resource (alias '{}'): hosted resources must be created via CreateExistedResource", res->alias);
            }
            auto* t = ram_allocator_.Construct(res->desc, res->mem_type, std::move(res_ptrs), std::string(res->alias));
            LDEBUG("Instanced a virtual resource: alias '{}' with {} layers", res->alias, res->layers);
            res->real_handle = t;
            resource_handles_.push_back(t);
            return t;
        }

        void DestroyResource(ResourceHandle res) {
            std::lock_guard lock(mtx_);
            auto n = std::erase_if(resource_handles_, [handle = res](const auto h) { return h == handle; });
            if (n != 1) {
                LFATAL("invalid erase count {} while destroy resource", n);
            }
            dying_resources_.push_back(res);
        }

        void CleanResource() {
            std::lock_guard lock(mtx_);
            CleanResourceUnlocked();
        }

        ~ResourceManager() {
            {
                std::lock_guard lock(mtx_);
                for (auto handle : resource_handles_) dying_resources_.push_back(handle);
                resource_handles_.clear();
            }
            while (true) {
                std::lock_guard lock(mtx_);
                CleanResourceUnlocked();
                if (dying_resources_.empty()) break;
            }
        }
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
            ResourceHandle instanced_real { nullptr };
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
                if (ih.vrs->real_handle == nullptr) {
                    LFATAL("cannot instancing descriptor(resource aliasing '{}') because its real handle not instanced yet", ih.vrs->alias);
                }
                if (ih.instanced_real == ih.vrs->real_handle) continue;
                D3D12_CPU_DESCRIPTOR_HANDLE ch = heap_->GetCPUDescriptorHandleForHeapStart();
                ch.ptr += ih.real_offset * increment_;
                for (uint64_t i = 0; i < ih.vrs->layers; ++i, ch.ptr += increment_) {
                    if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) {
                        device_->CreateShaderResourceView((*ih.vrs->real_handle)[i], nullptr, ch);
                    } else if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) {
                        device_->CreateRenderTargetView((*ih.vrs->real_handle)[i], nullptr, ch);
                    } else if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV) {
                        device_->CreateDepthStencilView((*ih.vrs->real_handle)[i], nullptr, ch);
                    } else {
                        static_assert(Type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
                            || Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV
                            || Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
                            "unsupported descriptor heap type for InstancingHandle");
                    }
                }
                ih.instanced_real = ih.vrs->real_handle;
            }
        }

        D3D12_CPU_DESCRIPTOR_HANDLE GetCPUHandle(Handle handle, uint64_t n = std::numeric_limits<uint64_t>::max()) const {
            InternalHandle ih = handles_[handle];
            auto real_offset = ih.real_offset;
            if (n == std::numeric_limits<uint64_t>::max()) {
                if (ih.vrs->layers > 1) {
                    real_offset += ctx_.GetBufferIndex();
                }
            } else {
                if (ih.vrs->layers > 1) {
                    real_offset += n;
                }
            }
            auto h = heap_->GetCPUDescriptorHandleForHeapStart();
            h.ptr += increment_ * real_offset;
            return h;
        }

        D3D12_GPU_DESCRIPTOR_HANDLE GetGPUHandle(Handle handle, uint64_t n = std::numeric_limits<uint64_t>::max()) const {
            InternalHandle ih = handles_[handle];
            auto real_offset = ih.real_offset;
            if (n == std::numeric_limits<uint64_t>::max()) {
                if (ih.vrs->layers > 1) {
                    real_offset += ctx_.GetBufferIndex();
                }
            } else {
                if (ih.vrs->layers > 1) {
                    real_offset += n;
                }
            }
            auto h = heap_->GetGPUDescriptorHandleForHeapStart();
            h.ptr += increment_ * real_offset;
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

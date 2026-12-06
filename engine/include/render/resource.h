#pragma once

#include <bitset>
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "context.h"
#include "framework.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"

namespace Prism
{
    class ResourceAllocator;

    enum class ResourceMemoryType {
        RAM,
        GRAM
    };

    enum class ResourceLifetimeType {
        PERSIST,
        TRANSIENT,
    };

    class Resource {
        friend ResourceAllocator;
        D3D12_RESOURCE_DESC create_desc;
        ResourceMemoryType memtype;
        std::vector<ComPtr<ID3D12Resource>> resource_handles;
        std::atomic<uint64_t> render_fence_value {};
        std::atomic<uint64_t> compute_fence_value {};
        std::atomic<uint64_t> copy_fence_value {};
        uint32_t layers;
        std::string alias;
        D3D12_RESOURCE_STATES state { D3D12_RESOURCE_STATE_COMMON };
        Resource(const std::string& alias) : alias(alias), create_desc(), memtype(), layers() {

        }
    public:
        Resource(const D3D12_RESOURCE_DESC& desc, ResourceMemoryType memtype,
            std::vector<ComPtr<ID3D12Resource>>&& handles, const std::string& alias) :
        create_desc(desc), memtype(memtype), resource_handles(std::move(handles)),
        layers(resource_handles.size()), alias(alias) {

        }
        Resource(const Resource& other) = delete;
        Resource(Resource&& other)  noexcept : create_desc(other.create_desc), memtype(other.memtype),
        resource_handles(std::move(other.resource_handles)), layers(other.layers),
        alias(std::move(other.alias)) {
            render_fence_value.exchange(other.render_fence_value);
            compute_fence_value.exchange(other.compute_fence_value);
            copy_fence_value.exchange(other.copy_fence_value);
        }
        Resource& operator=(const Resource&) = delete;
        Resource& operator=(Resource&& other) noexcept {
            if (this == &other) return *this;
            create_desc = other.create_desc;
            memtype = other.memtype;
            resource_handles = std::move(other.resource_handles);
            render_fence_value.exchange(other.render_fence_value);
            compute_fence_value.exchange(other.compute_fence_value);
            copy_fence_value.exchange(other.copy_fence_value);
            layers = other.layers;
            alias = std::move(other.alias);
            return *this;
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
            return resource_handles[i].Get();
        }

        void Transition(D3D12_RESOURCE_STATES new_state, RenderContext& ctx, ID3D12GraphicsCommandList* list) {
            if (new_state == state) {
                return;
            }
            D3D12_RESOURCE_BARRIER barrier {
                .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                .Transition = {
                    .pResource = layers > 1 ? resource_handles[ctx.GetBufferIndex()].Get() : resource_handles[0].Get(),
                    .Subresource = create_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D ? create_desc.MipLevels : 0u,
                    .StateBefore = state,
                    .StateAfter = new_state
                }
            };
            list->ResourceBarrier(1, &barrier);
            state = new_state;
        }

        bool operator==(const Resource& other) const {
            return alias == other.alias;
        }

        ~Resource();
    };

    using ResourceHandle = Resource*;

    struct VirtualResource {
        std::string alias;
        D3D12_RESOURCE_DESC desc;
        ResourceLifetimeType lifetime_type;
        ResourceMemoryType mem_type;
        uint64_t layers;
        ResourceHandle real_handle;

        bool operator==(const VirtualResource& other) const {
            return alias == other.alias;
        }
    };

    using VirtualResourceHandle = VirtualResource*;

    enum class ResourceAccess : uint8_t {
        READ,
        WRITE,
        READWRITE
    };

    struct ResourceUsage {
        D3D12_RESOURCE_STATES state;
        VirtualResourceHandle handle;
        ResourceAccess access = ResourceAccess::READ;
    };

    class ResourceAllocator {
        DXDevice device_;
        struct GCContext {
            std::mutex mtx;
            std::vector<Resource> dying_resources;
        };

        std::function<void(void*)> GCThread = [](void* p) {
            auto* context = static_cast<GCContext*>(p);
        };

        std::deque<Resource> resources_;
        uint64_t unique_ids_ {};

        uint64_t AllocateUniqueId() {
            return unique_ids_++;
        }
    public:

        ResourceAllocator() {

        }

        ResourceHandle AllocateRealResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc, ResourceMemoryType type, uint64_t layers) {
        }

        ResourceHandle AllocateRealResource(VirtualResourceHandle vrh) {
            Resource real(vrh->alias);
            auto found = std::find(resources_.begin(), resources_.end(), real);
            if (found != resources_.end()) {
                return &*found;
            }
            return AllocateRealResource(vrh->alias, vrh->desc, vrh->mem_type, vrh->layers);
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
        };
        std::vector<InternalHandle> handles_;
    public:
        using Handle = uint64_t;

        DescriptorsHeap(DXDevice& device, RenderContext& ctx, uint64_t size)
        : device_(device), ctx_(ctx), size_(size), alloc_index_() {
            D3D12_DESCRIPTOR_HEAP_DESC desc {
                .Type = Type,
                .NumDescriptors = static_cast<uint32_t>(size),
                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
                .NodeMask = 0
            };
            DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
            increment_ = device_->GetDescriptorHandleIncrementSize(Type);
        }

        Handle BindHandle(VirtualResourceHandle handle) {
            handles_.push_back({ handle, alloc_index_ });
            alloc_index_ += handle->layers;
            return handles_.size() - 1;
        }

        void InstancingHandle(const std::vector<Handle>& handles) const {
            for (auto handle : handles) {
                auto ih = handles_[handle];
                if (ih.vrs == nullptr) {
                    LFATAL("cannot instancing descriptor because its virtual resource handle is null");
                }
                if (ih.vrs->real_handle == nullptr) {
                    LFATAL("cannot instancing descriptor(resource aliasing '{}') because its real handle not instanced yet", ih.vrs->alias);
                }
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

    using TextureHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV>;
    using RTVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_RTV>;
    using DSVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_DSV>;


    class ResourceMap {

    };
}

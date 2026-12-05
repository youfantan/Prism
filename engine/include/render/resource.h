#pragma once

#include <bitset>
#include <functional>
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

        ~Resource();
    };

    using ResourceHandle = Resource*;

    enum class ResourceAccess : uint8_t {
        READ,
        WRITE,
        READWRITE
    };

    struct ResourceUsage {
        D3D12_RESOURCE_STATES state;
        ResourceHandle handle;
        ResourceAccess access = ResourceAccess::READ;
    };

    class ResourceAllocator {
        struct GCContext {
            std::mutex mtx;
            std::vector<Resource> dying_resources;
        };

        std::function<void(void*)> GCThread = [](void* p) {
            auto* context = static_cast<GCContext*>(p);
        };

        std::vector<Resource> resources_;
        uint64_t unique_ids_ {};

        uint64_t AllocateUniqueId() {
            return unique_ids_++;
        }
    public:

        ResourceAllocator() {

        }

    };

    class TextureHeap {
        DXDevice& device_;
        RenderContext& ctx_;
        ComPtr<ID3D12DescriptorHeap> heap_;
        uint64_t size_;
        uint64_t increment_;
        std::vector<ResourceHandle> handles_;
    public:
        using TextureHandle = uint64_t;

        TextureHeap(DXDevice& device, RenderContext& ctx, uint64_t size)
        : device_(device), ctx_(ctx), size_(size) {
            D3D12_DESCRIPTOR_HEAP_DESC desc {
                .Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                .NumDescriptors = static_cast<uint32_t>(size),
                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
                .NodeMask = 0
            };
            DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
            increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }

        TextureHandle BindTexture(ResourceHandle handle) {
            handles_.push_back(handle);
            uint64_t index = handles_.size() - 1;
            D3D12_CPU_DESCRIPTOR_HANDLE cpu_handle = heap_->GetCPUDescriptorHandleForHeapStart();
            for (uint64_t i = 0; i < handle->GetLayers(); ++i, ++index) {
                cpu_handle.ptr += increment_ * index;
                device_->CreateShaderResourceView((*handle)[i], nullptr, cpu_handle);
            }
            return index;
        }

        D3D12_CPU_DESCRIPTOR_HANDLE GetTextureCPUHandle(TextureHandle handle) const {
            ResourceHandle res_handle = handles_[handle];
            if (res_handle->GetLayers() > 1) {
                handle += ctx_.GetBufferIndex();
            }
            D3D12_CPU_DESCRIPTOR_HANDLE h = heap_->GetCPUDescriptorHandleForHeapStart();
            h.ptr += increment_ * handle;
            return h;
        }

        D3D12_GPU_DESCRIPTOR_HANDLE GetTextureGPUHandle(TextureHandle handle) const {
            ResourceHandle res_handle = handles_[handle];
            if (res_handle->GetLayers() > 1) {
                handle += ctx_.GetBufferIndex();
            }
            D3D12_GPU_DESCRIPTOR_HANDLE h = heap_->GetGPUDescriptorHandleForHeapStart();
            h.ptr += increment_ * handle;
            return h;
        }

        ResourceHandle GetResource(TextureHandle handle) const {
            if (handle >= handles_.size()) {
                return nullptr;
            }
            return handles_[handle];
        }

        ID3D12DescriptorHeap* operator->() const {
            return heap_.Get();
        }

        operator ID3D12DescriptorHeap*() const {
            return heap_.Get();
        }
    };


    class ResourceMap {

    };
}

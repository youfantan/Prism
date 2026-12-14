#pragma once

#include <bitset>
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "context.h"
#include "framework.h"
#include "sync.h"
#include "types.h"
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
    public:
        Resource(const D3D12_RESOURCE_DESC& desc, ResourceMemoryType mem_type,
            std::vector<ID3D12Resource*>&& handles, std::string&& alias) :
        create_desc(desc), mem_type(mem_type), resource_handles(std::move(handles)),
        layers(static_cast<uint32_t>(resource_handles.size())),
        render_fence_value(layers), compute_fence_value(layers), copy_fence_value(layers),
        alias(std::move(alias)), mapped(layers) {
            if (mem_type == ResourceMemoryType::UPLOAD || mem_type == ResourceMemoryType::READBACK) {
                for (uint64_t i = 0; i < layers; ++i) {
                    DXASSERT(resource_handles[i]->Map(0, nullptr, &mapped[i]));
                }
            }
        }
        Resource(const Resource& other) = delete;
        Resource(Resource&& other) noexcept : create_desc(other.create_desc), mem_type(other.mem_type),
        resource_handles(std::move(other.resource_handles)), layers(other.layers),
        alias(std::move(other.alias)), mapped(std::move(other.mapped)) {
            for (int i = 0; i < render_fence_value.size(); ++i) {
                render_fence_value[i].exchange(other.render_fence_value[i]);
                compute_fence_value[i].exchange(other.compute_fence_value[i]);
                copy_fence_value[i].exchange(other.copy_fence_value[i]);
            }
        }
        Resource& operator=(const Resource&) = delete;
        Resource& operator=(Resource&& other) noexcept {
            if (this == &other) return *this;
            create_desc = other.create_desc;
            mem_type = other.mem_type;
            resource_handles = std::move(other.resource_handles);
            for (int i = 0; i < render_fence_value.size(); ++i) {
                render_fence_value[i].exchange(other.render_fence_value[i]);
                compute_fence_value[i].exchange(other.compute_fence_value[i]);
                copy_fence_value[i].exchange(other.copy_fence_value[i]);
            }
            layers = other.layers;
            alias = std::move(other.alias);
            mapped = std::move(other.mapped);
            return *this;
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
            if (mem_type == ResourceMemoryType::REMOTE) {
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
                .MipLevels = 0,
                .Format = DXGI_FORMAT_UNKNOWN,
                .SampleDesc = {
                    .Count = 1,
                    .Quality = 0
                },
                .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
                .Flags = flags
            };
            return desc;
        }

        static D3D12_RESOURCE_DESC Texture2DDesc(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t mip_levels = 0, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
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
                .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                .Flags = flags
            };
            return desc;
        }

        ResourceHandle InstancingResource(VirtualResourceHandle res) {
            if (res->layers != 1 && res->layers != rctx_.GetBufferCount()) {
                LFATAL("invalid resource(alias '{}', layers {}) layers count, layers must equals to 1 or buffer count", res->alias, res->layers);
            }
            std::vector<ID3D12Resource*> res_ptrs(res->layers);
            if (res->mem_type == ResourceMemoryType::UPLOAD) {
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateUpload(res->desc);
            } else if (res->mem_type == ResourceMemoryType::REMOTE) {
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateRemote(res->desc);
            } else {
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateReadback(res->desc);
            }
            auto* t = ram_allocator_.Construct(res->desc, res->mem_type, std::move(res_ptrs), std::string(res->alias));
            res->real_handle = t;
            resource_handles_.push_back(t);
            return t;
        }

        void DestroyResource(ResourceHandle res) {
            auto n = std::erase_if(resource_handles_, [handle = res](const auto h) { return h == handle; });
            if (n != 1) {
                LFATAL("invalid erase count {} while destroy resource", n);
            }
            dying_resources_.push_back(res);
        }

        void CleanResource() {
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
                } else {
                    for (uint64_t i = 0; i < handle->GetLayers(); ++i) res_allocator_.ReclaimReadback((*handle)[i]);
                }
                ram_allocator_.Deconstruct(handle);
                return true;
            });
        }

        ~ResourceManager() {
            for (auto handle : resource_handles_) dying_resources_.push_back(handle);
            resource_handles_.clear();
            while (!dying_resources_.empty()) CleanResource();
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
}

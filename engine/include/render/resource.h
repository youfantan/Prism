#pragma once

#include <bitset>
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "command.h"
#include "context.h"
#include "framework.h"
#include "sync.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"
#include "../io/alloc.h"

namespace Prism
{
    class ResourceAllocator;

    enum class ResourceMemoryType {
        UPLOAD,
        REMOTE,
        READBACK,
    };

    enum class ResourceLifetimeType {
        PERSIST,
        TRANSIENT,
    };

    class Resource {
        friend ResourceAllocator;
        D3D12_RESOURCE_DESC create_desc;
        ResourceMemoryType memtype;
        std::vector<ID3D12Resource*> resource_handles;
        uint32_t layers;
        std::vector<std::atomic<uint64_t>> render_fence_value {};
        std::vector<std::atomic<uint64_t>> compute_fence_value {};
        std::vector<std::atomic<uint64_t>> copy_fence_value {};
        std::string alias;
        D3D12_RESOURCE_STATES state { D3D12_RESOURCE_STATE_COMMON };
        Resource(std::string&& alias) : alias(std::move(alias)), create_desc(), memtype(), layers(),
        render_fence_value(layers), compute_fence_value(layers), copy_fence_value(layers) {

        }
    public:
        Resource(const D3D12_RESOURCE_DESC& desc, ResourceMemoryType memtype,
            std::vector<ID3D12Resource*>&& handles, std::string&& alias) :
        create_desc(desc), memtype(memtype), resource_handles(std::move(handles)),
        layers(static_cast<uint32_t>(resource_handles.size())),
        render_fence_value(layers), compute_fence_value(layers), copy_fence_value(layers),
        alias(std::move(alias)) {

        }
        Resource(const Resource& other) = delete;
        Resource(Resource&& other) noexcept : create_desc(other.create_desc), memtype(other.memtype),
        resource_handles(std::move(other.resource_handles)), layers(other.layers),
        alias(std::move(other.alias)) {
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
            memtype = other.memtype;
            resource_handles = std::move(other.resource_handles);
            for (int i = 0; i < render_fence_value.size(); ++i) {
                render_fence_value[i].exchange(other.render_fence_value[i]);
                compute_fence_value[i].exchange(other.compute_fence_value[i]);
                copy_fence_value[i].exchange(other.copy_fence_value[i]);
            }
            layers = other.layers;
            alias = std::move(other.alias);
            return *this;
        }

        ResourceMemoryType GetMemoryType() const {
            return memtype;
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

        void Transition(D3D12_RESOURCE_STATES new_state, RenderContext& ctx, ID3D12GraphicsCommandList* list) {
            if (new_state == state) {
                return;
            }
            D3D12_RESOURCE_BARRIER barrier {
                .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                .Transition = {
                    .pResource = layers > 1 ? resource_handles[ctx.GetBufferIndex()] : resource_handles[0],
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

        ~Resource() = default;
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

    constexpr static uint64_t ResourcesCountHint = 128;

    template<typename RAMAlloc, typename ResAlloc>
    class ResourceManager {
        // using RAMAllocator = RAMAlloc;
        // using ResAllocator = ResAlloc;
        using RAMAllocator = FixedPoolAllocator<HeapAllocator, Resource, ResourcesCountHint>;
        using ResAllocator = CommonDXAllocator;

        DXDevice& device_;
        FenceSet& fences_;
        RenderContext& rctx_;
        ComPtr<ID3D12CommandQueue> copy_queue_;
        struct CopyTask {
            ResourceHandle src;
            ResourceHandle dest;
            uint64_t copy_layers_mask;
            union {
                struct {
                    uint64_t src_off;
                    uint64_t dest_off;
                    uint64_t length;
                } BufferCopy;
                struct {
                    uint64_t buffer_off;
                    uint32_t first_subresource;
                    uint32_t num_subresources;
                } TextureCopy;
            } copy_info;
        };
        RAMAllocator ram_allocator_;
        ResAllocator res_allocator_;
        std::deque<ResourceHandle> resource_handles_;
        struct Executable {
            DXDevice& device;
            FenceSet& fences;
            RAMAllocator& ram_alloc;
            ResAllocator& res_alloc;
            CommandQueue<D3D12_COMMAND_LIST_TYPE_COPY> copy_queue;
            std::deque<ResourceHandle> dying_resources;
            std::vector<CopyTask> copy_tasks;

            Executable(DXDevice& device, FenceSet& fences, RAMAllocator& ram_alloc, ResAllocator& res_alloc)
            : device(device), fences(fences), ram_alloc(ram_alloc), res_alloc(res_alloc), copy_queue(device, fences.GetCopyFence(), 64) {

            }

            void Dispatch() {
                CopyResources();
                CleanResource();
            }

            void CleanResource() {
                std::erase_if(dying_resources, [this](ResourceHandle handle) {
                    for (uint64_t i = 0; i < handle->GetLayers(); ++i) {
                        if (!fences.GetRenderFence().IsCompleted(handle->GetRenderFenceValue(i)) ||
                            !fences.GetCopyFence().IsCompleted(handle->GetCopyFenceValue(i)) ||
                            !fences.GetComputeFence().IsCompleted(handle->GetComputeFenceValue(i))) {
                            return false;
                        }
                    }
                    if (handle->GetMemoryType() == ResourceMemoryType::UPLOAD) {
                        for (uint64_t i = 0; i < handle->GetLayers(); ++i) {
                            res_alloc.ReclaimUpload((*handle)[i]);
                        }
                    } else if (handle->GetMemoryType() == ResourceMemoryType::REMOTE) {
                        for (uint64_t i = 0; i < handle->GetLayers(); ++i) {
                            res_alloc.ReclaimRemote((*handle)[i]);
                        }
                    } else {
                        for (uint64_t i = 0; i < handle->GetLayers(); ++i) {
                            res_alloc.ReclaimReadback((*handle)[i]);
                        }
                    }
                    ram_alloc.Deconstruct(handle);
                    return true;
                });
            }

            void CopyResources() {
                std::vector<std::function<void(ID3D12GraphicsCommandList* cmd)>> preds;
                for (uint64_t i = 0; i < copy_tasks.size(); ++i) {
                    preds.emplace_back([&, task = copy_tasks[i]](ID3D12GraphicsCommandList* cmd) {
                        if (task.src == nullptr || task.dest == nullptr) {
                            LFATAL("cannot copy resource, src or dest handle is null");
                        }
                        if (task.src->GetLayers() != task.dest->GetLayers()) {
                            LFATAL("cannot copy resource, source layers not equals to destination, src {} / dest {}",
                                task.src->GetLayers(), task.dest->GetLayers());
                        }

                        const auto src_desc = task.src->GetDesc();
                        const auto dest_desc = task.dest->GetDesc();
                        const auto src_mem = task.src->GetMemoryType();
                        const auto dest_mem = task.dest->GetMemoryType();

                        if (src_mem == ResourceMemoryType::UPLOAD && dest_mem == ResourceMemoryType::REMOTE) { // Upload Task
                            if (src_desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
                                LFATAL("cannot upload resource from UPLOAD heap, source must be a BUFFER, got {}",
                                    static_cast<uint32_t>(src_desc.Dimension));
                            }
                            if (dest_desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) { // Buffer Copy
                                for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                    if (task.copy_layers_mask & (1ull << layer)) {
                                        cmd->CopyBufferRegion(
                                            (*task.dest)[layer], task.copy_info.BufferCopy.dest_off,
                                            (*task.src)[layer], task.copy_info.BufferCopy.src_off,
                                            task.copy_info.BufferCopy.length
                                        );
                                    }
                                }
                            } else if (dest_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) { // 2D Texture Upload
                                const auto& tex_info = task.copy_info.TextureCopy;
                                const uint32_t total_subresources =
                                    static_cast<uint32_t>(dest_desc.MipLevels) * static_cast<uint32_t>(dest_desc.DepthOrArraySize);
                                const uint32_t first_sub = tex_info.first_subresource;
                                const uint32_t num_subs = tex_info.num_subresources == 0
                                    ? (total_subresources - first_sub)
                                    : tex_info.num_subresources;
                                if (first_sub >= total_subresources || num_subs == 0 || first_sub + num_subs > total_subresources) {
                                    LFATAL("cannot upload 2D texture, invalid subresource range [{}, {}) for total {}",
                                        first_sub, first_sub + num_subs, total_subresources);
                                }

                                std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(num_subs);
                                device->GetCopyableFootprints(
                                    &dest_desc, first_sub, num_subs, tex_info.buffer_off,
                                    footprints.data(), nullptr, nullptr, nullptr
                                );

                                for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                    if (task.copy_layers_mask & (1ull << layer)) {
                                        for (uint32_t sub = 0; sub < num_subs; ++sub) {
                                            D3D12_TEXTURE_COPY_LOCATION dst_loc {
                                                .pResource = (*task.dest)[layer],
                                                .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                                .SubresourceIndex = first_sub + sub
                                            };
                                            D3D12_TEXTURE_COPY_LOCATION src_loc {
                                                .pResource = (*task.src)[layer],
                                                .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                .PlacedFootprint = footprints[sub]
                                            };
                                            cmd->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
                                        }
                                    }
                                }
                            } else {
                                LFATAL("unsupported upload destination resource dimension {}",
                                    static_cast<uint32_t>(dest_desc.Dimension));
                            }
                        } else if (src_mem == ResourceMemoryType::REMOTE && dest_mem == ResourceMemoryType::READBACK) { // Download / Readback Task
                            if (dest_desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
                                LFATAL("cannot download resource to READBACK heap, destination must be a BUFFER, got {}",
                                    static_cast<uint32_t>(dest_desc.Dimension));
                            }
                            if (src_desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) { // Buffer Readback
                                for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                    if (task.copy_layers_mask & (1ull << layer)) {
                                        cmd->CopyBufferRegion(
                                            (*task.dest)[layer], task.copy_info.BufferCopy.dest_off,
                                            (*task.src)[layer], task.copy_info.BufferCopy.src_off,
                                            task.copy_info.BufferCopy.length
                                        );
                                    }
                                }
                            } else if (src_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) { // 2D Texture Readback
                                const auto& tex_info = task.copy_info.TextureCopy;
                                const uint32_t total_subresources =
                                    static_cast<uint32_t>(src_desc.MipLevels) * static_cast<uint32_t>(src_desc.DepthOrArraySize);
                                const uint32_t first_sub = tex_info.first_subresource;
                                const uint32_t num_subs = tex_info.num_subresources == 0
                                    ? (total_subresources - first_sub)
                                    : tex_info.num_subresources;
                                if (first_sub >= total_subresources || num_subs == 0 || first_sub + num_subs > total_subresources) {
                                    LFATAL("cannot download 2D texture, invalid subresource range [{}, {}) for total {}",
                                        first_sub, first_sub + num_subs, total_subresources);
                                }

                                std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(num_subs);
                                device->GetCopyableFootprints(
                                    &src_desc, first_sub, num_subs, tex_info.buffer_off,
                                    footprints.data(), nullptr, nullptr, nullptr
                                );

                                for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                    if (task.copy_layers_mask & (1ull << layer)) {
                                        for (uint32_t sub = 0; sub < num_subs; ++sub) {
                                            D3D12_TEXTURE_COPY_LOCATION dst_loc {
                                                .pResource = (*task.dest)[layer],
                                                .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                .PlacedFootprint = footprints[sub]
                                            };
                                            D3D12_TEXTURE_COPY_LOCATION src_loc {
                                                .pResource = (*task.src)[layer],
                                                .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                                .SubresourceIndex = first_sub + sub
                                            };
                                            cmd->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
                                        }
                                    }
                                }
                            } else {
                                LFATAL("unsupported download source resource dimension {}",
                                    static_cast<uint32_t>(src_desc.Dimension));
                            }
                        } else if (src_mem == ResourceMemoryType::REMOTE && dest_mem == ResourceMemoryType::REMOTE) { // Device-to-Device Copy
                            if (src_desc.Dimension != dest_desc.Dimension) {
                                LFATAL("cannot copy REMOTE resource, source dimension not equals to destination, src {} / dest {}",
                                    static_cast<uint32_t>(src_desc.Dimension), static_cast<uint32_t>(dest_desc.Dimension));
                            }
                            if (dest_desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
                                for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                    if (task.copy_layers_mask & (1ull << layer)) {
                                        cmd->CopyBufferRegion(
                                            (*task.dest)[layer], task.copy_info.BufferCopy.dest_off,
                                            (*task.src)[layer], task.copy_info.BufferCopy.src_off,
                                            task.copy_info.BufferCopy.length
                                        );
                                    }
                                }
                            } else if (dest_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                                const auto& tex_info = task.copy_info.TextureCopy;
                                const uint32_t total_subresources =
                                    static_cast<uint32_t>(dest_desc.MipLevels) * static_cast<uint32_t>(dest_desc.DepthOrArraySize);
                                const uint32_t first_sub = tex_info.first_subresource;
                                const uint32_t num_subs = tex_info.num_subresources == 0
                                    ? (total_subresources - first_sub)
                                    : tex_info.num_subresources;
                                if (first_sub >= total_subresources || num_subs == 0 || first_sub + num_subs > total_subresources) {
                                    LFATAL("cannot copy 2D texture, invalid subresource range [{}, {}) for total {}",
                                        first_sub, first_sub + num_subs, total_subresources);
                                }

                                for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                    if (task.copy_layers_mask & (1ull << layer)) {
                                        for (uint32_t sub = 0; sub < num_subs; ++sub) {
                                            D3D12_TEXTURE_COPY_LOCATION dst_loc {
                                                .pResource = (*task.dest)[layer],
                                                .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                                .SubresourceIndex = first_sub + sub
                                            };
                                            D3D12_TEXTURE_COPY_LOCATION src_loc {
                                                .pResource = (*task.src)[layer],
                                                .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                                .SubresourceIndex = first_sub + sub
                                            };
                                            cmd->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
                                        }
                                    }
                                }
                            } else {
                                LFATAL("unsupported REMOTE copy resource dimension {}",
                                    static_cast<uint32_t>(dest_desc.Dimension));
                            }
                        } else {
                            LFATAL("unsupported copy memory types, src {} -> dest {}",
                                static_cast<uint32_t>(src_mem), static_cast<uint32_t>(dest_mem));
                        }
                    });
                }
                auto sync = copy_queue.BatchedCommit(preds);
                for (auto& task : copy_tasks) {
                    for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                        if (task.copy_layers_mask & (1ull << layer)) {
                            task.src->SetCopyFenceValue(sync.GetValue(), layer);
                            task.dest->SetCopyFenceValue(sync.GetValue(), layer);
                        }
                    }
                }
                copy_tasks.clear();
            }

            bool Complete() {
                return dying_resources.empty();
            }
        };
        ParallelExecutor::Executor<Executable> executor_;

    public:
        ResourceManager(DXDevice& device, FenceSet& fences, RenderContext& rctx, RAMAlloc&& ram_alloc, ResAlloc&& res_alloc)
        : device_(device), fences_(fences), rctx_(rctx), ram_allocator_(std::move(ram_alloc)), res_allocator_(std::move(res_alloc)) {

        }

        ResourceHandle InstancingResource(VirtualResourceHandle res) {
            if (res->layers != 1 && res->layers != rctx_.GetBufferIndex()) {
                LFATAL("invalid resource(alias '{}', layers {}) layers count, layers must equals to 1 or buffer count", res->alias, res->layers);
            }
            std::vector<ID3D12Resource*> res_ptrs(res->layers);
            if (res->mem_type == ResourceMemoryType::UPLOAD) {
                for (uint64_t i = 0; i < res->layers; ++i) {
                    res_ptrs[i] = res_allocator_.AllocateUpload(res->desc);
                }
            } else if (res->mem_type == ResourceMemoryType::REMOTE) {
                for (uint64_t i = 0; i < res->layers; ++i) {
                    res_ptrs[i] = res_allocator_.AllocateRemote(res->desc);
                }
            } else {
                for (uint64_t i = 0; i < res->layers; ++i) {
                    res_ptrs[i] = res_allocator_.AllocateReadback(res->desc);
                }
            }
            auto* t = ram_allocator_.Construct(res->desc, res->mem_type, std::move(res_ptrs), std::move(res->alias));
            res->real_handle = t;
            return t;
        }

        void DestroyResource(VirtualResourceHandle res) {
            if (res->real_handle == nullptr) {
                LFATAL("cannot destroy a invalid resource(alias '{}')", res->alias);
            }
            auto n = std::erase_if(resource_handles_, [handle = res->real_handle](const auto h) {
                return h == handle;
            });
            if (n != 1) {
                LFATAL("invalid erase count {} while destroy resource", n);
            }
            executor_.Access([handle = res->real_handle](Executable& e) {
                e.dying_resources.push_back(handle);
            });
        }

        ~ResourceManager() {
            executor_.Access([&](Executable& e) {
                for (auto handle : resource_handles_) {
                    e.dying_resources.push_back(handle);
                }
            });
            resource_handles_.clear();
            executor_.Access([&](Executable& e) {
                while (!e.Complete()) {}
            });
            executor_.Cancel();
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
}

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
#include "types.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"
#include "../io/alloc.h"

namespace Prism
{
    class Resource {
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

    constexpr static uint64_t ResourcesCountHint = 128;

    template<typename RAMAlloc, typename ResAlloc>
    class ResourceManager {
        using RAMAllocator = RAMAlloc;
        using ResAllocator = ResAlloc;

        struct CopyTask {
            ResourceHandle src;
            ResourceHandle dest;
            uint64_t copy_layers_mask;
            CopyType type;
            bool is_texture;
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

        DXDevice& device_;
        FenceSet& fences_;
        RenderContext& rctx_;
        ComPtr<ID3D12CommandQueue> copy_queue_;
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
                if (copy_tasks.empty()) return;
                std::vector<std::function<void(uint64_t, ID3D12GraphicsCommandList*)>> preds;
                preds.reserve(copy_tasks.size());
                for (uint64_t i = 0; i < copy_tasks.size(); ++i) {
                    preds.emplace_back([&, task = copy_tasks[i]](uint64_t fv, ID3D12GraphicsCommandList* cmd) {
                        for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                            if (task.copy_layers_mask & (1ull << layer)) {
                                task.src->SetCopyFenceValue(fv, layer);
                                task.dest->SetCopyFenceValue(fv, layer);
                            }
                        }
                        if (!task.is_texture) {
                            const auto& buf = task.copy_info.BufferCopy;
                            for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                if (task.copy_layers_mask & (1ull << layer)) {
                                    cmd->CopyBufferRegion((*task.dest)[layer], buf.dest_off, (*task.src)[layer], buf.src_off, buf.length);
                                }
                            }
                            return;
                        }
                        const auto& tex = task.copy_info.TextureCopy;
                        if (task.type == CopyType::UPLOAD || task.type == CopyType::READBACK) {
                            const bool is_upload = task.type == CopyType::UPLOAD;
                            const auto tex_desc = is_upload ? task.dest->GetDesc() : task.src->GetDesc();
                            std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(tex.num_subresources);
                            device->GetCopyableFootprints(&tex_desc, tex.first_subresource, tex.num_subresources, tex.buffer_off, footprints.data(), nullptr, nullptr, nullptr);
                            for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                if (!(task.copy_layers_mask & (1ull << layer))) continue;
                                for (uint32_t sub = 0; sub < tex.num_subresources; ++sub) {
                                    D3D12_TEXTURE_COPY_LOCATION tex_loc {
                                        .pResource = is_upload ? (*task.dest)[layer] : (*task.src)[layer],
                                        .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                        .SubresourceIndex = tex.first_subresource + sub
                                    };
                                    D3D12_TEXTURE_COPY_LOCATION buf_loc {
                                        .pResource = is_upload ? (*task.src)[layer] : (*task.dest)[layer],
                                        .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                        .PlacedFootprint = footprints[sub]
                                    };
                                    cmd->CopyTextureRegion(is_upload ? &tex_loc : &buf_loc, 0, 0, 0, is_upload ? &buf_loc : &tex_loc, nullptr);
                                }
                            }
                        } else {
                            for (uint64_t layer = 0; layer < task.src->GetLayers(); ++layer) {
                                if (!(task.copy_layers_mask & (1ull << layer))) continue;
                                for (uint32_t sub = 0; sub < tex.num_subresources; ++sub) {
                                    D3D12_TEXTURE_COPY_LOCATION dst_loc {
                                        .pResource = (*task.dest)[layer],
                                        .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                        .SubresourceIndex = tex.first_subresource + sub
                                    };
                                    D3D12_TEXTURE_COPY_LOCATION src_loc {
                                        .pResource = (*task.src)[layer],
                                        .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                        .SubresourceIndex = tex.first_subresource + sub
                                    };
                                    cmd->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
                                }
                            }
                        }
                    });
                }
                copy_queue.BatchedCommit(preds);
                copy_tasks.clear();
            }

            bool Complete() {
                return dying_resources.empty();
            }
        };

        void ValidateCopy(ResourceHandle src, ResourceHandle dst, CopyType type) const {
            if (src == nullptr || dst == nullptr || src->Invalid() || dst->Invalid()) {
                LFATAL("cannot copy resource, src or dest handle is null or invalid");
            }
            if (src->GetLayers() != dst->GetLayers()) {
                LFATAL("cannot copy resource, source layers {} != dest layers {}", src->GetLayers(), dst->GetLayers());
            }
            const auto src_mem = src->GetMemoryType(), dst_mem = dst->GetMemoryType();
            const bool valid = (type == CopyType::UPLOAD && src_mem == ResourceMemoryType::UPLOAD && dst_mem == ResourceMemoryType::REMOTE)
                || (type == CopyType::READBACK && src_mem == ResourceMemoryType::REMOTE && dst_mem == ResourceMemoryType::READBACK)
                || (type == CopyType::COPY && src_mem == ResourceMemoryType::REMOTE && dst_mem == ResourceMemoryType::REMOTE);
            if (!valid) {
                LFATAL("invalid copy type {} for memory types src {} -> dest {}", static_cast<uint32_t>(type), static_cast<uint32_t>(src_mem), static_cast<uint32_t>(dst_mem));
            }
        }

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

        void DestroyResource(ResourceHandle res) {
            auto n = std::erase_if(resource_handles_, [handle = res](const auto h) {
                return h == handle;
            });
            if (n != 1) {
                LFATAL("invalid erase count {} while destroy resource", n);
            }
            executor_.Access([handle = res](Executable& e) {
                e.dying_resources.push_back(handle);
            });
        }

        void CopyBuffer(ResourceHandle src, ResourceHandle dst, CopyType type, uint64_t copy_mask, uint64_t src_off = 0, uint64_t dst_off = 0, uint64_t length = std::numeric_limits<uint64_t>::max()) {
            ValidateCopy(src, dst, type);
            const auto src_desc = src->GetDesc(), dst_desc = dst->GetDesc();
            if (src_desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || dst_desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
                LFATAL("cannot copy buffer, src ({}) and dest ({}) must both be BUFFER", static_cast<uint32_t>(src_desc.Dimension), static_cast<uint32_t>(dst_desc.Dimension));
            }
            if (src_off > src_desc.Width) {
                LFATAL("cannot copy buffer, src offset {} exceeds src size {}", src_off, src_desc.Width);
            }
            const uint64_t copy_length = length == std::numeric_limits<uint64_t>::max() ? (src_desc.Width - src_off) : length;
            if (copy_length == 0) return;
            if (copy_length > src_desc.Width - src_off || dst_off > dst_desc.Width || copy_length > dst_desc.Width - dst_off) {
                LFATAL("cannot copy buffer, copy range out of bounds (src_off {}, dst_off {}, len {}, src_size {}, dst_size {})", src_off, dst_off, copy_length, src_desc.Width, dst_desc.Width);
            }
            CopyTask task {
                .src = src,
                .dest = dst,
                .copy_layers_mask = copy_mask,
                .type = type,
                .is_texture = false,
                .copy_info = {
                    .BufferCopy = {
                        .src_off = src_off,
                        .dest_off = dst_off,
                        .length = copy_length
                    }
                }
            };
            executor_.Access([&](Executable& e) { e.copy_tasks.push_back(task); });
        }

        void CopyTexture(ResourceHandle src, ResourceHandle dst, CopyType type, uint64_t copy_mask, uint64_t buffer_off = 0, uint32_t first_subresource = 0, uint32_t num_subresources = 0) {
            ValidateCopy(src, dst, type);
            const auto src_desc = src->GetDesc(), dst_desc = dst->GetDesc();
            const bool uses_buffer = type != CopyType::COPY;
            const auto& tex_desc = type == CopyType::READBACK ? src_desc : dst_desc;
            const auto& buf_desc = type == CopyType::READBACK ? dst_desc : src_desc;

            if (type == CopyType::UPLOAD && (src_desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || dst_desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D)) {
                LFATAL("cannot upload texture, expected BUFFER -> TEXTURE2D, got {} -> {}", static_cast<uint32_t>(src_desc.Dimension), static_cast<uint32_t>(dst_desc.Dimension));
            } else if (type == CopyType::READBACK && (src_desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || dst_desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER)) {
                LFATAL("cannot readback texture, expected TEXTURE2D -> BUFFER, got {} -> {}", static_cast<uint32_t>(src_desc.Dimension), static_cast<uint32_t>(dst_desc.Dimension));
            } else if (type == CopyType::COPY) {
                if (src_desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || dst_desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                    LFATAL("cannot copy texture, expected TEXTURE2D -> TEXTURE2D, got {} -> {}", static_cast<uint32_t>(src_desc.Dimension), static_cast<uint32_t>(dst_desc.Dimension));
                }
                if (src_desc.Width != dst_desc.Width || src_desc.Height != dst_desc.Height) {
                    LFATAL("cannot copy texture, src size ({}x{}) != dest size ({}x{})", src_desc.Width, src_desc.Height, dst_desc.Width, dst_desc.Height);
                }
            }

            const uint32_t total_subs = static_cast<uint32_t>(tex_desc.MipLevels) * static_cast<uint32_t>(tex_desc.DepthOrArraySize);
            if (first_subresource >= total_subs) {
                LFATAL("cannot copy 2D texture, first subresource {} out of range for total {}", first_subresource, total_subs);
            }
            const uint32_t resolved_subs = num_subresources == 0 ? (total_subs - first_subresource) : num_subresources;
            if (resolved_subs == 0 || resolved_subs > total_subs - first_subresource) {
                LFATAL("cannot copy 2D texture, invalid subresource range [{}, {}) for total {}", first_subresource, static_cast<uint64_t>(first_subresource) + resolved_subs, total_subs);
            }

            if (type == CopyType::COPY) {
                const uint32_t src_total_subs = static_cast<uint32_t>(src_desc.MipLevels) * static_cast<uint32_t>(src_desc.DepthOrArraySize);
                if (first_subresource >= src_total_subs || resolved_subs > src_total_subs - first_subresource) {
                    LFATAL("cannot copy 2D texture, subresource range [{}, {}) exceeds src total {}", first_subresource, static_cast<uint64_t>(first_subresource) + resolved_subs, src_total_subs);
                }
            }

            if (uses_buffer) {
                if (buffer_off % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT != 0) {
                    LFATAL("cannot copy 2D texture, buffer offset {} not aligned to {}", buffer_off, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
                }
                uint64_t required_bytes = 0;
                device_->GetCopyableFootprints(&tex_desc, first_subresource, resolved_subs, buffer_off, nullptr, nullptr, nullptr, &required_bytes);
                if (buffer_off > buf_desc.Width || required_bytes > buf_desc.Width - buffer_off) {
                    LFATAL("cannot copy 2D texture, buffer size {} too small for offset {} + required {}", buf_desc.Width, buffer_off, required_bytes);
                }
            }
            CopyTask task {
                .src = src,
                .dest = dst,
                .copy_layers_mask = copy_mask,
                .type = type,
                .is_texture = true,
                .copy_info = {
                    .TextureCopy = {
                        .buffer_off = buffer_off,
                        .first_subresource = first_subresource,
                        .num_subresources = resolved_subs
                    }
                }
            };
            executor_.Access([&](Executable& e) { e.copy_tasks.push_back(task); });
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
}

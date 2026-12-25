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
#include "../unicmd/graphics_cmd_transpiler_d3d12.h"
#include "../unicmd/unicmds.h"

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

        void CleanResourceUnlocked() {
            std::erase_if(dying_resources_, [this](VirtualResourceHandle handle) {
                for (uint64_t i = 0; i < handle->layers; ++i) {
                    if (!fences_.GetRenderFence().IsCompleted(handle->graphics_fence_values[i]) ||
                        !fences_.GetCopyFence().IsCompleted(handle->copy_fence_values[i]) ||
                        !fences_.GetComputeFence().IsCompleted(handle->compute_fence_values[i])) {
                        return false;
                    }
                }
                if (handle->mem_type == ResourceMemoryType::UPLOAD) {
                    for (uint64_t i = 0; i < handle->layers; ++i) res_allocator_.ReclaimUpload(handle->GetResourcePtr(i));
                } else if (handle->mem_type == ResourceMemoryType::REMOTE) {
                    for (uint64_t i = 0; i < handle->layers; ++i) res_allocator_.ReclaimRemote(handle->GetResourcePtr(i));
                } else if (handle->mem_type == ResourceMemoryType::READBACK) {
                    for (uint64_t i = 0; i < handle->layers; ++i) res_allocator_.ReclaimReadback(handle->GetResourcePtr(i));
                } else if (handle->mem_type == ResourceMemoryType::HOSTED_REMOTE) {
                    
                }
                LDEBUG("Destroyed a virtual resource: alias '{}' with {} layers", handle->alias, handle->layers);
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

        VirtualResourceHandle HostResource(const std::string& alias,
            const std::vector<ID3D12Resource*>& resources, UniResourceStates initial_states,
            ResourceMemoryType mem_type, ResourceLifetimeType lifetime_type = ResourceLifetimeType::PERSIST) {
            std::lock_guard lock(mtx_);
            RUNTIME_ASSERT(!resources.empty());
            auto* t = ram_allocator_.Construct(alias, resources.back()->GetDesc(), lifetime_type, mem_type, static_cast<uint32_t>(resources.size()), initial_states, resources);
            if (mem_type == ResourceMemoryType::HOSTED_UPLOAD || mem_type == ResourceMemoryType::HOSTED_READBACK) {
                for (uint32_t i = 0; i < t->layers; ++i) DXASSERT(t->d3d12_resources[i]->Map(0, nullptr, &t->mapped[i]));
            }
            LDEBUG("Instanced a existed resource: alias '{}' with {} layers", t->alias, t->layers);
            resource_handles_.push_back(t);
            return t;
        }

        VirtualResourceHandle DeclareResource(const std::string& alias,
            const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type,
            uint32_t layers, UniResourceStates initial_states = UniResourceStates::COMMON,
            std::optional<D3D12_CLEAR_VALUE>&& clear_value = std::nullopt) {
            std::lock_guard lock(mtx_);
            auto* t = ram_allocator_.Construct(alias, desc, lifetime_type, mem_type, layers, initial_states, std::move(clear_value));
            resource_handles_.push_back(t);
            return t;
        }

        std::optional<VirtualResourceHandle> FindResourceByAlias(const std::string& alias) {
            std::lock_guard lock(mtx_);
            auto found = std::ranges::find_if(resource_handles_, [&](const VirtualResourceHandle h) { return h->alias == alias; });
            if (found != resource_handles_.end()) return *found;
            return std::nullopt;
        }

        VirtualResourceHandle InstancingResource(VirtualResourceHandle res) {
            if (res->layers != 1 && res->layers != rctx_.GetBufferCount()) {
                LFATAL("invalid resource(alias '{}', layers {}) layers count, layers must equals to 1 or buffer count", res->alias, res->layers);
            }
            std::lock_guard lock(mtx_);
            if (res->instanced) return res;
            std::vector<ID3D12Resource*> res_ptrs(res->layers);
            if (res->mem_type == ResourceMemoryType::UPLOAD) {
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateUpload(res->desc);
            } else if (res->mem_type == ResourceMemoryType::REMOTE) {
                const D3D12_CLEAR_VALUE* cv = res->clear_value.has_value() ? &res->clear_value.value() : nullptr;
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateRemote(res->desc, D3D12_RESOURCE_STATE_COMMON, cv);
            } else if (res->mem_type == ResourceMemoryType::READBACK) {
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = res_allocator_.AllocateReadback(res->desc);
            } else {
                LFATAL("Cannot instance HOSTED resource (alias '{}'): hosted resources must be created via HostResource", res->alias);
            }
            res->instanced = true;
            for (uint32_t i = 0; i < res->layers; ++i) {
                res->d3d12_resources[i] = res_ptrs[i];
                if (res->mem_type == ResourceMemoryType::UPLOAD || res->mem_type == ResourceMemoryType::READBACK) {
                    DXASSERT(res_ptrs[i]->Map(0, nullptr, &res->mapped[i]));
                }
            }
            LDEBUG("Instanced a virtual resource: alias '{}' with {} layers", res->alias, res->layers);
            return res;
        }

        bool IsResourceIdle(VirtualResourceHandle handle) const {
            for (uint32_t i = 0; i < handle->layers; ++i) {
                if (!fences_.GetRenderFence().IsCompleted(handle->graphics_fence_values[i]) ||
                    !fences_.GetCopyFence().IsCompleted(handle->copy_fence_values[i]) ||
                    !fences_.GetComputeFence().IsCompleted(handle->compute_fence_values[i])) {
                    return false;
                }
            }
            return true;
        }

        uint64_t CalcResourceSize(const D3D12_RESOURCE_DESC& desc, uint32_t layers = 1) const {
            return rctx_.GetDevice()->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes * layers;
        }

        void DestroyResource(VirtualResourceHandle res) {
            std::lock_guard lock(mtx_);
            if (auto n = std::erase_if(resource_handles_, [handle = res](const auto h) { return h == handle; }); n != 1) {
                LFATAL("Invalid erase count {} while destroy resource", n);
            }
            dying_resources_.push_back(res);
        }

        void CleanResource() {
            std::lock_guard lock(mtx_);
            CleanResourceUnlocked();
        }

        RAMAllocator& GetRAMAllocator() {
            return ram_allocator_;
        }

        ResAllocator& GetGRAMAllocator() {
            return res_allocator_;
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

            bool operator==(const TransientUsage& other) const {
                return resource == other.resource;
            }

            bool operator<(const TransientUsage& other) const {
                return reinterpret_cast<uint64_t>(resource) < reinterpret_cast<uint64_t>(other.resource);
            }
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

        std::set<TransientUsage> usages_;
        std::vector<TransientAllocateInfo> alloc_infos_;

    public:
        TransientResourceMap(DXDevice& device, uint64_t capacity) : device_(device), capacity_(capacity) {
            const D3D12_HEAP_DESC desc {
                .SizeInBytes = capacity_,
                .Properties = {
                    .Type = D3D12_HEAP_TYPE_DEFAULT,
                    .CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
                    .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
                    .CreationNodeMask = 0,
                    .VisibleNodeMask = 0
                },
                .Alignment = 0,
                .Flags = D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES
            };
            DXASSERT(device_->CreateHeap(&desc, IID_PPV_ARGS(&heap_)));
            Reset();
        }

        void UpdatePassUsage(VirtualResourceHandle h, uint64_t pass_id) {
            TransientUsage search { .resource = h };
            if (auto found = usages_.find(search); found == usages_.end()) {
                const auto alloc_info = device_->GetResourceAllocationInfo(0, 1, &h->desc);
                usages_.insert(TransientUsage{
                    .size = alloc_info.SizeInBytes,
                    .alignment = alloc_info.Alignment,
                    .first_pass = pass_id,
                    .last_pass = pass_id,
                    .resource = h
                });
            } else {
                found->last_pass = pass_id;
            }
        }

        const std::vector<TransientAllocateInfo>& GetAllocateInfos() const {
            return alloc_infos_;
        }

        void Reset() {
            usages_.clear();
            alloc_infos_.clear();
            free_blocks_.clear();
            dead_blocks_.clear();
            free_blocks_.emplace_back(0, capacity_);
        }

        std::string OutputDebugMap(const std::vector<TransientAllocateInfo>& alloc_info, uint64_t passes) {
            std::stringstream dbg_info;
            dbg_info << std::format("{} {}\n", capacity_, passes);
            for (auto& ai : alloc_info) {
                dbg_info << std::format("{} {} {} {} ", ai.resource->alias, ai.offset, ai.size, ai.aliasing_barriers.size());
                for (auto& ab : ai.aliasing_barriers) {
                    dbg_info << ab.before->alias << " ";
                }
                dbg_info << std::endl;
            }
            return dbg_info.str();
        }

        ID3D12Resource* CreatePlacedResource(const TransientAllocateInfo& ai) {
            ID3D12Resource* res;
            DXASSERT(device_->CreatePlacedResource(heap_.Detach(), ai.offset, &ai.resource->desc,
                UniGraphicsCommandTranspilerD3D12::TranslateState(ai.resource->init_state),
                ai.resource->clear_value.has_value() ? &ai.resource->clear_value.value() : nullptr, IID_PPV_ARGS(&res)));
            return res;
        }

        ID3D12Heap* GetHeap() const { return heap_.Get(); }

        void Build(uint64_t passes) {
            Reset();
            std::vector<FreeBlock> allocated_ranges(usages_.size());

            auto calc_aligned = [](uint64_t blk_offset, const TransientUsage& usage) -> std::pair<uint64_t, uint64_t> {
                const uint64_t align = usage.alignment ? usage.alignment : D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
                const uint64_t aligned_off = ((blk_offset + align - 1) / align) * align;
                return { aligned_off, (aligned_off - blk_offset) + usage.size };
            };

            auto free_range = [this](uint64_t offset, uint64_t size, VirtualResourceHandle owner) {
                auto next_it = std::ranges::lower_bound(free_blocks_, offset, {}, &FreeBlock::offset);
                const bool merge_prev = (next_it != free_blocks_.begin()) && (std::prev(next_it)->offset + std::prev(next_it)->size == offset);
                const bool merge_next = (next_it != free_blocks_.end()) && (offset + size == next_it->offset);

                if (merge_prev && merge_next) {
                    std::prev(next_it)->size += size + next_it->size;
                    free_blocks_.erase(next_it);
                } else if (merge_prev) {
                    std::prev(next_it)->size += size;
                } else if (merge_next) {
                    next_it->offset = offset;
                    next_it->size += size;
                } else {
                    free_blocks_.insert(next_it, FreeBlock { .offset = offset, .size = size });
                }

                auto dead_pos = std::ranges::lower_bound(dead_blocks_, offset, {}, &DeadBlock::beg);
                dead_blocks_.insert(dead_pos, DeadBlock { .beg = offset, .end = offset + size, .owner = owner });
            };

            FORI(passes) {
                if (i > 0) {
                    for (size_t idx = 0; idx < usages_.size(); ++idx) {
                        if (usages_[idx].last_pass + 1 == i) {
                            const auto& range = allocated_ranges[idx];
                            free_range(range.offset, range.size, usages_[idx].resource);
                        }
                    }
                }

                for (size_t idx = 0; idx < usages_.size(); ++idx) {
                    const auto& usage = usages_[idx];
                    if (usage.first_pass != i) continue;

                    auto best_fit_it = free_blocks_.end();
                    for (auto fb_it = free_blocks_.begin(); fb_it != free_blocks_.end(); ++fb_it) {
                        const auto [_, required] = calc_aligned(fb_it->offset, usage);
                        if (required <= fb_it->size) {
                            if (best_fit_it == free_blocks_.end() || best_fit_it->size > fb_it->size) best_fit_it = fb_it;
                        }
                    }
                    if (best_fit_it == free_blocks_.end()) {
#ifndef NDEBUG
                        WriteStringIntoFile("TRANSIENT_MAP_DEBUGINFO.txt", OutputDebugMap(passes));
#endif
                        LFATAL("Cannot build transient resource map (capacity {} bytes): no free block for '{}' ({} bytes). Try to enlarge transient map size",
                            capacity_, usage.resource ? usage.resource->alias : "unknown", usage.size);
                    }

                    const uint64_t consumed_offset = best_fit_it->offset;
                    const auto [aligned_off, required] = calc_aligned(consumed_offset, usage);
                    uint64_t consumed_size = best_fit_it->size;
                    if (best_fit_it->size - required >= kMinSliceSize) {
                        consumed_size = required;
                        best_fit_it->offset = consumed_offset + required;
                        best_fit_it->size -= required;
                    } else {
                        free_blocks_.erase(best_fit_it);
                    }

                    allocated_ranges[idx] = FreeBlock { .offset = consumed_offset, .size = consumed_size };
                    auto& alloc_info = alloc_infos_[idx];
                    alloc_info.begin_pass = usage.begin_pass;
                    alloc_info.end_pass = usage.end_pass;
                    alloc_info.offset = aligned_off;
                    alloc_info.size = usage.size;

                    const uint64_t alloc_beg = consumed_offset;
                    const uint64_t alloc_end = consumed_offset + consumed_size;
                    auto first = std::ranges::upper_bound(dead_blocks_, alloc_beg, {}, &DeadBlock::end);
                    auto last = first;
                    while (last != dead_blocks_.end() && last->beg < alloc_end) {
                        auto& barriers = alloc_info.aliasing_barriers;
                        const bool exists = std::ranges::any_of(barriers, [&](const auto& b) { return b.before == last->owner; });
                        if (!exists) barriers.push_back({ .before = last->owner, .after = usage.resource });
                        ++last;
                    }
                    if (first != last) {
                        std::optional<DeadBlock> left_rem, right_rem;
                        if (first->beg < alloc_beg) left_rem = DeadBlock { .beg = first->beg, .end = alloc_beg, .owner = first->owner };
                        auto prev_last = std::prev(last);
                        if (prev_last->end > alloc_end) right_rem = DeadBlock { .beg = alloc_end, .end = prev_last->end, .owner = prev_last->owner };
                        auto insert_pos = dead_blocks_.erase(first, last);
                        if (right_rem) insert_pos = dead_blocks_.insert(insert_pos, *right_rem);
                        if (left_rem)  dead_blocks_.insert(insert_pos, *left_rem);
                    }
                }
            }
        }

    private:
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
        BindlessHeap(DXDevice& device, uint32_t size) : device_(device), total_(size), handles_(size) {
            increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            D3D12_DESCRIPTOR_HEAP_DESC desc {
                .Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                .NumDescriptors = total_,
                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
                .NodeMask = 0
            };
            DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
        }

        using Handle = uint64_t;

        Handle AllocateHandle(VirtualResourceHandle res) {
            std::lock_guard lock(mtx_);
            if (alloc_index_ + res->layers > total_) {
                LFATAL("Cannot allocate handle in bindless heap, there is no slot available. Total {}", total_);
            }
            const Handle h = alloc_index_;
            handles_[h] = {
                .state = HandleState::Unbound,
                .res = res,
                .heap_offset_ = h
            };
            alloc_index_ += res->layers;
            return h;
        }

        Handle AllocateRange(uint32_t count) {
            std::lock_guard lock(mtx_);
            if (alloc_index_ + count > total_) {
                LFATAL("Cannot allocate range ({}) in bindless heap, there is no slot available. Total {}", count, total_);
            }
            const Handle base = alloc_index_;
            for (uint32_t i = 0; i < count; ++i) {
                handles_[base + i] = {
                    .state = HandleState::Unbound,
                    .res = nullptr,
                    .heap_offset_ = base + i
                };
            }
            alloc_index_ += count;
            return base;
        }

        Handle BindHandle(Handle h, VirtualResourceHandle res) {
            std::lock_guard lock(mtx_);
            if (handles_[h].state == HandleState::Bound) {
                LWARN("Bindless Heap slot {} is already placed", h);
            }
            auto& handle = handles_[h];
            handle.state = HandleState::Bound;
            handle.res = res;
            auto desc_handle = heap_->GetCPUDescriptorHandleForHeapStart();
            desc_handle.ptr += increment_ * handle.heap_offset_;
            FORI(handle.res->layers) {
                device_->CreateShaderResourceView(handle.res->GetResourcePtr(i), nullptr, desc_handle);
                desc_handle.ptr += increment_;
            }
            return h;
        }

        void EvictHandle(Handle h) {
            std::lock_guard lock(mtx_);
            if (handles_[h].state == HandleState::Unbound) {
                LFATAL("Cannot evict a handle in bindless heap because it is unbound");
            }
            handles_[h].state = HandleState::Unbound;
            handles_[h].res = nullptr;
        }

        VirtualResourceHandle GetResourceHandle(Handle h) const {
            std::lock_guard lock(mtx_);
            return handles_[h].state == HandleState::Bound ? handles_[h].res : nullptr;
        }

        uint32_t GetDescriptorIndex(Handle h, uint32_t layer = 0) const {
            std::lock_guard lock(mtx_);
            return static_cast<uint32_t>(handles_[h].heap_offset_ + layer);
        }

        ID3D12DescriptorHeap* operator->() const { return heap_.Get(); }
        operator ID3D12DescriptorHeap*() const { return heap_.Get(); }

        std::optional<D3D12_CPU_DESCRIPTOR_HANDLE> GetCPUHandle(Handle h, uint64_t i) {
            std::lock_guard lock(mtx_);
            const auto& handle = handles_[h];
            if (handle.state == HandleState::Unbound) {
                return std::nullopt;
            }
            if (i >= handle.res->layers) {
                LFATAL("Cannot get resource layer {} for resource (alias '{}', layers {}): out of bounds", i, handle.res->alias, handle.res->layers);
            }
            auto chandle = heap_->GetCPUDescriptorHandleForHeapStart();
            chandle.ptr += increment_ * (handle.heap_offset_ + i);
            return chandle;
        }

        std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> GetGPUHandle(Handle h, uint64_t i) const {
            std::lock_guard lock(mtx_);
            const auto& handle = handles_[h];
            if (handle.state == HandleState::Unbound) {
                return std::nullopt;
            }
            if (i >= handle.res->layers) {
                LFATAL("Cannot get resource layer {} for resource (alias '{}', layers {}): out of bounds", i, handle.res->alias, handle.res->layers);
            }
            auto ghandle = heap_->GetGPUDescriptorHandleForHeapStart();
            ghandle.ptr += increment_ * (handle.heap_offset_ + i);
            return ghandle;
        }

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

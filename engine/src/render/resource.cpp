#include "../../include/render/resource.h"

#include <algorithm>
#include <sstream>

#include "../../include/types.h"
#include "../../include/unicmd/unicmd_types_transpiler_d3d12.h"

namespace Prism {
    VirtualResource::VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc,
        ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type, uint32_t layers,
        UniResourceStates initial_states, std::optional<D3D12_CLEAR_VALUE>&& clear_value)
        : alias(alias), desc(desc), lifetime_type(lifetime_type), mem_type(mem_type), clear_value(std::move(clear_value)), layers(layers),
          init_state(initial_states), track_states(union_init_array<kMaxLayers>(initial_states)), d3d12_resources {}, instanced(false),
          graphics_fence_values {}, copy_fence_values {}, compute_fence_values {} {}

    VirtualResource::VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc,
        ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type, uint32_t layers, UniResourceStates initial_states,
        const std::vector<ID3D12Resource*>& r)
        : alias(alias), desc(desc), lifetime_type(lifetime_type), mem_type(mem_type), clear_value(std::nullopt), layers(layers),
          init_state(initial_states), track_states(union_init_array<kMaxLayers>(initial_states)), d3d12_resources(vector_to_array<ID3D12Resource*, kMaxLayers>(r)),
          instanced(true), graphics_fence_values {}, copy_fence_values {}, compute_fence_values {} {}

    VirtualResource::VirtualResource(const std::string& alias)
        : VirtualResource(alias, {}, ResourceLifetimeType::TRANSIENT, ResourceMemoryType::UPLOAD, 0) {}

    UniResourceStates& VirtualResource::GetTrackStates(uint32_t i) {
        return track_states[layers == 1 ? 0 : i];
    }

    const UniResourceStates& VirtualResource::GetTrackStates(uint32_t i) const {
        return track_states[layers == 1 ? 0 : i];
    }

    uint64_t VirtualResource::GetGraphicsFenceValue(uint32_t i) const {
        return graphics_fence_values[layers == 1 ? 0 : i].load();
    }

    uint64_t VirtualResource::GetCopyFenceValue(uint32_t i) const {
        return copy_fence_values[layers == 1 ? 0 : i].load();
    }

    uint64_t VirtualResource::GetComputeFenceValue(uint32_t i) const {
        return compute_fence_values[layers == 1 ? 0 : i].load();
    }

    void VirtualResource::SetGraphicsFenceValue(uint64_t val, uint32_t i) {
        graphics_fence_values[layers == 1 ? 0 : i].store(val);
    }

    void VirtualResource::SetCopyFenceValue(uint64_t val, uint32_t i) {
        copy_fence_values[layers == 1 ? 0 : i].store(val);
    }

    void VirtualResource::SetComputeFenceValue(uint64_t val, uint32_t i) {
        compute_fence_values[layers == 1 ? 0 : i].store(val);
    }

    ID3D12Resource* VirtualResource::GetResourcePtr(uint32_t layer) {
        return d3d12_resources[layers == 1 ? 0 : layer];
    }

    const ID3D12Resource* VirtualResource::GetResourcePtr(uint32_t layer) const {
        return d3d12_resources[layers == 1 ? 0 : layer];
    }

    void* VirtualResource::GetMapped(uint32_t layer) const {
        return mapped[layers == 1 ? 0 : layer];
    }

    bool VirtualResource::Instanced() const {
        return instanced;
    }

    VirtualResource::operator bool() const {
        return instanced;
    }

    bool VirtualResource::operator==(const VirtualResource& other) const {
        return alias == other.alias;
    }


    void ResourceManager::GCWorker::Dispatch() {
        mgr_.CleanResource();
    }

    void ResourceManager::CleanResourceUnlocked() {
        std::erase_if(dying_resources_, [this](VirtualResourceHandle handle) {
            for (uint64_t i = 0; i < handle->layers; ++i) {
                if (!fences_.GetRenderFence().IsCompleted(handle->graphics_fence_values[i]) ||
                    !fences_.GetCopyFence().IsCompleted(handle->copy_fence_values[i]) ||
                    !fences_.GetComputeFence().IsCompleted(handle->compute_fence_values[i])) {
                    return false;
                }
            }
            if (handle->instanced) {
                if (handle->mem_type == ResourceMemoryType::UPLOAD) {
                    for (uint64_t i = 0; i < handle->layers; ++i) upload_buffer_map_.Reclaim(handle->GetResourcePtr(i));
                } else if (handle->mem_type == ResourceMemoryType::REMOTE) {
                    const bool is_residency = handle->lifetime_type == ResourceLifetimeType::RESIDENCY;
                    if (handle->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
                        auto& map = is_residency ? residency_buffer_map_ : persist_buffer_map_;
                        for (uint64_t i = 0; i < handle->layers; ++i) map.Reclaim(handle->GetResourcePtr(i));
                    } else {
                        auto& map = is_residency ? residency_texture_map_ : persist_texture_map_;
                        for (uint64_t i = 0; i < handle->layers; ++i) map.Reclaim(handle->GetResourcePtr(i));
                    }
                } else if (handle->mem_type == ResourceMemoryType::READBACK) {
                    for (uint64_t i = 0; i < handle->layers; ++i) readback_buffer_map_.Reclaim(handle->GetResourcePtr(i));
                }
            }
            LDEBUG("Destroyed a virtual resource: alias '{}' with {} layers", handle->alias, handle->layers);
            ram_allocator_.Deconstruct(handle);
            return true;
        });
    }

    ResourceManager::ResourceManager(FenceSet& fences, RenderContext& rctx, TopGRAMAllocator& top_gram, WorkerGroup& wg, uint64_t resources_hint,
        uint64_t persist_buffer_size, uint64_t persist_texture_size,
        uint64_t residency_buffer_size, uint64_t residency_texture_size)
        : fences_(fences), rctx_(rctx), top_gram_(top_gram), wg_(wg), ram_allocator_(resources_hint),
          persist_buffer_map_(top_gram.GetDevice(), top_gram.GetPersistBufferHeap(), 0, persist_buffer_size, "PersistBufferMap"),
          persist_texture_map_(top_gram.GetDevice(), top_gram.GetPersistTextureHeap(), 0, persist_texture_size, "PersistTextureMap"),
          residency_buffer_map_(top_gram.GetDevice(), top_gram.GetPersistBufferHeap(), persist_buffer_size, residency_buffer_size, "ResidencyBufferMap"),
          residency_texture_map_(top_gram.GetDevice(), top_gram.GetPersistTextureHeap(), persist_texture_size, residency_texture_size, "ResidencyTextureMap"),
          upload_buffer_map_(top_gram.GetDevice(), top_gram.GetUploadHeap(), 0, top_gram.GetProfile().upload_size, "UploadBufferMap"),
          readback_buffer_map_(top_gram.GetDevice(), top_gram.GetReadbackHeap(), 0, top_gram.GetProfile().readback_size, "ReadbackBufferMap"),
          gc_handle_(wg.Add(GCWorker(*this))) {
        if (persist_buffer_size + residency_buffer_size > top_gram.GetProfile().persist_buffer_size) {
            LFATAL("ResourceManager buffer budget ({} + {} = {}) exceeds TopGRAMAllocator persist_buffer_size ({})",
                persist_buffer_size, residency_buffer_size, persist_buffer_size + residency_buffer_size, top_gram.GetProfile().persist_buffer_size);
        }
        if (persist_texture_size + residency_texture_size > top_gram.GetProfile().persist_texture_size) {
            LFATAL("ResourceManager texture budget ({} + {} = {}) exceeds TopGRAMAllocator persist_texture_size ({})",
                persist_texture_size, residency_texture_size, persist_texture_size + residency_texture_size, top_gram.GetProfile().persist_texture_size);
        }
    }

    D3D12_RESOURCE_DESC ResourceManager::BufferDesc(uint64_t bytes, D3D12_RESOURCE_FLAGS flags) {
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

    D3D12_RESOURCE_DESC ResourceManager::Texture2DDesc(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t mip_levels, D3D12_RESOURCE_FLAGS flags) {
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

    VirtualResourceHandle ResourceManager::HostResource(const std::string& alias,
        const std::vector<ID3D12Resource*>& resources, UniResourceStates initial_states,
        ResourceMemoryType mem_type, ResourceLifetimeType lifetime_type) {
        std::lock_guard lock(mtx_);
        RUNTIME_ASSERT(!resources.empty());
        auto* t = ram_allocator_.Construct(alias, resources.back()->GetDesc(), lifetime_type, mem_type, static_cast<uint32_t>(resources.size()), initial_states, resources);
        if (mem_type == ResourceMemoryType::HOSTED_UPLOAD) {
            constexpr D3D12_RANGE read_range { 0, 0 };
            for (uint32_t i = 0; i < t->layers; ++i) DXASSERT(t->d3d12_resources[i]->Map(0, &read_range, &t->mapped[i]));
        } else if (mem_type == ResourceMemoryType::HOSTED_READBACK) {
            for (uint32_t i = 0; i < t->layers; ++i) DXASSERT(t->d3d12_resources[i]->Map(0, nullptr, &t->mapped[i]));
        }
        LDEBUG("Instanced a existed resource: alias '{}' with {} layers", t->alias, t->layers);
        resource_handles_.push_back(t);
        return t;
    }

    VirtualResourceHandle ResourceManager::DeclareResource(const std::string& alias,
        const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type,
        uint32_t layers, UniResourceStates initial_states, std::optional<D3D12_CLEAR_VALUE>&& clear_value) {
        std::lock_guard lock(mtx_);
        auto* t = ram_allocator_.Construct(alias, desc, lifetime_type, mem_type, layers, initial_states, std::move(clear_value));
        resource_handles_.push_back(t);
        return t;
    }

    std::optional<VirtualResourceHandle> ResourceManager::FindResourceByAlias(const std::string& alias) {
        std::lock_guard lock(mtx_);
        auto found = std::ranges::find_if(resource_handles_, [&](const VirtualResourceHandle h) { return h->alias == alias; });
        if (found != resource_handles_.end()) return *found;
        return std::nullopt;
    }

    VirtualResourceHandle ResourceManager::InstancingResource(VirtualResourceHandle res) {
        if (res->layers != 1 && res->layers != rctx_.GetBufferCount()) {
            LFATAL("invalid resource(alias '{}', layers {}) layers count, layers must equals to 1 or buffer count", res->alias, res->layers);
        }
        std::lock_guard lock(mtx_);
        if (res->instanced) return res;
        std::vector<ID3D12Resource*> res_ptrs(res->layers);
        if (res->mem_type == ResourceMemoryType::UPLOAD) {
            for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = upload_buffer_map_.Allocate(res->desc, D3D12_RESOURCE_STATE_GENERIC_READ);
        } else if (res->mem_type == ResourceMemoryType::REMOTE) {
            if (res->lifetime_type == ResourceLifetimeType::TRANSIENT) {
                LFATAL("Cannot instance transient REMOTE resource (alias '{}') via ResourceManager: use RenderGraph::AllocateTransientResource", res->alias);
            }
            const bool is_residency = res->lifetime_type == ResourceLifetimeType::RESIDENCY;
            const auto d3d_init_state = TranslateStateD3D12(res->init_state);
            if (res->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
                auto& map = is_residency ? residency_buffer_map_ : persist_buffer_map_;
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = map.Allocate(res->desc, d3d_init_state);
            } else {
                auto& map = is_residency ? residency_texture_map_ : persist_texture_map_;
                const D3D12_CLEAR_VALUE* cv = res->clear_value.has_value() ? &res->clear_value.value() : nullptr;
                for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = map.Allocate(res->desc, d3d_init_state, cv);
            }
        } else if (res->mem_type == ResourceMemoryType::READBACK) {
            for (uint64_t i = 0; i < res->layers; ++i) res_ptrs[i] = readback_buffer_map_.Allocate(res->desc, D3D12_RESOURCE_STATE_COPY_DEST);
        } else {
            LFATAL("Cannot instance HOSTED resource (alias '{}'): hosted resources must be created via HostResource", res->alias);
        }
        res->instanced = true;
        for (uint32_t i = 0; i < res->layers; ++i) {
            res->d3d12_resources[i] = res_ptrs[i];
            DXASSERT(res->d3d12_resources[i]->SetName(StringToWString(std::format("{} #{}", res->alias, i)).c_str()));
            if (res->mem_type == ResourceMemoryType::UPLOAD) {
                constexpr D3D12_RANGE read_range { 0, 0 };
                DXASSERT(res_ptrs[i]->Map(0, &read_range, &res->mapped[i]));
            } else if (res->mem_type == ResourceMemoryType::READBACK) {
                DXASSERT(res_ptrs[i]->Map(0, nullptr, &res->mapped[i]));
            }
        }
        LDEBUG("Instanced a virtual resource: alias '{}' with {} layers", res->alias, res->layers);
        return res;
    }

    bool ResourceManager::IsResourceIdle(VirtualResourceHandle handle) const {
        for (uint32_t i = 0; i < handle->layers; ++i) {
            if (!fences_.GetRenderFence().IsCompleted(handle->graphics_fence_values[i]) ||
                !fences_.GetCopyFence().IsCompleted(handle->copy_fence_values[i]) ||
                !fences_.GetComputeFence().IsCompleted(handle->compute_fence_values[i])) {
                return false;
            }
        }
        return true;
    }

    uint64_t ResourceManager::CalcResourceSize(const D3D12_RESOURCE_DESC& desc, uint32_t layers) const {
        return rctx_.GetDevice()->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes * layers;
    }

    void ResourceManager::DestroyResource(VirtualResourceHandle res) {
        std::lock_guard lock(mtx_);
        if (auto n = std::erase_if(resource_handles_, [handle = res](const auto h) { return h == handle; }); n != 1) {
            LFATAL("Invalid erase count {} while destroy resource", n);
        }
        dying_resources_.push_back(res);
    }

    void ResourceManager::CleanResource() {
        std::lock_guard lock(mtx_);
        CleanResourceUnlocked();
    }

    ResourceManager::RAMAllocator& ResourceManager::GetRAMAllocator() {
        return ram_allocator_;
    }

    TopGRAMAllocator& ResourceManager::GetTopGRAMAllocator() const {
        return top_gram_;
    }

    uint64_t ResourceManager::GetPersistBufferBudget() const {
        return persist_buffer_map_.GetCapacity();
    }

    uint64_t ResourceManager::GetPersistTextureBudget() const {
        return persist_texture_map_.GetCapacity();
    }

    uint64_t ResourceManager::GetResidencyBufferBudget() const {
        return residency_buffer_map_.GetCapacity();
    }

    uint64_t ResourceManager::GetResidencyTextureBudget() const {
        return residency_texture_map_.GetCapacity();
    }

    ResourceManager::~ResourceManager() {
        gc_handle_.Cancel();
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

    ConstantResourceMap::ConstantResourceMap(ResourceManager& res_mgr, const std::string& alias, uint64_t capacity)
        : res_mgr_(res_mgr), capacity_(capacity),
          buffer_res_(res_mgr.DeclareResource(alias, ResourceManager::BufferDesc(capacity),
              ResourceLifetimeType::PERSIST, ResourceMemoryType::UPLOAD, 1)) {
        res_mgr_.InstancingResource(buffer_res_);
        mapped_ptr_ = static_cast<uint8_t*>(buffer_res_->GetMapped(0));
    }

    ConstantResourceMap::ConstantResourceMap(ConstantResourceMap&& other) noexcept
        : res_mgr_(other.res_mgr_), capacity_(other.capacity_),
          buffer_res_(std::exchange(other.buffer_res_, nullptr)),
          mapped_ptr_(std::exchange(other.mapped_ptr_, nullptr)),
          cursor_(std::exchange(other.cursor_, 0)) {}

    ConstantResourceMap::Allocation ConstantResourceMap::Allocate(uint64_t bytes, uint64_t alignment) {
        const uint64_t mask = alignment - 1ull;
        const uint64_t aligned_offset = (cursor_ + mask) & ~mask;
        const uint64_t aligned_size = (bytes + mask) & ~mask;
        if (aligned_offset + aligned_size > capacity_) {
            LFATAL("ConstantResourceMap out of memory (capacity {} bytes, requested {} bytes)", capacity_, aligned_size);
        }
        cursor_ = aligned_offset + aligned_size;
        return { .resource = buffer_res_, .offset = aligned_offset, .ptr = mapped_ptr_ + aligned_offset };
    }

    void ConstantResourceMap::Reset() {
        cursor_ = 0;
    }

    uint64_t ConstantResourceMap::Used() const {
        return cursor_;
    }

    uint64_t ConstantResourceMap::Capacity() const {
        return capacity_;
    }

    ConstantResourceMap::~ConstantResourceMap() {
        if (buffer_res_ != nullptr) res_mgr_.DestroyResource(buffer_res_);
    }


    TransientResourceMap::TransientResourceMap(DXDevice& device, ID3D12Heap* heap, uint64_t capacity)
        : device_(device), heap_(heap), capacity_(capacity) {
        Reset();
    }

    TransientResourceMap::TransientResourceMap(TransientResourceMap&& other) noexcept
        : device_(other.device_), heap_(std::exchange(other.heap_, nullptr)), capacity_(other.capacity_),
          free_blocks_(std::move(other.free_blocks_)), dead_blocks_(std::move(other.dead_blocks_)),
          usages_(std::move(other.usages_)), alloc_infos_(std::move(other.alloc_infos_)) {}

    void TransientResourceMap::UpdatePassUsage(VirtualResourceHandle h, uint64_t pass_id) {
        auto found = usages_.find(h);
        if (found == usages_.end()) {
            const auto alloc_info = device_->GetResourceAllocationInfo(0, 1, &h->desc);
            usages_.emplace(h, TransientUsage {
                .size = alloc_info.SizeInBytes,
                .alignment = alloc_info.Alignment,
                .first_pass = pass_id,
                .last_pass = pass_id,
                .resource = h
            });
        } else {
            found->second.last_pass = pass_id;
        }
    }

    const std::vector<TransientResourceMap::TransientAllocateInfo>& TransientResourceMap::GetAllocateInfos() const {
        return alloc_infos_;
    }

    void TransientResourceMap::Reset() {
        usages_.clear();
        alloc_infos_.clear();
        free_blocks_.clear();
        dead_blocks_.clear();
        free_blocks_.emplace_back(0, capacity_);
    }

    std::string TransientResourceMap::OutputDebugMap(uint64_t passes) const {
        std::stringstream dbg_info;
        dbg_info << std::format("{} {}\n", capacity_, passes);
        for (const auto& ai : alloc_infos_) {
            if (ai.resource == nullptr) continue;
            dbg_info << std::format("{} {} {} {} ", ai.resource->alias, ai.offset, ai.size, ai.aliasing_barriers.size());
            for (const auto& ab : ai.aliasing_barriers) {
                dbg_info << ab.before->alias << " ";
            }
            dbg_info << std::endl;
        }
        return dbg_info.str();
    }

    ID3D12Resource* TransientResourceMap::CreatePlacedResource(const TransientAllocateInfo& ai) {
        ID3D12Resource* res = nullptr;
        DXASSERT(device_->CreatePlacedResource(heap_, ai.offset, &ai.resource->desc,
            TranslateStateD3D12(ai.resource->init_state),
            ai.resource->clear_value.has_value() ? &ai.resource->clear_value.value() : nullptr, IID_PPV_ARGS(&res)));
        DXASSERT(res->SetName(StringToWString(ai.resource->alias).c_str()));
        ai.resource->d3d12_resources[0] = res;
        ai.resource->instanced = true;
        return res;
    }

    ID3D12Heap* TransientResourceMap::GetHeap() const {
        return heap_;
    }

    void TransientResourceMap::Build(uint64_t passes) {
        alloc_infos_.clear();
        free_blocks_.clear();
        dead_blocks_.clear();
        free_blocks_.emplace_back(0, capacity_);

        std::vector<const TransientUsage*> usages;
        usages.reserve(usages_.size());
        for (const auto& [_, u] : usages_) usages.push_back(&u);

        alloc_infos_.resize(usages.size());
        std::vector<FreeBlock> allocated_ranges(usages.size());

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
                for (size_t idx = 0; idx < usages.size(); ++idx) {
                    if (usages[idx]->last_pass + 1 == i) {
                        const auto& range = allocated_ranges[idx];
                        free_range(range.offset, range.size, usages[idx]->resource);
                    }
                }
            }

            for (size_t idx = 0; idx < usages.size(); ++idx) {
                const auto& usage = *usages[idx];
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
                alloc_info.begin_pass = usage.first_pass;
                alloc_info.end_pass = usage.last_pass;
                alloc_info.offset = aligned_off;
                alloc_info.size = usage.size;
                alloc_info.resource = usage.resource;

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

    BindlessHeap::BindlessHeap(DXDevice& device, RenderContext& ctx, uint32_t persist_srv_size, uint32_t persist_uav_size, uint32_t transient_srv_size, uint32_t transient_uav_size)
        : device_(device), ctx_(ctx),
          total_(static_cast<uint32_t>(ctx.GetBufferCount()) * (transient_srv_size + transient_uav_size) + persist_srv_size + persist_uav_size),
          reserved_for_transient_srv_(transient_srv_size),
          reserved_for_transient_uav_(transient_uav_size),
          persist_srv_limit_(persist_srv_size),
          transient_srv_base_(persist_srv_size),
          uav_base_(persist_srv_size + static_cast<uint32_t>(ctx.GetBufferCount()) * transient_srv_size),
          persist_uav_limit_(uav_base_ + persist_uav_size),
          transient_uav_base_(persist_uav_limit_),
          srv_alloc_index_(0),
          uav_alloc_index_(uav_base_),
          handles_(total_) {
        increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_DESCRIPTOR_HEAP_DESC desc {
            .Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
            .NumDescriptors = total_,
            .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
            .NodeMask = 0
        };
        DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
    }

    BindlessHeap::Handle BindlessHeap::AllocateSRVHandle(VirtualResourceHandle res) {
        RUNTIME_ASSERT(res != nullptr);
        std::lock_guard lock(mtx_);
        if (srv_alloc_index_ + res->layers > persist_srv_limit_) {
            LFATAL("Cannot allocate SRV handle in BindlessHeap: no persist SRV slot available (required {} / limit {})",
                srv_alloc_index_ + res->layers, persist_srv_limit_);
        }
        const Handle h = srv_alloc_index_;
        handles_[h] = {
            .state = HandleState::Unbound,
            .res = res,
            .heap_offset_ = h
        };
        srv_alloc_index_ += res->layers;
        return h;
    }

    BindlessHeap::Handle BindlessHeap::AllocateUAVHandle(VirtualResourceHandle res) {
        RUNTIME_ASSERT(res != nullptr);
        std::lock_guard lock(mtx_);
        if (uav_alloc_index_ + res->layers > persist_uav_limit_) {
            LFATAL("Cannot allocate UAV handle in BindlessHeap: no persist UAV slot available (required {} / limit {})",
                (uav_alloc_index_ - uav_base_) + res->layers, persist_uav_limit_ - uav_base_);
        }
        const Handle h = uav_alloc_index_;
        handles_[h] = {
            .state = HandleState::Unbound,
            .res = res,
            .heap_offset_ = h
        };
        uav_alloc_index_ += res->layers;
        return h;
    }

    BindlessHeap::Handle BindlessHeap::AllocateRange(uint32_t count) {
        std::lock_guard lock(mtx_);
        if (srv_alloc_index_ + count > persist_srv_limit_) {
            LFATAL("Cannot allocate range ({}) in BindlessHeap: no persist SRV slot available (required {} / limit {})",
                count, srv_alloc_index_ + count, persist_srv_limit_);
        }
        const Handle base = srv_alloc_index_;
        for (uint32_t i = 0; i < count; ++i) {
            handles_[base + i] = {
                .state = HandleState::Unbound,
                .res = nullptr,
                .heap_offset_ = base + i
            };
        }
        srv_alloc_index_ += count;
        return base;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC BindlessHeap::MakeDefaultSRVDesc(const D3D12_RESOURCE_DESC& rdesc) {
        D3D12_SHADER_RESOURCE_VIEW_DESC desc {
            .Format = ToDepthSRVFormat(rdesc.Format),
            .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING
        };
        if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
            if (rdesc.SampleDesc.Count > 1) {
                desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY : D3D12_SRV_DIMENSION_TEXTURE2DMS;
                if (rdesc.DepthOrArraySize > 1) desc.Texture2DMSArray.ArraySize = rdesc.DepthOrArraySize;
            } else if (rdesc.DepthOrArraySize > 1) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                desc.Texture2DArray = {
                    .MostDetailedMip = 0,
                    .MipLevels = rdesc.MipLevels,
                    .FirstArraySlice = 0,
                    .ArraySize = rdesc.DepthOrArraySize
                };
            } else {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                desc.Texture2D = {
                    .MostDetailedMip = 0,
                    .MipLevels = rdesc.MipLevels
                };
            }
        } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
            desc.Texture3D = {
                .MostDetailedMip = 0,
                .MipLevels = rdesc.MipLevels
            };
        } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D) {
            if (rdesc.DepthOrArraySize > 1) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1DARRAY;
                desc.Texture1DArray = {
                    .MostDetailedMip = 0,
                    .MipLevels = rdesc.MipLevels,
                    .FirstArraySlice = 0,
                    .ArraySize = rdesc.DepthOrArraySize
                };
            } else {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1D;
                desc.Texture1D = {
                    .MostDetailedMip = 0,
                    .MipLevels = rdesc.MipLevels
                };
            }
        } else {
            desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        }
        return desc;
    }

    D3D12_UNORDERED_ACCESS_VIEW_DESC BindlessHeap::MakeDefaultUAVDesc(const D3D12_RESOURCE_DESC& rdesc) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc {
            .Format = rdesc.Format
        };
        if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
            if (rdesc.DepthOrArraySize > 1) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
                desc.Texture2DArray = {
                    .MipSlice = 0,
                    .FirstArraySlice = 0,
                    .ArraySize = rdesc.DepthOrArraySize,
                    .PlaneSlice = 0
                };
            } else {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                desc.Texture2D = {
                    .MipSlice = 0,
                    .PlaneSlice = 0
                };
            }
        } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
            desc.Texture3D = {
                .MipSlice = 0,
                .FirstWSlice = 0,
                .WSize = rdesc.DepthOrArraySize
            };
        } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D) {
            if (rdesc.DepthOrArraySize > 1) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1DARRAY;
                desc.Texture1DArray = {
                    .MipSlice = 0,
                    .FirstArraySlice = 0,
                    .ArraySize = rdesc.DepthOrArraySize
                };
            } else {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1D;
                desc.Texture1D = {
                    .MipSlice = 0
                };
            }
        } else {
            desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            if (desc.Format == DXGI_FORMAT_UNKNOWN) {
                desc.Format = DXGI_FORMAT_R32_TYPELESS;
                desc.Buffer = {
                    .FirstElement = 0,
                    .NumElements = static_cast<UINT>(rdesc.Width / 4),
                    .StructureByteStride = 0,
                    .CounterOffsetInBytes = 0,
                    .Flags = D3D12_BUFFER_UAV_FLAG_RAW
                };
            }
        }
        return desc;
    }

    BindlessHeap::Handle BindlessHeap::BindSRVHandle(Handle h, VirtualResourceHandle res, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc) {
        RUNTIME_ASSERT(res != nullptr && res->Instanced());
        std::lock_guard lock(mtx_);
        if (h >= persist_srv_limit_) {
            LFATAL("Cannot bind persist SRV handle {} in BindlessHeap: out of persist SRV range [0, {})", h, persist_srv_limit_);
        }
        if (handles_[h].state == HandleState::Bound) {
            LWARN("Bindless Heap SRV slot {} is already placed", h);
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC fallback_desc {};
        if (desc == nullptr && ToDepthSRVFormat(res->desc.Format) != res->desc.Format) {
            fallback_desc = MakeDefaultSRVDesc(res->desc);
            desc = &fallback_desc;
        }
        auto& handle = handles_[h];
        handle.state = HandleState::Bound;
        handle.res = res;
        auto desc_handle = heap_->GetCPUDescriptorHandleForHeapStart();
        desc_handle.ptr += increment_ * handle.heap_offset_;
        FORI(handle.res->layers) {
            device_->CreateShaderResourceView(handle.res->GetResourcePtr(static_cast<uint32_t>(i)), desc, desc_handle);
            desc_handle.ptr += increment_;
        }
        return h;
    }

    BindlessHeap::Handle BindlessHeap::BindUAVHandle(Handle h, VirtualResourceHandle res, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc) {
        RUNTIME_ASSERT(res != nullptr && res->Instanced());
        if ((res->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
            LFATAL("Cannot bind UAV handle {} for resource(alias '{}'): missing D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS", h, res->alias);
        }
        std::lock_guard lock(mtx_);
        if (h < uav_base_ || h >= persist_uav_limit_) {
            LFATAL("Cannot bind persist UAV handle {} in BindlessHeap: out of persist UAV range [{}, {})", h, uav_base_, persist_uav_limit_);
        }
        if (handles_[h].state == HandleState::Bound) {
            LWARN("Bindless Heap UAV slot {} is already placed", h);
        }
        auto& handle = handles_[h];
        handle.state = HandleState::Bound;
        handle.res = res;
        auto desc_handle = heap_->GetCPUDescriptorHandleForHeapStart();
        desc_handle.ptr += increment_ * handle.heap_offset_;
        FORI(handle.res->layers) {
            device_->CreateUnorderedAccessView(handle.res->GetResourcePtr(static_cast<uint32_t>(i)), nullptr, desc, desc_handle);
            desc_handle.ptr += increment_;
        }
        return h;
    }

    BindlessHeap::Handle BindlessHeap::AllocateTransientSRVHandle(VirtualResourceHandle res) {
        RUNTIME_ASSERT(res != nullptr);
        std::lock_guard lock(mtx_);
        const uint32_t frame_idx = static_cast<uint32_t>(ctx_.GetBufferIndex());
        auto& used = transient_srv_alloc_indices_[frame_idx];
        if (used >= reserved_for_transient_srv_) {
            LFATAL("Cannot allocate transient SRV handle for resource(alias '{}') in BindlessHeap: frame {} out of range ({}/{})",
                res->alias, frame_idx, used, reserved_for_transient_srv_);
        }
        const Handle slot = transient_srv_base_ + frame_idx * reserved_for_transient_srv_ + used++;
        handles_[slot] = {
            .state = HandleState::TransientPending,
            .res = res,
            .heap_offset_ = slot
        };
        return slot;
    }

    void BindlessHeap::BindTransientSRVHandle(Handle h, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc) {
        std::lock_guard lock(mtx_);
        if (h < transient_srv_base_ || h >= uav_base_) {
            LFATAL("Cannot bind transient SRV handle {} in BindlessHeap: out of transient SRV range [{}, {})", h, transient_srv_base_, uav_base_);
        }
        auto& handle = handles_[h];
        RUNTIME_ASSERT(handle.res != nullptr && handle.res->Instanced());
        D3D12_SHADER_RESOURCE_VIEW_DESC fallback_desc {};
        if (desc == nullptr && ToDepthSRVFormat(handle.res->desc.Format) != handle.res->desc.Format) {
            fallback_desc = MakeDefaultSRVDesc(handle.res->desc);
            desc = &fallback_desc;
        }
        auto desc_handle = heap_->GetCPUDescriptorHandleForHeapStart();
        desc_handle.ptr += increment_ * handle.heap_offset_;
        const uint32_t layer = handle.res->layers == 1 ? 0 : static_cast<uint32_t>(ctx_.GetBufferIndex());
        device_->CreateShaderResourceView(handle.res->GetResourcePtr(layer), desc, desc_handle);
        handle.state = HandleState::Bound;
    }

    BindlessHeap::Handle BindlessHeap::AllocateTransientUAVHandle(VirtualResourceHandle res) {
        RUNTIME_ASSERT(res != nullptr);
        std::lock_guard lock(mtx_);
        const uint32_t frame_idx = static_cast<uint32_t>(ctx_.GetBufferIndex());
        auto& used = transient_uav_alloc_indices_[frame_idx];
        if (used >= reserved_for_transient_uav_) {
            LFATAL("Cannot allocate transient UAV handle for resource(alias '{}') in BindlessHeap: frame {} out of range ({}/{})",
                res->alias, frame_idx, used, reserved_for_transient_uav_);
        }
        const Handle slot = transient_uav_base_ + frame_idx * reserved_for_transient_uav_ + used++;
        handles_[slot] = {
            .state = HandleState::TransientPending,
            .res = res,
            .heap_offset_ = slot
        };
        return slot;
    }

    void BindlessHeap::BindTransientUAVHandle(Handle h, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc) {
        std::lock_guard lock(mtx_);
        if (h < transient_uav_base_ || h >= total_) {
            LFATAL("Cannot bind transient UAV handle {} in BindlessHeap: out of transient UAV range [{}, {})", h, transient_uav_base_, total_);
        }
        auto& handle = handles_[h];
        RUNTIME_ASSERT(handle.res != nullptr && handle.res->Instanced());
        if ((handle.res->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
            LFATAL("Cannot bind transient UAV handle {} for resource(alias '{}'): missing D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS", h, handle.res->alias);
        }
        auto desc_handle = heap_->GetCPUDescriptorHandleForHeapStart();
        desc_handle.ptr += increment_ * handle.heap_offset_;
        const uint32_t layer = handle.res->layers == 1 ? 0 : static_cast<uint32_t>(ctx_.GetBufferIndex());
        device_->CreateUnorderedAccessView(handle.res->GetResourcePtr(layer), nullptr, desc, desc_handle);
        handle.state = HandleState::Bound;
    }

    void BindlessHeap::ResetTransient(uint32_t frame_idx) {
        std::lock_guard lock(mtx_);
        const uint32_t srv_base = transient_srv_base_ + frame_idx * reserved_for_transient_srv_;
        const uint32_t srv_used = transient_srv_alloc_indices_[frame_idx];
        for (uint32_t i = 0; i < srv_used; ++i) {
            handles_[srv_base + i] = {
                .state = HandleState::Unbound,
                .res = nullptr,
                .heap_offset_ = kInvalidU64
            };
        }
        transient_srv_alloc_indices_[frame_idx] = 0;

        const uint32_t uav_base = transient_uav_base_ + frame_idx * reserved_for_transient_uav_;
        const uint32_t uav_used = transient_uav_alloc_indices_[frame_idx];
        for (uint32_t i = 0; i < uav_used; ++i) {
            handles_[uav_base + i] = {
                .state = HandleState::Unbound,
                .res = nullptr,
                .heap_offset_ = kInvalidU64
            };
        }
        transient_uav_alloc_indices_[frame_idx] = 0;
    }

    void BindlessHeap::EvictHandle(Handle h) {
        std::lock_guard lock(mtx_);
        const bool is_persist = (h < persist_srv_limit_) || (h >= uav_base_ && h < persist_uav_limit_);
        if (!is_persist) {
            LFATAL("Cannot evict transient or invalid handle {} in BindlessHeap", h);
        }
        if (handles_[h].state == HandleState::Unbound) {
            LFATAL("Cannot evict a handle in bindless heap because it is unbound");
        }
        handles_[h].state = HandleState::Unbound;
        handles_[h].res = nullptr;
    }

    VirtualResourceHandle BindlessHeap::GetResourceHandle(Handle h) const {
        std::lock_guard lock(mtx_);
        return handles_[h].state != HandleState::Unbound ? handles_[h].res : nullptr;
    }

    uint32_t BindlessHeap::GetDescriptorIndex(Handle h, uint32_t layer) const {
        std::lock_guard lock(mtx_);
        return static_cast<uint32_t>(handles_[h].heap_offset_ + layer);
    }

    ID3D12DescriptorHeap* BindlessHeap::operator->() const {
        return heap_.Get();
    }

    BindlessHeap::operator ID3D12DescriptorHeap*() const {
        return heap_.Get();
    }

    std::optional<D3D12_CPU_DESCRIPTOR_HANDLE> BindlessHeap::GetCPUHandle(Handle h, uint64_t i) {
        std::lock_guard lock(mtx_);
        const auto& handle = handles_[h];
        if (handle.state != HandleState::Bound) {
            return std::nullopt;
        }
        if (i >= handle.res->layers) {
            LFATAL("Cannot get resource layer {} for resource (alias '{}', layers {}): out of bounds", i, handle.res->alias, handle.res->layers);
        }
        auto chandle = heap_->GetCPUDescriptorHandleForHeapStart();
        chandle.ptr += increment_ * (handle.heap_offset_ + i);
        return chandle;
    }

    std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> BindlessHeap::GetGPUHandle(Handle h, uint64_t i) const {
        std::lock_guard lock(mtx_);
        const auto& handle = handles_[h];
        if (handle.state != HandleState::Bound) {
            return std::nullopt;
        }
        if (i >= handle.res->layers) {
            LFATAL("Cannot get resource layer {} for resource (alias '{}', layers {}): out of bounds", i, handle.res->alias, handle.res->layers);
        }
        auto ghandle = heap_->GetGPUDescriptorHandleForHeapStart();
        ghandle.ptr += increment_ * (handle.heap_offset_ + i);
        return ghandle;
    }
}


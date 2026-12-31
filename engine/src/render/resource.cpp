#include "../../include/render/resource.h"
#include "../../include/unicmd/unicmd_types_transpiler_d3d12.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <thread>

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

    UniResourceStates& VirtualResource::GetTrackStates(uint32_t i) { return track_states[layers == 1 ? 0 : i]; }
    const UniResourceStates& VirtualResource::GetTrackStates(uint32_t i) const { return track_states[layers == 1 ? 0 : i]; }
    uint64_t VirtualResource::GetGraphicsFenceValue(uint32_t i) const { return graphics_fence_values[layers == 1 ? 0 : i].load(); }
    uint64_t VirtualResource::GetCopyFenceValue(uint32_t i) const { return copy_fence_values[layers == 1 ? 0 : i].load(); }
    uint64_t VirtualResource::GetComputeFenceValue(uint32_t i) const { return compute_fence_values[layers == 1 ? 0 : i].load(); }
    void VirtualResource::SetGraphicsFenceValue(uint64_t val, uint32_t i) { graphics_fence_values[layers == 1 ? 0 : i].store(val); }
    void VirtualResource::SetCopyFenceValue(uint64_t val, uint32_t i) { copy_fence_values[layers == 1 ? 0 : i].store(val); }
    void VirtualResource::SetComputeFenceValue(uint64_t val, uint32_t i) { compute_fence_values[layers == 1 ? 0 : i].store(val); }
    ID3D12Resource* VirtualResource::GetResourcePtr(uint32_t layer) { return d3d12_resources[layers == 1 ? 0 : layer]; }
    const ID3D12Resource* VirtualResource::GetResourcePtr(uint32_t layer) const { return d3d12_resources[layers == 1 ? 0 : layer]; }
    void* VirtualResource::GetMapped(uint32_t layer) const { return mapped[layers == 1 ? 0 : layer]; }
    bool VirtualResource::Instanced() const { return instanced; }
    VirtualResource::operator bool() const { return instanced; }
    bool VirtualResource::operator==(const VirtualResource& other) const { return alias == other.alias; }

    void TransientResource::UpdatePassID(uint64_t pass_id) {
        if (first_pass == std::numeric_limits<uint64_t>::max()) {
            first_pass = pass_id;
            last_pass = pass_id;
        } else {
            last_pass = pass_id;
        }
    }

    uint64_t& TransientResource::Offset() { return offset; }
    uint64_t& TransientResource::Size() { return size; }

    D3D12_RESOURCE_DESC ResourceDescHelper::Buffer(uint64_t size, D3D12_RESOURCE_FLAGS flags) {
        return D3D12_RESOURCE_DESC {
            .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
            .Alignment = 0,
            .Width = size,
            .Height = 1,
            .DepthOrArraySize = 1,
            .MipLevels = 1,
            .Format = DXGI_FORMAT_UNKNOWN,
            .SampleDesc = { .Count = 1, .Quality = 0 },
            .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
            .Flags = flags
        };
    }

    D3D12_RESOURCE_DESC ResourceDescHelper::Texture2D(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t mip_levels, D3D12_RESOURCE_FLAGS flags) {
        return D3D12_RESOURCE_DESC {
            .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
            .Alignment = 0,
            .Width = width,
            .Height = height,
            .DepthOrArraySize = 1,
            .MipLevels = mip_levels,
            .Format = format,
            .SampleDesc = { .Count = 1, .Quality = 0 },
            .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
            .Flags = flags
        };
    }

    D3D12_RESOURCE_DESC ResourceDescHelper::TextureCube(uint32_t size, DXGI_FORMAT format, uint16_t mip_levels, D3D12_RESOURCE_FLAGS flags) {
        return D3D12_RESOURCE_DESC {
            .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
            .Alignment = 0,
            .Width = size,
            .Height = size,
            .DepthOrArraySize = 6,
            .MipLevels = mip_levels,
            .Format = format,
            .SampleDesc = { .Count = 1, .Quality = 0 },
            .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
            .Flags = flags
        };
    }

    std::pair<ID3D12Resource*, NonIntrusiveVirtualTLSFAllocator::AllocInfo> PersistResourceManager::AllocateD3D12Resource(
        const std::string& alias, uint32_t layer, const D3D12_RESOURCE_DESC& desc,
        D3D12_RESOURCE_STATES initial_states, const std::optional<D3D12_CLEAR_VALUE>& val) {
        auto& device = top_alloc_.GetDevice();
        auto req = device->GetResourceAllocationInfo(0, 1, &desc);
        auto alloc_opt = v_tlsf_alloc_.Allocate(req.Alignment, req.SizeInBytes);
        if (!alloc_opt.has_value()) LFATAL("PersistResourceManager out of GRAM while allocating '{}' ({} bytes)", alias, req.SizeInBytes);
        auto alloc_info = *alloc_opt;
        ID3D12Resource* res = nullptr;
        DXASSERT(device->CreatePlacedResource(
            persist_remote_heap_, alloc_info.GetOffset(), &desc, initial_states, val.has_value() ? &val.value() : nullptr, IID_PPV_ARGS(&res)
        ));
        DXASSERT(res->SetName(StringToWString(std::format("{} #{}", alias, layer)).c_str()));
        return { res, alloc_info };
    }

    PersistResourceManager::GCWorker::GCWorker(PersistResourceManager* self) : self_(*self) {}
    PersistResourceManager::GCWorker::GCWorker(GCWorker&& other) noexcept
        : self_(other.self_), dying_handles_(std::move(other.dying_handles_)) {}

    void PersistResourceManager::GCWorker::Dispatch() {
        if (dying_handles_.empty()) return;
        std::deque<PersistResourceHandle> remaining;
        for (auto h : dying_handles_) {
            bool idle = true;
            for (uint32_t i = 0; i < h->layers; ++i) {
                if (!self_.fences_.GetRenderFence().IsCompleted(h->graphics_fence_values[i]) ||
                    !self_.fences_.GetCopyFence().IsCompleted(h->copy_fence_values[i]) ||
                    !self_.fences_.GetComputeFence().IsCompleted(h->compute_fence_values[i])) {
                    idle = false;
                    break;
                }
            }
            if (idle) {
                std::lock_guard lock(self_.mtx_);
                if (h->instanced && h->mem_type != ResourceMemoryType::HOSTED_REMOTE) {
                    for (uint32_t i = 0; i < h->layers; ++i) {
                        if (h->d3d12_resources[i] != nullptr) h->d3d12_resources[i]->Release();
                        self_.v_tlsf_alloc_.Reclaim(h->alloc_infos[i]);
                    }
                }
                self_.handle_allocator_.Deconstruct(h);
            } else {
                remaining.push_back(h);
            }
        }
        dying_handles_ = std::move(remaining);
    }

    PersistResourceManager::PersistResourceManager(const CoreBootstrapParameters& params, TopGRAMAllocator& top_gram_allocator, FenceSet& fences, WorkerGroup& wg)
        : handle_allocator_(params.persist_resources_slots_hint), top_alloc_(top_gram_allocator), fences_(fences),
          v_tlsf_alloc_(params.persist_resource_size, 64 * 1024, 5), wg_(wg), gc_handle_(wg.Add(GCWorker(this))) {
        persist_remote_heap_ = top_alloc_.AllocateHeap("PersistResourceManager/RemoteHeap", D3D12_HEAP_TYPE_DEFAULT,
            params.persist_resource_size, D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES);
    }

    PersistResourceHandle PersistResourceManager::CreatePersistResource(const std::string& alias,
        const D3D12_RESOURCE_DESC& desc, uint32_t layers, UniResourceStates initial_state,
        std::optional<D3D12_CLEAR_VALUE> clear_value) {
        std::lock_guard lock(mtx_);
        auto h = resource_handles_.emplace_back(
            handle_allocator_.Construct(alias, desc,
                ResourceLifetimeType::PERSIST, ResourceMemoryType::REMOTE,
                layers, initial_state, std::move(clear_value))
        );
        const auto d3d_init_state = TranslateStateD3D12(initial_state);
        FORI(layers) {
            auto [res, alloc_info] = AllocateD3D12Resource(alias, static_cast<uint32_t>(i), desc, d3d_init_state, h->clear_value);
            h->d3d12_resources[i] = res;
            h->alloc_infos[i] = alloc_info;
#ifndef NDEBUG
            h->d3d12_resources[i]->SetName(StringToWString(alias).c_str());
            LDEBUG("Created remote persist resource (alias '{}')", alias);
#endif
        }
        h->instanced = true;
        return h;
    }

    PersistResourceHandle PersistResourceManager::CreateHostedResource(const std::string& alias, UniResourceStates initial_states, const std::vector<ID3D12Resource*>& resources) {
        std::lock_guard lock(mtx_);
        RUNTIME_ASSERT(!resources.empty());
        auto desc = resources[0]->GetDesc();
        auto h = resource_handles_.emplace_back(
            handle_allocator_.Construct(alias, desc, ResourceLifetimeType::PERSIST,
                ResourceMemoryType::HOSTED_REMOTE, resources.size(),initial_states, resources)
        );
        FORI(resources.size()) {
            h->d3d12_resources[i] = resources[i];
#ifndef NDEBUG
            h->d3d12_resources[i]->SetName(StringToWString(alias).c_str());
            LDEBUG("Created remote persist resource (alias '{}')", alias);
#endif
        }
        h->instanced = true;
        return h;
    }

    void PersistResourceManager::DestroyPersistResource(PersistResourceHandle h) {
        {
            std::lock_guard lock(mtx_);
            const auto found_it = std::ranges::find(resource_handles_.begin(), resource_handles_.end(), h->alias, &PersistResource::alias);
            if (found_it == resource_handles_.end()) LFATAL("Cannot destroy persist resource handle (alias '{}'): handle not found", h->alias);
#ifndef NDEBUG
            LDEBUG("Destroyed persist resource (alias '{}')", h->alias);
#endif
            resource_handles_.erase(found_it);
        }
        gc_handle_.Access([h](GCWorker& worker) {
            worker.dying_handles_.push_back(h);
        });
    }

    PersistResourceManager::~PersistResourceManager() {
        std::deque<PersistResourceHandle> remaining;
        {
            std::lock_guard lock(mtx_);
            remaining = std::move(resource_handles_);
        }
        gc_handle_.Access([&](GCWorker& worker) {
            for (auto h : remaining) worker.dying_handles_.push_back(h);
        });
        bool cont = true;
        while (cont) {
            gc_handle_.Access([&](GCWorker& worker) {
                worker.Dispatch();
                if (worker.dying_handles_.empty()) cont = false;
            });
            if (cont) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        gc_handle_.Cancel();
        top_alloc_.ReclaimHeap(persist_remote_heap_);
    }

    std::tuple<uint64_t, uint64_t> TransientResourceManager::AllocateD3D12UploadResource(const D3D12_RESOURCE_DESC& desc) {
        auto info = v_linear_alloc_upload_.Allocate(512, desc.Width);
        if (info.offset == 0 && info.size == 0) LFATAL("Cannot allocate Transient Upload Resource from LinearAllocator");
        return std::make_tuple(info.offset, info.size);
    }

    std::tuple<uint64_t, uint64_t> TransientResourceManager::AllocateD3D12ReadbackResource(const D3D12_RESOURCE_DESC& desc) {
        auto info = v_linear_alloc_readback_.Allocate(512, desc.Width);
        if (info.offset == 0 && info.size == 0) LFATAL("Cannot allocate Transient Readback Resource from LinearAllocator");
        return std::make_tuple(info.offset, info.size);
    }

    TransientResourceManager::TransientResourceManager(const CoreBootstrapParameters& params, TopGRAMAllocator& top_gram_allocator)
        : handle_allocator_(params.transient_resources_slots_hint), top_alloc_(top_gram_allocator),
          v_tlsf_alloc_(params.transient_remote_size_per_frame, 64 * 1024, 5),
          v_linear_alloc_upload_(params.transient_upload_size_per_frame),
          v_linear_alloc_readback_(params.transient_readback_size_per_frame) {
        transient_remote_heap_ = top_alloc_.AllocateHeap("TransientResourceManager/RemoteHeap", D3D12_HEAP_TYPE_DEFAULT, params.transient_remote_size_per_frame, D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES);
        transient_upload_heap_ = top_alloc_.AllocateHeap("TransientResourceManager/UploadHeap", D3D12_HEAP_TYPE_UPLOAD, params.transient_upload_size_per_frame, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS);
        transient_readback_heap_ = top_alloc_.AllocateHeap("TransientResourceManager/ReadBackHeap", D3D12_HEAP_TYPE_READBACK, params.transient_readback_size_per_frame, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS);
        auto& device = top_alloc_.GetDevice();
        if (transient_upload_heap_ != nullptr) {
            auto cb_desc = ResourceDescHelper::Buffer(params.transient_upload_size_per_frame);
            DXASSERT(device->CreatePlacedResource(transient_upload_heap_, 0, &cb_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&transient_upload_buffer_)));
            constexpr D3D12_RANGE read_range { 0, 0 };
            DXASSERT(transient_upload_buffer_->Map(0, &read_range, reinterpret_cast<void**>(&upload_mapped_ptr_)));
        }
        if (transient_readback_heap_ != nullptr) {
            auto rb_desc = ResourceDescHelper::Buffer(params.transient_readback_size_per_frame);
            DXASSERT(device->CreatePlacedResource(transient_readback_heap_, 0, &rb_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&transient_readback_buffer_)));
            DXASSERT(transient_readback_buffer_->Map(0, nullptr, reinterpret_cast<void**>(&readback_mapped_ptr_)));
        }
    }

    void TransientResourceManager::Reset() {
        for (const auto h : resource_handles_) {
            if (h->mem_type == ResourceMemoryType::REMOTE && h->d3d12_resources[0] != nullptr) h->d3d12_resources[0]->Release();
            handle_allocator_.Deconstruct(h);
        }
        resource_handles_.clear();
        pass_aliasing_barriers_.clear();
        pass_instancing_resources_.clear();
        v_linear_alloc_upload_.Reset();
        v_linear_alloc_readback_.Reset();
        v_tlsf_alloc_.Reset();
    }

    TransientResourceHandle TransientResourceManager::CreateTransientRemoteResource(const std::string& alias,
        const D3D12_RESOURCE_DESC& desc, UniResourceStates initial_state, std::optional<D3D12_CLEAR_VALUE> clear_value) {
        auto h = resource_handles_.emplace_back(
            handle_allocator_.Construct(alias, desc,
                ResourceLifetimeType::TRANSIENT, ResourceMemoryType::REMOTE,
                1, initial_state, std::move(clear_value))
        );
        h->instanced = false;
        return h;
    }

    TransientResourceHandle TransientResourceManager::CreateTransientUploadResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc) {
        auto [off, size] = AllocateD3D12UploadResource(desc);
        auto h = resource_handles_.emplace_back(
            handle_allocator_.Construct(alias, desc,
                ResourceLifetimeType::TRANSIENT, ResourceMemoryType::UPLOAD,
                1, UniResourceStates::COMMON, std::nullopt)
        );
        h->d3d12_resources[0] = transient_upload_buffer_;
        h->mapped[0] = upload_mapped_ptr_ + off;
        h->instanced = true;
        h->offset = off;
        h->size = size;
        return h;
    }

    TransientResourceHandle TransientResourceManager::CreateTransientReadbackResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc) {
        auto [off, size] = AllocateD3D12ReadbackResource(desc);
        auto h = resource_handles_.emplace_back(
            handle_allocator_.Construct(alias, desc,
                ResourceLifetimeType::TRANSIENT, ResourceMemoryType::READBACK,
                1, UniResourceStates::COPY_DESTINATION, std::nullopt)
        );
        h->d3d12_resources[0] = transient_readback_buffer_;
        h->mapped[0] = readback_mapped_ptr_ + off;
        h->instanced = true;
        h->offset = off;
        h->size = size;
        return h;
    }

    TransientResourceHandle TransientResourceManager::InstancingRemoteResource(TransientResourceHandle h) const {
        auto& device = top_alloc_.GetDevice();
        ID3D12Resource* res = nullptr;
        DXASSERT(device->CreatePlacedResource(
            transient_remote_heap_, h->offset, &h->desc, TranslateStateD3D12(h->init_state),
            h->clear_value.has_value() ? &h->clear_value.value() : nullptr, IID_PPV_ARGS(&res)
        ));
        DXASSERT(res->SetName(StringToWString(h->alias).c_str()));
        h->d3d12_resources[0] = res;
        h->instanced = true;
        return h;
    }

    const std::vector<UniResourceAliasingBarrier>& TransientResourceManager::GetPassAliasingBarriers(uint64_t pass_id) const {
        return pass_aliasing_barriers_[pass_id];
    }

    const std::vector<TransientResourceHandle>& TransientResourceManager::GetPassInstancingResources(uint64_t pass_id) const {
        return pass_instancing_resources_[pass_id];
    }

    void TransientResourceManager::Build(uint64_t max_pass) {
        struct HistoryInterval {
            uint64_t end;
            TransientResourceHandle owner;
        };
        std::map<uint64_t, HistoryInterval> history;
        pass_aliasing_barriers_.assign(max_pass + 1, {});
        pass_instancing_resources_.assign(max_pass + 1, {});

        auto record_and_collect_barriers = [&](uint64_t L, uint64_t R, TransientResourceHandle h, std::vector<UniResourceAliasingBarrier>& barriers) {
            auto first = history.upper_bound(L);
            if (first != history.begin() && std::prev(first)->second.end > L) --first;
            std::optional<std::pair<uint64_t, HistoryInterval>> left_rem, right_rem;
            auto it = first;
            while (it != history.end() && it->first < R) {
                if (it->first < L) left_rem.emplace(it->first, HistoryInterval { L, it->second.owner });
                if (it->second.end > R) right_rem.emplace(R, HistoryInterval { it->second.end, it->second.owner });
                auto old_owner = it->second.owner;
                if (std::ranges::none_of(barriers, [&](const auto& b) { return b.before == old_owner && b.after == h; })) {
                    barriers.push_back({ .before = old_owner, .after = h });
                }
                ++it;
            }
            history.erase(first, it);
            if (left_rem)  history.emplace(*left_rem);
            if (right_rem) history.emplace(*right_rem);
            history.emplace(L, HistoryInterval { R, h });
        };

        std::vector<TransientResourceHandle> overlapped;
        for (auto h : resource_handles_) {
            if (h->mem_type == ResourceMemoryType::REMOTE && h->first_pass != std::numeric_limits<uint64_t>::max()) {
                overlapped.push_back(h);
            }
        }
        auto& device = top_alloc_.GetDevice();
        std::map<TransientResourceHandle, NonIntrusiveVirtualTLSFAllocator::AllocInfo> alloc_infos;
        for (uint64_t pass = 0; pass <= max_pass; ++pass) {
            for (auto* h : overlapped) {
                if (h->last_pass + 1 == pass) v_tlsf_alloc_.Reclaim(alloc_infos[h]);
            }
            for (auto* h : overlapped) {
                if (h->first_pass == pass) {
                    auto alloc = device->GetResourceAllocationInfo(0, 1, &h->desc);
                    auto info_opt = v_tlsf_alloc_.Allocate(alloc.Alignment, alloc.SizeInBytes);
                    if (!info_opt.has_value()) LFATAL("TransientResourceManager out of GRAM while allocating '{}' ({} bytes)", h->alias, alloc.SizeInBytes);
                    auto info = *info_opt;
                    h->offset = info.GetOffset();
                    h->size = info.GetSize();
                    alloc_infos[h] = info;
                    pass_instancing_resources_[pass].push_back(h);
                    record_and_collect_barriers(h->offset, h->offset + h->size, h, pass_aliasing_barriers_[pass]);
                }
            }
        }
    }

    TransientResourceManager::~TransientResourceManager() {
        Reset();
        if (transient_upload_buffer_ != nullptr) transient_upload_buffer_->Release();
        if (transient_readback_buffer_ != nullptr) transient_readback_buffer_->Release();
        top_alloc_.ReclaimHeap(transient_remote_heap_);
        top_alloc_.ReclaimHeap(transient_upload_heap_);
        top_alloc_.ReclaimHeap(transient_readback_heap_);
    }

    ResidentResourceManager::GCWorker::GCWorker(ResidentResourceManager* self) : self_(*self) {}
    ResidentResourceManager::GCWorker::GCWorker(GCWorker&& other) noexcept
        : self_(other.self_), dying_entries_(std::move(other.dying_entries_)) {}

    void ResidentResourceManager::GCWorker::Dispatch() {
        if (dying_entries_.empty()) return;
        std::deque<EvictEntry> remaining;
        for (auto& e : dying_entries_) {
            if (self_.fences_.GetRenderFence().IsCompleted(e.graphics_fv) &&
                self_.fences_.GetCopyFence().IsCompleted(e.copy_fv) &&
                self_.fences_.GetComputeFence().IsCompleted(e.compute_fv)) {
                e.res->Release();
                const uint64_t reclaimed = e.alloc_info.GetSize();
                {
                    std::lock_guard lock(self_.mtx_);
                    self_.v_tlsf_alloc_.Reclaim(e.alloc_info);
                }
                self_.pending_evict_bytes_.fetch_sub(reclaimed, std::memory_order_relaxed);
            } else {
                remaining.push_back(e);
            }
        }
        dying_entries_ = std::move(remaining);
    }

    ResidentResourceManager::ResidentResourceManager(const CoreBootstrapParameters& params, TopGRAMAllocator& top_gram_allocator, FenceSet& fences, WorkerGroup& wg)
        : handle_allocator_(params.resident_resources_slots_hint), top_alloc_(top_gram_allocator), fences_(fences),
          v_tlsf_alloc_(params.resident_resource_size, 64 * 1024, 5), wg_(wg), gc_handle_(wg.Add(GCWorker(this))) {
        resident_remote_heap_ = top_alloc_.AllocateHeap("ResidentResourceManager/RemoteHeap", D3D12_HEAP_TYPE_DEFAULT,
            params.resident_resource_size, D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES);
    }

    ResidentResourceHandle ResidentResourceManager::DeclareResidentResource(const std::string& alias,
        const D3D12_RESOURCE_DESC& desc, uint32_t layers, UniResourceStates initial_state,
        std::optional<D3D12_CLEAR_VALUE> clear_value) {
        std::lock_guard lock(mtx_);
        auto h = resource_handles_.emplace_back(
            handle_allocator_.Construct(alias, desc,
                ResourceLifetimeType::RESIDENCY, ResourceMemoryType::REMOTE,
                layers, initial_state, std::move(clear_value))
        );
#ifndef NDEBUG
        LDEBUG("Created remote resident resource (alias '{}')", alias);
#endif
        h->instanced = false;
        return h;
    }

    bool ResidentResourceManager::MakeResidentInstanced(ResidentResourceHandle h) {
        RUNTIME_ASSERT(h != nullptr);
        std::lock_guard lock(mtx_);
        if (h->instanced) return true;
        auto& device = top_alloc_.GetDevice();
        const auto req = device->GetResourceAllocationInfo(0, 1, &h->desc);
        std::array<NonIntrusiveVirtualTLSFAllocator::AllocInfo, kMaxLayers> infos {};
        uint32_t allocated = 0;
        for (; allocated < h->layers; ++allocated) {
            auto ai = v_tlsf_alloc_.Allocate(req.Alignment, req.SizeInBytes);
            if (!ai.has_value()) {
                for (uint32_t j = 0; j < allocated; ++j) v_tlsf_alloc_.Reclaim(infos[j]);
                return false;
            }
            infos[allocated] = *ai;
        }
        const auto d3d_init_state = TranslateStateD3D12(h->init_state);
        const D3D12_CLEAR_VALUE* cv = h->clear_value.has_value() ? &h->clear_value.value() : nullptr;
        uint64_t total_bytes = 0;
        FORI(h->layers) {
            ID3D12Resource* res = nullptr;
            DXASSERT(device->CreatePlacedResource(resident_remote_heap_, infos[i].GetOffset(), &h->desc, d3d_init_state, cv, IID_PPV_ARGS(&res)));
            DXASSERT(res->SetName(StringToWString(std::format("{} #{}", h->alias, i)).c_str()));
            h->d3d12_resources[i] = res;
            h->alloc_infos[i] = infos[i];
            h->track_states[i] = h->init_state;
            total_bytes += infos[i].GetSize();
        }
#ifndef NDEBUG
        LDEBUG("Instanced remote resident resource (alias '{}')", h->alias);
#endif
        h->alloc_bytes = total_bytes;
        h->instanced = true;
        return true;
    }

    void ResidentResourceManager::MakeResidentEvicted(ResidentResourceHandle h) {
        RUNTIME_ASSERT(h != nullptr);
        std::array<EvictEntry, kMaxLayers> entries {};
        uint32_t count = 0;
        {
            std::lock_guard lock(mtx_);
            if (!h->instanced) return;
            count = h->layers;
            const uint64_t current_render_fv = fences_.GetRenderFence().CurrentValue();
            FORI(count) {
                entries[i] = EvictEntry {
                    .res = h->d3d12_resources[i],
                    .alloc_info = h->alloc_infos[i],
                    .graphics_fv = std::max(h->graphics_fence_values[i].load(), current_render_fv),
                    .copy_fv = h->copy_fence_values[i].load(),
                    .compute_fv = h->compute_fence_values[i].load()
                };
                h->d3d12_resources[i] = nullptr;
                h->track_states[i] = h->init_state;
            }
            h->alloc_bytes = 0;
            h->instanced = false;
        }
        uint64_t evicted_bytes = 0;
        FORI(count) evicted_bytes += entries[i].alloc_info.GetSize();
        pending_evict_bytes_.fetch_add(evicted_bytes, std::memory_order_relaxed);
#ifndef NDEBUG
        LDEBUG("Evicted remote resident resource (alias '{}')", h->alias);
#endif
        gc_handle_.Access([&](GCWorker& worker) {
            FORI(count) worker.dying_entries_.push_back(entries[i]);
        });
    }

    uint64_t ResidentResourceManager::CalcResourceSize(const D3D12_RESOURCE_DESC& desc, uint32_t layers) const {
        return top_alloc_.GetDevice()->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes * layers;
    }

    uint64_t ResidentResourceManager::GetCapacity() const {
        std::lock_guard lock(mtx_);
        return v_tlsf_alloc_.GetCapacity();
    }

    uint64_t ResidentResourceManager::GetUsedBytes() const {
        std::lock_guard lock(mtx_);
        return v_tlsf_alloc_.GetUsed();
    }

    uint64_t ResidentResourceManager::GetAvailableBytes() const {
        std::lock_guard lock(mtx_);
        return v_tlsf_alloc_.GetAvailable();
    }

    uint64_t ResidentResourceManager::GetPendingEvictBytes() const noexcept {
        return pending_evict_bytes_.load(std::memory_order_relaxed);
    }

    void ResidentResourceManager::TryReclaim() {
        gc_handle_.Access([](GCWorker& worker) {
            worker.Dispatch();
        });
    }

    ResidentResourceManager::~ResidentResourceManager() {
        for (auto h : resource_handles_) MakeResidentEvicted(h);
        bool cont = true;
        while (cont) {
            gc_handle_.Access([&](GCWorker& worker) {
                worker.Dispatch();
                if (worker.dying_entries_.empty()) cont = false;
            });
            if (cont) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        gc_handle_.Cancel();
        for (auto h : resource_handles_) handle_allocator_.Deconstruct(h);
        resource_handles_.clear();
        top_alloc_.ReclaimHeap(resident_remote_heap_);
    }
}

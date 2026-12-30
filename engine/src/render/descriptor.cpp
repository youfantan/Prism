#include "../../include/render/descriptor.h"

namespace Prism {
    BindlessHeap::SRVDescType BindlessHeap::MakeDefaultSRVDesc(const D3D12_RESOURCE_DESC& rdesc) {
        SRVDescType desc {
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
                desc.Texture2D = { .MostDetailedMip = 0, .MipLevels = rdesc.MipLevels };
            }
        } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
            desc.Texture3D = { .MostDetailedMip = 0, .MipLevels = rdesc.MipLevels };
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
                desc.Texture1D = { .MostDetailedMip = 0, .MipLevels = rdesc.MipLevels };
            }
        } else {
            desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        }
        return desc;
    }

    BindlessHeap::UAVDescType BindlessHeap::MakeDefaultUAVDesc(const D3D12_RESOURCE_DESC& rdesc) {
        UAVDescType desc { .Format = rdesc.Format };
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
                desc.Texture2D = { .MipSlice = 0, .PlaneSlice = 0 };
            }
        } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
            desc.Texture3D = { .MipSlice = 0, .FirstWSlice = 0, .WSize = rdesc.DepthOrArraySize };
        } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D) {
            if (rdesc.DepthOrArraySize > 1) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1DARRAY;
                desc.Texture1DArray = { .MipSlice = 0, .FirstArraySlice = 0, .ArraySize = rdesc.DepthOrArraySize };
            } else {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1D;
                desc.Texture1D = { .MipSlice = 0 };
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

    void BindlessHeap::EnsureInstancedUnlocked(Handle h) {
        RUNTIME_ASSERT(h < total_);
        auto& slot = slots_[h];
        if (slot.instanced || slot.kind == ViewKind::Unbound) return;
        RUNTIME_ASSERT(slot.handle != nullptr && slot.handle->Instanced());
        auto cpu_handle = heap_->GetCPUDescriptorHandleForHeapStart();
        cpu_handle.ptr += h * increment_size_;
        if (slot.kind == ViewKind::SRV) {
            SRVDescType fallback_desc {};
            const SRVDescType* desc = slot.srv_desc.has_value() ? &slot.srv_desc.value() : nullptr;
            if (desc == nullptr && ToDepthSRVFormat(slot.handle->desc.Format) != slot.handle->desc.Format) {
                fallback_desc = MakeDefaultSRVDesc(slot.handle->desc);
                desc = &fallback_desc;
            }
            FORI(slot.handle->layers) {
                device_->CreateShaderResourceView(slot.handle->d3d12_resources[i], desc, cpu_handle);
                cpu_handle.ptr += increment_size_;
            }
        } else {
            const UAVDescType* desc = slot.uav_desc.has_value() ? &slot.uav_desc.value() : nullptr;
            FORI(slot.handle->layers) {
                device_->CreateUnorderedAccessView(slot.handle->d3d12_resources[i], nullptr, desc, cpu_handle);
                cpu_handle.ptr += increment_size_;
            }
        }
        slot.instanced = true;
    }

    void BindlessHeap::BindFallbackSRVUnlocked(Handle h, VirtualResourceHandle fallback) {
        if (fallback == nullptr || !fallback->Instanced()) return;
        const auto& slot = slots_[h];
        SRVDescType fb_desc = MakeDefaultSRVDesc(fallback->desc);
        auto cpu_handle = heap_->GetCPUDescriptorHandleForHeapStart();
        cpu_handle.ptr += h * increment_size_;
        const uint32_t layers = slot.handle ? slot.handle->layers : 1;
        FORI(layers) {
            device_->CreateShaderResourceView(fallback->GetResourcePtr(static_cast<uint32_t>(i)), &fb_desc, cpu_handle);
            cpu_handle.ptr += increment_size_;
        }
    }

    uint64_t BindlessHeap::ResolveLayerIndex(const Slot& slot, uint64_t layer) const {
        if (slot.handle == nullptr || slot.handle->layers <= 1) return 0;
        return layer == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : layer;
    }

    BindlessHeap::BindlessHeap(const CoreBootstrapParameters& params, FrameContext& rctx, DXDevice& device)
        : device_(device), rctx_(rctx),
          persist_srv_limit_(params.bindless_srv_persist_slots_),
          transient_srv_base_(persist_srv_limit_),
          transient_srv_per_frame_(params.bindless_srv_transient_slots_per_frame_),
          uav_base_(transient_srv_base_ + static_cast<uint64_t>(params.buffers) * transient_srv_per_frame_),
          persist_uav_limit_(uav_base_ + params.bindless_uav_persist_slots_),
          transient_uav_base_(persist_uav_limit_),
          transient_uav_per_frame_(params.bindless_uav_transient_slots_per_frame_),
          persist_srv_index_(0),
          persist_uav_index_(uav_base_) {
        total_ = transient_uav_base_ + static_cast<uint64_t>(params.buffers) * transient_uav_per_frame_;
        increment_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        FORI(params.buffers) {
            transient_srv_indices_[i] = transient_srv_base_ + i * transient_srv_per_frame_;
            transient_uav_indices_[i] = transient_uav_base_ + i * transient_uav_per_frame_;
        }
        slots_.resize(total_);
        if (total_ > 0) {
            D3D12_DESCRIPTOR_HEAP_DESC desc {
                .Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                .NumDescriptors = static_cast<UINT>(total_),
                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
                .NodeMask = 0
            };
            DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
        }
    }

    BindlessHeap::Handle BindlessHeap::AllocatePersistSRVRange(uint32_t count) {
        std::lock_guard lock(mtx_);
        if (persist_srv_index_ + count > persist_srv_limit_) {
            LFATAL("Cannot allocate persist SRV range ({}) in BindlessHeap: out of bounds ({}/{})",
                count, persist_srv_index_ + count, persist_srv_limit_);
        }
        const Handle base = persist_srv_index_;
        persist_srv_index_ += count;
        return base;
    }

    BindlessHeap::Handle BindlessHeap::ReserveResidentShaderResource(ResidentResourceHandle res, const SRVDescType* desc, VirtualResourceHandle fallback) {
        RUNTIME_ASSERT(res != nullptr);
        std::lock_guard lock(mtx_);
        if (persist_srv_index_ + res->layers > persist_srv_limit_) {
            LFATAL("Cannot reserve resident SRV (alias '{}') in BindlessHeap: out of bounds ({}/{})",
                res->alias, persist_srv_index_ + res->layers, persist_srv_limit_);
        }
        const Handle h = persist_srv_index_;
        slots_[h] = {
            .handle = res,
            .fallback = fallback,
            .kind = ViewKind::SRV,
            .instanced = false,
            .srv_desc = desc != nullptr ? std::optional<SRVDescType>(*desc) : std::nullopt
        };
        persist_srv_index_ += res->layers;
        if (res->Instanced()) EnsureInstancedUnlocked(h);
        else BindFallbackSRVUnlocked(h, fallback);
        return h;
    }

    BindlessHeap::Handle BindlessHeap::ReserveResidentUnorderedResource(ResidentResourceHandle res, const UAVDescType* desc) {
        RUNTIME_ASSERT(res != nullptr);
        if ((res->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
            LFATAL("Cannot reserve resident UAV (alias '{}') in BindlessHeap: missing ALLOW_UNORDERED_ACCESS", res->alias);
        }
        std::lock_guard lock(mtx_);
        if (persist_uav_index_ + res->layers > persist_uav_limit_) {
            LFATAL("Cannot reserve resident UAV (alias '{}') in BindlessHeap: out of bounds ({}/{})",
                res->alias, (persist_uav_index_ - uav_base_) + res->layers, persist_uav_limit_ - uav_base_);
        }
        const Handle h = persist_uav_index_;
        slots_[h] = {
            .handle = res,
            .kind = ViewKind::UAV,
            .instanced = false,
            .uav_desc = desc != nullptr ? std::optional<UAVDescType>(*desc) : std::nullopt
        };
        persist_uav_index_ += res->layers;
        if (res->Instanced()) EnsureInstancedUnlocked(h);
        return h;
    }

    BindlessHeap::Handle BindlessHeap::InstancingResident(Handle h) {
        std::lock_guard lock(mtx_);
        RUNTIME_ASSERT(h < total_);
        auto& slot = slots_[h];
        RUNTIME_ASSERT(slot.handle != nullptr && slot.handle->Instanced());
        slot.instanced = false;
        EnsureInstancedUnlocked(h);
        return h;
    }

    void BindlessHeap::DeinstanceResident(Handle h) {
        std::lock_guard lock(mtx_);
        RUNTIME_ASSERT(h < total_);
        auto& slot = slots_[h];
        slot.instanced = false;
        if (slot.kind == ViewKind::SRV) BindFallbackSRVUnlocked(h, slot.fallback);
    }

    BindlessHeap::Handle BindlessHeap::BindPersistShaderResource(PersistResourceHandle res, const SRVDescType* desc) {
        RUNTIME_ASSERT(res != nullptr && res->Instanced());
        std::lock_guard lock(mtx_);
        if (persist_srv_index_ + res->layers > persist_srv_limit_) {
            LFATAL("Cannot bind persist SRV (alias '{}') in BindlessHeap: out of bounds ({}/{})",
                res->alias, persist_srv_index_ + res->layers, persist_srv_limit_);
        }
        const Handle h = persist_srv_index_;
        slots_[h] = {
            .handle = res,
            .kind = ViewKind::SRV,
            .instanced = false,
            .srv_desc = desc != nullptr ? std::optional<SRVDescType>(*desc) : std::nullopt
        };
        EnsureInstancedUnlocked(h);
        persist_srv_index_ += res->layers;
        return h;
    }

    BindlessHeap::Handle BindlessHeap::BindPersistUnorderedAccess(PersistResourceHandle res, const UAVDescType* desc) {
        RUNTIME_ASSERT(res != nullptr && res->Instanced());
        if ((res->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
            LFATAL("Cannot bind persist UAV (alias '{}') in BindlessHeap: missing ALLOW_UNORDERED_ACCESS", res->alias);
        }
        std::lock_guard lock(mtx_);
        if (persist_uav_index_ + res->layers > persist_uav_limit_) {
            LFATAL("Cannot bind persist UAV (alias '{}') in BindlessHeap: out of bounds ({}/{})",
                res->alias, (persist_uav_index_ - uav_base_) + res->layers, persist_uav_limit_ - uav_base_);
        }
        const Handle h = persist_uav_index_;
        slots_[h] = {
            .handle = res,
            .kind = ViewKind::UAV,
            .instanced = false,
            .uav_desc = desc != nullptr ? std::optional<UAVDescType>(*desc) : std::nullopt
        };
        EnsureInstancedUnlocked(h);
        persist_uav_index_ += res->layers;
        return h;
    }

    BindlessHeap::Handle BindlessHeap::BindTransientShaderResource(TransientResourceHandle res, const SRVDescType* desc, uint64_t buffer_idx) {
        RUNTIME_ASSERT(res != nullptr);
        std::lock_guard lock(mtx_);
        buffer_idx = buffer_idx == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : buffer_idx;
        const uint64_t limit = transient_srv_base_ + (buffer_idx + 1) * transient_srv_per_frame_;
        if (transient_srv_indices_[buffer_idx] + res->layers > limit) {
            LFATAL("Cannot bind transient SRV (alias '{}') in BindlessHeap (frame {}): out of bounds", res->alias, buffer_idx);
        }
        const Handle h = transient_srv_indices_[buffer_idx];
        slots_[h] = {
            .handle = res,
            .kind = ViewKind::SRV,
            .instanced = false,
            .srv_desc = desc != nullptr ? std::optional<SRVDescType>(*desc) : std::nullopt
        };
        transient_srv_indices_[buffer_idx] += res->layers;
        return h;
    }

    BindlessHeap::Handle BindlessHeap::BindTransientUnorderedAccess(TransientResourceHandle res, const UAVDescType* desc, uint64_t buffer_idx) {
        RUNTIME_ASSERT(res != nullptr);
        if ((res->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
            LFATAL("Cannot bind transient UAV (alias '{}') in BindlessHeap: missing ALLOW_UNORDERED_ACCESS", res->alias);
        }
        std::lock_guard lock(mtx_);
        buffer_idx = buffer_idx == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : buffer_idx;
        const uint64_t limit = transient_uav_base_ + (buffer_idx + 1) * transient_uav_per_frame_;
        if (transient_uav_indices_[buffer_idx] + res->layers > limit) {
            LFATAL("Cannot bind transient UAV (alias '{}') in BindlessHeap (frame {}): out of bounds", res->alias, buffer_idx);
        }
        const Handle h = transient_uav_indices_[buffer_idx];
        slots_[h] = {
            .handle = res,
            .kind = ViewKind::UAV,
            .instanced = false,
            .uav_desc = desc != nullptr ? std::optional<UAVDescType>(*desc) : std::nullopt
        };
        transient_uav_indices_[buffer_idx] += res->layers;
        return h;
    }

    void BindlessHeap::FlushTransient(uint64_t buffer_idx) {
        std::lock_guard lock(mtx_);
        buffer_idx = buffer_idx == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : buffer_idx;
        const uint64_t srv_beg = transient_srv_base_ + buffer_idx * transient_srv_per_frame_;
        for (uint64_t h = srv_beg; h < transient_srv_indices_[buffer_idx]; ++h) {
            if (slots_[h].handle != nullptr && !slots_[h].instanced && slots_[h].handle->Instanced()) EnsureInstancedUnlocked(h);
        }
        const uint64_t uav_beg = transient_uav_base_ + buffer_idx * transient_uav_per_frame_;
        for (uint64_t h = uav_beg; h < transient_uav_indices_[buffer_idx]; ++h) {
            if (slots_[h].handle != nullptr && !slots_[h].instanced && slots_[h].handle->Instanced()) EnsureInstancedUnlocked(h);
        }
    }

    void BindlessHeap::EvictHandle(Handle h) {
        std::lock_guard lock(mtx_);
        RUNTIME_ASSERT(h < total_);
        slots_[h] = {};
    }

    uint32_t BindlessHeap::GetDescriptorIndex(Handle h, uint64_t layer) const {
        std::lock_guard lock(mtx_);
        RUNTIME_ASSERT(h < total_);
        return static_cast<uint32_t>(h + ResolveLayerIndex(slots_[h], layer));
    }

    D3D12_CPU_DESCRIPTOR_HANDLE BindlessHeap::GetCPUHandle(Handle h, uint64_t layer) {
        std::lock_guard lock(mtx_);
        EnsureInstancedUnlocked(h);
        auto cpu_handle = heap_->GetCPUDescriptorHandleForHeapStart();
        cpu_handle.ptr += (h + ResolveLayerIndex(slots_[h], layer)) * increment_size_;
        return cpu_handle;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE BindlessHeap::GetGPUHandle(Handle h, uint64_t layer) {
        std::lock_guard lock(mtx_);
        EnsureInstancedUnlocked(h);
        auto gpu_handle = heap_->GetGPUDescriptorHandleForHeapStart();
        gpu_handle.ptr += (h + ResolveLayerIndex(slots_[h], layer)) * increment_size_;
        return gpu_handle;
    }

    VirtualResourceHandle BindlessHeap::GetResourceHandle(Handle h) const {
        std::lock_guard lock(mtx_);
        RUNTIME_ASSERT(h < total_);
        const auto& slot = slots_[h];
        if (slot.handle != nullptr && slot.handle->lifetime_type == ResourceLifetimeType::RESIDENCY && !slot.instanced) {
            return slot.fallback;
        }
        return slot.handle;
    }

    void BindlessHeap::ResetTransient(uint64_t i) {
        std::lock_guard lock(mtx_);
        const uint64_t srv_beg = transient_srv_base_ + i * transient_srv_per_frame_;
        for (uint64_t h = srv_beg; h < transient_srv_indices_[i]; ++h) slots_[h] = {};
        transient_srv_indices_[i] = srv_beg;

        const uint64_t uav_beg = transient_uav_base_ + i * transient_uav_per_frame_;
        for (uint64_t h = uav_beg; h < transient_uav_indices_[i]; ++h) slots_[h] = {};
        transient_uav_indices_[i] = uav_beg;
    }

    ID3D12DescriptorHeap* BindlessHeap::operator->() const { return heap_.Get(); }
    BindlessHeap::operator ID3D12DescriptorHeap*() const { return heap_.Get(); }
}

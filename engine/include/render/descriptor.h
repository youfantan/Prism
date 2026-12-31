#pragma once

#include <array>
#include <concepts>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

#include "context.h"
#include "../base.h"
#include "framework.h"
#include "resource.h"
#include "../types.h"

namespace Prism {
    constexpr DXGI_FORMAT ToDSVFormat(DXGI_FORMAT fmt) noexcept {
        switch (fmt) {
            case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_D32_FLOAT;
            case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_D16_UNORM;
            case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_D24_UNORM_S8_UINT;
            case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            default: return fmt;
        }
    }

    constexpr DXGI_FORMAT ToDepthSRVFormat(DXGI_FORMAT fmt) noexcept {
        switch (fmt) {
            case DXGI_FORMAT_R32_TYPELESS:
            case DXGI_FORMAT_D32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_R16_TYPELESS:
            case DXGI_FORMAT_D16_UNORM: return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_R24G8_TYPELESS:
            case DXGI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_R32G8X24_TYPELESS:
            case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default: return fmt;
        }
    }

    namespace detail {
        template<D3D12_DESCRIPTOR_HEAP_TYPE>
        struct DescriptorHeapTypeTrait {};

        template<> struct DescriptorHeapTypeTrait<D3D12_DESCRIPTOR_HEAP_TYPE_RTV> {
            using DescType = D3D12_RENDER_TARGET_VIEW_DESC;
        };

        template<> struct DescriptorHeapTypeTrait<D3D12_DESCRIPTOR_HEAP_TYPE_DSV> {
            using DescType = D3D12_DEPTH_STENCIL_VIEW_DESC;
        };
    }

    template<D3D12_DESCRIPTOR_HEAP_TYPE Type>
    requires (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV || Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV)
    class DescriptorHeap {
    public:
        using DescType = typename detail::DescriptorHeapTypeTrait<Type>::DescType;

        struct Handle {
            uint32_t index {};
            uint16_t type {}; // 0 = persist, 1 = transient
            uint16_t buf_index {};
        };

        static DescType MakeDefaultDesc(const D3D12_RESOURCE_DESC& rdesc) {
            DescType desc {};
            if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) {
                desc.Format = rdesc.Format;
                if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                    if (rdesc.SampleDesc.Count > 1) {
                        desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY : D3D12_RTV_DIMENSION_TEXTURE2DMS;
                        if (rdesc.DepthOrArraySize > 1) desc.Texture2DMSArray.ArraySize = rdesc.DepthOrArraySize;
                    } else if (rdesc.DepthOrArraySize > 1) {
                        desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                        desc.Texture2DArray.ArraySize = rdesc.DepthOrArraySize;
                    } else {
                        desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                    }
                } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
                    desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE3D;
                    desc.Texture3D.WSize = rdesc.DepthOrArraySize;
                } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D) {
                    desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_RTV_DIMENSION_TEXTURE1DARRAY : D3D12_RTV_DIMENSION_TEXTURE1D;
                    if (rdesc.DepthOrArraySize > 1) desc.Texture1DArray.ArraySize = rdesc.DepthOrArraySize;
                } else {
                    desc.ViewDimension = D3D12_RTV_DIMENSION_BUFFER;
                }
            } else {
                desc.Format = ToDSVFormat(rdesc.Format);
                desc.Flags = D3D12_DSV_FLAG_NONE;
                if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                    if (rdesc.SampleDesc.Count > 1) {
                        desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY : D3D12_DSV_DIMENSION_TEXTURE2DMS;
                        if (rdesc.DepthOrArraySize > 1) desc.Texture2DMSArray.ArraySize = rdesc.DepthOrArraySize;
                    } else if (rdesc.DepthOrArraySize > 1) {
                        desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
                        desc.Texture2DArray.ArraySize = rdesc.DepthOrArraySize;
                    } else {
                        desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
                    }
                } else if (rdesc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D) {
                    desc.ViewDimension = rdesc.DepthOrArraySize > 1 ? D3D12_DSV_DIMENSION_TEXTURE1DARRAY : D3D12_DSV_DIMENSION_TEXTURE1D;
                    if (rdesc.DepthOrArraySize > 1) desc.Texture1DArray.ArraySize = rdesc.DepthOrArraySize;
                }
            }
            return desc;
        }

    private:
        DXDevice& device_;
        FrameContext& rctx_;
        ComPtr<ID3D12DescriptorHeap> heap_;
        uint64_t total_ {};
        uint64_t persist_alloc_index_ {};
        std::array<uint64_t, kMaxLayers> transient_alloc_index_ {};
        uint64_t persist_alloc_size_ {};
        uint64_t transient_alloc_size_ {};
        uint64_t increment_size_ {};

        struct Bound {
            VirtualResourceHandle handle {};
            uint64_t slot {};
            std::optional<DescType> desc {};
            bool instanced { false };
        };
        std::vector<Bound> persist_bounds_;
        std::array<std::vector<Bound>, kMaxLayers> transient_bounds_;

        constexpr static std::string_view kDebugName = Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV ? "RTV" : "DSV";

        void CreateView(ID3D12Resource* res, const D3D12_RESOURCE_DESC& rdesc, const DescType* desc, D3D12_CPU_DESCRIPTOR_HANDLE h) {
            if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) {
                device_->CreateRenderTargetView(res, desc, h);
            } else {
                DescType fallback_desc {};
                if (desc == nullptr && ToDSVFormat(rdesc.Format) != rdesc.Format) {
                    fallback_desc = MakeDefaultDesc(rdesc);
                    desc = &fallback_desc;
                }
                device_->CreateDepthStencilView(res, desc, h);
            }
        }

        void EnsureInstanced(Bound& b) {
            if (b.instanced) return;
            RUNTIME_ASSERT(b.handle != nullptr && b.handle->Instanced());
            auto cpu_handle = heap_->GetCPUDescriptorHandleForHeapStart();
            cpu_handle.ptr += b.slot * increment_size_;
            const DescType* desc_ptr = b.desc.has_value() ? &b.desc.value() : nullptr;
            FORI(b.handle->layers) {
                CreateView(b.handle->d3d12_resources[i], b.handle->desc, desc_ptr, cpu_handle);
                cpu_handle.ptr += increment_size_;
            }
            b.instanced = true;
        }

        const Bound& GetBound(Handle h) const {
            if (h.type == 0) {
                RUNTIME_ASSERT(h.index < persist_bounds_.size());
                return persist_bounds_[h.index];
            }
            RUNTIME_ASSERT(h.buf_index < kMaxLayers && h.index < transient_bounds_[h.buf_index].size());
            return transient_bounds_[h.buf_index][h.index];
        }

        Bound& GetBound(Handle h) {
            if (h.type == 0) {
                RUNTIME_ASSERT(h.index < persist_bounds_.size());
                return persist_bounds_[h.index];
            }
            RUNTIME_ASSERT(h.buf_index < kMaxLayers && h.index < transient_bounds_[h.buf_index].size());
            return transient_bounds_[h.buf_index][h.index];
        }

        Handle BindPersistResource(VirtualResourceHandle res, const DescType* desc = nullptr) {
            RUNTIME_ASSERT(res != nullptr && res->lifetime_type == ResourceLifetimeType::PERSIST && res->Instanced());
            if (persist_alloc_index_ + res->layers > persist_alloc_size_) {
                LFATAL("Cannot bind persist resource (alias '{}') to {} heap: out of bounds ({}/{})",
                    res->alias, kDebugName, persist_alloc_index_ + res->layers, persist_alloc_size_);
            }
            Bound b {
                .handle = res,
                .slot = persist_alloc_index_,
                .desc = desc != nullptr ? std::optional<DescType>(*desc) : std::nullopt,
                .instanced = false
            };
            EnsureInstanced(b);
            persist_alloc_index_ += res->layers;
            persist_bounds_.push_back(b);
            return { static_cast<uint32_t>(persist_bounds_.size() - 1), 0, 0 };
        }

        template<std::invocable<DescType&> Fn>
        Handle BindPersistResource(VirtualResourceHandle res, Fn&& pred) {
            RUNTIME_ASSERT(res != nullptr && res->lifetime_type == ResourceLifetimeType::PERSIST && res->Instanced());
            auto desc = MakeDefaultDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindPersistResource(res, &desc);
        }

        Handle BindTransientResource(TransientResourceHandle res, const DescType* desc = nullptr, uint64_t buffer_idx = std::numeric_limits<uint64_t>::max()) {
            RUNTIME_ASSERT(res != nullptr);
            buffer_idx = buffer_idx == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : buffer_idx;
            const uint64_t limit = persist_alloc_size_ + transient_alloc_size_ * (buffer_idx + 1);
            if (transient_alloc_index_[buffer_idx] + res->layers > limit) {
                LFATAL("Cannot bind transient resource (alias '{}') to {} heap (frame {}): out of bounds", res->alias, kDebugName, buffer_idx);
            }
            Bound b {
                .handle = res,
                .slot = transient_alloc_index_[buffer_idx],
                .desc = desc != nullptr ? std::optional<DescType>(*desc) : std::nullopt,
                .instanced = false
            };
            transient_alloc_index_[buffer_idx] += res->layers;
            transient_bounds_[buffer_idx].push_back(b);
            return { static_cast<uint32_t>(transient_bounds_[buffer_idx].size() - 1), 1, static_cast<uint16_t>(buffer_idx) };
        }

        template<std::invocable<DescType&> Fn>
        Handle BindTransientResource(TransientResourceHandle res, Fn&& pred, uint64_t buffer_idx = std::numeric_limits<uint64_t>::max()) {
            RUNTIME_ASSERT(res != nullptr);
            auto desc = MakeDefaultDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindTransientResource(res, &desc, buffer_idx);
        }

        void ResetTransient(uint64_t i) {
            transient_alloc_index_[i] = persist_alloc_size_ + i * transient_alloc_size_;
            transient_bounds_[i].clear();
        }

        friend class RenderGraph;

    public:
        DescriptorHeap(const CoreBootstrapParameters& params, FrameContext& rctx, DXDevice& device) : device_(device), rctx_(rctx) {
            if constexpr (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) {
                persist_alloc_size_ = params.rtv_persist_slots_;
                transient_alloc_size_ = params.rtv_transient_slots_per_frame_;
            } else {
                persist_alloc_size_ = params.dsv_persist_slots_;
                transient_alloc_size_ = params.dsv_transient_slots_per_frame_;
            }
            persist_alloc_index_ = 0;
            FORI(params.buffers) {
                transient_alloc_index_[i] = persist_alloc_size_ + i * transient_alloc_size_;
            }
            increment_size_ = device_->GetDescriptorHandleIncrementSize(Type);
            total_ = persist_alloc_size_ + transient_alloc_size_ * params.buffers;
            if (total_ > 0) {
                D3D12_DESCRIPTOR_HEAP_DESC desc {
                    .Type = Type,
                    .NumDescriptors = static_cast<UINT>(total_),
                    .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
                    .NodeMask = 0
                };
                DXASSERT(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)));
            }
        }
        NO_COPY_MOVE(DescriptorHeap);

        uint32_t GetDescriptorIndex(Handle h, uint64_t layer = std::numeric_limits<uint64_t>::max()) const {
            const auto& b = GetBound(h);
            const uint64_t idx = b.handle->layers == 1 ? 0 : (layer == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : layer);
            return static_cast<uint32_t>(b.slot + idx);
        }

        D3D12_CPU_DESCRIPTOR_HANDLE GetCPUHandle(Handle h, uint64_t layer = std::numeric_limits<uint64_t>::max()) {
            auto& b = GetBound(h);
            EnsureInstanced(b);
            auto cpu_handle = heap_->GetCPUDescriptorHandleForHeapStart();
            const uint64_t idx = b.handle->layers == 1 ? 0 : (layer == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : layer);
            cpu_handle.ptr += (b.slot + idx) * increment_size_;
            return cpu_handle;
        }

        D3D12_GPU_DESCRIPTOR_HANDLE GetGPUHandle(Handle h, uint64_t layer = std::numeric_limits<uint64_t>::max()) {
            auto& b = GetBound(h);
            EnsureInstanced(b);
            auto gpu_handle = heap_->GetGPUDescriptorHandleForHeapStart();
            const uint64_t idx = b.handle->layers == 1 ? 0 : (layer == std::numeric_limits<uint64_t>::max() ? rctx_.GetBufferIndex() : layer);
            gpu_handle.ptr += (b.slot + idx) * increment_size_;
            return gpu_handle;
        }

        VirtualResourceHandle GetResourceHandle(Handle h) const {
            return GetBound(h).handle;
        }

        ID3D12DescriptorHeap* operator->() const { return heap_.Get(); }
        operator ID3D12DescriptorHeap*() const { return heap_.Get(); }
    };

    class BindlessHeap {
    public:
        using Handle = uint64_t;
        using SRVDescType = D3D12_SHADER_RESOURCE_VIEW_DESC;
        using UAVDescType = D3D12_UNORDERED_ACCESS_VIEW_DESC;

        static SRVDescType MakeDefaultSRVDesc(const D3D12_RESOURCE_DESC& rdesc);
        static UAVDescType MakeDefaultUAVDesc(const D3D12_RESOURCE_DESC& rdesc);

    private:
        enum class ViewKind : uint8_t {
            Unbound,
            SRV,
            UAV,
        };

        struct Slot {
            VirtualResourceHandle handle {};
            VirtualResourceHandle fallback {};
            ViewKind kind { ViewKind::Unbound };
            bool instanced { false };
            std::optional<SRVDescType> srv_desc {};
            std::optional<UAVDescType> uav_desc {};
        };

        DXDevice& device_;
        FrameContext& rctx_;
        ComPtr<ID3D12DescriptorHeap> heap_;
        uint64_t total_ {};
        uint64_t increment_size_ {};
        uint64_t persist_srv_limit_ {};
        uint64_t transient_srv_base_ {};
        uint64_t transient_srv_per_frame_ {};
        uint64_t uav_base_ {};
        uint64_t persist_uav_limit_ {};
        uint64_t transient_uav_base_ {};
        uint64_t transient_uav_per_frame_ {};
        uint64_t persist_srv_index_ {};
        uint64_t persist_uav_index_ {};
        std::array<uint64_t, kMaxLayers> transient_srv_indices_ {};
        std::array<uint64_t, kMaxLayers> transient_uav_indices_ {};
        std::vector<Slot> slots_;
        mutable std::mutex mtx_;

        void EnsureInstancedUnlocked(Handle h);
        void BindFallbackSRVUnlocked(Handle h, VirtualResourceHandle fallback);
        uint64_t ResolveLayerIndex(const Slot& slot, uint64_t layer) const;

        Handle ReserveResidentShaderResource(ResidentResourceHandle res, const SRVDescType* desc = nullptr, VirtualResourceHandle fallback = nullptr);

        template<std::invocable<SRVDescType&> Fn>
        Handle ReserveResidentShaderResource(ResidentResourceHandle res, Fn&& pred, VirtualResourceHandle fallback = nullptr) {
            RUNTIME_ASSERT(res != nullptr);
            auto desc = MakeDefaultSRVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return ReserveResidentShaderResource(res, &desc, fallback);
        }

        Handle ReserveResidentUnorderedResource(ResidentResourceHandle res, const UAVDescType* desc = nullptr);

        template<std::invocable<UAVDescType&> Fn>
        Handle ReserveResidentUnorderedResource(ResidentResourceHandle res, Fn&& pred) {
            RUNTIME_ASSERT(res != nullptr);
            auto desc = MakeDefaultUAVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return ReserveResidentUnorderedResource(res, &desc);
        }

        Handle InstancingResident(Handle h);
        void DeinstanceResident(Handle h);

        Handle BindPersistShaderResource(PersistResourceHandle res, const SRVDescType* desc = nullptr);

        template<std::invocable<SRVDescType&> Fn>
        Handle BindPersistShaderResource(PersistResourceHandle res, Fn&& pred) {
            RUNTIME_ASSERT(res != nullptr && res->Instanced());
            auto desc = MakeDefaultSRVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindPersistShaderResource(res, &desc);
        }

        Handle BindPersistUnorderedAccess(PersistResourceHandle res, const UAVDescType* desc = nullptr);

        template<std::invocable<UAVDescType&> Fn>
        Handle BindPersistUnorderedAccess(PersistResourceHandle res, Fn&& pred) {
            RUNTIME_ASSERT(res != nullptr && res->Instanced());
            auto desc = MakeDefaultUAVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindPersistUnorderedAccess(res, &desc);
        }

        Handle BindTransientShaderResource(TransientResourceHandle res, const SRVDescType* desc = nullptr, uint64_t buffer_idx = std::numeric_limits<uint64_t>::max());

        template<std::invocable<SRVDescType&> Fn>
        Handle BindTransientShaderResource(TransientResourceHandle res, Fn&& pred, uint64_t buffer_idx = std::numeric_limits<uint64_t>::max()) {
            RUNTIME_ASSERT(res != nullptr);
            auto desc = MakeDefaultSRVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindTransientShaderResource(res, &desc, buffer_idx);
        }

        Handle BindTransientUnorderedAccess(TransientResourceHandle res, const UAVDescType* desc = nullptr, uint64_t buffer_idx = std::numeric_limits<uint64_t>::max());

        template<std::invocable<UAVDescType&> Fn>
        Handle BindTransientUnorderedAccess(TransientResourceHandle res, Fn&& pred, uint64_t buffer_idx = std::numeric_limits<uint64_t>::max()) {
            RUNTIME_ASSERT(res != nullptr);
            auto desc = MakeDefaultUAVDesc(res->desc);
            std::forward<Fn>(pred)(desc);
            return BindTransientUnorderedAccess(res, &desc, buffer_idx);
        }

        void FlushTransient(uint64_t buffer_idx = std::numeric_limits<uint64_t>::max());
        void ResetTransient(uint64_t i);

        friend class RenderGraph;
        friend class StreamingAssetsManager;

    public:
        BindlessHeap(const CoreBootstrapParameters& params, FrameContext& rctx, DXDevice& device);
        NO_COPY_MOVE(BindlessHeap);

        Handle AllocatePersistSRVRange(uint32_t count);
        void EvictHandle(Handle h);
        uint32_t GetDescriptorIndex(Handle h, uint64_t layer = std::numeric_limits<uint64_t>::max()) const;
        D3D12_CPU_DESCRIPTOR_HANDLE GetCPUHandle(Handle h, uint64_t layer = std::numeric_limits<uint64_t>::max());
        D3D12_GPU_DESCRIPTOR_HANDLE GetGPUHandle(Handle h, uint64_t layer = std::numeric_limits<uint64_t>::max());
        VirtualResourceHandle GetResourceHandle(Handle h) const;

        ID3D12DescriptorHeap* operator->() const;
        operator ID3D12DescriptorHeap*() const;
    };
}

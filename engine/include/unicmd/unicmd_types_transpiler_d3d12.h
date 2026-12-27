#pragma once

#include "unicmds.h"

namespace Prism {
    constexpr static DXGI_FORMAT GetUniDataFormatD3D12(UniDataFormat format) {
        switch (format) {
            case UniDataFormat::R16_FLOAT: return DXGI_FORMAT_R16_FLOAT;
            case UniDataFormat::R32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
            case UniDataFormat::D32_FLOAT: return DXGI_FORMAT_D32_FLOAT;
            case UniDataFormat::R8G8B8A8_UINT: return DXGI_FORMAT_R8G8B8A8_UINT;
            case UniDataFormat::R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM;
            case UniDataFormat::R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            case UniDataFormat::R16G16B16A16_FLOAT: return DXGI_FORMAT_R16G16B16A16_FLOAT;
            case UniDataFormat::BC4_UNORM: return DXGI_FORMAT_BC4_UNORM;
            case UniDataFormat::BC5_UNORM: return DXGI_FORMAT_BC5_UNORM;
            case UniDataFormat::BC7_UNORM: return DXGI_FORMAT_BC7_UNORM;
            case UniDataFormat::BC7_UNORM_SRGB: return DXGI_FORMAT_BC7_UNORM_SRGB;
            default: {
                LFATAL("Unsupport UniDataFormat {}", static_cast<uint32_t>(format));
            }
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    inline D3D12_RESOURCE_STATES TranslateStateD3D12(UniResourceStates s) {
        if (s == UniResourceStates::UNDEFINED || s == UniResourceStates::COMMON) return D3D12_RESOURCE_STATE_COMMON;
        uint32_t out = 0;
        if (HasAnyState(s, UniResourceStates::VERTEX_BUFFER | UniResourceStates::CONSTANT_BUFFER))
            out |= D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
        if (HasAnyState(s, UniResourceStates::INDEX_BUFFER)) out |= D3D12_RESOURCE_STATE_INDEX_BUFFER;
        if (HasAnyState(s, UniResourceStates::INDIRECT_DRAW)) out |= D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
        if (HasAnyState(s, UniResourceStates::PIXEL_SHADER_RESOURCES))
            out |= D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        if (HasAnyState(s, UniResourceStates::NON_PIXEL_SHADER_RESOURCES | UniResourceStates::COMPUTE_SHADER_RESOURCE))
            out |= D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        if (HasAnyState(s, UniResourceStates::DEPTH_READ)) out |= D3D12_RESOURCE_STATE_DEPTH_READ;
        if (HasAnyState(s, UniResourceStates::COPY_SOURCE)) out |= D3D12_RESOURCE_STATE_COPY_SOURCE;
        if (HasAnyState(s, UniResourceStates::RESOLVE_SOURCE)) out |= D3D12_RESOURCE_STATE_RESOLVE_SOURCE;
        if (HasAnyState(s, UniResourceStates::RENDER_TARGET)) out |= D3D12_RESOURCE_STATE_RENDER_TARGET;
        if (HasAnyState(s, UniResourceStates::DEPTH_WRITE)) out |= D3D12_RESOURCE_STATE_DEPTH_WRITE;
        if (HasAnyState(s, UniResourceStates::GRAPHICS_UAV | UniResourceStates::COMPUTE_UAV))
            out |= D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        if (HasAnyState(s, UniResourceStates::COPY_DESTINATION)) out |= D3D12_RESOURCE_STATE_COPY_DEST;
        if (HasAnyState(s, UniResourceStates::RESOLVE_DESTINATION)) out |= D3D12_RESOURCE_STATE_RESOLVE_DEST;
        if (HasAnyState(s, UniResourceStates::PRESENT)) out |= D3D12_RESOURCE_STATE_PRESENT;
        return static_cast<D3D12_RESOURCE_STATES>(out);
    }

    template<typename Barrier>
    requires (std::is_same_v<std::remove_cvref_t<Barrier>, UniResourceTransitionBarrier> ||
              std::is_same_v<std::remove_cvref_t<Barrier>, UniResourceAliasingBarrier>)
    std::optional<D3D12_RESOURCE_BARRIER> TranslateBarrierD3D12(const Barrier& barrier, uint64_t buffer_idx) {
        auto resolve = [buffer_idx](VirtualResourceHandle h) -> ID3D12Resource* {
            if (h == nullptr || !h->Instanced()) {
                LFATAL("Cannot translate 'ResourceBarrier': resource or real handle is nullptr");
            }
            return h->GetResourcePtr(static_cast<uint32_t>(buffer_idx));
        };
        if constexpr (std::is_same_v<std::remove_cvref_t<Barrier>, UniResourceTransitionBarrier>) {
            auto* res = resolve(barrier.ref_resource);
            const bool before_uav = (static_cast<uint32_t>(barrier.before) & UNISTATES_UAV_MASK) != 0;
            const bool after_uav = (static_cast<uint32_t>(barrier.after) & UNISTATES_UAV_MASK) != 0;
            if (before_uav && after_uav) {
                return D3D12_RESOURCE_BARRIER {
                    .Type = D3D12_RESOURCE_BARRIER_TYPE_UAV,
                    .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                    .UAV = {
                        .pResource = res
                    }
                };
            }
            const auto d3d_before = TranslateStateD3D12(barrier.before);
            const auto d3d_after = TranslateStateD3D12(barrier.after);
            if (d3d_before == d3d_after) return std::nullopt;
            return D3D12_RESOURCE_BARRIER {
                .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                .Transition = {
                    .pResource = res,
                    .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    .StateBefore = d3d_before,
                    .StateAfter = d3d_after
                }
            };
        } else {
            return D3D12_RESOURCE_BARRIER {
                .Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING,
                .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                .Aliasing = {
                    .pResourceBefore = resolve(barrier.before),
                    .pResourceAfter = resolve(barrier.after)
                }
            };
        }
    }

    inline constexpr DXGI_FORMAT TranslateDataFormatD3D12(UniDataFormat fmt) {
        switch (fmt) {
            case UniDataFormat::R16_FLOAT: return DXGI_FORMAT_R16_FLOAT;
            case UniDataFormat::R32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
            case UniDataFormat::D32_FLOAT: return DXGI_FORMAT_D32_FLOAT;
            case UniDataFormat::R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM;
            case UniDataFormat::R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            case UniDataFormat::R8G8B8A8_UINT: return DXGI_FORMAT_R8G8B8A8_UINT;
            case UniDataFormat::R16G16B16A16_FLOAT: return DXGI_FORMAT_R16G16B16A16_FLOAT;
            case UniDataFormat::BC4_UNORM: return DXGI_FORMAT_BC4_UNORM;
            case UniDataFormat::BC5_UNORM: return DXGI_FORMAT_BC5_UNORM;
            case UniDataFormat::BC7_UNORM: return DXGI_FORMAT_BC7_UNORM;
            case UniDataFormat::BC7_UNORM_SRGB: return DXGI_FORMAT_BC7_UNORM_SRGB;
            default: return DXGI_FORMAT_UNKNOWN;
        }
    }


    template<typename UniCommandListType>
    struct UniCommandListTrait {
        static_assert(!sizeof(UniCommandListType*), "Illegal UniCommandListType");
    };

    template<>
    struct UniCommandListTrait<UniGraphicsCommandList> {
        constexpr static D3D12_COMMAND_LIST_TYPE ListType = D3D12_COMMAND_LIST_TYPE_DIRECT;
        using TranspilerType = UniGraphicsCommandTranspilerD3D12;
    };

    template<>
    struct UniCommandListTrait<UniCopyCommandList> {
        constexpr static D3D12_COMMAND_LIST_TYPE ListType = D3D12_COMMAND_LIST_TYPE_COPY;
        using TranspilerType = UniCopyCommandTranspilerD3D12;
    };

    template<>
    struct UniCommandListTrait<UniComputeCommandList> {
        constexpr static D3D12_COMMAND_LIST_TYPE ListType = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        using TranspilerType = UniComputeCommandTranspilerD3D12;
    };
}

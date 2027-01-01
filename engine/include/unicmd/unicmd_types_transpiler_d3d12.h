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
            case UniDataFormat::R32G32B32A32_FLOAT: return DXGI_FORMAT_R32G32B32A32_FLOAT;
            case UniDataFormat::BC6H_UF16: return DXGI_FORMAT_BC6H_UF16;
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
        if (HasAnyState(s, UniResourceStates::ACCELERATION_STRUCTURE_READ | UniResourceStates::ACCELERATION_STRUCTURE_WRITE))
            out |= D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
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
            const bool before_as = (static_cast<uint32_t>(barrier.before) & UNISTATES_AS_MASK) != 0;
            const bool after_as = (static_cast<uint32_t>(barrier.after) & UNISTATES_AS_MASK) != 0;
            if (before_as || after_as) {
                if (!(before_as && after_as)) {
                    LFATAL("Cannot transition Acceleration Structure resource '{}' between AS and non-AS states", barrier.ref_resource->alias);
                }
                if (barrier.before == UniResourceStates::ACCELERATION_STRUCTURE_READ && barrier.after == UniResourceStates::ACCELERATION_STRUCTURE_READ) {
                    return std::nullopt;
                }
                return D3D12_RESOURCE_BARRIER {
                    .Type = D3D12_RESOURCE_BARRIER_TYPE_UAV,
                    .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                    .UAV = {
                        .pResource = res
                    }
                };
            }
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
            case UniDataFormat::R32G32B32A32_FLOAT: return DXGI_FORMAT_R32G32B32A32_FLOAT;
            case UniDataFormat::BC6H_UF16: return DXGI_FORMAT_BC6H_UF16;
            default: return DXGI_FORMAT_UNKNOWN;
        }
    }

    inline uint64_t GetResourceSubOffset(VirtualResourceHandle h) noexcept {
        if (h != nullptr && h->lifetime_type == ResourceLifetimeType::TRANSIENT && !IsRemoteMemory(h->mem_type)) {
            return static_cast<const TransientResource*>(h)->offset;
        }
        return 0;
    }

    inline void TranslateCopyBufferD3D12(ID3D12GraphicsCommandList* list, const UniBufferCopyRegion& r, ID3D12Resource* src_res, ID3D12Resource* dst_res) {
        const uint64_t src_off = GetResourceSubOffset(r.src) + r.src_offset;
        const uint64_t dst_off = GetResourceSubOffset(r.dst) + r.dst_offset;
        const uint64_t copy_size = r.size ? r.size : (r.src->desc.Width - r.src_offset);
        list->CopyBufferRegion(dst_res, dst_off, src_res, src_off, copy_size);
    }

    inline void TranslateCopyTextureD3D12(ID3D12GraphicsCommandList* list, DXDevice& device, const UniTextureCopyRegion& r, ID3D12Resource* src_res, ID3D12Resource* dst_res) {
        const bool src_is_buf = r.src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
        const bool dst_is_buf = r.dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
        D3D12_TEXTURE_COPY_LOCATION src_loc {};
        D3D12_TEXTURE_COPY_LOCATION dst_loc {};
        if (src_is_buf != dst_is_buf) {
            const auto& tex_desc = src_is_buf ? r.dst->desc : r.src->desc;
            const uint32_t sub = src_is_buf ? r.dst_subresource : r.src_subresource;
            const uint64_t buf_off = GetResourceSubOffset(src_is_buf ? r.src : r.dst) + r.buffer_offset;
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
            device->GetCopyableFootprints(&tex_desc, sub, 1, buf_off, &footprint, nullptr, nullptr, nullptr);
            D3D12_TEXTURE_COPY_LOCATION buf_loc {
                .pResource = src_is_buf ? src_res : dst_res,
                .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                .PlacedFootprint = footprint
            };
            D3D12_TEXTURE_COPY_LOCATION tex_loc {
                .pResource = src_is_buf ? dst_res : src_res,
                .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                .SubresourceIndex = sub
            };
            src_loc = src_is_buf ? buf_loc : tex_loc;
            dst_loc = src_is_buf ? tex_loc : buf_loc;
        } else {
            src_loc = {
                .pResource = src_res,
                .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                .SubresourceIndex = r.src_subresource
            };
            dst_loc = {
                .pResource = dst_res,
                .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                .SubresourceIndex = r.dst_subresource
            };
        }
        D3D12_BOX src_box = r.ToSrcBox();
        list->CopyTextureRegion(&dst_loc, r.dst_x, r.dst_y, r.dst_z, &src_loc, r.HasSrcBox() ? &src_box : nullptr);
    }

    inline void TranslateBuildBLASD3D12(ID3D12GraphicsCommandList4* list, ID3D12Resource* dest_blas, ID3D12Resource* scratch,
        ID3D12Resource* source_blas, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags,
        const D3D12_RAYTRACING_GEOMETRY_DESC* geo_descs, uint32_t geo_count) {
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc {
            .DestAccelerationStructureData = dest_blas->GetGPUVirtualAddress(),
            .Inputs = {
                .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                .Flags = flags,
                .NumDescs = geo_count,
                .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                .pGeometryDescs = geo_descs
            },
            .SourceAccelerationStructureData = source_blas ? source_blas->GetGPUVirtualAddress() : 0,
            .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()
        };
        list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    }

    inline void TranslateBuildTLASD3D12(ID3D12GraphicsCommandList4* list, ID3D12Resource* dest_tlas, ID3D12Resource* scratch,
        ID3D12Resource* source_tlas, ID3D12Resource* instance_descs, uint64_t instance_descs_offset, uint32_t instance_count,
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags) {
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc {
            .DestAccelerationStructureData = dest_tlas->GetGPUVirtualAddress(),
            .Inputs = {
                .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                .Flags = flags,
                .NumDescs = instance_count,
                .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                .InstanceDescs = instance_count > 0 ? (instance_descs->GetGPUVirtualAddress() + instance_descs_offset) : 0
            },
            .SourceAccelerationStructureData = source_tlas ? source_tlas->GetGPUVirtualAddress() : 0,
            .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()
        };
        list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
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

#pragma once

#include <algorithm>

#include "copy_cmd_list.h"

namespace Prism {
    class UniCopyCommandTranspilerD3D12 : public UniCommandTranspilerD3D12<UniCopyCommandList> {
        uint64_t ResolveLayerMask(uint64_t mask, uint64_t layers) const {
            if (layers == 1) return 1ull;
            uint64_t resolved = mask & ~UniCopyCommandList::COPY_MASK_CURRENT_BIT;
            if (mask == 0 || (mask & UniCopyCommandList::COPY_MASK_CURRENT_BIT) != 0) {
                resolved |= (1ull << list_.GetBufferIndex());
            }
            const uint64_t valid_bits = layers >= 64 ? ~0ull : ((1ull << layers) - 1);
            return resolved & valid_bits;
        }

        void ValidateResource(VirtualResourceHandle handle, const char* cmd_name) const {
            if (handle == nullptr || !handle->Instanced()) {
                UNI_TRANSPILER_THROW("Cannot translate '{}': resource or real handle is nullptr", cmd_name);
            }
        }

        static void EmitCopyBarriersForMask(ID3D12GraphicsCommandList* list, VirtualResourceHandle src, VirtualResourceHandle dst, uint64_t active_mask, uint64_t max_layers, bool begin) {
            std::vector<D3D12_RESOURCE_BARRIER> barriers;
            const uint64_t src_layers = src->layers;
            const uint64_t dst_layers = dst->layers;
            bool src_single_added = false;
            bool dst_single_added = false;

            const bool src_is_buf = src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
            const bool dst_is_buf = dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;

            for (uint64_t layer = 0; layer < max_layers; ++layer) {
                if ((active_mask & (1ull << layer)) == 0) continue;
                auto* src_res = src->d3d12_resources[src_layers == 1 ? 0 : layer];
                auto* dst_res = dst->d3d12_resources[dst_layers == 1 ? 0 : layer];

                // On COPY queues, textures must stay in COMMON layout (implicit promotion + decay); only transition remote buffers.
                if (src_is_buf && IsRemoteMemory(src->mem_type) && (src_layers > 1 || !src_single_added)) {
                    barriers.push_back({
                        .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                        .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                        .Transition = {
                            .pResource = src_res,
                            .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            .StateBefore = begin ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_SOURCE,
                            .StateAfter = begin ? D3D12_RESOURCE_STATE_COPY_SOURCE : D3D12_RESOURCE_STATE_COMMON
                        }
                    });
                    if (src_layers == 1) src_single_added = true;
                }
                if (dst_is_buf && IsRemoteMemory(dst->mem_type) && dst_res != src_res && (dst_layers > 1 || !dst_single_added)) {
                    barriers.push_back({
                        .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                        .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                        .Transition = {
                            .pResource = dst_res,
                            .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            .StateBefore = begin ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_DEST,
                            .StateAfter = begin ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON
                        }
                    });
                    if (dst_layers == 1) dst_single_added = true;
                }
            }
            if (!barriers.empty()) list->ResourceBarrier(static_cast<uint32_t>(barriers.size()), barriers.data());
        }

    public:
        UniCopyCommandTranspilerD3D12(UniCopyCommandList& cmdlist, RenderContext& ctx)
            : UniCommandTranspilerD3D12(cmdlist, ctx, "UniCopyCommandTranspilerD3D12") {}

        void Translate(ID3D12GraphicsCommandList* list) {
            stream_.ReadPosition() = 0;
            uint16_t prefix;
            while (stream_.TryFetch(prefix)) {
                switch (prefix) {
                    case UniCopyCommandPrefix_CopyBuffer: {
                        const auto cmd = TryFetchCmd<UniCopyCommandCopyBuffer>(prefix);
                        const auto& r = cmd.region;
                        ValidateResource(r.src, "CopyBuffer");
                        ValidateResource(r.dst, "CopyBuffer");
                        const uint64_t src_layers = r.src->layers;
                        const uint64_t dst_layers = r.dst->layers;
                        const uint64_t max_layers = std::max(src_layers, dst_layers);
                        const uint64_t active_mask = ResolveLayerMask(r.copy_mask, max_layers);
                        if (active_mask == 0) break;

                        EmitCopyBarriersForMask(list, r.src, r.dst, active_mask, max_layers, true);
                        const uint64_t copy_size = r.size ? r.size : (r.src->desc.Width - r.src_offset);
                        for (uint64_t layer = 0; layer < max_layers; ++layer) {
                            if ((active_mask & (1ull << layer)) == 0) continue;
                            auto* src_res = r.src->d3d12_resources[src_layers == 1 ? 0 : layer];
                            auto* dst_res = r.dst->d3d12_resources[dst_layers == 1 ? 0 : layer];
                            list->CopyBufferRegion(dst_res, r.dst_offset, src_res, r.src_offset, copy_size);
                        }
                        EmitCopyBarriersForMask(list, r.src, r.dst, active_mask, max_layers, false);
                        break;
                    }
                    case UniCopyCommandPrefix_CopyTexture: {
                        const auto cmd = TryFetchCmd<UniCopyCommandCopyTexture>(prefix);
                        const auto& r = cmd.region;
                        ValidateResource(r.src, "CopyTexture");
                        ValidateResource(r.dst, "CopyTexture");
                        const uint64_t src_layers = r.src->layers;
                        const uint64_t dst_layers = r.dst->layers;
                        const uint64_t max_layers = std::max(src_layers, dst_layers);
                        const uint64_t active_mask = ResolveLayerMask(r.copy_mask, max_layers);
                        if (active_mask == 0) break;

                        EmitCopyBarriersForMask(list, r.src, r.dst, active_mask, max_layers, true);
                        const bool src_is_buf = r.src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
                        const bool dst_is_buf = r.dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
                        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
                        if (src_is_buf != dst_is_buf) {
                            const auto& tex_desc = src_is_buf ? r.dst->desc : r.src->desc;
                            const uint32_t sub = src_is_buf ? r.dst_subresource : r.src_subresource;
                            list_.rctx_.GetDevice()->GetCopyableFootprints(&tex_desc, sub, 1, r.buffer_offset, &footprint, nullptr, nullptr, nullptr);
                        }
                        D3D12_BOX src_box {
                            .left = r.src_x,
                            .top = r.src_y,
                            .front = r.src_z,
                            .right = r.src_x + r.width,
                            .bottom = r.src_y + r.height,
                            .back = r.src_z + (r.depth ? r.depth : 1)
                        };
                        for (uint64_t layer = 0; layer < max_layers; ++layer) {
                            if ((active_mask & (1ull << layer)) == 0) continue;
                            auto* src_res = r.src->d3d12_resources[src_layers == 1 ? 0 : layer];
                            auto* dst_res = r.dst->d3d12_resources[dst_layers == 1 ? 0 : layer];
                            D3D12_TEXTURE_COPY_LOCATION src_loc {};
                            D3D12_TEXTURE_COPY_LOCATION dst_loc {};
                            if (src_is_buf != dst_is_buf) {
                                const uint32_t sub = src_is_buf ? r.dst_subresource : r.src_subresource;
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
                            const D3D12_BOX* box_ptr = (!(src_is_buf && r.src_x == 0 && r.src_y == 0 && r.src_z == 0) && r.width) ? &src_box : nullptr;
                            list->CopyTextureRegion(&dst_loc, r.dst_x, r.dst_y, r.dst_z, &src_loc, box_ptr);
                        }
                        EmitCopyBarriersForMask(list, r.src, r.dst, active_mask, max_layers, false);
                        break;
                    }
                    default: UNI_TRANSPILER_THROW("Unknown UniCopyCommand prefix '0x{:04X}'", prefix);
                }
            }
            if (!stream_.Eof()) UNI_TRANSPILER_THROW("cannot fetch command prefix: command buffer is illegal(EOF)");
        }
    };
}
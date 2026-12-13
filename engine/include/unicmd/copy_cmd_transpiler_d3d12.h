#pragma once

#include "copy_cmd_list.h"

namespace Prism {
    class UniCopyCommandTranspilerD3D12 : UniCommandTranspiler<UniCopyCommandList, "UniCopyCommandTranspilerD3D12"> {
        DXDevice& device_;

        static void EmitCopyBarriers(ID3D12GraphicsCommandList* list, VirtualResourceHandle src, ID3D12Resource* src_res, VirtualResourceHandle dst, ID3D12Resource* dst_res, bool begin) {
            D3D12_RESOURCE_BARRIER barriers[2];
            uint32_t count = 0;
            if (src->mem_type == ResourceMemoryType::REMOTE) {
                barriers[count++] = {
                    .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                    .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                    .Transition = {
                        .pResource = src_res,
                        .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                        .StateBefore = begin ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_SOURCE,
                        .StateAfter = begin ? D3D12_RESOURCE_STATE_COPY_SOURCE : D3D12_RESOURCE_STATE_COMMON
                    }
                };
            }
            if (dst->mem_type == ResourceMemoryType::REMOTE && dst_res != src_res) {
                barriers[count++] = {
                    .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                    .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                    .Transition = {
                        .pResource = dst_res,
                        .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                        .StateBefore = begin ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_DEST,
                        .StateAfter = begin ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON
                    }
                };
            }
            if (count > 0) list->ResourceBarrier(count, barriers);
        }

    public:
        UniCopyCommandTranspilerD3D12(UniCopyCommandList& cmdlist, RenderContext& ctx, DXDevice& device)
            : UniCommandTranspiler(cmdlist, ctx), device_(device) {}

        void Translate(ID3D12GraphicsCommandList* list) {
            stream_.ReadPosition() = 0;
            uint16_t prefix;
            while (stream_.Fetch(prefix)) {
                switch (prefix) {
                    case UniCopyCommandPrefix_CopyBuffer: {
                        const auto cmd = TryFetchCmd<UniCopyCommandCopyBuffer>(prefix);
                        auto* src_res = ResolveResource(cmd.region.src, "CopyBuffer");
                        auto* dst_res = ResolveResource(cmd.region.dst, "CopyBuffer");
                        EmitCopyBarriers(list, cmd.region.src, src_res, cmd.region.dst, dst_res, true);
                        const uint64_t copy_size = cmd.region.size ? cmd.region.size : (cmd.region.src->desc.Width - cmd.region.src_offset);
                        list->CopyBufferRegion(dst_res, cmd.region.dst_offset, src_res, cmd.region.src_offset, copy_size);
                        EmitCopyBarriers(list, cmd.region.src, src_res, cmd.region.dst, dst_res, false);
                        break;
                    }
                    case UniCopyCommandPrefix_CopyTexture: {
                        const auto cmd = TryFetchCmd<UniCopyCommandCopyTexture>(prefix);
                        const auto& r = cmd.region;
                        auto* src_res = ResolveResource(r.src, "CopyTexture");
                        auto* dst_res = ResolveResource(r.dst, "CopyTexture");
                        EmitCopyBarriers(list, r.src, src_res, r.dst, dst_res, true);

                        const bool src_is_buf = r.src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
                        const bool dst_is_buf = r.dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
                        D3D12_TEXTURE_COPY_LOCATION src_loc {};
                        D3D12_TEXTURE_COPY_LOCATION dst_loc {};
                        if (src_is_buf != dst_is_buf) {
                            const auto& tex_desc = src_is_buf ? r.dst->desc : r.src->desc;
                            const uint32_t sub = src_is_buf ? r.dst_subresource : r.src_subresource;
                            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
                            device_->GetCopyableFootprints(&tex_desc, sub, 1, r.buffer_offset, &footprint, nullptr, nullptr, nullptr);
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
                        D3D12_BOX src_box {
                            .left = r.src_x,
                            .top = r.src_y,
                            .front = r.src_z,
                            .right = r.src_x + r.width,
                            .bottom = r.src_y + r.height,
                            .back = r.src_z + (r.depth ? r.depth : 1)
                        };
                        list->CopyTextureRegion(&dst_loc, r.dst_x, r.dst_y, r.dst_z, &src_loc, r.width ? &src_box : nullptr);
                        EmitCopyBarriers(list, r.src, src_res, r.dst, dst_res, false);
                        break;
                    }
                    default: UNI_TRANSPILER_THROW("Unknown UniCopyCommand prefix '0x{:04X}'", prefix);
                }
            }
        }

        std::tuple<uint64_t, uint64_t> SynchronizeResources(uint64_t fence_value) const {
            uint64_t max_render_value {};
            uint64_t max_compute_value {};
            auto max = [](auto cmp, auto& dest) {
                if (cmp > dest) dest = cmp;
            };
            for (auto h : list_.ref_handles_) {
                const uint64_t layer = h->real_handle->GetLayers() == 1 ? 0 : ctx_.GetBufferIndex();
                max(h->real_handle->GetRenderFenceValue(layer), max_render_value);
                max(h->real_handle->GetComputeFenceValue(layer), max_compute_value);
                h->real_handle->SetCopyFenceValue(fence_value, layer);
            }
            return { max_render_value, max_compute_value };
        }
    };
}
#pragma once

#include <optional>

#include "unicmds.h"
#include "../render/context.h"
#include "../render/resource.h"

namespace Prism {
    class UniGraphicsCommandTranspilerD3D12 {
        UniGraphicsCommandList& list_;
        UniGraphicsCommandList::ByteBuffer& buffer_ { list_.buffer_ };
        UniGraphicsCommandList::ByteBufferStream& stream_ { list_.stream_ };
        RenderContext& ctx_;
        uint64_t cmd_idx_ {};
        ID3D12DescriptorHeap* bound_srv_heap_ {};

#define UGCT_THROW(fmt, ...) LFATAL("Error occurred in UniGraphicsCommandTranspilerD3D12 | CommandBuffer[{}] | " fmt, stream_.ReadPosition() __VA_OPT__(,) __VA_ARGS__)

        template<typename T>
        T TryFetchCmd(uint16_t prefix) {
            stream_.ReadPosition() -= sizeof(uint16_t);
            T t;
            if (!stream_.Fetch(t)) {
                LFATAL("cannot fetch UniGraphicsCommand: command buffer is illegal(EOF). At bytes [{}], prefix {}", stream_.ReadPosition(), prefix);
            }
            return t;
        }

        template<typename T>
        void TryFetchArray(T* dst, uint64_t count, uint16_t prefix) {
            for (uint64_t i = 0; i < count; ++i) {
                if (!stream_.Fetch(dst[i])) {
                    LFATAL("cannot fetch UniGraphicsCommand array: command buffer is illegal(EOF). At bytes [{}], prefix {}", stream_.ReadPosition(), prefix);
                }
            }
        }

        ID3D12Resource* ResolveResource(VirtualResourceHandle handle, const char* cmd_name) const {
            if (handle == nullptr || handle->real_handle == nullptr) {
                UGCT_THROW("Cannot translate '{}': resource or real handle is nullptr", cmd_name);
            }
            auto* r = handle->real_handle;
            return r->GetLayers() == 1 ? (*r)[0] : (*r)[ctx_.GetBufferIndex()];
        }

        static D3D_PRIMITIVE_TOPOLOGY TranslateTopology(UniPrimitiveTopology topology) {
            switch (topology) {
                case UniPrimitiveTopology::POINT_LIST: return D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
                case UniPrimitiveTopology::LINE_LIST: return D3D_PRIMITIVE_TOPOLOGY_LINELIST;
                case UniPrimitiveTopology::LINE_STRIP: return D3D_PRIMITIVE_TOPOLOGY_LINESTRIP;
                case UniPrimitiveTopology::TRIANGLE_LIST: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
                case UniPrimitiveTopology::TRIANGLE_STRIP: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
                default: return D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
            }
        }

        static D3D12_RESOURCE_STATES TranslateState(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED || s == UniResourceStates::COMMON) return D3D12_RESOURCE_STATE_COMMON;
            uint32_t out = 0;
            if (HasAnyState(s, UniResourceStates::VERTEX_BUFFER | UniResourceStates::CONSTANT_BUFFER)) out |= D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
            if (HasAnyState(s, UniResourceStates::INDEX_BUFFER)) out |= D3D12_RESOURCE_STATE_INDEX_BUFFER;
            if (HasAnyState(s, UniResourceStates::INDIRECT_DRAW)) out |= D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
            if (HasAnyState(s, UniResourceStates::PIXEL_SHADER_RESOURCES)) out |= D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            if (HasAnyState(s, UniResourceStates::NON_PIXEL_SHADER_RESOURCES | UniResourceStates::COMPUTE_SHADER_RESOURCE)) out |= D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            if (HasAnyState(s, UniResourceStates::DEPTH_READ)) out |= D3D12_RESOURCE_STATE_DEPTH_READ;
            if (HasAnyState(s, UniResourceStates::COPY_SOURCE)) out |= D3D12_RESOURCE_STATE_COPY_SOURCE;
            if (HasAnyState(s, UniResourceStates::RESOLVE_SOURCE)) out |= D3D12_RESOURCE_STATE_RESOLVE_SOURCE;
            if (HasAnyState(s, UniResourceStates::RENDER_TARGET)) out |= D3D12_RESOURCE_STATE_RENDER_TARGET;
            if (HasAnyState(s, UniResourceStates::DEPTH_WRITE)) out |= D3D12_RESOURCE_STATE_DEPTH_WRITE;
            if (HasAnyState(s, UniResourceStates::GRAPHICS_UAV | UniResourceStates::COMPUTE_UAV)) out |= D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            if (HasAnyState(s, UniResourceStates::COPY_DESTINATION)) out |= D3D12_RESOURCE_STATE_COPY_DEST;
            if (HasAnyState(s, UniResourceStates::RESOLVE_DESTINATION)) out |= D3D12_RESOURCE_STATE_RESOLVE_DEST;
            if (HasAnyState(s, UniResourceStates::PRESENT)) out |= D3D12_RESOURCE_STATE_PRESENT;
            return static_cast<D3D12_RESOURCE_STATES>(out);
        }

        std::optional<D3D12_RESOURCE_BARRIER> TranslateBarrier(UniResourceBarrier barrier) const {
            auto* res = ResolveResource(barrier.ref_resource, "ResourceBarrier");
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
            const auto d3d_before = TranslateState(barrier.before);
            const auto d3d_after = TranslateState(barrier.after);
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
        }

    public:
        UniGraphicsCommandTranspilerD3D12(UniGraphicsCommandList& list, RenderContext& ctx) : list_(list), ctx_(ctx) {}

        void Translate(ID3D12GraphicsCommandList* list) {
            uint16_t prefix;
            auto& insert_barriers = list_.merged_auto_insert_barriers_;
            while (stream_.Fetch(prefix)) {
                std::vector<D3D12_RESOURCE_BARRIER> barriers;
                while (!insert_barriers.empty() && insert_barriers.front().cmd_idx == cmd_idx_) {
                    if (auto b = TranslateBarrier(insert_barriers.front().barrier)) barriers.push_back(*b);
                    insert_barriers.pop_front();
                }
                if (!barriers.empty()) list->ResourceBarrier(static_cast<uint32_t>(barriers.size()), barriers.data());
                switch (prefix) {
                    case UniGraphicsCommandPrefix_BeginRenderPass: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBeginRenderPass>(prefix);
                        if (cmd.color_attachment_count > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT) {
                            UGCT_THROW("Cannot translate 'BeginRenderPass': color attachment count {} exceeds limit {}", cmd.color_attachment_count, D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT);
                        }
                        UniColorAttachment colors[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];
                        TryFetchArray(colors, cmd.color_attachment_count, prefix);
                        D3D12_CPU_DESCRIPTOR_HANDLE rtvs[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];
                        for (uint32_t i = 0; i < cmd.color_attachment_count; ++i) {
                            rtvs[i] = colors[i].heap->GetCPUHandle(colors[i].handle);
                            if (colors[i].load_op == UniLoadOp::CLEAR) list->ClearRenderTargetView(rtvs[i], colors[i].clear_color, 0, nullptr);
                        }
                        D3D12_CPU_DESCRIPTOR_HANDLE dsv {};
                        if (cmd.has_depth_stencil) {
                            const auto& ds = cmd.depth_stencil;
                            dsv = ds.heap->GetCPUHandle(ds.handle);
                            uint32_t clear_flags = 0;
                            if (ds.depth_load_op == UniLoadOp::CLEAR) clear_flags |= D3D12_CLEAR_FLAG_DEPTH;
                            if (ds.stencil_load_op == UniLoadOp::CLEAR) clear_flags |= D3D12_CLEAR_FLAG_STENCIL;
                            if (clear_flags != 0) list->ClearDepthStencilView(dsv, static_cast<D3D12_CLEAR_FLAGS>(clear_flags), ds.clear_depth, ds.clear_stencil, 0, nullptr);
                        }
                        list->OMSetRenderTargets(cmd.color_attachment_count, cmd.color_attachment_count ? rtvs : nullptr, FALSE, cmd.has_depth_stencil ? &dsv : nullptr);
                        break;
                    }
                    case UniGraphicsCommandPrefix_EndRenderPass: {
                        (void)TryFetchCmd<UniGraphicsCommandEndRenderPass>(prefix);
                        break;
                    }
                    case UniGraphicsCommandPrefix_SetPipelineState: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandSetPipelineState>(prefix);
                        list->SetPipelineState(cmd.storage.pso);
                        list->SetGraphicsRootSignature(cmd.storage.signature);
                        break;
                    }
                    case UniGraphicsCommandPrefix_SetViewPorts: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandSetViewPorts>(prefix);
                        if (cmd.count > D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE) {
                            UGCT_THROW("Cannot translate 'SetViewPorts': count {} exceeds limit {}", cmd.count, D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE);
                        }
                        UniViewport uni_vps[D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
                        D3D12_VIEWPORT vps[D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
                        TryFetchArray(uni_vps, cmd.count, prefix);
                        for (uint32_t i = 0; i < cmd.count; ++i) {
                            vps[i] = {
                                .TopLeftX = uni_vps[i].x,
                                .TopLeftY = uni_vps[i].y,
                                .Width = uni_vps[i].width,
                                .Height = uni_vps[i].height,
                                .MinDepth = uni_vps[i].min_depth,
                                .MaxDepth = uni_vps[i].max_depth
                            };
                        }
                        list->RSSetViewports(cmd.count, vps);
                        break;
                    }
                    case UniGraphicsCommandPrefix_SetScissorRects: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandSetScissorRects>(prefix);
                        if (cmd.count > D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE) {
                            UGCT_THROW("Cannot translate 'SetScissorRects': count {} exceeds limit {}", cmd.count, D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE);
                        }
                        UniRect uni_rects[D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
                        D3D12_RECT rects[D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
                        TryFetchArray(uni_rects, cmd.count, prefix);
                        for (uint32_t i = 0; i < cmd.count; ++i) {
                            rects[i] = {
                                .left = uni_rects[i].left,
                                .top = uni_rects[i].top,
                                .right = uni_rects[i].right,
                                .bottom = uni_rects[i].bottom
                            };
                        }
                        list->RSSetScissorRects(cmd.count, rects);
                        break;
                    }
                    case UniGraphicsCommandPrefix_SetPrimitiveTopology: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandSetPrimitiveTopology>(prefix);
                        list->IASetPrimitiveTopology(TranslateTopology(cmd.topology));
                        break;
                    }
                    case UniGraphicsCommandPrefix_SetStencilRef: {
                        // list->OMSetStencilRef(...);
                        break;
                    }
                    case UniGraphicsCommandPrefix_SetBlendFactor: {
                        // list->OMSetBlendFactor(...);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindVertexBuffers: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindVertexBuffers>(prefix);
                        if (cmd.count > D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT) {
                            UGCT_THROW("Cannot translate 'BindVertexBuffers': count {} exceeds limit {}", cmd.count, D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT);
                        }
                        UniVertexBufferBinding bindings[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT];
                        D3D12_VERTEX_BUFFER_VIEW views[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT];
                        TryFetchArray(bindings, cmd.count, prefix);
                        for (uint32_t i = 0; i < cmd.count; ++i) {
                            auto* res = ResolveResource(bindings[i].handle, "BindVertexBuffers");
                            views[i] = {
                                .BufferLocation = res->GetGPUVirtualAddress() + bindings[i].offset,
                                .SizeInBytes = bindings[i].size ? bindings[i].size : static_cast<uint32_t>(bindings[i].handle->desc.Width - bindings[i].offset),
                                .StrideInBytes = bindings[i].stride
                            };
                        }
                        list->IASetVertexBuffers(cmd.start_slot, cmd.count, views);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindIndexBuffer: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindIndexBuffer>(prefix);
                        auto* res = ResolveResource(cmd.handle, "BindIndexBuffer");
                        D3D12_INDEX_BUFFER_VIEW view {
                            .BufferLocation = res->GetGPUVirtualAddress() + cmd.offset,
                            .SizeInBytes = cmd.size ? cmd.size : static_cast<uint32_t>(cmd.handle->desc.Width - cmd.offset),
                            .Format = cmd.format == UniIndexFormat::UINT16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT
                        };
                        list->IASetIndexBuffer(&view);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindPushConstants: {
                        // list->SetGraphicsRoot32BitConstants(...);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindDescriptorSet: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindDescriptorSet>(prefix);
                        if (cmd.heap == nullptr) UGCT_THROW("Cannot translate 'BindDescriptorSet': TextureHeap is nullptr");
                        if (ID3D12DescriptorHeap* raw_heap = *cmd.heap; raw_heap != bound_srv_heap_) {
                            list->SetDescriptorHeaps(1, &raw_heap);
                            bound_srv_heap_ = raw_heap;
                        }
                        const auto gpu_handle = cmd.use_heap_start ? (*cmd.heap)->GetGPUDescriptorHandleForHeapStart() : cmd.heap->GetGPUHandle(cmd.handle);
                        list->SetGraphicsRootDescriptorTable(cmd.index, gpu_handle);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindConstantBuffer: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindConstantBuffer>(prefix);
                        list->SetGraphicsRootConstantBufferView(cmd.index, ResolveResource(cmd.handle, "BindConstantBuffer")->GetGPUVirtualAddress());
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindReadOnlySSBO: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindReadOnlySSBO>(prefix);
                        list->SetGraphicsRootShaderResourceView(cmd.index, ResolveResource(cmd.handle, "BindReadOnlySSBO")->GetGPUVirtualAddress());
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindReadWriteSSBO: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindReadWriteSSBO>(prefix);
                        list->SetGraphicsRootUnorderedAccessView(cmd.index, ResolveResource(cmd.handle, "BindReadWriteSSBO")->GetGPUVirtualAddress());
                        break;
                    }
                    case UniGraphicsCommandPrefix_Draw: {
                        // list->DrawInstanced(...);
                        break;
                    }
                    case UniGraphicsCommandPrefix_DrawIndexed: {
                        auto cmd = TryFetchCmd<UniGraphicsCommandDrawIndexed>(prefix);
                        list->DrawIndexedInstanced(cmd.indices_per_instance, cmd.instance_count, cmd.start_index_location, cmd.base_vertex_location, cmd.start_instance_location);
                        break;
                    }
                    case UniGraphicsCommandPrefix_CopyBuffer: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandCopyBuffer>(prefix);
                        auto* src_res = ResolveResource(cmd.region.src, "CopyBuffer");
                        auto* dst_res = ResolveResource(cmd.region.dst, "CopyBuffer");
                        const uint64_t copy_size = cmd.region.size ? cmd.region.size : (cmd.region.src->desc.Width - cmd.region.src_offset);
                        list->CopyBufferRegion(dst_res, cmd.region.dst_offset, src_res, cmd.region.src_offset, copy_size);
                        break;
                    }
                    case UniGraphicsCommandPrefix_CopyTexture: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandCopyTexture>(prefix);
                        const auto& r = cmd.region;
                        D3D12_TEXTURE_COPY_LOCATION src_loc {
                            .pResource = ResolveResource(r.src, "CopyTexture"),
                            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                            .SubresourceIndex = r.src_subresource
                        };
                        D3D12_TEXTURE_COPY_LOCATION dst_loc {
                            .pResource = ResolveResource(r.dst, "CopyTexture"),
                            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                            .SubresourceIndex = r.dst_subresource
                        };
                        D3D12_BOX src_box {
                            .left = r.src_x,
                            .top = r.src_y,
                            .front = r.src_z,
                            .right = r.src_x + r.width,
                            .bottom = r.src_y + r.height,
                            .back = r.src_z + (r.depth ? r.depth : 1)
                        };
                        list->CopyTextureRegion(&dst_loc, r.dst_x, r.dst_y, r.dst_z, &src_loc, r.width ? &src_box : nullptr);
                        break;
                    }
                    case UniGraphicsCommandPrefix_ResolveTexture: {
                        // list->ResolveSubresource(...);
                        break;
                    }
                    case UniGraphicsCommandPrefix_ResourceBarrier: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandResourceBarrier>(prefix);
                        if (cmd.barriers_count == 0) break;
                        std::vector<UniResourceBarrier> uni_barriers(cmd.barriers_count);
                        TryFetchArray(uni_barriers.data(), cmd.barriers_count, prefix);
                        std::vector<D3D12_RESOURCE_BARRIER> d3d_barriers;
                        d3d_barriers.reserve(cmd.barriers_count);
                        for (const auto& b : uni_barriers) {
                            if (auto tb = TranslateBarrier(b)) d3d_barriers.push_back(*tb);
                        }
                        if (!d3d_barriers.empty()) list->ResourceBarrier(static_cast<uint32_t>(d3d_barriers.size()), d3d_barriers.data());
                        break;
                    }
                    default: {
                        UGCT_THROW("Unknown UniGraphicsCommand prefix '0x{:04X}'", prefix);
                    }
                }
                ++cmd_idx_;
            }

        }

        std::tuple<uint64_t, uint64_t> SynchronizeResources(uint64_t fence_value) const {
            uint64_t max_copy_value {};
            uint64_t max_compute_value {};
            auto max = [](auto cmp, auto& dest) {
                if (cmp > dest) dest = cmp;
            };
            for (auto h : list_.ref_handles_) {
                max(h->real_handle->GetComputeFenceValue(h->real_handle->GetLayers() == 1 ? 0 : ctx_.GetBufferIndex()), max_compute_value);
                max(h->real_handle->GetCopyFenceValue(h->real_handle->GetLayers() == 1 ? 0 : ctx_.GetBufferIndex()), max_copy_value);
                h->real_handle->SetRenderFenceValue(fence_value, h->real_handle->GetLayers() == 1 ? 0 : ctx_.GetBufferIndex());
            }

            return { max_copy_value, max_compute_value };
        }
    };
}

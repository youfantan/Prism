#pragma once

#include <optional>
#include "graphics_cmd_list.h"
#include "unicmd_types_transpiler_d3d12.h"

namespace Prism {
    class UniGraphicsCommandTranspilerD3D12 : public UniCommandTranspilerD3D12<UniGraphicsCommandList> {
        uint64_t cmd_idx_ {};
        ID3D12DescriptorHeap* bound_srv_heap_ {};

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

        static bool HasStencilPlane(DXGI_FORMAT fmt) {
            return fmt == DXGI_FORMAT_D24_UNORM_S8_UINT || fmt == DXGI_FORMAT_R24G8_TYPELESS
                || fmt == DXGI_FORMAT_D32_FLOAT_S8X24_UINT || fmt == DXGI_FORMAT_R32G8X24_TYPELESS;
        }

        struct InjectedBarrier {
            uint64_t cmd_idx;
            D3D12_RESOURCE_BARRIER barrier;
        };

        std::vector<InjectedBarrier> injected_barriers_;

    public:
        UniGraphicsCommandTranspilerD3D12(UniGraphicsCommandList& list, FrameContext& ctx) : UniCommandTranspilerD3D12(list, ctx, "UniGraphicsCommandTranspilerD3D12") {}

        template<typename Barrier>
        void InjectBarrier(uint64_t cmd_idx, const Barrier& barrier) {
            if (auto b = TranslateBarrierD3D12(barrier, list_.GetBufferIndex())) {
                injected_barriers_.push_back({ .cmd_idx = cmd_idx, .barrier = *b });
            }
        }

        void Translate(ID3D12GraphicsCommandList4* list) {
            stream_.ReadPosition() = 0;
            cmd_idx_ = 0;
            bound_srv_heap_ = nullptr;
            std::ranges::sort(injected_barriers_, [](const auto& a, const auto& b) {
                return a.cmd_idx < b.cmd_idx;
            });
            uint16_t prefix;
            const auto& insert_barriers = list_.merged_auto_insert_barriers_;
            size_t barrier_idx = 0;
            size_t inject_barrier_idx = 0;
            while (stream_.TryFetch(prefix)) {
                std::vector<D3D12_RESOURCE_BARRIER> barriers;
                while (inject_barrier_idx < injected_barriers_.size() && injected_barriers_[inject_barrier_idx].cmd_idx == cmd_idx_) {
                    barriers.push_back(injected_barriers_[inject_barrier_idx].barrier);
                    ++inject_barrier_idx;
                }
                while (barrier_idx < insert_barriers.size() && insert_barriers[barrier_idx].cmd_idx == cmd_idx_) {
                    if (auto b = TranslateBarrierD3D12(insert_barriers[barrier_idx].barrier, list_.GetBufferIndex())) barriers.push_back(*b);
                    ++barrier_idx;
                }
                if (!barriers.empty()) list->ResourceBarrier(static_cast<uint32_t>(barriers.size()), barriers.data());
                switch (prefix) {
                    case UniGraphicsCommandPrefix_BeginRenderPass: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBeginRenderPass>(prefix);
                        if (cmd.color_attachment_count > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT) {
                            UNI_TRANSPILER_THROW("Cannot translate 'BeginRenderPass': color attachment count {} exceeds limit {}", cmd.color_attachment_count, D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT);
                        }
                        UniColorAttachment colors[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];
                        TryFetchArray(colors, cmd.color_attachment_count, prefix);
                        D3D12_CPU_DESCRIPTOR_HANDLE rtvs[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];
                        for (uint32_t i = 0; i < cmd.color_attachment_count; ++i) {
                            rtvs[i] = colors[i].heap->GetCPUHandle(colors[i].handle);
                            if (colors[i].load_op == UniLoadOp::CLEAR) list->ClearRenderTargetView(rtvs[i], colors[i].clear_color, 0, nullptr);
                            else if (colors[i].load_op == UniLoadOp::DONT_CARE) list->DiscardResource(ResolveResource(colors[i].heap->GetResourceHandle(colors[i].handle), "BeginRenderPass"), nullptr);
                        }
                        D3D12_CPU_DESCRIPTOR_HANDLE dsv {};
                        if (cmd.has_depth_stencil) {
                            const auto& ds = cmd.depth_stencil;
                            dsv = ds.heap->GetCPUHandle(ds.handle);
                            if (ds.states == UniResourceStates::DEPTH_WRITE) {
                                auto* ds_vh = ds.heap->GetResourceHandle(ds.handle);
                                const bool has_stencil = HasStencilPlane(ds_vh->desc.Format);
                                const bool discard_depth = ds.depth_load_op == UniLoadOp::DONT_CARE;
                                const bool discard_stencil = has_stencil && ds.stencil_load_op == UniLoadOp::DONT_CARE;
                                if (discard_depth || discard_stencil) {
                                    auto* ds_res = ResolveResource(ds_vh, "BeginRenderPass");
                                    if (discard_depth && (!has_stencil || discard_stencil)) {
                                        list->DiscardResource(ds_res, nullptr);
                                    } else {
                                        const auto desc = ds_res->GetDesc();
                                        const uint32_t plane_subresources = static_cast<uint32_t>(desc.MipLevels) * desc.DepthOrArraySize;
                                        const D3D12_DISCARD_REGION region {
                                            .NumRects = 0,
                                            .pRects = nullptr,
                                            .FirstSubresource = discard_depth ? 0u : plane_subresources,
                                            .NumSubresources = plane_subresources
                                        };
                                        list->DiscardResource(ds_res, &region);
                                    }
                                }
                            }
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
                            UNI_TRANSPILER_THROW("Cannot translate 'SetViewPorts': count {} exceeds limit {}", cmd.count, D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE);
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
                            UNI_TRANSPILER_THROW("Cannot translate 'SetScissorRects': count {} exceeds limit {}", cmd.count, D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE);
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
                            UNI_TRANSPILER_THROW("Cannot translate 'BindVertexBuffers': count {} exceeds limit {}", cmd.count, D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT);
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
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindPushConstants>(prefix);
                        if (cmd.num_32bit_values > 64) {
                            UNI_TRANSPILER_THROW("Cannot translate 'BindPushConstants': num_32bit_values {} exceeds limit 64", cmd.num_32bit_values);
                        }
                        uint32_t values[64];
                        TryFetchArray(values, cmd.num_32bit_values, prefix);
                        list->SetGraphicsRoot32BitConstants(cmd.index, cmd.num_32bit_values, values, cmd.dest_offset);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindBindlessHeap: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindBindlessHeap>(prefix);
                        if (cmd.heap == nullptr) UNI_TRANSPILER_THROW("Cannot translate 'BindBindlessHeap': BindlessHeap is nullptr");
                        if (ID3D12DescriptorHeap* raw_heap = *cmd.heap; raw_heap != bound_srv_heap_) {
                            list->SetDescriptorHeaps(1, &raw_heap);
                            bound_srv_heap_ = raw_heap;
                        }
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindConstantBuffer: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindConstantBuffer>(prefix);
                        list->SetGraphicsRootConstantBufferView(cmd.index, ResolveResource(cmd.handle, "BindConstantBuffer")->GetGPUVirtualAddress() + cmd.offset);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindReadOnlySSBO: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindReadOnlySSBO>(prefix);
                        list->SetGraphicsRootShaderResourceView(cmd.index, ResolveResource(cmd.handle, "BindReadOnlySSBO")->GetGPUVirtualAddress() + cmd.offset);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BindReadWriteSSBO: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBindReadWriteSSBO>(prefix);
                        list->SetGraphicsRootUnorderedAccessView(cmd.index, ResolveResource(cmd.handle, "BindReadWriteSSBO")->GetGPUVirtualAddress());
                        break;
                    }
                    case UniGraphicsCommandPrefix_Draw: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandDraw>(prefix);
                        list->DrawInstanced(cmd.vertices_per_instance, cmd.instance_count, cmd.start_vertex_location, cmd.start_instance_location);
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
                        TranslateCopyBufferD3D12(list, cmd.region, src_res, dst_res);
                        break;
                    }
                    case UniGraphicsCommandPrefix_CopyTexture: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandCopyTexture>(prefix);
                        auto* src_res = ResolveResource(cmd.region.src, "CopyTexture");
                        auto* dst_res = ResolveResource(cmd.region.dst, "CopyTexture");
                        TranslateCopyTextureD3D12(list, list_.rctx_.GetDevice(), cmd.region, src_res, dst_res);
                        break;
                    }
                    case UniGraphicsCommandPrefix_ResolveTexture: {
                        // list->ResolveSubresource(...);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BuildBLAS: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBuildBLAS>(prefix);
                        std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geo_descs(cmd.geometry_desc_count);
                        TryFetchArray(geo_descs.data(), cmd.geometry_desc_count, prefix);
                        auto* dest = ResolveResource(cmd.dest_blas, "BuildBLAS");
                        auto* scratch = ResolveResource(cmd.scratch, "BuildBLAS");
                        auto* src = cmd.source_blas ? ResolveResource(cmd.source_blas, "BuildBLAS") : nullptr;
                        TranslateBuildBLASD3D12(list, dest, scratch, src, cmd.flags, geo_descs.data(), cmd.geometry_desc_count);
                        break;
                    }
                    case UniGraphicsCommandPrefix_BuildTLAS: {
                        const auto cmd = TryFetchCmd<UniGraphicsCommandBuildTLAS>(prefix);
                        auto* dest = ResolveResource(cmd.dest_tlas, "BuildTLAS");
                        auto* scratch = ResolveResource(cmd.scratch, "BuildTLAS");
                        auto* src = cmd.source_tlas ? ResolveResource(cmd.source_tlas, "BuildTLAS") : nullptr;
                        auto* inst = cmd.instance_count > 0 ? ResolveResource(cmd.instance_descs, "BuildTLAS") : nullptr;
                        const uint64_t inst_off = cmd.instance_descs ? (GetResourceSubOffset(cmd.instance_descs) + cmd.instance_descs_offset) : 0;
                        TranslateBuildTLASD3D12(list, dest, scratch, src, inst, inst_off, cmd.instance_count, cmd.flags);
                        break;
                    }
                    default: {
                        UNI_TRANSPILER_THROW("Unknown UniGraphicsCommand prefix '0x{:04X}'", prefix);
                    }
                }
                ++cmd_idx_;
            }
            if (!stream_.Eof()) UNI_TRANSPILER_THROW("cannot fetch command prefix: command buffer is illegal(EOF)");
            std::vector<D3D12_RESOURCE_BARRIER> trailing_barriers;
            while (inject_barrier_idx < injected_barriers_.size()) {
                trailing_barriers.push_back(injected_barriers_[inject_barrier_idx++].barrier);
            }
            while (barrier_idx < insert_barriers.size()) {
                if (auto b = TranslateBarrierD3D12(insert_barriers[barrier_idx++].barrier, list_.GetBufferIndex())) trailing_barriers.push_back(*b);
            }
            if (!trailing_barriers.empty()) list->ResourceBarrier(static_cast<uint32_t>(trailing_barriers.size()), trailing_barriers.data());
        }
    };
}

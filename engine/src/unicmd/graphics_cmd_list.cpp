#include "../../include/render/resource.h"
#include "../../include/unicmd/unicmds.h"
#include "../../include/unicmd/graphics_cmd_list.h"

namespace Prism {
    void UniGraphicsCommandList::BeginRenderPass(const std::vector<UniColorAttachment>& color_attachments, const UniDepthStencilAttachment* depth_stencil) {
        if (in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BeginRenderPass call: nested RenderPass is not allowed");
        in_render_pass_ = true;
        sync_scopes_.emplace_back();
        auto& scope = sync_scopes_.back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        for (const auto& c : color_attachments) {
            auto* res = c.heap != nullptr ? c.heap->GetResourceHandle(c.handle) : nullptr;
            if (res == nullptr) LFATAL("Illegal UniGraphicsCommandList::BeginRenderPass: invalid color attachment");
            ref_handles_.insert(res);
            scope.barriers[res].push_back(UniResourceStates::RENDER_TARGET);
        }
        if (depth_stencil != nullptr) {
            auto* ds_res = depth_stencil->heap != nullptr ? depth_stencil->heap->GetResourceHandle(depth_stencil->handle) : nullptr;
            if (ds_res == nullptr) LFATAL("Illegal UniGraphicsCommandList::BeginRenderPass: invalid depth stencil attachment");
            ref_handles_.insert(ds_res);
            scope.barriers[ds_res].push_back(depth_stencil->states);
        }
        UniGraphicsCommandBeginRenderPass cmd {
            .color_attachment_count = static_cast<uint32_t>(color_attachments.size()),
            .has_depth_stencil = depth_stencil != nullptr,
            .depth_stencil = depth_stencil ? *depth_stencil : UniDepthStencilAttachment {}
        };
        AppendCommandWithArray(cmd, color_attachments.data(), color_attachments.size());
    }

    void UniGraphicsCommandList::EndRenderPass() {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::EndRenderPass call: no active RenderPass");
        sync_scopes_.back().cmd_idx_end = cmd_idx_;
        in_render_pass_ = false;
        UniGraphicsCommandEndRenderPass cmd {};
        AppendCommand(cmd);
    }

    void UniGraphicsCommandList::SetPipelineState(const GraphicsPipelineStorage& storage) {
        UniGraphicsCommandSetPipelineState cmd {
            .storage = storage
        };
        AppendCommand(cmd);
    }

    void UniGraphicsCommandList::SetViewPorts(const std::vector<UniViewport>& viewports) {
        UniGraphicsCommandSetViewPorts cmd {
            .count = static_cast<uint32_t>(viewports.size())
        };
        AppendCommandWithArray(cmd, viewports.data(), viewports.size());
    }

    void UniGraphicsCommandList::SetScissorRects(const std::vector<UniRect>& rects) {
        UniGraphicsCommandSetScissorRects cmd {
            .count = static_cast<uint32_t>(rects.size())
        };
        AppendCommandWithArray(cmd, rects.data(), rects.size());
    }

    void UniGraphicsCommandList::SetPrimitiveTopology(UniPrimitiveTopology topology) {
        UniGraphicsCommandSetPrimitiveTopology cmd {
            .topology = topology
        };
        AppendCommand(cmd);
    }

    void UniGraphicsCommandList::BindVertexBuffers(uint32_t start_slot, const std::vector<UniVertexBufferBinding>& bindings) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindVertexBuffers call: must be inside a RenderPass");
        UniGraphicsCommandBindVertexBuffers cmd {
            .start_slot = start_slot,
            .count = static_cast<uint32_t>(bindings.size())
        };
        AppendCommandWithArray(cmd, bindings.data(), bindings.size());
        for (const auto& b : bindings) {
            ref_handles_.insert(b.handle);
            sync_scopes_.back().barriers[b.handle].push_back(b.states);
        }
    }

    void UniGraphicsCommandList::BindIndexBuffer(VirtualResourceHandle handle, UniIndexFormat format, uint64_t offset, uint32_t size, UniResourceStates states) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindIndexBuffer call: must be inside a RenderPass");
        UniGraphicsCommandBindIndexBuffer cmd {
            .handle = handle,
            .offset = offset,
            .size = size,
            .format = format
        };
        AppendCommand(cmd);
        ref_handles_.insert(handle);
        sync_scopes_.back().barriers[handle].push_back(states);
    }

    void UniGraphicsCommandList::BindPushConstants(uint32_t index, const void* data, uint32_t num_32bit_values, uint32_t dest_offset_in_32bit_values) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindPushConstants call: must be inside a RenderPass");
        UniGraphicsCommandBindPushConstants cmd {
            .index = index,
            .num_32bit_values = num_32bit_values,
            .dest_offset = dest_offset_in_32bit_values
        };
        AppendCommandWithArray(cmd, static_cast<const uint32_t*>(data), num_32bit_values);
    }

    void UniGraphicsCommandList::BindBindlessHeap(BindlessHeap* heap, const std::vector<BindlessHeap::Handle>& ref_handles, UniResourceStates states) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindBindlessHeap call: must be inside a RenderPass");
        UniGraphicsCommandBindBindlessHeap cmd {
            .heap = heap
        };
        AppendCommand(cmd);
        if (heap != nullptr) {
            for (auto h : ref_handles) {
                if (auto res = heap->GetResourceHandle(h); res != nullptr) {
                    ref_handles_.insert(res);
                    sync_scopes_.back().barriers[res].push_back(states);
                }
            }
        }
    }

    void UniGraphicsCommandList::BindConstantBuffer(uint32_t index, VirtualResourceHandle handle, uint64_t offset, UniResourceStates states) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindConstantBuffer call: must be inside a RenderPass");
        UniGraphicsCommandBindConstantBuffer cmd {
            .index = index,
            .handle = handle,
            .offset = offset
        };
        AppendCommand(cmd);
        ref_handles_.insert(handle);
        sync_scopes_.back().barriers[handle].push_back(states);
    }

    void UniGraphicsCommandList::BindReadOnlySSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states, uint64_t offset) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindReadOnlySSBO call: must be inside a RenderPass");
        UniGraphicsCommandBindReadOnlySSBO cmd {
            .index = index,
            .handle = handle,
            .offset = offset
        };
        AppendCommand(cmd);
        ref_handles_.insert(handle);
        sync_scopes_.back().barriers[handle].push_back(states);
    }

    void UniGraphicsCommandList::BindReadWriteSSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindReadWriteSSBO call: must be inside a RenderPass");
        UniGraphicsCommandBindReadWriteSSBO cmd {
            .index = index,
            .handle = handle
        };
        AppendCommand(cmd);
        ref_handles_.insert(handle);
        sync_scopes_.back().barriers[handle].push_back(states);
    }

    void UniGraphicsCommandList::Draw(uint32_t vertices_per_instance, uint32_t instance_count, uint32_t start_vertex_location, uint32_t start_instance_location) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::Draw call: must be inside a RenderPass");
        UniGraphicsCommandDraw cmd {
            .vertices_per_instance = vertices_per_instance,
            .instance_count = instance_count,
            .start_vertex_location = start_vertex_location,
            .start_instance_location = start_instance_location
        };
        AppendCommand(cmd);
    }

    void UniGraphicsCommandList::DrawIndexed(uint32_t indices_per_instance, uint32_t instance_count, uint32_t start_index_location, int32_t base_vertex_location, uint32_t start_instance_location) {
        UniGraphicsCommandDrawIndexed cmd {
            .indices_per_instance = indices_per_instance,
            .instance_count = instance_count,
            .start_index_location = start_index_location,
            .base_vertex_location = base_vertex_location,
            .start_instance_location = start_instance_location
        };
        AppendCommand(cmd);
    }

    void UniGraphicsCommandList::CopyBuffer(const UniBufferCopyRegion& region) {
        if (in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::CopyBuffer call: cannot copy inside an active RenderPass");
        sync_scopes_.emplace_back();
        auto& scope = sync_scopes_.back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        scope.barriers[region.src].push_back(UniResourceStates::COPY_SOURCE);
        scope.barriers[region.dst].push_back(UniResourceStates::COPY_DESTINATION);
        UniGraphicsCommandCopyBuffer cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
    }

    void UniGraphicsCommandList::CopyTexture(const UniTextureCopyRegion& region) {
        if (in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::CopyTexture call: cannot copy inside an active RenderPass");
        sync_scopes_.emplace_back();
        auto& scope = sync_scopes_.back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        scope.barriers[region.src].push_back(UniResourceStates::COPY_SOURCE);
        scope.barriers[region.dst].push_back(UniResourceStates::COPY_DESTINATION);
        UniGraphicsCommandCopyTexture cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
    }

    void UniGraphicsCommandList::CrossPassResourceBarrier(VirtualResourceHandle res, UniResourceStates states) {
        if (in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::CrossPassResourceBarrier call: must be outside a RenderPass");
        auto& scope = sync_scopes_.emplace_back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        scope.is_cross_pass = true;
        scope.barriers[res].push_back(states);
        ref_handles_.insert(res);
    }

    void UniGraphicsCommandList::BuildBLAS(const UniBLASBuildDesc& desc) {
        RUNTIME_ASSERT(desc.dest_blas != nullptr && desc.scratch != nullptr && !desc.geometry_descs.empty());
        if (in_render_pass_) sync_scopes_.back().cmd_idx_end = cmd_idx_;
        auto& scope = sync_scopes_.emplace_back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.barriers[desc.dest_blas].push_back(UniResourceStates::ACCELERATION_STRUCTURE_WRITE);
        scope.barriers[desc.scratch].push_back(UniResourceStates::GRAPHICS_UAV);
        ref_handles_.insert(desc.dest_blas);
        ref_handles_.insert(desc.scratch);
        if (desc.source_blas != nullptr) {
            if (desc.source_blas != desc.dest_blas) scope.barriers[desc.source_blas].push_back(UniResourceStates::ACCELERATION_STRUCTURE_READ);
            ref_handles_.insert(desc.source_blas);
        }
        for (auto in : desc.ref_inputs) {
            if (in != nullptr) {
                scope.barriers[in].push_back(UniResourceStates::NON_PIXEL_SHADER_RESOURCES);
                ref_handles_.insert(in);
            }
        }
        UniGraphicsCommandBuildBLAS cmd {
            .dest_blas = desc.dest_blas,
            .scratch = desc.scratch,
            .source_blas = desc.source_blas,
            .flags = desc.flags,
            .geometry_desc_count = static_cast<uint32_t>(desc.geometry_descs.size())
        };
        AppendCommandWithArray(cmd, desc.geometry_descs.data(), desc.geometry_descs.size());
        scope.cmd_idx_end = cmd_idx_;
        if (in_render_pass_) {
            auto& next = sync_scopes_.emplace_back();
            next.cmd_idx_begin = cmd_idx_;
            next.cmd_idx_end = cmd_idx_;
        }
    }

    void UniGraphicsCommandList::BuildTLAS(const UniTLASBuildDesc& desc) {
        RUNTIME_ASSERT(desc.dest_tlas != nullptr && desc.scratch != nullptr);
        RUNTIME_ASSERT(desc.instance_count == 0 || desc.instance_descs != nullptr);
        if (in_render_pass_) sync_scopes_.back().cmd_idx_end = cmd_idx_;
        auto& scope = sync_scopes_.emplace_back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.barriers[desc.dest_tlas].push_back(UniResourceStates::ACCELERATION_STRUCTURE_WRITE);
        scope.barriers[desc.scratch].push_back(UniResourceStates::GRAPHICS_UAV);
        ref_handles_.insert(desc.dest_tlas);
        ref_handles_.insert(desc.scratch);
        if (desc.source_tlas != nullptr) {
            if (desc.source_tlas != desc.dest_tlas) scope.barriers[desc.source_tlas].push_back(UniResourceStates::ACCELERATION_STRUCTURE_READ);
            ref_handles_.insert(desc.source_tlas);
        }
        if (desc.instance_descs != nullptr) {
            scope.barriers[desc.instance_descs].push_back(UniResourceStates::NON_PIXEL_SHADER_RESOURCES);
            ref_handles_.insert(desc.instance_descs);
        }
        for (auto blas : desc.ref_blases) {
            if (blas != nullptr) {
                scope.barriers[blas].push_back(UniResourceStates::ACCELERATION_STRUCTURE_READ);
                ref_handles_.insert(blas);
            }
        }
        UniGraphicsCommandBuildTLAS cmd {
            .dest_tlas = desc.dest_tlas,
            .scratch = desc.scratch,
            .source_tlas = desc.source_tlas,
            .instance_descs = desc.instance_descs,
            .instance_descs_offset = desc.instance_descs_offset,
            .instance_count = desc.instance_count,
            .flags = desc.flags
        };
        AppendCommand(cmd);
        scope.cmd_idx_end = cmd_idx_;
        if (in_render_pass_) {
            auto& next = sync_scopes_.emplace_back();
            next.cmd_idx_begin = cmd_idx_;
            next.cmd_idx_end = cmd_idx_;
        }
    }

    void UniGraphicsCommandList::Close() {
        if (in_render_pass_) LFATAL("Cannot close UniGraphicsCommandList: a RenderPass is still open");
        MergeScopeBarriers();
        FreezeCommandBuffer();
    }
}

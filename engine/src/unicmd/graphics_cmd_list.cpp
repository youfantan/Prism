#include <algorithm>

#include "../../include/render/resource.h"
#include "../../include/unicmd/unicmds.h"
#include "../../include/unicmd/graphics_cmd_list.h"

namespace Prism {
    namespace {
        struct ScopeStateRecord {
            UniResourceStates state;
            uint64_t cmd_idx;
        };

        bool IsReadOnlyStates(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED || s == UniResourceStates::COMMON) return false;
            return (static_cast<uint32_t>(s) & ~UNISTATES_READ_ONLY_MASK) == 0;
        }

        bool IsWriteOnlyStates(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED || s == UniResourceStates::COMMON) return false;
            const uint32_t bits = static_cast<uint32_t>(s);
            return (bits & ~UNISTATES_WRITE_ONLY_MASK) == 0 && (bits & (bits - 1)) == 0;
        }

        bool IsUAVState(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED) return false;
            return (static_cast<uint32_t>(s) & ~UNISTATES_UAV_MASK) == 0;
        }

        UniResourceStates MergeInnerScopeStates(UniResourceStates before, UniResourceStates current) {
            if (!IsReadOnlyStates(current) && !IsWriteOnlyStates(current) && !IsUAVState(current)) {
                LFATAL("Invalid or unsupported UniResourceStates {} in sync scope", static_cast<uint32_t>(current));
            }
            if (HasAnyState(current, UniResourceStates::DEPTH_READ) && (static_cast<uint32_t>(current) & UNISTATES_BUFFER_ONLY_MASK) != 0) {
                LFATAL("Cannot mix buffer-only read states with DEPTH_READ in sync scope (current: {})", static_cast<uint32_t>(current));
            }
            if (before == UniResourceStates::UNDEFINED || before == UniResourceStates::COMMON) return current;

            if (IsReadOnlyStates(before) && IsReadOnlyStates(current)) {
                const auto merged = before | current;
                if (HasAnyState(merged, UniResourceStates::DEPTH_READ) && (static_cast<uint32_t>(merged) & UNISTATES_BUFFER_ONLY_MASK) != 0) {
                    LFATAL("Cannot mix buffer-only read states with DEPTH_READ in sync scope (before: {}, current: {})", static_cast<uint32_t>(before), static_cast<uint32_t>(current));
                }
                return merged;
            }
            if (IsUAVState(before) && IsUAVState(current)) return before | current;
            if (IsUAVState(before) || IsUAVState(current)) {
                LFATAL("Resource state conflict in sync scope: UAV cannot be combined with other state (before: {}, current: {})", static_cast<uint32_t>(before), static_cast<uint32_t>(current));
            }
            if (IsWriteOnlyStates(before) && IsWriteOnlyStates(current)) {
                LFATAL("Write-Write resource state conflict in sync scope (before: {}, current: {})", static_cast<uint32_t>(before), static_cast<uint32_t>(current));
            }
            LFATAL("Read-Write resource state conflict in sync scope (before: {}, current: {})", static_cast<uint32_t>(before), static_cast<uint32_t>(current));
            return UniResourceStates::UNDEFINED;
        }

        std::vector<ScopeStateRecord> MergeOuterScopeStates(const std::vector<ScopeStateRecord>& track) {
            std::vector<ScopeStateRecord> merged;
            merged.reserve(track.size());

            bool used_as_rt = false, used_as_ds = false, used_as_uav = false, used_as_buf_only = false;
            for (const auto& record : track) {
                if (record.state == UniResourceStates::RENDER_TARGET) used_as_rt = true;
                if (record.state == UniResourceStates::DEPTH_WRITE || HasAnyState(record.state, UniResourceStates::DEPTH_READ)) used_as_ds = true;
                if (IsUAVState(record.state)) used_as_uav = true;
                if ((static_cast<uint32_t>(record.state) & UNISTATES_BUFFER_ONLY_MASK) != 0) used_as_buf_only = true;

                if (used_as_rt && used_as_ds) LFATAL("Resource cannot be used as both RenderTarget and DepthStencil in UniGraphicsCommandList");
                if (used_as_ds && used_as_uav) LFATAL("Resource cannot be used as both DepthStencil and UAV in UniGraphicsCommandList");
                if (used_as_buf_only && (used_as_rt || used_as_ds)) LFATAL("Resource cannot mix buffer-only states with RenderTarget/DepthStencil in UniGraphicsCommandList");

                if (merged.empty()) {
                    merged.push_back(record);
                    continue;
                }
                auto& last = merged.back();
                if (IsReadOnlyStates(last.state) && IsReadOnlyStates(record.state)) {
                    last.state |= record.state;
                    continue;
                }
                if (IsWriteOnlyStates(last.state) && last.state == record.state) continue;
                merged.push_back(record);
            }
            return merged;
        }
    }

    void UniGraphicsCommandList::BeginRenderPass(const std::vector<UniColorAttachment>& color_attachments, const UniDepthStencilAttachment* depth_stencil) {
        if (in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BeginRenderPass call: nested RenderPass is not allowed");
        in_render_pass_ = true;
        sync_scopes_.emplace_back();
        auto& scope = sync_scopes_.back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        for (const auto& c : color_attachments) {
            if (c.heap == nullptr || c.handle.res == nullptr) LFATAL("Illegal UniGraphicsCommandList::BeginRenderPass: invalid color attachment");
            ref_handles_.insert(c.handle.res);
            scope.barriers[c.handle.res].push_back(UniResourceStates::RENDER_TARGET);
        }
        if (depth_stencil != nullptr) {
            if (depth_stencil->heap == nullptr || depth_stencil->handle.res == nullptr) LFATAL("Illegal UniGraphicsCommandList::BeginRenderPass: invalid depth stencil attachment");
            ref_handles_.insert(depth_stencil->handle.res);
            scope.barriers[depth_stencil->handle.res].push_back(depth_stencil->states);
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

    void UniGraphicsCommandList::SetPipelineState(GraphicsPipelineStorage storage) {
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

    void UniGraphicsCommandList::BindReadOnlySSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states) {
        if (!in_render_pass_) LFATAL("Illegal UniGraphicsCommandList::BindReadOnlySSBO call: must be inside a RenderPass");
        UniGraphicsCommandBindReadOnlySSBO cmd {
            .index = index,
            .handle = handle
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

    void UniGraphicsCommandList::ResourceBarrier(const std::vector<UniResourceTransitionBarrier>& barriers) {
        UniGraphicsCommandResourceBarrier cmd {
            .barriers_count = barriers.size()
        };
        AppendCommandWithArray(cmd, barriers.data(), barriers.size());
        for (const auto& b : barriers) ref_handles_.insert(b.ref_resource);
    }

    void UniGraphicsCommandList::Close() {
        if (in_render_pass_) LFATAL("Cannot close UniGraphicsCommandList: a RenderPass is still open");
        merged_auto_insert_barriers_.clear();

        std::map<VirtualResourceHandle, std::vector<ScopeStateRecord>> tracks;
        for (const auto& scope : sync_scopes_) {
            for (const auto& [res, states] : scope.barriers) {
                if (res == nullptr) LFATAL("Null VirtualResourceHandle in sync scope at cmd_idx {}", scope.cmd_idx_begin);
                auto merged = UniResourceStates::UNDEFINED;
                for (auto s : states) merged = MergeInnerScopeStates(merged, s);
                if (merged != UniResourceStates::UNDEFINED) tracks[res].emplace_back(merged, scope.cmd_idx_begin);
            }
        }

        std::vector<InsertBarrier> generated;
        for (auto& [res, track] : tracks) {
            if (!IsRemoteMemory(res->mem_type)) continue;
            auto merged_track = MergeOuterScopeStates(track);
            if (merged_track.empty()) continue;
            auto& track_state = res->GetTrackStates(buffer_idx_);
            if (track_state != merged_track[0].state) {
                generated.push_back({
                .cmd_idx = merged_track[0].cmd_idx,
                .barrier = {
                    .before = track_state,
                    .after = merged_track[0].state,
                    .ref_resource = res
                }});
            }

            for (size_t i = 1; i < merged_track.size(); ++i) {
                generated.push_back({
                    .cmd_idx = merged_track[i].cmd_idx,
                    .barrier = {
                        .before = merged_track[i - 1].state,
                        .after = merged_track[i].state,
                        .ref_resource = res
                    }
                });
            }
            track_state = merged_track.back().state;
        }

        std::stable_sort(generated.begin(), generated.end(), [](const InsertBarrier& a, const InsertBarrier& b) {
            return a.cmd_idx < b.cmd_idx;
        });
        for (const auto& b : generated) merged_auto_insert_barriers_.push_back(b);
        sync_scopes_.clear();
        FreezeCommandBuffer();
    }
}

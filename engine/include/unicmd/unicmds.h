#pragma once

#include <algorithm>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "../base.h"
#include "../utils.h"
#include "../io/buffer.h"
#include "../types.h"
#include "../render/context.h"
#include "../render/resource.h"
#include "../render/descriptor.h"

namespace Prism {
    template<uint16_t Prefix>
    struct UniCommandBase {
        uint16_t prefix { Prefix };
    };

#define DECL_UNIGRAPCMD_PREFIX(cmd, prefix) constexpr static uint16_t UniGraphicsCommandPrefix_##cmd = (prefix + 0x0000)
#define DECL_UNICOMPCMD_PREFIX(cmd, prefix) constexpr static uint16_t UniComputeCommandPrefix_##cmd = (prefix + 0x1000)
#define DECL_UNICOPYCMD_PREFIX(cmd, prefix) constexpr static uint16_t UniCopyCommandPrefix_##cmd = (prefix + 0x2000)

    DECL_UNIGRAPCMD_PREFIX(BeginRenderPass, 0x000);
    DECL_UNIGRAPCMD_PREFIX(EndRenderPass, 0x001);
    DECL_UNIGRAPCMD_PREFIX(SetPipelineState, 0x002);
    DECL_UNIGRAPCMD_PREFIX(SetViewPorts, 0x003);
    DECL_UNIGRAPCMD_PREFIX(SetScissorRects, 0x004);
    DECL_UNIGRAPCMD_PREFIX(SetPrimitiveTopology, 0x005);
    DECL_UNIGRAPCMD_PREFIX(SetStencilRef, 0x006);
    DECL_UNIGRAPCMD_PREFIX(SetBlendFactor, 0x007);

    DECL_UNIGRAPCMD_PREFIX(BindVertexBuffers, 0x100);
    DECL_UNIGRAPCMD_PREFIX(BindIndexBuffer, 0x101);
    DECL_UNIGRAPCMD_PREFIX(BindPushConstants, 0x102);
    DECL_UNIGRAPCMD_PREFIX(BindBindlessHeap, 0x103);
    DECL_UNIGRAPCMD_PREFIX(BindConstantBuffer, 0x104);
    DECL_UNIGRAPCMD_PREFIX(BindReadOnlySSBO, 0x105);
    DECL_UNIGRAPCMD_PREFIX(BindReadWriteSSBO, 0x106);

    DECL_UNIGRAPCMD_PREFIX(Draw, 0x200);
    DECL_UNIGRAPCMD_PREFIX(DrawIndexed, 0x201);

    DECL_UNIGRAPCMD_PREFIX(CopyBuffer, 0x300);
    DECL_UNIGRAPCMD_PREFIX(CopyTexture, 0x301);
    DECL_UNIGRAPCMD_PREFIX(ResolveTexture, 0x302);

    DECL_UNIGRAPCMD_PREFIX(BuildBLAS, 0x400);
    DECL_UNIGRAPCMD_PREFIX(BuildTLAS, 0x401);


    DECL_UNICOPYCMD_PREFIX(CopyBuffer, 0x000);
    DECL_UNICOPYCMD_PREFIX(CopyTexture, 0x001);

    DECL_UNICOPYCMD_PREFIX(ResourceBarrier, 0x100);


    DECL_UNICOMPCMD_PREFIX(BeginComputePass, 0x000);
    DECL_UNICOMPCMD_PREFIX(EndComputePass,   0x001);
    DECL_UNICOMPCMD_PREFIX(SetPipelineState, 0x002);

    DECL_UNICOMPCMD_PREFIX(BindPushConstants,  0x100);
    DECL_UNICOMPCMD_PREFIX(BindBindlessHeap,   0x101);
    DECL_UNICOMPCMD_PREFIX(BindConstantBuffer, 0x102);
    DECL_UNICOMPCMD_PREFIX(BindReadOnlySSBO,   0x103);
    DECL_UNICOMPCMD_PREFIX(BindReadWriteSSBO,  0x104);

    DECL_UNICOMPCMD_PREFIX(Dispatch, 0x200);

    DECL_UNICOMPCMD_PREFIX(CopyBuffer,  0x300);
    DECL_UNICOMPCMD_PREFIX(CopyTexture, 0x301);

    DECL_UNICOMPCMD_PREFIX(BuildBLAS, 0x400);
    DECL_UNICOMPCMD_PREFIX(BuildTLAS, 0x401);

    enum class UniPrimitiveTopology : uint8_t {
        POINT_LIST,
        LINE_LIST,
        LINE_STRIP,
        TRIANGLE_LIST,
        TRIANGLE_STRIP,
    };

    enum class UniLoadOp : uint8_t { LOAD, CLEAR, DONT_CARE };
    enum class UniStoreOp : uint8_t { STORE, DONT_CARE };
    enum class UniIndexFormat : uint8_t { UINT16, UINT32 };

    struct UniColorAttachment {
        RTVHeap* heap {};
        RTVHeap::Handle handle {};
        UniLoadOp load_op { UniLoadOp::LOAD };
        UniStoreOp store_op { UniStoreOp::STORE };
        float clear_color[4] { 0.0f, 0.0f, 0.0f, 1.0f };
    };

    struct UniDepthStencilAttachment {
        DSVHeap* heap {};
        DSVHeap::Handle handle {};
        UniLoadOp depth_load_op { UniLoadOp::LOAD };
        UniStoreOp depth_store_op { UniStoreOp::STORE };
        UniLoadOp stencil_load_op { UniLoadOp::DONT_CARE };
        UniStoreOp stencil_store_op { UniStoreOp::DONT_CARE };
        float clear_depth { 1.0f };
        uint8_t clear_stencil { 0 };
        UniResourceStates states { UniResourceStates::DEPTH_WRITE };
    };

    struct UniViewport {
        float x {}, y {}, width {}, height {};
        float min_depth { 0.0f }, max_depth { 1.0f };
    };

    struct UniRect {
        int32_t left {}, top {}, right {}, bottom {};
    };

    struct UniVertexBufferBinding {
        VirtualResourceHandle handle {};
        uint64_t offset {};
        uint32_t size {};
        uint32_t stride {};
        UniResourceStates states { UniResourceStates::VERTEX_BUFFER };
    };

    struct UniBufferCopyRegion {
        VirtualResourceHandle src {};
        VirtualResourceHandle dst {};
        uint64_t src_offset {};
        uint64_t dst_offset {};
        uint64_t size {};
        uint32_t src_layer {};
        uint32_t dst_layer {};
    };

    struct UniTextureCopyRegion {
        VirtualResourceHandle src {};
        VirtualResourceHandle dst {};
        uint64_t buffer_offset {};
        uint32_t src_subresource {};
        uint32_t dst_subresource {};
        uint32_t src_left {};
        uint32_t src_top {};
        uint32_t src_front {};
        uint32_t src_right {};
        uint32_t src_bottom {};
        uint32_t src_back {};
        uint32_t dst_x {};
        uint32_t dst_y {};
        uint32_t dst_z {};
        uint32_t src_layer {};
        uint32_t dst_layer {};

        bool HasSrcBox() const noexcept {
            return src_right != 0 || src_bottom != 0 || src_back != 0;
        }

        D3D12_BOX ToSrcBox() const noexcept {
            return D3D12_BOX {
                .left = src_left,
                .top = src_top,
                .front = src_front,
                .right = src_right,
                .bottom = src_bottom,
                .back = src_back
            };
        }
    };

    struct UniBLASBuildDesc {
        VirtualResourceHandle dest_blas {};
        VirtualResourceHandle scratch {};
        VirtualResourceHandle source_blas {};
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags { D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE };
        std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometry_descs;
        std::vector<VirtualResourceHandle> ref_inputs;
    };

    struct UniTLASBuildDesc {
        VirtualResourceHandle dest_tlas {};
        VirtualResourceHandle scratch {};
        VirtualResourceHandle source_tlas {};
        VirtualResourceHandle instance_descs {};
        uint64_t instance_descs_offset { 0 };
        uint32_t instance_count { 0 };
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags { D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD };
        std::vector<VirtualResourceHandle> ref_blases;
    };



    constexpr static uint32_t UNISTATES_READ_MASK = 0b0000'0000'0000'0000'1111'1111'1111'1111;
    constexpr static uint32_t UNISTATES_WRITE_MASK = 0b1111'1111'1111'1111'0000'0000'0000'0001;
    constexpr static uint32_t UNISTATES_READ_ONLY_MASK = 0b0000'0000'0000'0000'0000'1111'1111'1110;
    constexpr static uint32_t UNISTATES_WRITE_ONLY_MASK = static_cast<uint32_t>(UniResourceStates::RENDER_TARGET | UniResourceStates::DEPTH_WRITE | UniResourceStates::COPY_DESTINATION | UniResourceStates::RESOLVE_DESTINATION | UniResourceStates::ACCELERATION_STRUCTURE_WRITE);
    constexpr static uint32_t UNISTATES_UAV_MASK = static_cast<uint32_t>(UniResourceStates::GRAPHICS_UAV | UniResourceStates::COMPUTE_UAV);
    constexpr static uint32_t UNISTATES_AS_MASK = static_cast<uint32_t>(UniResourceStates::ACCELERATION_STRUCTURE_READ | UniResourceStates::ACCELERATION_STRUCTURE_WRITE);
    constexpr static uint32_t UNISTATES_BUFFER_ONLY_MASK = static_cast<uint32_t>(UniResourceStates::VERTEX_BUFFER | UniResourceStates::INDEX_BUFFER | UniResourceStates::CONSTANT_BUFFER | UniResourceStates::INDIRECT_DRAW);

    static UniResourceAccess GetStatesAccess(uint32_t state) {
        if (state == static_cast<uint32_t>(UniResourceStates::UNDEFINED)) return UniResourceAccess::NONE;
        auto access { UniResourceAccess::NONE };
        if (state & UNISTATES_READ_MASK) {
            access = UniResourceAccess::READ;
        }
        if (state & UNISTATES_WRITE_MASK) {
            if (access == UniResourceAccess::READ) {
                access = UniResourceAccess::READWRITE;
            } else {
                access = UniResourceAccess::WRITE;
            }
        }
        return access;
    }

#define DECL_UNIGRAPCMD(cmd) struct UniGraphicsCommand##cmd : UniCommandBase<UniGraphicsCommandPrefix_##cmd>

    DECL_UNIGRAPCMD(BeginRenderPass) {
        uint32_t color_attachment_count {};
        bool has_depth_stencil {};
        UniDepthStencilAttachment depth_stencil {};
    };

    DECL_UNIGRAPCMD(EndRenderPass) {

    };

    DECL_UNIGRAPCMD(SetPipelineState) {
        GraphicsPipelineStorage storage;
    };

    DECL_UNIGRAPCMD(SetViewPorts) {
        uint32_t count {};
    };

    DECL_UNIGRAPCMD(SetScissorRects) {
        uint32_t count {};
    };

    DECL_UNIGRAPCMD(SetPrimitiveTopology) {
        UniPrimitiveTopology topology { UniPrimitiveTopology::TRIANGLE_LIST };
    };

    DECL_UNIGRAPCMD(BindVertexBuffers) {
        uint32_t start_slot {};
        uint32_t count {};
    };

    DECL_UNIGRAPCMD(BindIndexBuffer) {
        VirtualResourceHandle handle {};
        uint64_t offset {};
        uint32_t size {};
        UniIndexFormat format { UniIndexFormat::UINT32 };
    };

    DECL_UNIGRAPCMD(BindPushConstants) {
        uint32_t index {};
        uint32_t num_32bit_values {};
        uint32_t dest_offset {};
    };

    DECL_UNIGRAPCMD(BindBindlessHeap) {
        BindlessHeap* heap {};
    };

    DECL_UNIGRAPCMD(BindConstantBuffer) {
        uint32_t index;
        VirtualResourceHandle handle;
        uint64_t offset { 0 };
    };

    DECL_UNIGRAPCMD(BindReadOnlySSBO) {
        uint32_t index;
        VirtualResourceHandle handle;
        uint64_t offset { 0 };
    };

    DECL_UNIGRAPCMD(BindReadWriteSSBO) {
        uint32_t index;
        VirtualResourceHandle handle;
    };

    DECL_UNIGRAPCMD(Draw) {
        uint32_t vertices_per_instance;
        uint32_t instance_count;
        uint32_t start_vertex_location;
        uint32_t start_instance_location;
    };

    DECL_UNIGRAPCMD(DrawIndexed) {
        uint32_t indices_per_instance;
        uint32_t instance_count;
        uint32_t start_index_location;
        int32_t base_vertex_location;
        uint32_t start_instance_location;
    };

    DECL_UNIGRAPCMD(CopyBuffer) {
        UniBufferCopyRegion region;
    };

    DECL_UNIGRAPCMD(CopyTexture) {
        UniTextureCopyRegion region;
    };

    DECL_UNIGRAPCMD(BuildBLAS) {
        VirtualResourceHandle dest_blas {};
        VirtualResourceHandle scratch {};
        VirtualResourceHandle source_blas {};
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags { D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE };
        uint32_t geometry_desc_count {};
    };

    DECL_UNIGRAPCMD(BuildTLAS) {
        VirtualResourceHandle dest_tlas {};
        VirtualResourceHandle scratch {};
        VirtualResourceHandle source_tlas {};
        VirtualResourceHandle instance_descs {};
        uint64_t instance_descs_offset { 0 };
        uint32_t instance_count { 0 };
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags { D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD };
    };

#define DECL_UNICOPYCMD(cmd) struct UniCopyCommand##cmd : UniCommandBase<UniCopyCommandPrefix_##cmd>

    DECL_UNICOPYCMD(CopyBuffer) {
        UniBufferCopyRegion region;
    };

    DECL_UNICOPYCMD(CopyTexture) {
        UniTextureCopyRegion region;
    };


#define DECL_UNICOMPCMD(cmd) struct UniComputeCommand##cmd : UniCommandBase<UniComputeCommandPrefix_##cmd>

    DECL_UNICOMPCMD(BeginComputePass) {};
    DECL_UNICOMPCMD(EndComputePass) {};

    DECL_UNICOMPCMD(SetPipelineState) {
        ComputePipelineStorage storage {};
    };

    DECL_UNICOMPCMD(BindPushConstants) {
        uint32_t index {};
        uint32_t num_32bit_values {};
        uint32_t dest_offset {};
    };

    DECL_UNICOMPCMD(BindBindlessHeap) {
        BindlessHeap* heap {};
    };

    DECL_UNICOMPCMD(BindConstantBuffer) {
        uint32_t index {};
        VirtualResourceHandle handle {};
        uint64_t offset { 0 };
    };

    DECL_UNICOMPCMD(BindReadOnlySSBO) {
        uint32_t index {};
        VirtualResourceHandle handle {};
        uint64_t offset { 0 };
    };

    DECL_UNICOMPCMD(BindReadWriteSSBO) {
        uint32_t index {};
        VirtualResourceHandle handle {};
        uint64_t offset { 0 };
    };

    DECL_UNICOMPCMD(Dispatch) {
        uint32_t group_count_x { 1 };
        uint32_t group_count_y { 1 };
        uint32_t group_count_z { 1 };
    };

    DECL_UNICOMPCMD(CopyBuffer) {
        UniBufferCopyRegion region {};
    };

    DECL_UNICOMPCMD(CopyTexture) {
        UniTextureCopyRegion region {};
    };

    DECL_UNICOMPCMD(BuildBLAS) {
        VirtualResourceHandle dest_blas {};
        VirtualResourceHandle scratch {};
        VirtualResourceHandle source_blas {};
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags { D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE };
        uint32_t geometry_desc_count {};
    };

    DECL_UNICOMPCMD(BuildTLAS) {
        VirtualResourceHandle dest_tlas {};
        VirtualResourceHandle scratch {};
        VirtualResourceHandle source_tlas {};
        VirtualResourceHandle instance_descs {};
        uint64_t instance_descs_offset { 0 };
        uint32_t instance_count { 0 };
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags { D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD };
    };



    struct UniCommandList {
        UniCommandList(const UniCommandList&) = delete;
        NO_COPY_MOVE_ASSIGNOP(UniCommandList);
    protected:
        struct SynchronizeScope {
            uint64_t cmd_idx_begin;
            uint64_t cmd_idx_end;
            bool is_cross_pass { false };
            std::map<VirtualResourceHandle, std::vector<UniResourceStates>> barriers;
        };

        struct InsertBarrier {
            uint64_t cmd_idx;
            UniResourceTransitionBarrier barrier;
        };

        struct ScopeStateRecord {
            UniResourceStates state;
            uint64_t cmd_idx;
            bool is_cross_pass { false };
        };

        std::optional<FlexibleByteBuffer> rec_buffer_;
        std::optional<ByteBufferOutputStream> rec_stream_;
        std::optional<FixedByteBuffer> cmd_buffer_;
        std::set<VirtualResourceHandle> ref_handles_;
        std::deque<SynchronizeScope> sync_scopes_;
        std::deque<InsertBarrier> merged_auto_insert_barriers_;
        uint64_t cmd_idx_ {};
        FrameContext& rctx_;
        uint64_t buffer_idx_;

        UniCommandList(BufferAllocator& allocator, FrameContext& rctx)
            : rec_buffer_(std::in_place, allocator, 32 * 1024),
              rec_stream_(std::in_place, *rec_buffer_),
              rctx_(rctx),
              buffer_idx_(rctx.GetBufferIndex()) {}

        UniCommandList(UniCommandList&& other) noexcept
            : rec_buffer_(std::move(other.rec_buffer_)),
              cmd_buffer_(std::move(other.cmd_buffer_)),
              ref_handles_(std::move(other.ref_handles_)),
              sync_scopes_(std::move(other.sync_scopes_)),
              merged_auto_insert_barriers_(std::move(other.merged_auto_insert_barriers_)),
              cmd_idx_(std::exchange(other.cmd_idx_, 0)),
              rctx_(other.rctx_),
              buffer_idx_(other.buffer_idx_) {
            if (other.rec_stream_.has_value() && rec_buffer_.has_value()) {
                const uint64_t pos = std::exchange(other.rec_stream_->WritePosition(), 0);
                rec_stream_.emplace(*rec_buffer_, pos);
                other.rec_stream_.reset();
            }
        }

        static bool IsReadOnlyStates(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED || s == UniResourceStates::COMMON) return false;
            return (static_cast<uint32_t>(s) & ~UNISTATES_READ_ONLY_MASK) == 0;
        }

        static bool IsWriteOnlyStates(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED || s == UniResourceStates::COMMON) return false;
            const uint32_t bits = static_cast<uint32_t>(s);
            return (bits & ~UNISTATES_WRITE_ONLY_MASK) == 0 && (bits & (bits - 1)) == 0;
        }

        static bool IsUAVState(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED) return false;
            return (static_cast<uint32_t>(s) & ~UNISTATES_UAV_MASK) == 0;
        }

        static bool IsASState(UniResourceStates s) {
            if (s == UniResourceStates::UNDEFINED) return false;
            return (static_cast<uint32_t>(s) & ~UNISTATES_AS_MASK) == 0;
        }

        static bool HasASState(UniResourceStates s) {
            return (static_cast<uint32_t>(s) & UNISTATES_AS_MASK) != 0;
        }

        static bool IsRepeatBarrierState(UniResourceStates s) {
            return IsUAVState(s) || s == UniResourceStates::ACCELERATION_STRUCTURE_WRITE;
        }

        static bool IsExplicitTransitionState(UniResourceStates s) {
            return s == UniResourceStates::COMMON || s == UniResourceStates::PRESENT;
        }

        static UniResourceStates MergeInnerScopeStates(UniResourceStates before, UniResourceStates current) {
            if (!IsReadOnlyStates(current) && !IsWriteOnlyStates(current) && !IsUAVState(current) && !IsExplicitTransitionState(current)) {
                LFATAL("Invalid or unsupported UniResourceStates {} in sync scope", static_cast<uint32_t>(current));
            }
            if (HasASState(current) && !IsASState(current)) {
                LFATAL("Cannot mix acceleration structure state with non-AS state in sync scope (current: {})", static_cast<uint32_t>(current));
            }
            if (HasAnyState(current, UniResourceStates::DEPTH_READ) && (static_cast<uint32_t>(current) & UNISTATES_BUFFER_ONLY_MASK) != 0) {
                LFATAL("Cannot mix buffer-only read states with DEPTH_READ in sync scope (current: {})", static_cast<uint32_t>(current));
            }
            if (before == UniResourceStates::UNDEFINED) return current;
            if (IsASState(before) != IsASState(current)) {
                LFATAL("Cannot mix acceleration structure state with non-AS state in sync scope (before: {}, current: {})", static_cast<uint32_t>(before), static_cast<uint32_t>(current));
            }
            if (IsExplicitTransitionState(before) || IsExplicitTransitionState(current)) {
                if (before == current) return current;
                LFATAL("Explicit transition state cannot be combined with other state in sync scope (before: {}, current: {})", static_cast<uint32_t>(before), static_cast<uint32_t>(current));
            }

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

        static std::vector<ScopeStateRecord> MergeOuterScopeStates(const std::vector<ScopeStateRecord>& track) {
            std::vector<ScopeStateRecord> merged;
            merged.reserve(track.size());

            bool used_as_rt = false, used_as_ds = false, used_as_uav = false, used_as_buf_only = false;
            bool used_as_as = false, used_as_non_as = false;
            for (const auto& record : track) {
                if (IsASState(record.state)) used_as_as = true;
                else used_as_non_as = true;
                if (record.state == UniResourceStates::RENDER_TARGET) used_as_rt = true;
                if (record.state == UniResourceStates::DEPTH_WRITE || HasAnyState(record.state, UniResourceStates::DEPTH_READ)) used_as_ds = true;
                if (IsUAVState(record.state)) used_as_uav = true;
                if ((static_cast<uint32_t>(record.state) & UNISTATES_BUFFER_ONLY_MASK) != 0) used_as_buf_only = true;

                if (used_as_as && used_as_non_as) LFATAL("Resource cannot mix acceleration structure states with non-AS states in UniCommandList");
                if (used_as_rt && used_as_ds) LFATAL("Resource cannot be used as both RenderTarget and DepthStencil in UniCommandList");
                if (used_as_ds && used_as_uav) LFATAL("Resource cannot be used as both DepthStencil and UAV in UniCommandList");
                if (used_as_buf_only && (used_as_rt || used_as_ds)) LFATAL("Resource cannot mix buffer-only states with RenderTarget/DepthStencil in UniCommandList");

                if (merged.empty()) {
                    merged.push_back(record);
                    continue;
                }
                auto& last = merged.back();
                if (last.cmd_idx == record.cmd_idx) {
                    last.state = record.state;
                    last.is_cross_pass = record.is_cross_pass;
                    continue;
                }
                if (!record.is_cross_pass && !last.is_cross_pass && IsReadOnlyStates(last.state) && IsReadOnlyStates(record.state)) {
                    last.state |= record.state;
                    continue;
                }
                if (!IsRepeatBarrierState(record.state) && last.state == record.state) continue;
                merged.push_back(record);
            }
            return merged;
        }

        void MergeScopeBarriers() {
            merged_auto_insert_barriers_.clear();

            std::map<VirtualResourceHandle, std::vector<ScopeStateRecord>> tracks;
            for (const auto& scope : sync_scopes_) {
                for (const auto& [res, states] : scope.barriers) {
                    if (res == nullptr) LFATAL("Null VirtualResourceHandle in sync scope at cmd_idx {}", scope.cmd_idx_begin);
                    auto merged = UniResourceStates::UNDEFINED;
                    for (auto s : states) merged = MergeInnerScopeStates(merged, s);
                    tracks[res].emplace_back(merged, scope.cmd_idx_begin, scope.is_cross_pass);
                }
            }

            std::vector<InsertBarrier> generated;
            for (auto& [res, track] : tracks) {
                if (!IsRemoteMemory(res->mem_type)) continue;
                auto merged_track = MergeOuterScopeStates(track);
                if (merged_track.empty()) continue;
                auto& track_state = res->GetTrackStates(static_cast<uint32_t>(buffer_idx_));
                if (track_state != merged_track[0].state || (IsRepeatBarrierState(track_state) && IsRepeatBarrierState(merged_track[0].state))) {
                    generated.push_back({
                        .cmd_idx = merged_track[0].cmd_idx,
                        .barrier = {
                            .before = track_state,
                            .after = merged_track[0].state,
                            .ref_resource = res
                        }
                    });
                }
                for (size_t i = 1; i < merged_track.size(); ++i) {
                    const auto prev = merged_track[i - 1].state;
                    const auto curr = merged_track[i].state;
                    if (prev != curr || (IsRepeatBarrierState(prev) && IsRepeatBarrierState(curr))) {
                        generated.push_back({
                            .cmd_idx = merged_track[i].cmd_idx,
                            .barrier = {
                                .before = prev,
                                .after = curr,
                                .ref_resource = res
                            }
                        });
                    }
                }
                track_state = merged_track.back().state;
            }

            std::stable_sort(generated.begin(), generated.end(), [](const InsertBarrier& a, const InsertBarrier& b) {
                return a.cmd_idx < b.cmd_idx;
            });
            for (const auto& b : generated) merged_auto_insert_barriers_.push_back(b);
            sync_scopes_.clear();
        }

        void FreezeCommandBuffer() {
            if (!rec_buffer_.has_value()) LFATAL("UniCommandList is already closed");
            rec_stream_.reset();
            cmd_buffer_.emplace(std::move(*rec_buffer_).Freeze());
            rec_buffer_.reset();
        }

        template<typename Cmd>
        void AppendCommand(const Cmd& cmd) {
            if (!rec_stream_.has_value()) LFATAL("Cannot append command to closed UniCommandList");
            ++cmd_idx_;
            rec_stream_->Append(cmd);
        }

        template<typename Cmd, typename Elem>
        void AppendCommandWithArray(const Cmd& cmd, const Elem* data, uint64_t count) {
            if (!rec_stream_.has_value()) LFATAL("Cannot append command to closed UniCommandList");
            ++cmd_idx_;
            rec_stream_->Append(cmd);
            if (count > 0) rec_stream_->AppendArray(data, count);
        }

    public:
        uint64_t GetBufferIndex() const {
            return buffer_idx_;
        }

        template<typename CommandListType>
        friend struct UniCommandTranspilerD3D12;
        friend UniGraphicsCommandTranspilerD3D12;
        friend UniComputeCommandTranspilerD3D12;
        friend RenderGraph;
    };

    template<typename CommandListType>
    struct UniCommandTranspilerD3D12 {
    private:
        static const FixedByteBuffer& RequireFrozenBuffer(const CommandListType& list) {
            if (!list.cmd_buffer_.has_value()) LFATAL("UniCommandTranspiler requires a closed UniCommandList");
            return *list.cmd_buffer_;
        }

    protected:
        CommandListType& list_;
        FrameContext& rctx_;
        const FixedByteBuffer& buffer_;
        ByteBufferInputStream stream_;
        std::string transpiler_name_;

        UniCommandTranspilerD3D12(CommandListType& list, FrameContext& ctx, const std::string& transpiler_name)
            : list_(list),
              rctx_(ctx),
              buffer_(RequireFrozenBuffer(list)),
              stream_(buffer_, 0, transpiler_name),
              transpiler_name_(transpiler_name) {

        }

        template<typename... Args>
        void Throw(const std::source_location& loc, const std::string& fmt, Args&&... args) const {
            microtrace::basic_logger::output<microtrace::log_level::FATAL>(loc, fmt, transpiler_name_, stream_.GetReadPosition(), std::forward<Args>(args)...);
        }

#define UNI_TRANSPILER_THROW(fmt, ...) Throw(std::source_location::current(), "Error occurred in {} | CommandBuffer[{}] | " fmt __VA_OPT__(,) __VA_ARGS__)

        template<typename T>
        T TryFetchCmd(uint16_t prefix) {
            stream_.ReadPosition() -= sizeof(uint16_t);
            T t;
            if (!stream_.TryFetch(t)) {
                UNI_TRANSPILER_THROW("cannot fetch command: command buffer is illegal(EOF)");
            }
            return t;
        }

        template<typename T>
        void TryFetchArray(T* dst, uint64_t count, uint16_t prefix) {
            if (!stream_.TryFetchArray(dst, count)) {
                UNI_TRANSPILER_THROW("cannot fetch command array: command buffer is illegal(EOF)");
            }
        }

        ID3D12Resource* ResolveResource(VirtualResourceHandle handle, const char* cmd_name) const {
            if (handle == nullptr || !handle->Instanced()) {
                UNI_TRANSPILER_THROW("Cannot translate '{}': resource or real handle is nullptr", cmd_name);
            }
            auto* r = handle;
            return r->layers == 1 ? r->d3d12_resources[0] : r->d3d12_resources[list_.GetBufferIndex()];
        }

    public:
        template<typename QueueType>
        std::tuple<uint64_t, uint64_t, uint64_t> SynchronizeResources(uint64_t fence_value) const {
            uint64_t max_graphics_value {};
            uint64_t max_copy_value {};
            uint64_t max_compute_value {};
            auto max = [](auto cmp, auto& dest) {
                if (cmp > dest) dest = cmp;
            };
            auto sync_layer = [&](VirtualResourceHandle r, uint64_t layer) {
                max(r->GetGraphicsFenceValue(layer), max_graphics_value);
                max(r->GetComputeFenceValue(layer), max_compute_value);
                max(r->GetCopyFenceValue(layer), max_copy_value);
                if constexpr (std::is_same_v<QueueType, UniGraphicsCommandList>) {
                    r->SetGraphicsFenceValue(fence_value, layer);
                } else if constexpr (std::is_same_v<QueueType, UniCopyCommandList>) {
                    r->SetCopyFenceValue(fence_value, layer);
                } else if constexpr (std::is_same_v<QueueType, UniComputeCommandList>) {
                    r->SetComputeFenceValue(fence_value, layer);
                }
            };
            for (auto h : list_.ref_handles_) {
                auto* r = h;
                const uint64_t layers = r->layers;
                if constexpr (std::is_same_v<CommandListType, UniCopyCommandList>) {
                    if (layers == 1) {
                        sync_layer(r, 0);
                    } else {
                        auto it = list_.ref_layer_masks_.find(h);
                        const uint64_t mask = it != list_.ref_layer_masks_.end() ? it->second : (1ull << list_.GetBufferIndex());
                        const uint64_t valid_bits = layers >= 64 ? ~0ull : ((1ull << layers) - 1);
                        ApplyCopyMask(mask & valid_bits, [&](uint64_t layer) { sync_layer(r, layer); });
                    }
                } else {
                    sync_layer(r, layers == 1 ? 0 : list_.GetBufferIndex());
                }
            }

            return { max_graphics_value, max_copy_value, max_compute_value };
        }
        friend RenderGraph;
    };



}

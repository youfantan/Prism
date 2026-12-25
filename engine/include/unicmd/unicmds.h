#pragma once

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

    DECL_UNIGRAPCMD_PREFIX(ResourceBarrier, 0x400);



    DECL_UNICOPYCMD_PREFIX(CopyBuffer, 0x000);
    DECL_UNICOPYCMD_PREFIX(CopyTexture, 0x001);

    DECL_UNICOPYCMD_PREFIX(ResourceBarrier, 0x100);

    enum class UniResourceStates : uint32_t {
        UNDEFINED = 0,
        COMMON = 1u << 0,
        /* ReadOnly States */
        VERTEX_BUFFER = 1u << 1,
        INDEX_BUFFER = 1u << 2,
        CONSTANT_BUFFER = 1u << 3,
        INDIRECT_DRAW = 1u << 4,
        PIXEL_SHADER_RESOURCES = 1u << 5,
        NON_PIXEL_SHADER_RESOURCES = 1u << 6,
        COMPUTE_SHADER_RESOURCE = 1u << 7,
        DEPTH_READ = 1u << 8,
        COPY_SOURCE = 1u << 9,
        RESOLVE_SOURCE = 1u << 10,
        /* WriteOnly States */
        RENDER_TARGET = 1u << 16,
        DEPTH_WRITE = 1u << 17,
        GRAPHICS_UAV = 1u << 18,
        COMPUTE_UAV = 1u << 19,
        COPY_DESTINATION = 1u << 20,
        RESOLVE_DESTINATION = 1u << 21,
        PRESENT = 1u << 22,
    };

    struct UniResourceTransitionBarrier {
        UniResourceStates before;
        UniResourceStates after;
        VirtualResourceHandle ref_resource;
    };

    struct UniResourceAliasingBarrier {
        VirtualResourceHandle before;
        VirtualResourceHandle after;
    };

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
        uint64_t handle {};
        UniLoadOp load_op { UniLoadOp::LOAD };
        UniStoreOp store_op { UniStoreOp::STORE };
        float clear_color[4] { 0.0f, 0.0f, 0.0f, 1.0f };
    };

    struct UniDepthStencilAttachment {
        DSVHeap* heap {};
        uint64_t handle {};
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
        uint64_t copy_mask {};
    };

    struct UniTextureCopyRegion {
        VirtualResourceHandle src {};
        VirtualResourceHandle dst {};
        uint32_t src_subresource {}, dst_subresource {};
        uint32_t src_x {}, src_y {}, src_z {};
        uint32_t dst_x {}, dst_y {}, dst_z {};
        uint32_t width {}, height {}, depth {};
        uint64_t buffer_offset {};
        uint64_t copy_mask {};
    };



    constexpr UniResourceStates operator|(UniResourceStates a, UniResourceStates b) noexcept { return static_cast<UniResourceStates>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b)); }
    constexpr UniResourceStates operator&(UniResourceStates a, UniResourceStates b) noexcept { return static_cast<UniResourceStates>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b)); }
    constexpr UniResourceStates operator~(UniResourceStates a) noexcept { return static_cast<UniResourceStates>(~static_cast<uint32_t>(a)); }
    constexpr UniResourceStates& operator|=(UniResourceStates& a, UniResourceStates b) noexcept { return a = a | b; }
    constexpr bool HasAnyState(UniResourceStates s, UniResourceStates mask) noexcept { return (static_cast<uint32_t>(s) & static_cast<uint32_t>(mask)) != 0; }

    constexpr static uint32_t UNISTATES_READ_MASK = 0b0000'0000'0000'0000'1111'1111'1111'1111;
    constexpr static uint32_t UNISTATES_WRITE_MASK = 0b1111'1111'1111'1111'0000'0000'0000'0001;
    constexpr static uint32_t UNISTATES_READ_ONLY_MASK = 0b0000'0000'0000'0000'0000'0111'1111'1110;
    constexpr static uint32_t UNISTATES_WRITE_ONLY_MASK = static_cast<uint32_t>(UniResourceStates::RENDER_TARGET | UniResourceStates::DEPTH_WRITE | UniResourceStates::COPY_DESTINATION | UniResourceStates::RESOLVE_DESTINATION);
    constexpr static uint32_t UNISTATES_UAV_MASK = static_cast<uint32_t>(UniResourceStates::GRAPHICS_UAV | UniResourceStates::COMPUTE_UAV);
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
    };

    DECL_UNIGRAPCMD(BindReadOnlySSBO) {
        uint32_t index;
        VirtualResourceHandle handle;
    };

    DECL_UNIGRAPCMD(BindReadWriteSSBO) {
        uint32_t index;
        VirtualResourceHandle handle;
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

    DECL_UNIGRAPCMD(ResourceBarrier) {
        uint64_t barriers_count {};
    };

#define DECL_UNICOPYCMD(cmd) struct UniCopyCommand##cmd : UniCommandBase<UniCopyCommandPrefix_##cmd>

    DECL_UNICOPYCMD(CopyBuffer) {
        UniBufferCopyRegion region;
    };

    DECL_UNICOPYCMD(CopyTexture) {
        UniTextureCopyRegion region;
    };

    struct UniCommandList {
        UniCommandList(const UniCommandList&) = delete;
        NO_COPY_MOVE_ASSIGNOP(UniCommandList);
    protected:
        std::optional<FlexibleByteBuffer> rec_buffer_;
        std::optional<ByteBufferOutputStream> rec_stream_;
        std::optional<FixedByteBuffer> cmd_buffer_;
        std::set<VirtualResourceHandle> ref_handles_;
        uint64_t cmd_idx_ {};
        RenderContext& rctx_;
        uint64_t buffer_idx_;

        UniCommandList(BufferAllocator& allocator, RenderContext& rctx)
            : rec_buffer_(std::in_place, allocator, 32 * 1024),
              rec_stream_(std::in_place, *rec_buffer_),
              rctx_(rctx),
              buffer_idx_(rctx.GetBufferIndex()) {}

        UniCommandList(UniCommandList&& other) noexcept
            : rec_buffer_(std::move(other.rec_buffer_)),
              cmd_buffer_(std::move(other.cmd_buffer_)),
              ref_handles_(std::move(other.ref_handles_)),
              cmd_idx_(std::exchange(other.cmd_idx_, 0)),
              rctx_(other.rctx_),
              buffer_idx_(other.buffer_idx_) {
            if (other.rec_stream_.has_value() && rec_buffer_.has_value()) {
                const uint64_t pos = std::exchange(other.rec_stream_->WritePosition(), 0);
                rec_stream_.emplace(*rec_buffer_, pos);
                other.rec_stream_.reset();
            }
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

        friend RenderGraph;
    };

    template<typename CommandListType, fixed_string_view TranspilerName>
    struct UniCommandTranspilerD3D12 {
    private:
        static const FixedByteBuffer& RequireFrozenBuffer(const CommandListType& list) {
            if (!list.cmd_buffer_.has_value()) LFATAL("UniCommandTranspiler requires a closed UniCommandList");
            return *list.cmd_buffer_;
        }

    protected:
        CommandListType& list_;
        const FixedByteBuffer& buffer_;
        ByteBufferInputStream stream_;

        UniCommandTranspilerD3D12(CommandListType& list, RenderContext& ctx)
            : list_(list),
              buffer_(RequireFrozenBuffer(list)),
              stream_(buffer_, 0, TranspilerName.view()) {}

        template<typename... Args>
        void Throw(const std::source_location& loc, const std::string& fmt, Args&&... args) const {
            microtrace::basic_logger::output<microtrace::log_level::FATAL>(loc, fmt, TranspilerName.view(), stream_.GetReadPosition(), std::forward<Args>(args)...);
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
            if (handle == nullptr || handle->real_handle == nullptr) {
                UNI_TRANSPILER_THROW("Cannot translate '{}': resource or real handle is nullptr", cmd_name);
            }
            auto* r = handle->real_handle;
            return r->GetLayers() == 1 ? (*r)[0] : (*r)[list_.GetBufferIndex()];
        }

    public:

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

        template<typename Barrier>
        std::optional<D3D12_RESOURCE_BARRIER> TranslateBarrier(Barrier& barrier) {
            if constexpr (std::is_same_v<Barrier, UniResourceTransitionBarrier>) {
                auto* res = ResolveResource(barrier.ref_resource.d3d12_resources, "ResourceBarrier");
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
            } else if constexpr (std::is_same_v<Barrier, UniResourceAliasingBarrier>) {
                return D3D12_RESOURCE_BARRIER {
                    .Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING,
                    .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                    .Aliasing = {
                        .pResourceBefore = ResolveResource(barrier.before->d3d12_resources, "ResourceBarrier"),
                        .pResourceAfter = ResolveResource(barrier.after->d3d12_resources, "ResourceBarrier")
                    }
                };
            }
        }

        std::tuple<uint64_t, uint64_t, uint64_t> SynchronizeResources(uint64_t fence_value) const {
            uint64_t max_graphics_value {};
            uint64_t max_copy_value {};
            uint64_t max_compute_value {};
            auto max = [](auto cmp, auto& dest) {
                if (cmp > dest) dest = cmp;
            };
            auto sync_layer = [&](ResourceHandle r, uint64_t layer) {
                max(r->GetRenderFenceValue(layer), max_graphics_value);
                max(r->GetComputeFenceValue(layer), max_compute_value);
                max(r->GetCopyFenceValue(layer), max_copy_value);
                if constexpr (std::is_same_v<CommandListType, UniGraphicsCommandList>) {
                    r->SetRenderFenceValue(fence_value, layer);
                } else if constexpr (std::is_same_v<CommandListType, UniCopyCommandList>) {
                    r->SetCopyFenceValue(fence_value, layer);
                } else if constexpr (std::is_same_v<CommandListType, UniComputeCommandList>) {
                    r->SetComputeFenceValue(fence_value, layer);
                }
            };
            for (auto h : list_.ref_handles_) {
                auto* r = h->real_handle;
                const uint64_t layers = r->GetLayers();
                if constexpr (std::is_same_v<CommandListType, UniCopyCommandList>) {
                    if (layers == 1) {
                        sync_layer(r, 0);
                    } else {
                        auto it = list_.ref_layer_masks_.find(h);
                        const uint64_t raw = it != list_.ref_layer_masks_.end() ? it->second : 0;
                        uint64_t mask = raw & ~CommandListType::COPY_MASK_CURRENT_BIT;
                        if (raw == 0 || (raw & CommandListType::COPY_MASK_CURRENT_BIT) != 0) {
                            mask |= (1ull << list_.GetBufferIndex());
                        }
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

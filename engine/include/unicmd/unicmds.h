#pragma once

#include <deque>
#include <map>
#include <set>
#include <vector>

#include "../base.h"
#include "../io/alloc.h"
#include "../io/buffer.h"
#include "../render/types.h"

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
    DECL_UNIGRAPCMD_PREFIX(BindDescriptorSet, 0x103);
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

    enum class UniResourceAccess {
        NONE,
        READ,
        WRITE,
        READWRITE
    };


    constexpr UniResourceStates operator|(UniResourceStates a, UniResourceStates b) noexcept { return static_cast<UniResourceStates>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b)); }
    constexpr UniResourceStates operator&(UniResourceStates a, UniResourceStates b) noexcept { return static_cast<UniResourceStates>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b)); }
    constexpr UniResourceStates operator~(UniResourceStates a) noexcept { return static_cast<UniResourceStates>(~static_cast<uint32_t>(a)); }
    constexpr UniResourceStates& operator|=(UniResourceStates& a, UniResourceStates b) noexcept { return a = a | b; }
    constexpr bool HasAnyState(UniResourceStates s, UniResourceStates mask) noexcept { return (static_cast<uint32_t>(s) & static_cast<uint32_t>(mask)) != 0; }

    constexpr static uint32_t UNISTATES_READ_MASK        = 0b0000'0000'0000'0000'1111'1111'1111'1111;
    constexpr static uint32_t UNISTATES_WRITE_MASK       = 0b1111'1111'1111'1111'0000'0000'0000'0001;
    constexpr static uint32_t UNISTATES_READ_ONLY_MASK   = 0b0000'0000'0000'0000'0000'0111'1111'1110;
    constexpr static uint32_t UNISTATES_WRITE_ONLY_MASK  = static_cast<uint32_t>(UniResourceStates::RENDER_TARGET | UniResourceStates::DEPTH_WRITE | UniResourceStates::COPY_DESTINATION | UniResourceStates::RESOLVE_DESTINATION);
    constexpr static uint32_t UNISTATES_UAV_MASK         = static_cast<uint32_t>(UniResourceStates::GRAPHICS_UAV | UniResourceStates::COMPUTE_UAV);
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

    struct UniResourceBarrier {
        UniResourceStates before;
        UniResourceStates after;
        VirtualResourceHandle ref_resource;
    };

    enum class UniLoadOp : uint8_t { LOAD, CLEAR, DONT_CARE };
    enum class UniStoreOp : uint8_t { STORE, DONT_CARE };

    enum class UniPrimitiveTopology : uint8_t {
        POINT_LIST,
        LINE_LIST,
        LINE_STRIP,
        TRIANGLE_LIST,
        TRIANGLE_STRIP,
    };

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
    };

    struct UniTextureCopyRegion {
        VirtualResourceHandle src {};
        VirtualResourceHandle dst {};
        uint32_t src_subresource {}, dst_subresource {};
        uint32_t src_x {}, src_y {}, src_z {};
        uint32_t dst_x {}, dst_y {}, dst_z {};
        uint32_t width {}, height {}, depth {};
    };

#define DECL_UNIGRAPCMD(cmd) struct UniGraphicsCommand##cmd : UniCommandBase<UniGraphicsCommandPrefix_##cmd>
#define DECL_UNICOPYCMD(cmd) struct UniCopyCommand##cmd : UniCommandBase<UniCopyCommandPrefix_##cmd>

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

    DECL_UNIGRAPCMD(BindDescriptorSet) {
        uint32_t index {};
        TextureHeap* heap {};
        uint64_t handle {};
        bool use_heap_start { true };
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

    DECL_UNICOPYCMD(CopyBuffer) {
        UniBufferCopyRegion region;
    };

    DECL_UNICOPYCMD(CopyTexture) {
        UniTextureCopyRegion region;
    };


}

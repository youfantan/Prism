#pragma once

#include "unicmds.h"
#include "../io/buffer.h"
#include "../types.h"

namespace Prism {
    struct UniGraphicsCommandList : UniCommandList {
        UniGraphicsCommandList(ByteBuffer::Allocator& allocator, RenderContext& rctx) : UniCommandList(allocator, rctx) {}
        UniGraphicsCommandList(const UniGraphicsCommandList&) = delete;
        UniGraphicsCommandList(UniGraphicsCommandList&& other) noexcept
            : UniCommandList(std::move(other)),
              in_render_pass_(std::exchange(other.in_render_pass_, false)),
              sync_scopes_(std::move(other.sync_scopes_)),
              merged_auto_insert_barriers_(std::move(other.merged_auto_insert_barriers_)),
              instancing_heap_handles_(std::move(other.instancing_heap_handles_)) {}
        NO_COPY_MOVE_ASSIGNOP(UniGraphicsCommandList);

        void BeginRenderPass(const std::vector<UniColorAttachment>& color_attachments, const UniDepthStencilAttachment* depth_stencil = nullptr);
        void EndRenderPass();
        void SetPipelineState(GraphicsPipelineStorage storage);
        void SetViewPorts(const std::vector<UniViewport>& viewports);
        void SetScissorRects(const std::vector<UniRect>& rects);
        void SetPrimitiveTopology(UniPrimitiveTopology topology);
        void BindVertexBuffers(uint32_t start_slot, const std::vector<UniVertexBufferBinding>& bindings);
        void BindIndexBuffer(VirtualResourceHandle handle, UniIndexFormat format, uint64_t offset = 0, uint32_t size = 0, UniResourceStates states = UniResourceStates::INDEX_BUFFER);
        void BindPushConstants(uint32_t index, const void* data, uint32_t num_32bit_values, uint32_t dest_offset_in_32bit_values = 0);
        template<typename T>
        requires (sizeof(T) > 0 && sizeof(T) % 4 == 0 && std::is_trivially_copyable_v<T>)
        void BindPushConstants(uint32_t index, const T& value, uint32_t dest_offset_in_32bit_values = 0) {
            BindPushConstants(index, &value, static_cast<uint32_t>(sizeof(T) / 4), dest_offset_in_32bit_values);
        }
        void BindDescriptorSet(uint32_t index, TextureHeap* heap, uint64_t handle = 0, bool use_heap_start = true, const std::vector<uint64_t>& ref_handles = {}, UniResourceStates states = UniResourceStates::PIXEL_SHADER_RESOURCES);
        void BindConstantBuffer(uint32_t index, VirtualResourceHandle handle, UniResourceStates states = UniResourceStates::CONSTANT_BUFFER);
        void BindReadOnlySSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states);
        void BindReadWriteSSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states);
        void DrawIndexed(uint32_t indices_per_instance, uint32_t instance_count, uint32_t start_index_location, int32_t base_vertex_location, uint32_t start_instance_location);
        void CopyBuffer(const UniBufferCopyRegion& region);
        void CopyTexture(const UniTextureCopyRegion& region);
        void ResourceBarrier(const std::vector<UniResourceBarrier>& barriers);
        void Close();
    private:
        bool in_render_pass_ { false };

        struct SynchronizeScope {
            uint64_t cmd_idx_begin;
            uint64_t cmd_idx_end;
            std::map<VirtualResourceHandle, std::vector<UniResourceStates>> barriers;
        };

        struct InsertBarrier {
            uint64_t cmd_idx;
            UniResourceBarrier barrier;
        };

        std::deque<SynchronizeScope> sync_scopes_;
        std::deque<InsertBarrier> merged_auto_insert_barriers_;
        std::vector<std::function<void()>> instancing_heap_handles_;

        template<typename, fixed_string_view> friend class UniCommandTranspiler;
        friend UniGraphicsCommandTranspilerD3D12;
        friend class RenderGraph;
    };
}
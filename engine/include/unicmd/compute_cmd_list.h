#pragma once

#include "unicmds.h"

namespace Prism {
    struct UniComputeCommandList : UniCommandList {
        UniComputeCommandList(BufferAllocator& allocator, FrameContext& rctx) : UniCommandList(allocator, rctx) {}
        UniComputeCommandList(const UniComputeCommandList&) = delete;
        UniComputeCommandList(UniComputeCommandList&& other) noexcept
            : UniCommandList(std::move(other)),
              in_compute_pass_(std::exchange(other.in_compute_pass_, false)) {}
        NO_COPY_MOVE_ASSIGNOP(UniComputeCommandList);

        void BeginComputePass();
        void EndComputePass();
        void SetPipelineState(const ComputePipelineStorage& storage);
        void BindPushConstants(uint32_t index, const void* data, uint32_t num_32bit_values, uint32_t dest_offset_in_32bit_values = 0);
        template<typename T>
        requires (sizeof(T) > 0 && sizeof(T) % 4 == 0 && std::is_trivially_copyable_v<T>)
        void BindPushConstants(uint32_t index, const T& value, uint32_t dest_offset_in_32bit_values = 0) {
            BindPushConstants(index, &value, static_cast<uint32_t>(sizeof(T) / 4), dest_offset_in_32bit_values);
        }
        void BindBindlessHeap(BindlessHeap* heap, const std::vector<BindlessHeap::Handle>& ref_handles = {}, UniResourceStates states = UniResourceStates::COMPUTE_SHADER_RESOURCE);
        void BindConstantBuffer(uint32_t index, VirtualResourceHandle handle, uint64_t offset = 0, UniResourceStates states = UniResourceStates::CONSTANT_BUFFER);
        void BindReadOnlySSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states = UniResourceStates::COMPUTE_SHADER_RESOURCE, uint64_t offset = 0);
        void BindReadWriteSSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states = UniResourceStates::COMPUTE_UAV, uint64_t offset = 0);
        void CopyBuffer(const UniBufferCopyRegion& region);
        void CopyTexture(const UniTextureCopyRegion& region);
        void CrossPassResourceBarrier(VirtualResourceHandle res, UniResourceStates states);
        void Dispatch(uint32_t x, uint32_t y = 1, uint32_t z = 1);
        void BuildBLAS(const UniBLASBuildDesc& desc);
        void BuildTLAS(const UniTLASBuildDesc& desc);
        void Close();
    private:
        bool in_compute_pass_ { false };

        template<typename> friend struct UniCommandTranspilerD3D12;
        friend UniComputeCommandTranspilerD3D12;
        friend class RenderGraph;
    };
}
#include "../../include/unicmd/compute_cmd_list.h"

namespace Prism {
    void UniComputeCommandList::BeginComputePass() {
        if (in_compute_pass_) LFATAL("Illegal UniComputeCommandList::BeginComputePass call: nested ComputePass is not allowed");
        in_compute_pass_ = true;
        sync_scopes_.emplace_back();
        auto& scope = sync_scopes_.back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        UniComputeCommandBeginComputePass cmd {};
        AppendCommand(cmd);
    }

    void UniComputeCommandList::EndComputePass() {
        if (!in_compute_pass_) LFATAL("Illegal UniComputeCommandList::EndComputePass call: no active ComputePass");
        sync_scopes_.back().cmd_idx_end = cmd_idx_;
        in_compute_pass_ = false;
        UniComputeCommandEndComputePass cmd {};
        AppendCommand(cmd);
    }

    void UniComputeCommandList::SetPipelineState(const ComputePipelineStorage& storage) {
        UniComputeCommandSetPipelineState cmd {
            .storage = storage
        };
        AppendCommand(cmd);
    }

    void UniComputeCommandList::BindPushConstants(uint32_t index, const void* data, uint32_t num_32bit_values, uint32_t dest_offset_in_32bit_values) {
        if (!in_compute_pass_) LFATAL("Illegal UniComputeCommandList::BindPushConstants call: must be inside a ComputePass");
        UniComputeCommandBindPushConstants cmd {
            .index = index,
            .num_32bit_values = num_32bit_values,
            .dest_offset = dest_offset_in_32bit_values
        };
        AppendCommandWithArray(cmd, static_cast<const uint32_t*>(data), num_32bit_values);
    }

    void UniComputeCommandList::BindBindlessHeap(BindlessHeap* heap, const std::vector<BindlessHeap::Handle>& ref_handles, UniResourceStates states) {
        if (!in_compute_pass_) LFATAL("Illegal UniComputeCommandList::BindBindlessHeap call: must be inside a ComputePass");
        UniComputeCommandBindBindlessHeap cmd {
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

    void UniComputeCommandList::BindConstantBuffer(uint32_t index, VirtualResourceHandle handle, uint64_t offset, UniResourceStates states) {
        if (!in_compute_pass_) LFATAL("Illegal UniComputeCommandList::BindConstantBuffer call: must be inside a ComputePass");
        UniComputeCommandBindConstantBuffer cmd {
            .index = index,
            .handle = handle,
            .offset = offset
        };
        AppendCommand(cmd);
        ref_handles_.insert(handle);
        sync_scopes_.back().barriers[handle].push_back(states);
    }

    void UniComputeCommandList::BindReadOnlySSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states, uint64_t offset) {
        if (!in_compute_pass_) LFATAL("Illegal UniComputeCommandList::BindReadOnlySSBO call: must be inside a ComputePass");
        UniComputeCommandBindReadOnlySSBO cmd {
            .index = index,
            .handle = handle,
            .offset = offset
        };
        AppendCommand(cmd);
        ref_handles_.insert(handle);
        sync_scopes_.back().barriers[handle].push_back(states);
    }

    void UniComputeCommandList::BindReadWriteSSBO(uint32_t index, VirtualResourceHandle handle, UniResourceStates states, uint64_t offset) {
        if (!in_compute_pass_) LFATAL("Illegal UniComputeCommandList::BindReadWriteSSBO call: must be inside a ComputePass");
        UniComputeCommandBindReadWriteSSBO cmd {
            .index = index,
            .handle = handle,
            .offset = offset
        };
        AppendCommand(cmd);
        ref_handles_.insert(handle);
        sync_scopes_.back().barriers[handle].push_back(states);
    }

    void UniComputeCommandList::CopyBuffer(const UniBufferCopyRegion& region) {
        if (in_compute_pass_) LFATAL("Illegal UniComputeCommandList::CopyBuffer call: cannot copy inside an active ComputePass");
        sync_scopes_.emplace_back();
        auto& scope = sync_scopes_.back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        scope.barriers[region.src].push_back(UniResourceStates::COPY_SOURCE);
        scope.barriers[region.dst].push_back(UniResourceStates::COPY_DESTINATION);
        UniComputeCommandCopyBuffer cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
    }

    void UniComputeCommandList::CopyTexture(const UniTextureCopyRegion& region) {
        if (in_compute_pass_) LFATAL("Illegal UniComputeCommandList::CopyTexture call: cannot copy inside an active ComputePass");
        sync_scopes_.emplace_back();
        auto& scope = sync_scopes_.back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        scope.barriers[region.src].push_back(UniResourceStates::COPY_SOURCE);
        scope.barriers[region.dst].push_back(UniResourceStates::COPY_DESTINATION);
        UniComputeCommandCopyTexture cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
    }

    void UniComputeCommandList::CrossPassResourceBarrier(VirtualResourceHandle res, UniResourceStates states) {
        if (in_compute_pass_) LFATAL("Illegal UniComputeCommandList::CrossPassResourceBarrier call: must be outside a ComputePass");
        auto& scope = sync_scopes_.emplace_back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.cmd_idx_end = cmd_idx_;
        scope.is_cross_pass = true;
        scope.barriers[res].push_back(states);
        ref_handles_.insert(res);
    }

    void UniComputeCommandList::Dispatch(uint32_t x, uint32_t y, uint32_t z) {
        if (!in_compute_pass_) LFATAL("Illegal UniComputeCommandList::Dispatch call: must be inside a ComputePass");
        UniComputeCommandDispatch cmd {
            .group_count_x = x,
            .group_count_y = y,
            .group_count_z = z
        };
        AppendCommand(cmd);
    }

    void UniComputeCommandList::BuildBLAS(const UniBLASBuildDesc& desc) {
        RUNTIME_ASSERT(desc.dest_blas != nullptr && desc.scratch != nullptr && !desc.geometry_descs.empty());
        if (in_compute_pass_) sync_scopes_.back().cmd_idx_end = cmd_idx_;
        auto& scope = sync_scopes_.emplace_back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.barriers[desc.dest_blas].push_back(UniResourceStates::ACCELERATION_STRUCTURE_WRITE);
        scope.barriers[desc.scratch].push_back(UniResourceStates::COMPUTE_UAV);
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
        UniComputeCommandBuildBLAS cmd {
            .dest_blas = desc.dest_blas,
            .scratch = desc.scratch,
            .source_blas = desc.source_blas,
            .flags = desc.flags,
            .geometry_desc_count = static_cast<uint32_t>(desc.geometry_descs.size())
        };
        AppendCommandWithArray(cmd, desc.geometry_descs.data(), desc.geometry_descs.size());
        scope.cmd_idx_end = cmd_idx_;
        if (in_compute_pass_) {
            auto& next = sync_scopes_.emplace_back();
            next.cmd_idx_begin = cmd_idx_;
            next.cmd_idx_end = cmd_idx_;
        }
    }

    void UniComputeCommandList::BuildTLAS(const UniTLASBuildDesc& desc) {
        RUNTIME_ASSERT(desc.dest_tlas != nullptr && desc.scratch != nullptr);
        RUNTIME_ASSERT(desc.instance_count == 0 || desc.instance_descs != nullptr);
        if (in_compute_pass_) sync_scopes_.back().cmd_idx_end = cmd_idx_;
        auto& scope = sync_scopes_.emplace_back();
        scope.cmd_idx_begin = cmd_idx_;
        scope.barriers[desc.dest_tlas].push_back(UniResourceStates::ACCELERATION_STRUCTURE_WRITE);
        scope.barriers[desc.scratch].push_back(UniResourceStates::COMPUTE_UAV);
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
        UniComputeCommandBuildTLAS cmd {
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
        if (in_compute_pass_) {
            auto& next = sync_scopes_.emplace_back();
            next.cmd_idx_begin = cmd_idx_;
            next.cmd_idx_end = cmd_idx_;
        }
    }

    void UniComputeCommandList::Close() {
        if (in_compute_pass_) LFATAL("Cannot close UniComputeCommandList: a ComputePass is still open");
        MergeScopeBarriers();
        FreezeCommandBuffer();
    }
}
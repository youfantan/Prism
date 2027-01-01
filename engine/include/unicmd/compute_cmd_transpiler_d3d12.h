#pragma once

#include <algorithm>
#include <vector>
#include "compute_cmd_list.h"
#include "unicmd_types_transpiler_d3d12.h"

namespace Prism {
    class UniComputeCommandTranspilerD3D12 : public UniCommandTranspilerD3D12<UniComputeCommandList> {
        uint64_t cmd_idx_ {};
        ID3D12DescriptorHeap* bound_srv_heap_ {};

        struct InjectedBarrier {
            uint64_t cmd_idx;
            D3D12_RESOURCE_BARRIER barrier;
        };

        std::vector<InjectedBarrier> injected_barriers_;

    public:
        UniComputeCommandTranspilerD3D12(UniComputeCommandList& list, FrameContext& ctx)
            : UniCommandTranspilerD3D12(list, ctx, "UniComputeCommandTranspilerD3D12") {}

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
                    case UniComputeCommandPrefix_BeginComputePass: {
                        (void)TryFetchCmd<UniComputeCommandBeginComputePass>(prefix);
                        break;
                    }
                    case UniComputeCommandPrefix_EndComputePass: {
                        (void)TryFetchCmd<UniComputeCommandEndComputePass>(prefix);
                        break;
                    }
                    case UniComputeCommandPrefix_SetPipelineState: {
                        const auto cmd = TryFetchCmd<UniComputeCommandSetPipelineState>(prefix);
                        list->SetPipelineState(cmd.storage.pso);
                        list->SetComputeRootSignature(cmd.storage.signature);
                        break;
                    }
                    case UniComputeCommandPrefix_BindPushConstants: {
                        const auto cmd = TryFetchCmd<UniComputeCommandBindPushConstants>(prefix);
                        if (cmd.num_32bit_values > 64) {
                            UNI_TRANSPILER_THROW("Cannot translate 'BindPushConstants': num_32bit_values {} exceeds limit 64", cmd.num_32bit_values);
                        }
                        uint32_t values[64];
                        TryFetchArray(values, cmd.num_32bit_values, prefix);
                        list->SetComputeRoot32BitConstants(cmd.index, cmd.num_32bit_values, values, cmd.dest_offset);
                        break;
                    }
                    case UniComputeCommandPrefix_BindBindlessHeap: {
                        const auto cmd = TryFetchCmd<UniComputeCommandBindBindlessHeap>(prefix);
                        if (cmd.heap == nullptr) UNI_TRANSPILER_THROW("Cannot translate 'BindBindlessHeap': BindlessHeap is nullptr");
                        if (ID3D12DescriptorHeap* raw_heap = *cmd.heap; raw_heap != bound_srv_heap_) {
                            list->SetDescriptorHeaps(1, &raw_heap);
                            bound_srv_heap_ = raw_heap;
                        }
                        break;
                    }
                    case UniComputeCommandPrefix_BindConstantBuffer: {
                        const auto cmd = TryFetchCmd<UniComputeCommandBindConstantBuffer>(prefix);
                        list->SetComputeRootConstantBufferView(cmd.index, ResolveResource(cmd.handle, "BindConstantBuffer")->GetGPUVirtualAddress() + cmd.offset);
                        break;
                    }
                    case UniComputeCommandPrefix_BindReadOnlySSBO: {
                        const auto cmd = TryFetchCmd<UniComputeCommandBindReadOnlySSBO>(prefix);
                        list->SetComputeRootShaderResourceView(cmd.index, ResolveResource(cmd.handle, "BindReadOnlySSBO")->GetGPUVirtualAddress() + cmd.offset);
                        break;
                    }
                    case UniComputeCommandPrefix_BindReadWriteSSBO: {
                        const auto cmd = TryFetchCmd<UniComputeCommandBindReadWriteSSBO>(prefix);
                        list->SetComputeRootUnorderedAccessView(cmd.index, ResolveResource(cmd.handle, "BindReadWriteSSBO")->GetGPUVirtualAddress() + cmd.offset);
                        break;
                    }
                    case UniComputeCommandPrefix_Dispatch: {
                        const auto cmd = TryFetchCmd<UniComputeCommandDispatch>(prefix);
                        list->Dispatch(cmd.group_count_x, cmd.group_count_y, cmd.group_count_z);
                        break;
                    }
                    case UniComputeCommandPrefix_CopyBuffer: {
                        const auto cmd = TryFetchCmd<UniComputeCommandCopyBuffer>(prefix);
                        auto* src_res = ResolveResource(cmd.region.src, "CopyBuffer");
                        auto* dst_res = ResolveResource(cmd.region.dst, "CopyBuffer");
                        TranslateCopyBufferD3D12(list, cmd.region, src_res, dst_res);
                        break;
                    }
                    case UniComputeCommandPrefix_CopyTexture: {
                        const auto cmd = TryFetchCmd<UniComputeCommandCopyTexture>(prefix);
                        auto* src_res = ResolveResource(cmd.region.src, "CopyTexture");
                        auto* dst_res = ResolveResource(cmd.region.dst, "CopyTexture");
                        TranslateCopyTextureD3D12(list, list_.rctx_.GetDevice(), cmd.region, src_res, dst_res);
                        break;
                    }
                    case UniComputeCommandPrefix_BuildBLAS: {
                        const auto cmd = TryFetchCmd<UniComputeCommandBuildBLAS>(prefix);
                        std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geo_descs(cmd.geometry_desc_count);
                        TryFetchArray(geo_descs.data(), cmd.geometry_desc_count, prefix);
                        auto* dest = ResolveResource(cmd.dest_blas, "BuildBLAS");
                        auto* scratch = ResolveResource(cmd.scratch, "BuildBLAS");
                        auto* src = cmd.source_blas ? ResolveResource(cmd.source_blas, "BuildBLAS") : nullptr;
                        TranslateBuildBLASD3D12(list, dest, scratch, src, cmd.flags, geo_descs.data(), cmd.geometry_desc_count);
                        break;
                    }
                    case UniComputeCommandPrefix_BuildTLAS: {
                        const auto cmd = TryFetchCmd<UniComputeCommandBuildTLAS>(prefix);
                        auto* dest = ResolveResource(cmd.dest_tlas, "BuildTLAS");
                        auto* scratch = ResolveResource(cmd.scratch, "BuildTLAS");
                        auto* src = cmd.source_tlas ? ResolveResource(cmd.source_tlas, "BuildTLAS") : nullptr;
                        auto* inst = cmd.instance_count > 0 ? ResolveResource(cmd.instance_descs, "BuildTLAS") : nullptr;
                        const uint64_t inst_off = cmd.instance_descs ? (GetResourceSubOffset(cmd.instance_descs) + cmd.instance_descs_offset) : 0;
                        TranslateBuildTLASD3D12(list, dest, scratch, src, inst, inst_off, cmd.instance_count, cmd.flags);
                        break;
                    }
                    default: {
                        UNI_TRANSPILER_THROW("Unknown UniComputeCommand prefix '0x{:04X}'", prefix);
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

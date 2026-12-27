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
        UniComputeCommandTranspilerD3D12(UniComputeCommandList& list, RenderContext& ctx)
            : UniCommandTranspilerD3D12(list, ctx, "UniComputeCommandTranspilerD3D12") {}

        template<typename Barrier>
        void InjectBarrier(uint64_t cmd_idx, const Barrier& barrier) {
            if (auto b = TranslateBarrierD3D12(barrier, list_.GetBufferIndex())) {
                injected_barriers_.push_back({ .cmd_idx = cmd_idx, .barrier = *b });
            }
        }

        void Translate(ID3D12GraphicsCommandList* list) {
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
                        const uint64_t copy_size = cmd.region.size ? cmd.region.size : (cmd.region.src->desc.Width - cmd.region.src_offset);
                        list->CopyBufferRegion(dst_res, cmd.region.dst_offset, src_res, cmd.region.src_offset, copy_size);
                        break;
                    }
                    case UniComputeCommandPrefix_CopyTexture: {
                        const auto cmd = TryFetchCmd<UniComputeCommandCopyTexture>(prefix);
                        const auto& r = cmd.region;
                        D3D12_TEXTURE_COPY_LOCATION src_loc {
                            .pResource = ResolveResource(r.src, "CopyTexture"),
                            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                            .SubresourceIndex = r.src_subresource
                        };
                        D3D12_TEXTURE_COPY_LOCATION dst_loc {
                            .pResource = ResolveResource(r.dst, "CopyTexture"),
                            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                            .SubresourceIndex = r.dst_subresource
                        };
                        D3D12_BOX src_box {
                            .left = r.src_x,
                            .top = r.src_y,
                            .front = r.src_z,
                            .right = r.src_x + r.width,
                            .bottom = r.src_y + r.height,
                            .back = r.src_z + (r.depth ? r.depth : 1)
                        };
                        list->CopyTextureRegion(&dst_loc, r.dst_x, r.dst_y, r.dst_z, &src_loc, r.width ? &src_box : nullptr);
                        break;
                    }
                    case UniComputeCommandPrefix_ResourceBarrier: {
                        const auto cmd = TryFetchCmd<UniComputeCommandResourceBarrier>(prefix);
                        if (cmd.barriers_count == 0) break;
                        std::vector<UniResourceTransitionBarrier> uni_barriers(cmd.barriers_count);
                        TryFetchArray(uni_barriers.data(), cmd.barriers_count, prefix);
                        std::vector<D3D12_RESOURCE_BARRIER> d3d_barriers;
                        d3d_barriers.reserve(cmd.barriers_count);
                        for (const auto& b : uni_barriers) {
                            if (auto tb = TranslateBarrierD3D12(b, list_.GetBufferIndex())) d3d_barriers.push_back(*tb);
                        }
                        if (!d3d_barriers.empty()) list->ResourceBarrier(static_cast<uint32_t>(d3d_barriers.size()), d3d_barriers.data());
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
            while (barrier_idx < insert_barriers.size()) {
                if (auto b = TranslateBarrierD3D12(insert_barriers[barrier_idx].barrier, list_.GetBufferIndex())) trailing_barriers.push_back(*b);
                ++barrier_idx;
            }
            if (!trailing_barriers.empty()) list->ResourceBarrier(static_cast<uint32_t>(trailing_barriers.size()), trailing_barriers.data());
        }
    };
}

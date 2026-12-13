#pragma once
#include <cstdint>
#include <d3d12.h>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

#include "../render/graphics_pipeline.h"
#include "../render/resource.h"

namespace Prism
{
    struct VirtualBarrier {
            VirtualResourceHandle resource;
            D3D12_RESOURCE_STATES before;
            D3D12_RESOURCE_STATES after;
            D3D12_RESOURCE_BARRIER_TYPE type;

            std::optional<D3D12_RESOURCE_BARRIER> ToRealBarrier(RenderContext& rc) const {
                if (resource == nullptr || resource->real_handle == nullptr) {
                    LFATAL("Compiled Virtual Barrier has invalid resource handle");
                    return std::nullopt;
                }
                auto real_handle = resource->real_handle;
                ID3D12Resource* d3d_resource = real_handle->GetLayers() > 1 ? (*real_handle)[rc.GetBufferIndex()] : (*real_handle)[0];

                if (type == D3D12_RESOURCE_BARRIER_TYPE_UAV) {
                    return D3D12_RESOURCE_BARRIER {
                        .Type = D3D12_RESOURCE_BARRIER_TYPE_UAV,
                        .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                        .UAV = {
                            .pResource = d3d_resource
                        }
                    };
                }

                if (type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) {
                    if (before == D3D12_RESOURCE_STATE_INVALID || after == D3D12_RESOURCE_STATE_INVALID) {
                        LFATAL("Unresolved Virtual Barrier state (before: {}, after: {}) for resource '{}'",
                            static_cast<uint32_t>(before),
                            static_cast<uint32_t>(after),
                            resource->alias);
                        return std::nullopt;
                    }
                    if (before == after) {
                        return std::nullopt;
                    }
                    return D3D12_RESOURCE_BARRIER {
                        .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                        .Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE,
                        .Transition = {
                            .pResource = d3d_resource,
                            .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            .StateBefore = before,
                            .StateAfter = after
                        }
                    };
                }
                LFATAL("Unsupported Virtual Barrier type {}", static_cast<uint32_t>(type));
                return std::nullopt;
            }
        };

    struct RenderPassInstance {
        std::vector<std::vector<VirtualBarrier>> barriers;
        std::function<void(const std::vector<std::vector<VirtualBarrier>>&, RenderContext&, ID3D12GraphicsCommandList*)> exec;
    };

    struct CopyPassInstance {
        std::vector<VirtualBarrier> barriers;
        std::function<void(ResourceAllocator&)> exec;
    };

    using PassInstance = std::variant<RenderPassInstance, CopyPassInstance>;

    template<typename... Pipelines>
    struct RenderPass {
        std::tuple<GraphicsDrawcall<Pipelines>...> drawcalls;

        template<typename... Drawcalls>
        RenderPass(std::vector<PassInstance>& closures, std::decay_t<Drawcalls>&&... drawcalls) : instances_(closures), drawcalls { std::move(drawcalls)... } {

        }

        RenderPass(const RenderPass&) = delete;
        RenderPass(RenderPass&& other) noexcept : instances_(other.instances_), drawcalls(std::move(other.drawcalls)) {

        }
        NO_COPY_MOVE_ASSIGNOP(RenderPass);

        void operator()(typename Pipelines::PipelineBindings... drawcall_bindings) {
            std::vector<std::vector<ResourceUsage>> per_pso_usages;
            per_pso_usages.reserve(sizeof...(Pipelines));
            auto collect_usages = [&]<typename Drawcall>(Drawcall& drawcall, typename Drawcall::PipelineBindings& bindings) {
                per_pso_usages.push_back(drawcall.pipeline.CollectResourcesUsages(bindings));
            };
            std::apply([&](auto&... drawcall) {
                (collect_usages(drawcall, drawcall_bindings), ...);
            }, drawcalls);

            instances_.emplace_back(RenderPass {
                Compile(per_pso_usages),
                [this, ...drawcall_bindings = std::move(drawcall_bindings)](const std::vector<std::vector<VirtualBarrier>>& vbarriers, uint64_t fence_value, RenderContext& rc, ID3D12GraphicsCommandList* cmd) mutable {
                    if (vbarriers.size() != sizeof...(Pipelines)) {
                        LFATAL("Virtual barrier count ({}) does not match PSO count ({}) in RenderPass", vbarriers.size(), sizeof...(Pipelines));
                    }
                    auto run = [&rc, cmd]<typename Drawcall>(const std::vector<VirtualBarrier>& pso_vbarriers, Drawcall& drawcall, typename Drawcall::PipelineBindings& bindings) {
                        std::vector<D3D12_RESOURCE_BARRIER> barriers;
                        barriers.reserve(pso_vbarriers.size());
                        for (const auto& vbarrier : pso_vbarriers) {
                            if (auto barrier = vbarrier.ToRealBarrier(rc)) {
                                barriers.push_back(*barrier);
                            }
                        }
                        if (!barriers.empty()) cmd->ResourceBarrier(static_cast<uint32_t>(barriers.size()), barriers.data());
                        drawcall.pipeline.PrefillCommands(cmd, bindings);
                        drawcall.exec(rc, cmd);
                    };
                    std::apply([&](auto&... drawcall) {
                        stl_container_apply vbarriers_apply(vbarriers);
                        (run(vbarriers_apply(), drawcall, drawcall_bindings), ...);
                    }, drawcalls);
                }
            });
        }
    private:
        std::vector<PassInstance>& instances_;
        struct ResourceStateRecord {
            D3D12_RESOURCE_STATES state;
            uint64_t pso_id;
        };

        constexpr static uint32_t ReadOnlyStateMask =
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_INDEX_BUFFER) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_READ) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

        constexpr static uint32_t WriteOnlyStateMask =
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_RENDER_TARGET) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_WRITE);

        constexpr static uint32_t BufferOnlyStateMask =
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_INDEX_BUFFER) |
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

        static bool IsReadOnlyStates(D3D12_RESOURCE_STATES s) {
            if (s == D3D12_RESOURCE_STATE_INVALID || s == D3D12_RESOURCE_STATE_COMMON) return false;
            const auto bits = static_cast<uint32_t>(s);
            return (bits & ~ReadOnlyStateMask) == 0;
        }

        static bool IsWriteOnlyStates(D3D12_RESOURCE_STATES s) {
            if (s == D3D12_RESOURCE_STATE_INVALID || s == D3D12_RESOURCE_STATE_COMMON) return false;
            const auto bits = static_cast<uint32_t>(s);
            return (bits & ~WriteOnlyStateMask) == 0 && (bits & (bits - 1)) == 0;
        }

        static bool IsUAVState(D3D12_RESOURCE_STATES s) {
            return s == D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        }

        static D3D12_RESOURCE_STATES MergeInnerPSOStates(D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES current) {
            const bool current_valid = IsReadOnlyStates(current) || IsWriteOnlyStates(current) || IsUAVState(current);
            if (!current_valid) {
                LFATAL("Invalid or unsupported resource state {} in single PSO", static_cast<uint32_t>(current));
                return D3D12_RESOURCE_STATE_INVALID;
            }
            if ((static_cast<uint32_t>(current) & static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_READ)) != 0 &&
                (static_cast<uint32_t>(current) & BufferOnlyStateMask) != 0) {
                LFATAL("Cannot mix buffer-only read states with DEPTH_READ in single PSO (current: {})",
                    static_cast<uint32_t>(current));
                return D3D12_RESOURCE_STATE_INVALID;
            }

            if (before == D3D12_RESOURCE_STATE_INVALID || before == D3D12_RESOURCE_STATE_COMMON) {
                return current;
            }

            const bool before_valid = IsReadOnlyStates(before) || IsWriteOnlyStates(before) || IsUAVState(before);
            if (!before_valid) {
                LFATAL("Invalid or unsupported prior resource state {} in single PSO", static_cast<uint32_t>(before));
                return D3D12_RESOURCE_STATE_INVALID;
            }

            if (IsReadOnlyStates(before) && IsReadOnlyStates(current)) {
                const auto merged = static_cast<uint32_t>(before) | static_cast<uint32_t>(current);
                if ((merged & static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_READ)) != 0 &&
                    (merged & BufferOnlyStateMask) != 0) {
                    LFATAL("Cannot mix buffer-only read states with DEPTH_READ on the same resource in single PSO (before: {}, current: {})",
                        static_cast<uint32_t>(before), static_cast<uint32_t>(current));
                    return D3D12_RESOURCE_STATE_INVALID;
                }
                return static_cast<D3D12_RESOURCE_STATES>(merged);
            }

            if (IsUAVState(before) && IsUAVState(current)) {
                return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            }

            if (IsUAVState(before) || IsUAVState(current)) {
                LFATAL("Resource state conflict in single PSO: UNORDERED_ACCESS cannot be combined with other state (before: {}, current: {})",
                    static_cast<uint32_t>(before), static_cast<uint32_t>(current));
                return D3D12_RESOURCE_STATE_INVALID;
            }

            if (IsWriteOnlyStates(before) && IsWriteOnlyStates(current)) {
                LFATAL("Write-Write resource state conflict in single PSO (before: {}, current: {})",
                    static_cast<uint32_t>(before), static_cast<uint32_t>(current));
                return D3D12_RESOURCE_STATE_INVALID;
            }

            LFATAL("Read-Write resource state conflict in single PSO (before: {}, current: {})",
                static_cast<uint32_t>(before), static_cast<uint32_t>(current));
            return D3D12_RESOURCE_STATE_INVALID;
        }

        static std::vector<ResourceStateRecord> MergeOuterPSOStates(const std::vector<ResourceStateRecord>& track) {
            std::vector<ResourceStateRecord> merged;
            merged.reserve(track.size());

            bool used_as_rt = false;
            bool used_as_ds = false;
            bool used_as_uav = false;
            bool used_as_buf_only = false;

            for (const auto& record : track) {
                if (!IsReadOnlyStates(record.state) && !IsWriteOnlyStates(record.state) && !IsUAVState(record.state)) {
                    LFATAL("Invalid or unsupported resource state {} at PSO {} in RenderPass",
                        static_cast<uint32_t>(record.state), record.pso_id);
                }

                const auto bits = static_cast<uint32_t>(record.state);
                if (record.state == D3D12_RESOURCE_STATE_RENDER_TARGET) used_as_rt = true;
                if (record.state == D3D12_RESOURCE_STATE_DEPTH_WRITE ||
                    (bits & static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_READ)) != 0) {
                    used_as_ds = true;
                }
                if (IsUAVState(record.state)) used_as_uav = true;
                if ((bits & BufferOnlyStateMask) != 0) used_as_buf_only = true;

                if (used_as_rt && used_as_ds) {
                    LFATAL("Resource cannot be used as both RenderTarget and DepthStencil across PSOs in a RenderPass");
                }
                if (used_as_ds && used_as_uav) {
                    LFATAL("Resource cannot be used as both DepthStencil and UnorderedAccess across PSOs in a RenderPass");
                }
                if (used_as_buf_only && (used_as_rt || used_as_ds)) {
                    LFATAL("Resource cannot mix buffer-only states with RenderTarget/DepthStencil across PSOs in a RenderPass");
                }

                if (merged.empty()) {
                    merged.push_back(record);
                    continue;
                }

                auto& last = merged.back();
                if (IsReadOnlyStates(last.state) && IsReadOnlyStates(record.state)) {
                    last.state = static_cast<D3D12_RESOURCE_STATES>(
                        static_cast<uint32_t>(last.state) | bits
                    );
                    continue;
                }

                if (IsWriteOnlyStates(last.state) && last.state == record.state) {
                    continue;
                }
                merged.push_back(record);
            }

            return merged;
        }

        std::vector<std::vector<VirtualBarrier>> Compile(std::vector<std::vector<ResourceUsage>>& per_pso_usages) {
            std::map<VirtualResourceHandle, std::vector<ResourceStateRecord>> tracks;
            for (uint64_t i = 0; i < per_pso_usages.size(); ++i) {
                std::map<VirtualResourceHandle, D3D12_RESOURCE_STATES> inner_pso_states;
                for (auto& j : per_pso_usages[i]) {
                    auto res = j.handle;
                    if (res == nullptr) {
                        LFATAL("Resource usage handle is null at PSO {}", i);
                    }
                    auto& state = j.state;
                    auto& current = inner_pso_states[res];
                    current = MergeInnerPSOStates(current, state);
                }
                for (const auto& pair : inner_pso_states) {
                    tracks[pair.first].emplace_back(pair.second, i);
                }
            }
            std::vector<std::vector<VirtualBarrier>> result;
            result.assign(per_pso_usages.size(), {});
            for (auto& track : tracks) {
                auto& states = track.second;
                auto merged = MergeOuterPSOStates(states);
                track.second = std::move(merged);
            }
            for (auto& track : tracks) {
                if (track.second.empty()) {
                    continue;
                }
                auto res = track.first;
                auto last_record = track.second[0];
                result[last_record.pso_id].emplace_back(
                    res,
                    D3D12_RESOURCE_STATE_INVALID,
                    last_record.state,
                    D3D12_RESOURCE_BARRIER_TYPE_TRANSITION
                );
                for (uint64_t i = 1; i < track.second.size(); ++i) {
                    const auto& curr = track.second[i];
                    const auto barrier_type =
                        (IsUAVState(last_record.state) && IsUAVState(curr.state))
                            ? D3D12_RESOURCE_BARRIER_TYPE_UAV
                            : D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                    result[curr.pso_id].emplace_back(
                        res, last_record.state, curr.state, barrier_type
                    );
                    last_record = curr;
                }
            }
            return result;
        }
    };

    template<typename ResMgr>
    struct CopyPass {
        uint64_t CopyMaskAll(VirtualResourceHandle r) const {
            return r->real_handle->GetLayers() == 1 ? 1 : (1 << (rctx_.GetBufferCount() + 1)) - 1;
        }

        template<uint64_t X>
        uint64_t CopyMaskX() const {
            return 1 << X;
        }

        uint64_t CopyMaskCurrent(VirtualResourceHandle r) const {
            return r->real_handle->GetLayers() == 1 ? 1 : 1 << rctx_.GetBufferIndex();
        }

        template<CopyType Type>
        void operator()(VirtualResourceHandle src, VirtualResourceHandle dst, bool copy_all) {
            if constexpr (Type == CopyType::UPLOAD) {
                if (src->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
                    mgr_.CopyBuffer(src->real_handle, dst->real_handle, copy_all ? CopyMaskAll(dst) : CopyMaskCurrent(dst));
                } else if (src->desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                    mgr_.CopyTexture(src->real_handle, dst->real_handle, copy_all ? CopyMaskAll(dst) : CopyMaskCurrent(dst));
                }
            }
        }
    private:
        ResMgr& mgr_;
        RenderContext& rctx_;
        std::vector<PassInstance>& instances_;
    };

    template<ResourceManager ResMgr>
    class RenderGraph {
        RenderContext& render_ctx_;
        GraphicsPipelineManager& graphics_pipeline_mgr_;

        std::deque<VirtualResource> persist_resources_map_;
        std::deque<VirtualResource> transient_resources_map_;
        std::vector<PassInstance> pass_instances_;
    public:
        RenderGraph(RenderContext& rc, GraphicsPipelineManager& gpm)
        : render_ctx_(rc), graphics_pipeline_mgr_(gpm) {

        }

        template<typename... Drawcalls>
        requires (is_specialization_of_v<Drawcalls, GraphicsPipeline> && ...)
        RenderPass<typename Drawcalls::PipelineType...> BeginPass(const std::decay_t<Drawcalls>&... drawcalls) const {
            return { render_pass_closures_, drawcalls... };
        }

        VirtualResourceHandle AllocatePersistResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc, ResourceMemoryType mem_type, uint64_t layers) {
            VirtualResource vr { alias };
            auto found = std::find(transient_resources_map_.begin(), transient_resources_map_.end(), vr);
            if (found != transient_resources_map_.end()) {
                return &*found;
            }
            persist_resources_map_.emplace_back(alias, desc, ResourceLifetimeType::PERSIST, mem_type, layers);
            return &persist_resources_map_.back();
        }

        VirtualResourceHandle AllocateTransientResource(const D3D12_RESOURCE_DESC& desc, ResourceMemoryType mem_type) {
            transient_resources_map_.emplace_back(std::format("[TRANSIENT_RESOURCE] #{}", transient_resources_map_.size()), desc, ResourceLifetimeType::TRANSIENT, mem_type, 1);
            return &transient_resources_map_.back();
        }

        void Build() {

        }
    };
}

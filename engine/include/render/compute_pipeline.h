#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <vector>

#include "pipeline.h"

namespace Prism {
    template<typename... ResourceBindings, typename... StaticSamplerBindings>
    struct ComputePipelineBindings<
        PipelineResourceDependencies<ResourceBindings...>,
        PipelineStaticSamplerDependencies<StaticSamplerBindings...>
    > {
        static_assert(((ResourceBindings::Visibility == D3D12_SHADER_VISIBILITY_ALL) && ...),
            "Compute pipeline resource bindings must use D3D12_SHADER_VISIBILITY_ALL");
        static_assert(((StaticSamplerBindings::Visibility == D3D12_SHADER_VISIBILITY_ALL) && ...),
            "Compute pipeline static sampler bindings must use D3D12_SHADER_VISIBILITY_ALL");

        using ResourceDependencies = PipelineResourceDependencies<ResourceBindings...>;
        using StaticSamplerDependencies = PipelineStaticSamplerDependencies<StaticSamplerBindings...>;

        static std::vector<D3D12_ROOT_PARAMETER> BindRootParams() {
            return ResourceDependencies::BindRootParams();
        }

        static constexpr D3D12_ROOT_SIGNATURE_FLAGS CollectRootSignatureFlags() {
            return ResourceDependencies::CollectRootSignatureFlags();
        }

        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return StaticSamplerDependencies::BindStaticSamplers();
        }

        ResourceDependencies resource_dependencies;

        const ResourceDependencies& GetResourceDependencies() const & {
            return resource_dependencies;
        }

        explicit ComputePipelineBindings(ResourceDependencies&& resource_dependencies)
            : resource_dependencies(std::move(resource_dependencies)) {}
        ComputePipelineBindings(const ComputePipelineBindings&) = delete;
        ComputePipelineBindings(ComputePipelineBindings&& other) noexcept
            : resource_dependencies(std::move(other.resource_dependencies)) {}
        NO_COPY_MOVE_ASSIGNOP(ComputePipelineBindings);

        void PrefillPrePipelineBindingCommands(UniComputeCommandList& cmdlist) const {
            ResourceDependencies::BindComputePrePipelineCommands(cmdlist, resource_dependencies);
        }

        void PrefillComputeResourceBindingCommands(UniComputeCommandList& cmdlist) const {
            ResourceDependencies::BindComputePipelineCommands(cmdlist, resource_dependencies);
        }
    };

    struct ComputePSO : ComputePipelineStorage {
        friend ComputePipelineManager;

        template<typename Bindings>
        void Build(DXDevice& device, const std::function<void(D3D12_COMPUTE_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            bindings_type = typeid(Bindings);
            std::vector<D3D12_ROOT_PARAMETER> root_params = Bindings::BindRootParams();
            std::vector<D3D12_STATIC_SAMPLER_DESC> static_samplers = Bindings::BindStaticSamplers();
            D3D12_ROOT_SIGNATURE_DESC rs_desc {
                .NumParameters = static_cast<uint32_t>(root_params.size()),
                .pParameters = root_params.empty() ? nullptr : root_params.data(),
                .NumStaticSamplers = static_cast<uint32_t>(static_samplers.size()),
                .pStaticSamplers = static_samplers.empty() ? nullptr : static_samplers.data(),
                .Flags = Bindings::CollectRootSignatureFlags()
            };
            ComPtr<ID3DBlob> rs_blob;
            ComPtr<ID3DBlob> err_blob;
            HRESULT r = D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &rs_blob, &err_blob);
            if (!SUCCEEDED(r)) {
                LFATAL("cannot serialize compute root signature, error message '{}'",
                    err_blob ? static_cast<const char*>(err_blob->GetBufferPointer()) : "unknown");
            }
            DXASSERT(device->CreateRootSignature(0, rs_blob->GetBufferPointer(), rs_blob->GetBufferSize(), IID_PPV_ARGS(&signature)));

            D3D12_COMPUTE_PIPELINE_STATE_DESC desc {};
            desc_mod_fn(desc);
            desc.pRootSignature = signature;
            DXASSERT(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso)));
            prefill = [this](UniComputeCommandList& cmdlist, const void* pbound) {
                const Bindings& bound = *static_cast<const Bindings*>(pbound);
                bound.PrefillPrePipelineBindingCommands(cmdlist);
                cmdlist.SetPipelineState({ .pso = pso, .signature = signature });
                bound.PrefillComputeResourceBindingCommands(cmdlist);
            };
        }

        ID3D12PipelineState* operator->() const {
            return pso;
        }

        operator ID3D12PipelineState*() const {
            return pso;
        }

        template<typename Bindings>
        void PrefillCommands(UniComputeCommandList& cmdlist, const Bindings& bindings) const {
            if (bindings_type != typeid(std::remove_cv_t<std::decay_t<Bindings>>)) {
                LFATAL("Cannot execute ComputePSO::PrefillCommands because Binding type not matched");
            }
            prefill(cmdlist, static_cast<const void*>(&bindings));
        }

        NO_COPY_MOVE(ComputePSO);

        ~ComputePSO() {
            if (pso) pso->Release();
            if (signature) signature->Release();
        }
    private:
        std::function<void(UniComputeCommandList&, const void*)> prefill;
        std::type_index bindings_type = typeid(void);

        ComputePSO() : ComputePipelineStorage {} {}
    };

    class ComputePipelineManager {
        DXDevice& device_;
        std::map<std::string, std::unique_ptr<ComputePSO>> pipeline_handles_;
    public:
        explicit ComputePipelineManager(DXDevice& device) : device_(device) {}

        template<typename Bindings>
        ComputePSOHandle CreatePipeline(const std::string& name, const std::function<void(D3D12_COMPUTE_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            std::unique_ptr<ComputePSO> h(new ComputePSO());
            h->Build<Bindings>(device_, desc_mod_fn);
            auto* raw = h.get();
            pipeline_handles_.insert_or_assign(name, std::move(h));
            return raw;
        }

        ComputePSOHandle GetPipeline(const std::string& name) const {
            auto it = pipeline_handles_.find(name);
            if (it == pipeline_handles_.end()) {
                LFATAL("cannot find compute pipeline '{}'", name);
            }
            return it->second.get();
        }
    };
}

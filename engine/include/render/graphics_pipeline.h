#pragma once
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <vector>

#include "pipeline.h"

namespace Prism
{


    template<fixed_string_view Semantic, DXGI_FORMAT Format, uint32_t SemanticIndex, uint32_t Offset>
    struct IAElement {
        constexpr static fixed_string_view Name = Semantic;
        constexpr static DXGI_FORMAT ElementFormat = Format;
        constexpr static uint32_t Index = SemanticIndex;
        constexpr static uint32_t ByteOffset = Offset;

        constexpr static D3D12_INPUT_ELEMENT_DESC MakeDesc(uint32_t slot, D3D12_INPUT_CLASSIFICATION slot_class, uint32_t step_rate) {
            return {
                .SemanticName = Name.c_str(),
                .SemanticIndex = SemanticIndex,
                .Format = Format,
                .InputSlot = slot,
                .AlignedByteOffset = Offset,
                .InputSlotClass = slot_class,
                .InstanceDataStepRate = step_rate
            };
        }
    };

    template<uint32_t Slot, D3D12_INPUT_CLASSIFICATION SlotClass, uint32_t StepRate, typename... Elements>
    requires (sizeof...(Elements) >= 1)
    struct VertexSlotBinding {
        constexpr static UINT InputSlot = Slot;
        constexpr static D3D12_INPUT_CLASSIFICATION Classification = SlotClass;
        constexpr static UINT InstanceStepRate = StepRate;

        static void BindInputElements(std::vector<D3D12_INPUT_ELEMENT_DESC>& out) {
            (out.push_back(Elements::MakeDesc(Slot, SlotClass, StepRate)), ...);
        }

        struct RuntimeBinding {
            UniVertexBufferBinding vb;
        } binding;

        VertexSlotBinding(VirtualResourceHandle handle, uint32_t stride, uint64_t offset = 0, uint32_t size = 0, UniResourceStates required_states = UniResourceStates::VERTEX_BUFFER)
            : binding { UniVertexBufferBinding {
                .handle = handle,
                .offset = offset,
                .size = size,
                .stride = stride,
                .states = required_states
            } } {}
        VertexSlotBinding(const VertexSlotBinding&) = delete;
        VertexSlotBinding(VertexSlotBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.vb.handle = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(VertexSlotBinding);

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, const VertexSlotBinding& real) {
            cmdlist.BindVertexBuffers(Slot, { real.binding.vb });
        }
    };

    template<DXGI_FORMAT Format>
    struct IndexBufferBinding {
        constexpr static DXGI_FORMAT IndexFormat = Format;

        static void BindInputElements(std::vector<D3D12_INPUT_ELEMENT_DESC>&) {}

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
            uint64_t offset;
            uint32_t size;
            UniResourceStates required_states;
        } binding;

        IndexBufferBinding(VirtualResourceHandle handle, uint64_t offset = 0, uint32_t size = 0, UniResourceStates required_states = UniResourceStates::INDEX_BUFFER)
            : binding { handle, offset, size, required_states } {}
        IndexBufferBinding(const IndexBufferBinding&) = delete;
        IndexBufferBinding(IndexBufferBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.res_handle = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(IndexBufferBinding);

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, const IndexBufferBinding& real) {
            constexpr auto fmt = (Format == DXGI_FORMAT_R16_UINT) ? UniIndexFormat::UINT16 : UniIndexFormat::UINT32;
            cmdlist.BindIndexBuffer(real.binding.res_handle, fmt, real.binding.offset, real.binding.size, real.binding.required_states);
        }
    };

    template<typename... IABindings>
    struct GraphicsPipelineIADependencies {
        std::tuple<IABindings...> storage;

        GraphicsPipelineIADependencies(IABindings&&... bindings) : storage { std::move(bindings)... } {}
        GraphicsPipelineIADependencies(const GraphicsPipelineIADependencies&) = delete;
        GraphicsPipelineIADependencies(GraphicsPipelineIADependencies&& other) noexcept : storage(std::move(other.storage)) {}
        NO_COPY_MOVE_ASSIGNOP(GraphicsPipelineIADependencies);

        static std::vector<D3D12_INPUT_ELEMENT_DESC> BindInputElements() {
            std::vector<D3D12_INPUT_ELEMENT_DESC> result;
            (IABindings::BindInputElements(result), ...);
            return result;
        }

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, const GraphicsPipelineIADependencies& real) {
            auto bind = [&cmdlist]<typename Binding>(const Binding& binding) {
                Binding::BindGraphicsCommands(cmdlist, binding);
            };
            std::apply([&](const auto&... values) {
                (bind(values), ...);
            }, real.storage);
        }
    };

    template<RenderTargetElement... RTElements>
    requires (sizeof...(RTElements) <= D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT)
    struct RenderTargetBinding {
        struct RuntimeBinding {
            RTVHeap* heap;
            std::array<RTVHeap::Handle, sizeof...(RTElements)> ref_handles;
            UniLoadOp load_op { UniLoadOp::LOAD };
            UniStoreOp store_op { UniStoreOp::STORE };
            std::array<float, 4> clear_color { 0.0f, 0.0f, 0.0f, 1.0f };
        } binding;

        template<typename... Args>
        requires (!(sizeof...(Args) == 1 && (std::is_same_v<std::remove_cvref_t<Args>, RenderTargetBinding> || ...)))
        RenderTargetBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {}
        RenderTargetBinding(const RenderTargetBinding&) = delete;
        RenderTargetBinding(RenderTargetBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.heap = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(RenderTargetBinding);

        static constexpr std::array<DXGI_FORMAT, sizeof...(RTElements)> CollectRTFormats() {
            return { RTElements.Format... };
        }

        static std::vector<UniColorAttachment> CollectColorAttachments(const RenderTargetBinding& real) {
            std::vector<UniColorAttachment> attachments;
            attachments.reserve(sizeof...(RTElements));
            for (auto h : real.binding.ref_handles) {
                attachments.push_back({
                    .heap = real.binding.heap,
                    .handle = h,
                    .load_op = real.binding.load_op,
                    .store_op = real.binding.store_op,
                    .clear_color = { real.binding.clear_color[0], real.binding.clear_color[1], real.binding.clear_color[2], real.binding.clear_color[3] }
                });
            }
            return attachments;
        }
    };

    template<DXGI_FORMAT DSFormat>
    struct DepthStencilBinding {
        struct RuntimeBinding {
            DSVHeap* heap;
            DSVHeap::Handle ref_handle;
            UniLoadOp depth_load_op { UniLoadOp::LOAD };
            UniStoreOp depth_store_op { UniStoreOp::STORE };
            UniLoadOp stencil_load_op { UniLoadOp::DONT_CARE };
            UniStoreOp stencil_store_op { UniStoreOp::DONT_CARE };
            float clear_depth { 1.0f };
            uint8_t clear_stencil { 0 };
            UniResourceStates required_states { UniResourceStates::DEPTH_WRITE };
        } binding;

        template<typename... Args>
        requires (!(sizeof...(Args) == 1 && (std::is_same_v<std::remove_cvref_t<Args>, DepthStencilBinding> || ...)))
        DepthStencilBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {}
        DepthStencilBinding(const DepthStencilBinding&) = delete;
        DepthStencilBinding(DepthStencilBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.heap = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(DepthStencilBinding);

        static constexpr DXGI_FORMAT CollectDSVFormat() {
            return DSFormat;
        }

        static UniDepthStencilAttachment MakeDepthAttachment(const DepthStencilBinding& real) {
            return {
                .heap = real.binding.heap,
                .handle = real.binding.ref_handle,
                .depth_load_op = real.binding.depth_load_op,
                .depth_store_op = real.binding.depth_store_op,
                .stencil_load_op = real.binding.stencil_load_op,
                .stencil_store_op = real.binding.stencil_store_op,
                .clear_depth = real.binding.clear_depth,
                .clear_stencil = real.binding.clear_stencil,
                .states = real.binding.required_states
            };
        }
    };

    template<typename DepthStencilBinding, typename RenderTargetBinding>
    struct GraphicsPipelineTargetDependencies {

    };

    template<DXGI_FORMAT DSFormat, RenderTargetElement... RTElements>
    struct GraphicsPipelineTargetDependencies
    <
        DepthStencilBinding<DSFormat>,
        RenderTargetBinding<RTElements...>
    > {
        DepthStencilBinding<DSFormat> ds_binding;
        RenderTargetBinding<RTElements...> rt_binding;

        GraphicsPipelineTargetDependencies(DepthStencilBinding<DSFormat>&& ds_binding, RenderTargetBinding<RTElements...>&& rt_binding) : ds_binding(std::move(ds_binding)), rt_binding(std::move(rt_binding)) {}
        GraphicsPipelineTargetDependencies(const GraphicsPipelineTargetDependencies&) = delete;
        GraphicsPipelineTargetDependencies(GraphicsPipelineTargetDependencies&& other) noexcept : ds_binding(std::move(other.ds_binding)), rt_binding(std::move(other.rt_binding)) {}
        NO_COPY_MOVE_ASSIGNOP(GraphicsPipelineTargetDependencies);

        static constexpr std::array<DXGI_FORMAT, sizeof...(RTElements)> CollectRTFormats() {
            return RenderTargetBinding<RTElements...>::CollectRTFormats();
        }

        static constexpr DXGI_FORMAT CollectDSFormat() {
            return DepthStencilBinding<DSFormat>::CollectDSVFormat();
        }

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, const GraphicsPipelineTargetDependencies& real) {
            auto colors = RenderTargetBinding<RTElements...>::CollectColorAttachments(real.rt_binding);
            if constexpr (DSFormat != DXGI_FORMAT_UNKNOWN) {
                auto ds = DepthStencilBinding<DSFormat>::MakeDepthAttachment(real.ds_binding);
                cmdlist.BeginRenderPass(colors, &ds);
            } else {
                cmdlist.BeginRenderPass(colors, nullptr);
            }
        }
    };

    template<typename DepthStencilBinding, typename RenderTargetBinding, typename... IABindings, typename... ResourceBindings, typename... StaticSamplerBindings>
    struct GraphicsPipelineBindings<
        GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>,
        GraphicsPipelineIADependencies<IABindings...>,
        PipelineResourceDependencies<ResourceBindings...>,
        PipelineStaticSamplerDependencies<StaticSamplerBindings...>
    > {
        using TargetDependencies = GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>;
        using IADependencies = GraphicsPipelineIADependencies<IABindings...>;
        using ResourceDependencies = PipelineResourceDependencies<ResourceBindings...>;
        using StaticSamplerDependencies = PipelineStaticSamplerDependencies<StaticSamplerBindings...>;

        static std::vector<D3D12_INPUT_ELEMENT_DESC> BindInputElements() {
            return GraphicsPipelineIADependencies<IABindings...>::BindInputElements();
        }

        static std::vector<D3D12_ROOT_PARAMETER> BindRootParams() {
            return PipelineResourceDependencies<ResourceBindings...>::BindRootParams();
        }

        static constexpr D3D12_ROOT_SIGNATURE_FLAGS CollectRootSignatureFlags() {
            return PipelineResourceDependencies<ResourceBindings...>::CollectRootSignatureFlags();
        }

        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return PipelineStaticSamplerDependencies<StaticSamplerBindings...>::BindStaticSamplers();
        }

        static auto CollectRTFormats() {
            return GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>::CollectRTFormats();
        }

        static auto CollectDSFormat() {
            return GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>::CollectDSFormat();
        }

        GraphicsPipelineIADependencies<IABindings...> ia_dependencies;
        PipelineResourceDependencies<ResourceBindings...> resource_dependencies;

        const GraphicsPipelineIADependencies<IABindings...>& GetIADependencies() const & {
            return ia_dependencies;
        }

        const PipelineResourceDependencies<ResourceBindings...>& GetResourceDependencies() const & {
            return resource_dependencies;
        }

        GraphicsPipelineBindings(
            GraphicsPipelineIADependencies<IABindings...>&& ia_dependencies,
            PipelineResourceDependencies<ResourceBindings...>&& resource_dependencies
        ) : ia_dependencies(std::move(ia_dependencies)), resource_dependencies(std::move(resource_dependencies)) {}
        GraphicsPipelineBindings(const GraphicsPipelineBindings&) = delete;
        GraphicsPipelineBindings(GraphicsPipelineBindings&& other) noexcept : ia_dependencies(std::move(other.ia_dependencies)), resource_dependencies(std::move(other.resource_dependencies)) {}
        NO_COPY_MOVE_ASSIGNOP(GraphicsPipelineBindings);

        void PrefillPrePipelineBindingCommands(UniGraphicsCommandList& cmdlist) const {
            PipelineResourceDependencies<ResourceBindings...>::BindGraphicsPrePipelineCommands(cmdlist, resource_dependencies);
        }

        void PrefillGraphicsResourceBindingCommands(UniGraphicsCommandList& cmdlist) const {
            PipelineResourceDependencies<ResourceBindings...>::BindGraphicsPipelineCommands(cmdlist, resource_dependencies);
        }

        void PrefillGraphicsIABindingCommands(UniGraphicsCommandList& cmdlist) const {
            GraphicsPipelineIADependencies<IABindings...>::BindGraphicsCommands(cmdlist, ia_dependencies);
        }

    };

    struct GraphicsPSO : GraphicsPipelineStorage {
        friend GraphicsPipelineManager;

        template<typename Bindings>
        void Build(DXDevice& device, const std::function<void(D3D12_GRAPHICS_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            bindings_type = typeid(Bindings);
            std::vector<D3D12_INPUT_ELEMENT_DESC> input_elements = Bindings::BindInputElements();
            std::vector<D3D12_ROOT_PARAMETER> root_params = Bindings::BindRootParams();
            std::vector<D3D12_STATIC_SAMPLER_DESC> static_samplers = Bindings::BindStaticSamplers();
            const D3D12_ROOT_SIGNATURE_FLAGS rs_flags = Bindings::CollectRootSignatureFlags() |
                (input_elements.empty() ? D3D12_ROOT_SIGNATURE_FLAG_NONE : D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);
            D3D12_ROOT_SIGNATURE_DESC rs_desc {
                .NumParameters = static_cast<uint32_t>(root_params.size()),
                .pParameters = root_params.empty() ? nullptr : root_params.data(),
                .NumStaticSamplers = static_cast<uint32_t>(static_samplers.size()),
                .pStaticSamplers = static_samplers.empty() ? nullptr : static_samplers.data(),
                .Flags = rs_flags
            };
            ComPtr<ID3DBlob> rs_blob;
            ComPtr<ID3DBlob> err_blob;
            HRESULT r = D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &rs_blob, &err_blob);
            if (!SUCCEEDED(r)) {
                LFATAL("cannot serialize root signature, error message '{}'",
                    err_blob ? static_cast<const char*>(err_blob->GetBufferPointer()) : "unknown");
            }
            DXASSERT(device->CreateRootSignature(0, rs_blob->GetBufferPointer(), rs_blob->GetBufferSize(), IID_PPV_ARGS(&signature)));

            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc {};
            desc_mod_fn(desc);
            auto rtv_formats = Bindings::CollectRTFormats();
            desc.NumRenderTargets = static_cast<UINT>(rtv_formats.size());
            for (size_t i = 0; i < rtv_formats.size(); ++i) {
                desc.RTVFormats[i] = rtv_formats[i];
            }
            desc.DSVFormat = Bindings::CollectDSFormat();
            desc.pRootSignature = signature;
            desc.InputLayout = {
                .pInputElementDescs = input_elements.empty() ? nullptr : input_elements.data(),
                .NumElements = static_cast<uint32_t>(input_elements.size())
            };
            DXASSERT(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)));
            prefill = [this](UniGraphicsCommandList& cmdlist, const void* pbound) {
                const Bindings& bound = *static_cast<const Bindings*>(pbound);
                bound.PrefillPrePipelineBindingCommands(cmdlist);
                cmdlist.SetPipelineState({ .pso = pso, .signature = signature });
                bound.PrefillGraphicsIABindingCommands(cmdlist);
                bound.PrefillGraphicsResourceBindingCommands(cmdlist);
            };
        }

        ID3D12PipelineState* operator->() const {
            return pso;
        }

        operator ID3D12PipelineState*() const {
            return pso;
        }

        template<typename Bindings>
        void PrefillCommands(UniGraphicsCommandList& cmdlist, const Bindings& bindings) const {
            if (bindings_type != typeid(std::remove_cv_t<std::decay_t<Bindings>>)) {
                LFATAL("Cannot execute GraphicsPSO::PrefillCommands because Binding type not matched");
            }
            prefill(cmdlist, static_cast<const void*>(&bindings));
        }

        NO_COPY_MOVE(GraphicsPSO);

        ~GraphicsPSO() {
            if (pso) pso->Release();
            if (signature) signature->Release();
        }
    private:
        std::function<void(UniGraphicsCommandList&, const void*)> prefill;
        std::type_index bindings_type = typeid(void);

        GraphicsPSO() : GraphicsPipelineStorage {} {}
    };

    class GraphicsPipelineManager {
        DXDevice& device_;
        std::map<std::string, std::unique_ptr<GraphicsPSO>> pipeline_handles_;
    public:
        GraphicsPipelineManager(DXDevice& device) : device_(device) {}

        template<typename Bindings>
        GraphicsPSOHandle CreatePipeline(const std::string& name, const std::function<void(D3D12_GRAPHICS_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            std::unique_ptr<GraphicsPSO> h(new GraphicsPSO());
            h->Build<Bindings>(device_, desc_mod_fn);
            auto* raw = h.get();
            pipeline_handles_.insert_or_assign(name, std::move(h));
            return raw;
        }

        GraphicsPSOHandle GetPipeline(const std::string& name) const {
            auto it = pipeline_handles_.find(name);
            if (it == pipeline_handles_.end()) {
                LFATAL("cannot find graphics pipeline '{}'", name);
            }
            return it->second.get();
        }
    };
}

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

#include "resource.h"
#include "../base.h"
#include "../types.h"
#include "../unicmd/graphics_cmd_list.h"

namespace Prism
{
    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ConstantBufferBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static bool OccupiesRootParam = true;
        constexpr static bool BindBeforeRootSignature = false;
        constexpr static D3D12_ROOT_SIGNATURE_FLAGS RootSignatureFlags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
        constexpr static UniResourceStates DefaultStates() {
            return UniResourceStates::CONSTANT_BUFFER;
        }

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
            uint64_t offset { 0 };
            UniResourceStates required_states { UniResourceStates::UNDEFINED };
        } binding;

        ConstantBufferBinding(VirtualResourceHandle handle, uint64_t offset = 0, UniResourceStates required_states = UniResourceStates::UNDEFINED)
            : binding { handle, offset, required_states } {}
        ConstantBufferBinding(const ConstantBufferBinding&) = delete;
        ConstantBufferBinding(ConstantBufferBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.res_handle = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(ConstantBufferBinding);

        static void BindRootParams(std::vector<D3D12_ROOT_PARAMETER>& rp) {
            rp.push_back({
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV,
                .Descriptor = {
                    .ShaderRegister = BaseShaderReg,
                    .RegisterSpace = ShaderRegSpace
                },
                .ShaderVisibility = ShaderVisibility
            });
        }

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, uint32_t rpi, const ConstantBufferBinding& real) {
            cmdlist.BindConstantBuffer(rpi, real.binding.res_handle, real.binding.offset,
                real.binding.required_states == UniResourceStates::UNDEFINED ? DefaultStates() : real.binding.required_states);
        }
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadOnlySSBOBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static bool OccupiesRootParam = true;
        constexpr static bool BindBeforeRootSignature = false;
        constexpr static D3D12_ROOT_SIGNATURE_FLAGS RootSignatureFlags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
        constexpr static UniResourceStates DefaultStates() {
            if constexpr (Visibility == D3D12_SHADER_VISIBILITY_PIXEL) {
                return UniResourceStates::PIXEL_SHADER_RESOURCES;
            } else if constexpr (Visibility == D3D12_SHADER_VISIBILITY_ALL) {
                return UniResourceStates::PIXEL_SHADER_RESOURCES | UniResourceStates::NON_PIXEL_SHADER_RESOURCES;
            } else {
                return UniResourceStates::NON_PIXEL_SHADER_RESOURCES;
            }
        }

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
            UniResourceStates required_states;
        } binding;

        ReadOnlySSBOBinding(VirtualResourceHandle handle, UniResourceStates required_states = UniResourceStates::UNDEFINED) : binding { handle, required_states } {}
        ReadOnlySSBOBinding(const ReadOnlySSBOBinding&) = delete;
        ReadOnlySSBOBinding(ReadOnlySSBOBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.res_handle = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(ReadOnlySSBOBinding);

        static void BindRootParams(std::vector<D3D12_ROOT_PARAMETER>& rp) {
            rp.push_back({
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV,
                .Descriptor = {
                    .ShaderRegister = BaseShaderReg,
                    .RegisterSpace = ShaderRegSpace
                },
                .ShaderVisibility = ShaderVisibility
            });
        }

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, uint32_t rpi, const ReadOnlySSBOBinding& real) {
            cmdlist.BindReadOnlySSBO(rpi, real.binding.res_handle, real.binding.required_states == UniResourceStates::UNDEFINED ? DefaultStates() : real.binding.required_states);
        }
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadWriteSSBOBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static bool OccupiesRootParam = true;
        constexpr static bool BindBeforeRootSignature = false;
        constexpr static D3D12_ROOT_SIGNATURE_FLAGS RootSignatureFlags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
        constexpr static UniResourceStates DefaultStates() {
            return UniResourceStates::GRAPHICS_UAV;
        }

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
            UniResourceStates required_states;
        } binding;

        ReadWriteSSBOBinding(VirtualResourceHandle handle, UniResourceStates required_states = UniResourceStates::UNDEFINED) : binding { handle, required_states } {}
        ReadWriteSSBOBinding(const ReadWriteSSBOBinding&) = delete;
        ReadWriteSSBOBinding(ReadWriteSSBOBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.res_handle = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(ReadWriteSSBOBinding);

        static void BindRootParams(std::vector<D3D12_ROOT_PARAMETER>& rp) {
            rp.push_back({
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
                .Descriptor = {
                    .ShaderRegister = BaseShaderReg,
                    .RegisterSpace = ShaderRegSpace
                },
                .ShaderVisibility = ShaderVisibility
            });
        }

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, uint32_t rpi, const ReadWriteSSBOBinding& real) {
            cmdlist.BindReadWriteSSBO(rpi, real.binding.res_handle, real.binding.required_states == UniResourceStates::UNDEFINED ? DefaultStates() : real.binding.required_states);
        }
    };

    template<D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct BindlessHeapBinding {
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static bool OccupiesRootParam = false;
        constexpr static bool BindBeforeRootSignature = true;
        constexpr static D3D12_ROOT_SIGNATURE_FLAGS RootSignatureFlags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED;
        constexpr static UniResourceStates DefaultStates() {
            if constexpr (Visibility == D3D12_SHADER_VISIBILITY_PIXEL) {
                return UniResourceStates::PIXEL_SHADER_RESOURCES;
            } else if constexpr (Visibility == D3D12_SHADER_VISIBILITY_ALL) {
                return UniResourceStates::PIXEL_SHADER_RESOURCES | UniResourceStates::NON_PIXEL_SHADER_RESOURCES;
            } else {
                return UniResourceStates::NON_PIXEL_SHADER_RESOURCES;
            }
        }

        struct RuntimeBinding {
            BindlessHeap* heap;
            std::vector<BindlessHeap::Handle> ref_handles;
            UniResourceStates required_states { UniResourceStates::UNDEFINED };
        } binding;

        template<typename... Args>
        requires (!(sizeof...(Args) == 1 && (std::is_same_v<std::remove_cvref_t<Args>, BindlessHeapBinding> || ...)))
        BindlessHeapBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {}
        BindlessHeapBinding(const BindlessHeapBinding&) = delete;
        BindlessHeapBinding(BindlessHeapBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.heap = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(BindlessHeapBinding);

        static void BindRootParams(std::vector<D3D12_ROOT_PARAMETER>&) {}

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, uint32_t, const BindlessHeapBinding& real) {
            cmdlist.BindBindlessHeap(real.binding.heap, real.binding.ref_handles,
                real.binding.required_states == UniResourceStates::UNDEFINED ? DefaultStates() : real.binding.required_states);
        }
    };

    template<typename T, uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    requires (sizeof(T) > 0 && sizeof(T) % 4 == 0 && std::is_trivially_copyable_v<T>)
    struct Const32BitsBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static uint32_t Num32BitValues = static_cast<uint32_t>(sizeof(T) / 4);
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static bool OccupiesRootParam = true;
        constexpr static bool BindBeforeRootSignature = false;
        constexpr static D3D12_ROOT_SIGNATURE_FLAGS RootSignatureFlags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

        struct RuntimeBinding {
            T value {};
            bool prefill { true };
        } binding;

        Const32BitsBinding() : binding { T{}, false } {}
        Const32BitsBinding(const T& val) : binding { val, true } {}
        Const32BitsBinding(const Const32BitsBinding&) = delete;
        Const32BitsBinding(Const32BitsBinding&& other) noexcept : binding(std::move(other.binding)) {}
        NO_COPY_MOVE_ASSIGNOP(Const32BitsBinding);

        static void BindRootParams(std::vector<D3D12_ROOT_PARAMETER>& rp) {
            rp.push_back({
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
                .Constants = {
                    .ShaderRegister = BaseShaderReg,
                    .RegisterSpace = ShaderRegSpace,
                    .Num32BitValues = Num32BitValues
                },
                .ShaderVisibility = ShaderVisibility
            });
        }

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, uint32_t rpi, const Const32BitsBinding& real) {
            if (real.binding.prefill) cmdlist.BindPushConstants(rpi, real.binding.value);
        }
    };

    template<typename... ResourceBindings>
    struct GraphicsPipelineResourceDependencies {
        std::tuple<ResourceBindings...> storage;

        GraphicsPipelineResourceDependencies(ResourceBindings&&... bindings) : storage { std::move(bindings)... } {}
        GraphicsPipelineResourceDependencies(const GraphicsPipelineResourceDependencies&) = delete;
        GraphicsPipelineResourceDependencies(GraphicsPipelineResourceDependencies&& other) noexcept : storage(std::move(other.storage)) {}
        NO_COPY_MOVE_ASSIGNOP(GraphicsPipelineResourceDependencies);

        static std::vector<D3D12_ROOT_PARAMETER> BindRootParams() {
            std::vector<D3D12_ROOT_PARAMETER> result;
            (ResourceBindings::BindRootParams(result), ...);
            return result;
        }

        static constexpr D3D12_ROOT_SIGNATURE_FLAGS CollectRootSignatureFlags() {
            return (D3D12_ROOT_SIGNATURE_FLAG_NONE | ... | ResourceBindings::RootSignatureFlags);
        }

        template<typename Target>
        consteval static uint32_t RootParamIndex() {
            static_assert((std::is_same_v<Target, ResourceBindings> || ...), "Target binding is not declared in GraphicsPipelineResourceDependencies");
            static_assert(Target::OccupiesRootParam, "Target binding does not occupy a root parameter slot");
            constexpr std::array<bool, sizeof...(ResourceBindings)> matches { std::is_same_v<Target, ResourceBindings>... };
            constexpr std::array<bool, sizeof...(ResourceBindings)> occupies { ResourceBindings::OccupiesRootParam... };
            uint32_t rpi = 0;
            for (uint32_t i = 0; i < sizeof...(ResourceBindings); ++i) {
                if (matches[i]) return rpi;
                if (occupies[i]) ++rpi;
            }
            return 0;
        }

        static void BindPrePipelineCommands(UniGraphicsCommandList& cmdlist, const GraphicsPipelineResourceDependencies& real) {
            auto bind = [&cmdlist]<typename Binding>(const Binding& binding) {
                if constexpr (Binding::BindBeforeRootSignature) {
                    Binding::BindGraphicsCommands(cmdlist, 0, binding);
                }
            };
            std::apply([&](const auto&... values) {
                (bind(values), ...);
            }, real.storage);
        }

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, const GraphicsPipelineResourceDependencies& real) {
            uint32_t rpi {};
            auto bind = [&cmdlist, &rpi]<typename Binding>(const Binding& binding) {
                if constexpr (!Binding::BindBeforeRootSignature) {
                    Binding::BindGraphicsCommands(cmdlist, rpi, binding);
                }
                if constexpr (Binding::OccupiesRootParam) ++rpi;
            };
            std::apply([&](const auto&... values) {
                (bind(values), ...);
            }, real.storage);
        }
    };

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

    struct StaticSamplerDesc {
        D3D12_FILTER Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        D3D12_TEXTURE_ADDRESS_MODE AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        D3D12_TEXTURE_ADDRESS_MODE AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        D3D12_TEXTURE_ADDRESS_MODE AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        FLOAT MipLODBias = 0.0f;
        UINT MaxAnisotropy = 16;
        D3D12_COMPARISON_FUNC ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        D3D12_STATIC_BORDER_COLOR BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        FLOAT MinLOD = 0.0f;
        FLOAT MaxLOD = D3D12_FLOAT32_MAX;
    };

    template<size_t ShaderReg, size_t ShaderRegSpace, StaticSamplerDesc Config = {}, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct StaticSamplerBinding {
        constexpr static size_t Reg = ShaderReg;
        constexpr static size_t RegSpace = ShaderRegSpace;
        constexpr static StaticSamplerDesc SamplerConfig = Config;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;

        constexpr static D3D12_STATIC_SAMPLER_DESC MakeStaticSamplerDesc() {
            return {
                .Filter = Config.Filter,
                .AddressU = Config.AddressU,
                .AddressV = Config.AddressV,
                .AddressW = Config.AddressW,
                .MipLODBias = Config.MipLODBias,
                .MaxAnisotropy = Config.MaxAnisotropy,
                .ComparisonFunc = Config.ComparisonFunc,
                .BorderColor = Config.BorderColor,
                .MinLOD = Config.MinLOD,
                .MaxLOD = Config.MaxLOD,
                .ShaderRegister = static_cast<UINT>(ShaderReg),
                .RegisterSpace = static_cast<UINT>(ShaderRegSpace),
                .ShaderVisibility = ShaderVisibility
            };
        }
    };

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using PointWrapSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        StaticSamplerDesc {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_POINT,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP
        },
        ShaderVisibility
    >;

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using PointClampSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        StaticSamplerDesc {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_POINT,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP
        },
        ShaderVisibility
    >;

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using LinearWrapSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        StaticSamplerDesc {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP
        },
        ShaderVisibility
    >;

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using LinearClampSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        StaticSamplerDesc {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP
        },
        ShaderVisibility
    >;

    constexpr StaticSamplerDesc MakeAnisotropicSamplerDesc(
        D3D12_TEXTURE_ADDRESS_MODE address,
        UINT max_anisotropy
    ) {
        StaticSamplerDesc desc {};
        desc.Filter = D3D12_FILTER_ANISOTROPIC;
        desc.AddressU = address;
        desc.AddressV = address;
        desc.AddressW = address;
        desc.MaxAnisotropy = max_anisotropy;
        return desc;
    }

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, UINT MaxAnisotropy = 16, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using AnisotropicWrapSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        MakeAnisotropicSamplerDesc(D3D12_TEXTURE_ADDRESS_MODE_WRAP, MaxAnisotropy),
        ShaderVisibility
    >;

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, UINT MaxAnisotropy = 16, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using AnisotropicClampSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        MakeAnisotropicSamplerDesc(D3D12_TEXTURE_ADDRESS_MODE_CLAMP, MaxAnisotropy),
        ShaderVisibility
    >;

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL>
    using ShadowComparisonSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        StaticSamplerDesc {
            .Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
            .BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE
        },
        ShaderVisibility
    >;

    template<typename... StaticSamplerBindings>
    struct GraphicsPipelineStaticSamplerDependencies {
        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return { StaticSamplerBindings::MakeStaticSamplerDesc()... };
        }
    };

    template<typename DepthStencilBinding, typename RenderTargetBinding, typename... IABindings, typename... ResourceBindings, typename... StaticSamplerBindings>
    struct GraphicsPipelineBindings<
        GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>,
        GraphicsPipelineIADependencies<IABindings...>,
        GraphicsPipelineResourceDependencies<ResourceBindings...>,
        GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>
    > {
        using TargetDependencies = GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>;
        using IADependencies = GraphicsPipelineIADependencies<IABindings...>;
        using ResourceDependencies = GraphicsPipelineResourceDependencies<ResourceBindings...>;
        using StaticSamplerDependencies = GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>;

        static std::vector<D3D12_INPUT_ELEMENT_DESC> BindInputElements() {
            return GraphicsPipelineIADependencies<IABindings...>::BindInputElements();
        }

        static std::vector<D3D12_ROOT_PARAMETER> BindRootParams() {
            return GraphicsPipelineResourceDependencies<ResourceBindings...>::BindRootParams();
        }

        static constexpr D3D12_ROOT_SIGNATURE_FLAGS CollectRootSignatureFlags() {
            return GraphicsPipelineResourceDependencies<ResourceBindings...>::CollectRootSignatureFlags();
        }

        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>::BindStaticSamplers();
        }

        static auto CollectRTFormats() {
            return GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>::CollectRTFormats();
        }

        static auto CollectDSFormat() {
            return GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>::CollectDSFormat();
        }

        GraphicsPipelineIADependencies<IABindings...> ia_dependencies;
        GraphicsPipelineResourceDependencies<ResourceBindings...> resource_dependencies;

        const GraphicsPipelineIADependencies<IABindings...>& GetIADependencies() const & {
            return ia_dependencies;
        }

        const GraphicsPipelineResourceDependencies<ResourceBindings...>& GetResourceDependencies() const & {
            return resource_dependencies;
        }

        GraphicsPipelineBindings(
            GraphicsPipelineIADependencies<IABindings...>&& ia_dependencies,
            GraphicsPipelineResourceDependencies<ResourceBindings...>&& resource_dependencies
        ) : ia_dependencies(std::move(ia_dependencies)), resource_dependencies(std::move(resource_dependencies)) {}
        GraphicsPipelineBindings(const GraphicsPipelineBindings&) = delete;
        GraphicsPipelineBindings(GraphicsPipelineBindings&& other) noexcept : ia_dependencies(std::move(other.ia_dependencies)), resource_dependencies(std::move(other.resource_dependencies)) {}
        NO_COPY_MOVE_ASSIGNOP(GraphicsPipelineBindings);

        void PrefillPrePipelineBindingCommands(UniGraphicsCommandList& cmdlist) const {
            GraphicsPipelineResourceDependencies<ResourceBindings...>::BindPrePipelineCommands(cmdlist, resource_dependencies);
        }

        void PrefillGraphicsResourceBindingCommands(UniGraphicsCommandList& cmdlist) const {
            GraphicsPipelineResourceDependencies<ResourceBindings...>::BindGraphicsCommands(cmdlist, resource_dependencies);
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

#pragma once
#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <vector>

#include "resource.h"
#include "../base.h"

namespace Prism
{
    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct CBVBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;

        struct RuntimeBinding {
            ResourceHandle res_handle;
        } binding;

        template<typename... Args>
        CBVBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {

        }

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

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, uint32_t rpi, CBVBinding& real) {
            cmd->SetGraphicsRootConstantBufferView(rpi, (*real.binding.res_handle)[0]->GetGPUVirtualAddress());
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, CBVBinding& real) {
            usages.push_back({
                .state = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                .handle = real.binding.res_handle,
                .access = ResourceAccess::READ
            });
        }
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct SRVBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;

        struct RuntimeBinding {
            ResourceHandle res_handle;
        } binding;

        template<typename... Args>
        SRVBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {

        }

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

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, uint32_t rpi, SRVBinding& real) {
            cmd->SetGraphicsRootShaderResourceView(rpi, (*real.binding.res_handle)[0]->GetGPUVirtualAddress());
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, SRVBinding& real) {
            if constexpr (Visibility == D3D12_SHADER_VISIBILITY_PIXEL) {
                usages.push_back({
                    .state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                    .handle = real.binding.res_handle,
                    .access = ResourceAccess::READ
                });
            } else if constexpr (Visibility == D3D12_SHADER_VISIBILITY_ALL) {
                usages.push_back({
                    .state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,
                    .handle = real.binding.res_handle,
                    .access = ResourceAccess::READ
                });
            } else {
                usages.push_back({
                    .state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                    .handle = real.binding.res_handle,
                    .access = ResourceAccess::READ
                });
            }
        }
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, ResourceAccess ResAccess, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct UAVBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static ResourceAccess Access = ResAccess;

        struct RuntimeBinding {
            ResourceHandle res_handle;
        } binding;

        template<typename... Args>
        UAVBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {

        }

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

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, uint32_t rpi, UAVBinding& real) {
            cmd->SetGraphicsRootUnorderedAccessView(rpi, (*real.binding.res_handle)[0]->GetGPUVirtualAddress());
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, UAVBinding& real) {
            usages.push_back({
                .state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                .handle = real.binding.res_handle,
                .access = Access
            });
        }
    };

    template<uint64_t BaseShaderReg, uint64_t ShaderRegSpace, uint64_t HeapSize, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct TextureHeapBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static ResourceAccess Access = ResourceAccess::READ;

        constexpr static D3D12_DESCRIPTOR_RANGE Range {
            .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
            .NumDescriptors = HeapSize,
            .BaseShaderRegister = BaseShaderReg,
            .RegisterSpace = ShaderRegSpace,
            .OffsetInDescriptorsFromTableStart = 0
        };

        struct RuntimeBinding {
            TextureHeap* heap;
            std::vector<ResourceHandle> ref_handles;
        } binding;

        template<typename... Args>
        TextureHeapBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {

        }

        static void BindRootParams(std::vector<D3D12_ROOT_PARAMETER>& rp) {
            rp.push_back({
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                .DescriptorTable = {
                    .NumDescriptorRanges = 1,
                    .pDescriptorRanges = &Range
                },
                .ShaderVisibility = ShaderVisibility
            });
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, uint32_t rpi, TextureHeapBinding& real) {
            cmd->SetGraphicsRootDescriptorTable(rpi, (*real.binding.heap)->GetGPUDescriptorHandleForHeapStart());
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, TextureHeapBinding& real) {
            for (auto h : real.binding.ref_handles) {
                D3D12_RESOURCE_STATES state;
                if constexpr (Visibility == D3D12_SHADER_VISIBILITY_PIXEL) {
                    state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
                } else if constexpr (Visibility == D3D12_SHADER_VISIBILITY_ALL) {
                    state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
                } else {
                    state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
                }
                usages.push_back({
                    .state = state,
                    .handle = h,
                    .access = Access
                });
            }
        }
    };

    template<typename T, uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    requires (sizeof(T) % 4 == 0)
    struct Const32BitsBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static ResourceAccess Access = ResourceAccess::READ;

        struct RuntimeBinding {
            const T value;
        } binding;

        template<typename... Args>
        Const32BitsBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {

        }

        static void BindRootParams(std::vector<D3D12_ROOT_PARAMETER>& rp) {
            rp.push_back({
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
                .Constants = D3D12_ROOT_CONSTANTS{
                    .ShaderRegister = BaseShaderReg,
                    .RegisterSpace = ShaderRegSpace,
                    .Num32BitValues = 1
                },
                .ShaderVisibility = ShaderVisibility
            });
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, uint32_t rpi, Const32BitsBinding& real) {
            cmd->SetGraphicsRoot32BitConstant(rpi, static_cast<uint32_t>(real.binding.value), 0);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, Const32BitsBinding& real) {

        }
    };

    template<typename... ResourceBindings>
    struct GraphicsPipelineResourceDependencies {
        std::tuple<ResourceBindings...> storage;

        GraphicsPipelineResourceDependencies(const ResourceBindings&... bindings) : storage { bindings... } {

        }

        static std::vector<D3D12_ROOT_PARAMETER> BindRootParams() {
            std::vector<D3D12_ROOT_PARAMETER> result;
            (ResourceBindings::BindRootParams(result), ...);
            return result;
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, GraphicsPipelineResourceDependencies& real) {
            uint64_t rpi {};
            auto bind = [cmd, &rpi]<typename Binding>(Binding& binding) {
                Binding::BindGraphicsCommands(cmd, rpi, binding);
                ++rpi;
            };
            std::apply([&](const auto&... values) {
                (bind(values), ...);
            }, real.storage);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, GraphicsPipelineResourceDependencies& real) {
            auto collect = [&]<typename Binding>(Binding& binding) {
                Binding::CollectResourcesUsages(usages, binding);
            };
            std::apply([&](const auto&... values) {
                (collect(values), ...);
            }, real.storage);
        }
    };

    template<FixedString Semantic, DXGI_FORMAT Format, uint32_t SemanticIndex, uint32_t Offset = D3D12_APPEND_ALIGNED_ELEMENT>
    struct IAElement {
        constexpr static FixedString Name = Semantic;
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
            ResourceHandle res_handle;
            D3D12_VERTEX_BUFFER_VIEW view;
        } binding;

        template<typename... Args>
        VertexSlotBinding(ResourceHandle handle) : binding{ handle } {
            auto desc = handle->GetDesc();
            uint32_t stride {};
            if (desc.Format == DXGI_FORMAT_R32_FLOAT) {
                stride = 4;
            } else if (desc.Format == DXGI_FORMAT_R16_FLOAT) {
                stride = 2;
            } else {
                LFATAL("unrecognized vertex buffer format: {}, expect fp16 or fp32", desc.Format);
            }
            binding.view = {
                .BufferLocation = (*handle)[0]->GetGPUVirtualAddress(),
                .SizeInBytes = static_cast<uint32_t>(desc.Width * stride),
                .StrideInBytes = stride
            };
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, VertexSlotBinding& real) {
            cmd->IASetVertexBuffers(Slot, 1, &real.binding.view);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, VertexSlotBinding& real) {
            usages.push_back({
                .state = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                .handle = real.binding.res_handle,
                .access = ResourceAccess::READ
            });
        }
    };

    template<UINT Slot, typename... Elements>
    using PerVertexSlotBinding = VertexSlotBinding<Slot, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0, Elements...>;

    template<UINT Slot, UINT StepRate, typename... Elements>
    using PerInstanceSlotBinding = VertexSlotBinding<Slot, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, StepRate, Elements...>;

    template<DXGI_FORMAT Format = DXGI_FORMAT_R32_UINT>
    struct IndexBufferBinding {
        constexpr static DXGI_FORMAT IndexFormat = Format;

        static void BindInputElements(std::vector<D3D12_INPUT_ELEMENT_DESC>&) {}

        struct RuntimeBinding {
            ResourceHandle res_handle;
            D3D12_INDEX_BUFFER_VIEW view;
        } binding;

        template<typename... Args>
        IndexBufferBinding(ResourceHandle handle) : binding{ handle } {
            auto desc = handle->GetDesc();
            uint32_t stride {};
            if (desc.Format == DXGI_FORMAT_R32_UINT) {
                stride = 4;
            } else if (desc.Format == DXGI_FORMAT_R16_UINT) {
                stride = 2;
            } else {
                LFATAL("unrecognized vertex buffer format: {}, expect uint16 or uint32", desc.Format);
            }
            binding.view = D3D12_INDEX_BUFFER_VIEW {
                .BufferLocation = (*handle)[0]->GetGPUVirtualAddress(),
                .SizeInBytes = static_cast<uint32_t>(desc.Width * stride),
                .Format = desc.Format
            };
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, IndexBufferBinding& real) {
            cmd->IASetIndexBuffer(&real.binding.view);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, IndexBufferBinding& real) {
            usages.push_back({
                .state = D3D12_RESOURCE_STATE_INDEX_BUFFER,
                .handle = real.binding.res_handle,
                .access = ResourceAccess::READ
            });
        }
    };

    template<typename... IABindings>
    struct GraphicsPipelineIADependencies {
        std::tuple<IABindings...> storage;

        GraphicsPipelineIADependencies(const IABindings&... bindings) : storage { bindings... } {

        }

        static std::vector<D3D12_INPUT_ELEMENT_DESC> BindInputElements(GraphicsPipelineIADependencies& real) {
            std::vector<D3D12_INPUT_ELEMENT_DESC> result;
            (IABindings::BindInputElements(result), ...);
            return result;
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, GraphicsPipelineIADependencies& real) {
            auto bind = [cmd]<typename Binding>(Binding& binding) {
                Binding::BindGraphicsCommands(cmd, binding);
            };
            std::apply([&](const auto&... values) {
                (bind(values), ...);
            }, real.storage);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, GraphicsPipelineIADependencies& real) {
            auto collect = [&]<typename Binding>(Binding& binding) {
                Binding::CollectResourcesUsages(usages, binding);
            };
            std::apply([&](const auto&... values) {
                (collect(values), ...);
            }, real.storage);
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

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, UINT MaxAnisotropy = 16, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using AnisotropicWrapSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        StaticSamplerDesc {
            .Filter = D3D12_FILTER_ANISOTROPIC,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .MaxAnisotropy = MaxAnisotropy
        },
        ShaderVisibility
    >;

    template<size_t ShaderReg, size_t ShaderRegSpace = 0, UINT MaxAnisotropy = 16, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    using AnisotropicClampSampler = StaticSamplerBinding<
        ShaderReg, ShaderRegSpace,
        StaticSamplerDesc {
            .Filter = D3D12_FILTER_ANISOTROPIC,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .MaxAnisotropy = MaxAnisotropy
        },
        ShaderVisibility
    >;

    template<typename... StaticSamplerBindings>
    struct GraphicsPipelineStaticSamplerDependencies {
        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return { StaticSamplerBindings::MakeStaticSamplerDesc()... };
        }
    };

    template<typename IADependencies, typename ResourceDependencies, typename StaticSamplerDependencies>
    struct GraphicsPipelineBindings {

    };

    template<typename... IABindings, typename... ResourceBindings, typename... StaticSamplerBindings>
    struct GraphicsPipelineBindings<
        GraphicsPipelineIADependencies<IABindings...>,
        GraphicsPipelineResourceDependencies<ResourceBindings...>,
        GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>
    > {
        static std::vector<D3D12_INPUT_ELEMENT_DESC> BindInputElements() {
            return GraphicsPipelineIADependencies<IABindings...>::BuildInputElements();
        }

        static std::vector<D3D12_ROOT_PARAMETER> BindRootParams() {
            return GraphicsPipelineResourceDependencies<ResourceBindings...>::BindRootParams();
        }

        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>::BindStaticSamplers();
        }

        GraphicsPipelineIADependencies<IABindings...> ia_dependencies;
        GraphicsPipelineResourceDependencies<ResourceBindings...> resource_dependencies;

        std::vector<ResourceUsage> CollectResourcesUsages() {
            std::vector<ResourceUsage> usages;
            GraphicsPipelineIADependencies<IABindings...>::CollectResourcesUsages(usages, ia_dependencies);
            GraphicsPipelineResourceDependencies<ResourceBindings...>::CollectResourcesUsages(usages, resource_dependencies);
            return usages;
        }

        void PrefillGraphicsResourceBindingCommands(ID3D12GraphicsCommandList* cmd) {
            GraphicsPipelineResourceDependencies<ResourceBindings...>::BindGraphicsCommands(cmd, resource_dependencies);
        }

        void PrefillGraphicsIABindingCommands(ID3D12GraphicsCommandList* cmd) {
            GraphicsPipelineIADependencies<IABindings...>::BindGraphicsCommands(cmd, ia_dependencies);
        }

    };

    struct GraphicsPipelineHandleStorage {
        ComPtr<ID3D12PipelineState> pso;
        ComPtr<ID3D12RootSignature> signature;
        std::type_index layout_type = typeid(void);
    };

    template<typename Layout>
    struct GraphicsPipelineHandle : GraphicsPipelineHandleStorage {
        ID3D12PipelineState* operator->() const {
            return pso.Get();
        }

        operator ID3D12PipelineState*() const {
            return pso.Get();
        }

        void PrefillCommands(ID3D12GraphicsCommandList* list, const Layout& bound) const {
            list->SetPipelineState(pso.Get());
            list->SetGraphicsRootSignature(signature.Get());
            bound.PrefillGraphicsIABindingCommands(list);
            bound.PrefillGraphicsResourceBindingCommands(list);
        }

        explicit GraphicsPipelineHandle(const GraphicsPipelineHandleStorage& storage)
            : GraphicsPipelineHandleStorage(storage) {
            if (layout_type != std::type_index(typeid(Layout))) {
                LFATAL("GraphicsPipelineHandle layout type mismatch, stored '{}', requested '{}'",
                    layout_type.name(), typeid(Layout).name());
            }
        }

        GraphicsPipelineHandle(DXDevice& device, const std::function<void(D3D12_GRAPHICS_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            layout_type = std::type_index(typeid(Layout));
            std::vector<D3D12_INPUT_ELEMENT_DESC> input_elements = Layout::BindInputElements();
            std::vector<D3D12_ROOT_PARAMETER> root_params = Layout::BindRootParams();
            std::vector<D3D12_STATIC_SAMPLER_DESC> static_samplers = Layout::BindStaticSamplers();
            D3D12_ROOT_SIGNATURE_DESC rs_desc {
                .NumParameters = static_cast<uint32_t>(root_params.size()),
                .pParameters = root_params.empty() ? nullptr : root_params.data(),
                .NumStaticSamplers = static_cast<uint32_t>(static_samplers.size()),
                .pStaticSamplers = static_samplers.empty() ? nullptr : static_samplers.data(),
                .Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED | D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED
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
            desc.pRootSignature = signature.Get();
            desc.InputLayout = {
                .pInputElementDescs = input_elements.empty() ? nullptr : input_elements.data(),
                .NumElements = static_cast<uint32_t>(input_elements.size())
            };
            DXASSERT(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)));
        }
    };

    class GraphicsPipelineManager {
        std::map<std::string, GraphicsPipelineHandleStorage> pipeline_handles_;
    public:
        GraphicsPipelineManager() = default;

        template<typename Layout>
        GraphicsPipelineHandle<Layout> CreatePipeline(
            const std::string& name,
            const std::function<void(D3D12_GRAPHICS_PIPELINE_STATE_DESC&)>& desc_mod_fn
        ) {
            GraphicsPipelineHandle<Layout> handle(desc_mod_fn);
            pipeline_handles_.insert_or_assign(name, static_cast<const GraphicsPipelineHandleStorage&>(handle));
            return handle;
        }

        template<typename Layout>
        GraphicsPipelineHandle<Layout> GetPipeline(const std::string& name) const {
            auto it = pipeline_handles_.find(name);
            if (it == pipeline_handles_.end()) {
                LFATAL("cannot find graphics pipeline '{}'", name);
            }
            return GraphicsPipelineHandle<Layout>(it->second);
        }
    };
}

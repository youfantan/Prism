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
    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility, D3D12_RESOURCE_STATES... RequiredStates>
    struct CBVBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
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
            cmd->SetGraphicsRootConstantBufferView(rpi, (*real.binding.res_handle->real_handle)[0]->GetGPUVirtualAddress());
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const CBVBinding& real) {
            if constexpr (sizeof...(RequiredStates) == 0) {
                usages.push_back({
                    .state = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                    .handle = real.binding.res_handle,
                    .access = ResourceAccess::READ
                });
            } else {
                usages.push_back({
                    .state = (RequiredStates | ...),
                    .handle = real.binding.res_handle,
                    .access = ResourceAccess::READ
                });
            }
        }
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility, D3D12_RESOURCE_STATES... RequiredStates>
    struct SRVBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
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
            cmd->SetGraphicsRootShaderResourceView(rpi, (*real.binding.res_handle->real_handle)[0]->GetGPUVirtualAddress());
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const SRVBinding& real) {
            if constexpr (sizeof...(RequiredStates) == 0) {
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
            } else {
                usages.push_back({
                    .state = (RequiredStates | ...),
                    .handle = real.binding.res_handle,
                    .access = ResourceAccess::READ
                });
            }
        }
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, ResourceAccess ResAccess, D3D12_SHADER_VISIBILITY ShaderVisibility, D3D12_RESOURCE_STATES... RequiredStates>
    struct UAVBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static ResourceAccess Access = ResAccess;

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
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
            cmd->SetGraphicsRootUnorderedAccessView(rpi, (*real.binding.res_handle->real_handle)[0]->GetGPUVirtualAddress());
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, UAVBinding& real) {
            if constexpr (sizeof...(RequiredStates) == 0) {
                usages.push_back({
                    .state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                    .handle = real.binding.res_handle,
                    .access = Access
                });
            } else {
                usages.push_back({
                    .state = (RequiredStates | ...),
                    .handle = real.binding.res_handle,
                    .access = Access
                });
            }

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
            std::vector<TextureHeap::Handle> ref_handles;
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

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const TextureHeapBinding& real) {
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
                    .handle = real.binding.heap->GetResourceHandle(h),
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

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const Const32BitsBinding& real) {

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
            std::apply([&](auto&... values) {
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
            VirtualResourceHandle res_handle;
            D3D12_VERTEX_BUFFER_VIEW view;
        } binding;

        VertexSlotBinding(VirtualResourceHandle handle) : binding{ handle } {
            auto desc = handle->real_handle->GetDesc();
            uint32_t stride {};
            if (desc.Format == DXGI_FORMAT_R32_FLOAT) {
                stride = 4;
            } else if (desc.Format == DXGI_FORMAT_R16_FLOAT) {
                stride = 2;
            } else {
                LFATAL("unrecognized vertex buffer format: {}, expect fp16 or fp32", static_cast<uint32_t>(desc.Format));
            }
            binding.view = {
                .BufferLocation = {},
                .SizeInBytes = static_cast<uint32_t>(desc.Width * stride),
                .StrideInBytes = stride
            };
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, VertexSlotBinding& real) {
            real.binding.view.BufferLocation = (*real.binding.res_handle->real_handle)[0]->GetGPUVirtualAddress();
            cmd->IASetVertexBuffers(Slot, 1, &real.binding.view);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const VertexSlotBinding& real) {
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
            VirtualResourceHandle res_handle;
            D3D12_INDEX_BUFFER_VIEW view;
        } binding;

        IndexBufferBinding(VirtualResourceHandle handle) : binding{ handle } {
            auto desc = handle->real_handle->GetDesc();
            uint32_t stride {};
            if (desc.Format == DXGI_FORMAT_R32_UINT) {
                stride = 4;
            } else if (desc.Format == DXGI_FORMAT_R16_UINT) {
                stride = 2;
            } else {
                LFATAL("unrecognized vertex buffer format: {}, expect uint16 or uint32", static_cast<uint32_t>(desc.Format));
            }
            binding.view = D3D12_INDEX_BUFFER_VIEW {
                .BufferLocation = {},
                .SizeInBytes = static_cast<uint32_t>(desc.Width * stride),
                .Format = desc.Format
            };
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, IndexBufferBinding& real) {
            real.binding.view.BufferLocation = (*real.binding.res_handle->real_handle)[0]->GetGPUVirtualAddress();
            cmd->IASetIndexBuffer(&real.binding.view);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const IndexBufferBinding& real) {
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

        static std::vector<D3D12_INPUT_ELEMENT_DESC> BindInputElements() {
            std::vector<D3D12_INPUT_ELEMENT_DESC> result;
            (IABindings::BindInputElements(result), ...);
            return result;
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, GraphicsPipelineIADependencies& real) {
            auto bind = [cmd]<typename Binding>(Binding& binding) {
                Binding::BindGraphicsCommands(cmd, binding);
            };
            std::apply([&](auto&... values) {
                (bind(values), ...);
            }, real.storage);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const GraphicsPipelineIADependencies& real) {
            auto collect = [&]<typename Binding>(const Binding& binding) {
                Binding::CollectResourcesUsages(usages, binding);
            };
            std::apply([&](const auto&... values) {
                (collect(values), ...);
            }, real.storage);
        }
    };

    struct RenderTargetElement {
        DXGI_FORMAT Format;
        D3D12_RESOURCE_STATES RequiredStates;

        constexpr RenderTargetElement(DXGI_FORMAT Format, D3D12_RESOURCE_STATES RequiredStates = D3D12_RESOURCE_STATE_RENDER_TARGET) : Format(Format), RequiredStates(RequiredStates) {

        }
    };

    template<RenderTargetElement... RTElements>
    requires (sizeof...(RTElements) <= D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT)
    struct RenderTargetBinding {
        struct RuntimeBinding {
            RTVHeap* heap;
            std::array<RTVHeap::Handle, sizeof...(RTElements)> ref_handles;
        } binding;

        template<typename... Args>
        RenderTargetBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {

        }

        static constexpr std::array<DXGI_FORMAT, sizeof...(RTElements)> CollectRTFormats() {
            return { RTElements.Format... };
        }

        static std::array<D3D12_CPU_DESCRIPTOR_HANDLE, sizeof...(RTElements)> CollectRuntimeHandles(RenderTargetBinding& real) {
            std::array<D3D12_CPU_DESCRIPTOR_HANDLE, sizeof...(RTElements)> cpu_handles {};
            auto* rtv_heap = real.binding.heap;
            auto& ref_handles = real.binding.ref_handles;
            for (size_t i = 0; i < ref_handles.size(); ++i) {
                cpu_handles[i] = rtv_heap->GetCPUHandle(ref_handles[i]);
            }
            return cpu_handles;
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const RenderTargetBinding& real) {
            (usages.push_back({
                    .state = RTElements.RequiredStates,
                    .handle = real.binding.heap->GetResourceHandle(real.binding.ref_handles),
                    .access = ResourceAccess::WRITE
            }), ...);
        }
    };

    template<DXGI_FORMAT DSFormat, D3D12_RESOURCE_STATES... RequiredStates>
    struct DepthStencilBinding {
        struct RuntimeBinding {
            DSVHeap* heap;
            DSVHeap::Handle ref_handle;
        } binding;

        template<typename... Args>
        DepthStencilBinding(Args&&... args) : binding{ std::forward<Args>(args)... } {

        }

        static constexpr DXGI_FORMAT CollectDSVFormat() {
            return DSFormat;
        }

        static D3D12_CPU_DESCRIPTOR_HANDLE CollectRuntimeHandles(DepthStencilBinding& real) {
            auto* dsv_heap = real.binding.heap;
            auto dsv_handle = real.binding.ref_handle;
            return dsv_heap->GetCPUHandle(dsv_handle);
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const DepthStencilBinding& real) {
            if constexpr (sizeof...(RequiredStates) == 0) {
                usages.push_back({
                        .state = D3D12_RESOURCE_STATE_DEPTH_WRITE,
                        .handle = real.binding.heap->GetResourceHandle(real.binding.ref_handle),
                        .access = ResourceAccess::WRITE
                });
            } else {
                usages.push_back({
                        .state = (RequiredStates | ...),
                        .handle = real.binding.heap->GetResourceHandle(real.binding.ref_handle),
                        .access = ResourceAccess::WRITE
                });
            }
        }
    };

    template<typename DepthStencilBinding, typename RenderTargetBinding>
    struct GraphicsPipelineTargetDependencies {

    };

    template<DXGI_FORMAT DSFormat, DXGI_FORMAT... RTFormats>
    struct GraphicsPipelineTargetDependencies
    <
        DepthStencilBinding<DSFormat>,
        RenderTargetBinding<RTFormats...>
    > {
        DepthStencilBinding<DSFormat> ds_binding;
        RenderTargetBinding<RTFormats...> rt_binding;

        GraphicsPipelineTargetDependencies(DepthStencilBinding<DSFormat>&& ds_binding, RenderTargetBinding<RTFormats...>&& rt_binding) : rt_binding(std::move(rt_binding)), ds_binding(std::move(ds_binding)) {

        }

        static constexpr std::array<DXGI_FORMAT, sizeof...(RTFormats)> CollectRTFormats() {
            return RenderTargetBinding<RTFormats...>::CollectRTFormats();
        }

        static constexpr DXGI_FORMAT CollectDSFormat() {
            return DepthStencilBinding<DSFormat>::CollectDSVFormat();
        }

        static void CollectResourcesUsages(std::vector<ResourceUsage>& usages, const GraphicsPipelineTargetDependencies& real) {
            DepthStencilBinding<DSFormat>::CollectResourcesUsages(usages, real.ds_binding);
            RenderTargetBinding<RTFormats...>::CollectResourcesUsages(usages, real.rt_binding);
        }

        static void BindGraphicsCommands(ID3D12GraphicsCommandList* cmd, GraphicsPipelineTargetDependencies& real) {
            auto rtv_handles = RenderTargetBinding<RTFormats...>::CollectRuntimeHandles(real.rt_binding);
            const D3D12_CPU_DESCRIPTOR_HANDLE* rtv_ptr = rtv_handles.empty() ? nullptr : rtv_handles.data();
            if constexpr (DSFormat != DXGI_FORMAT_UNKNOWN) {
                auto dsv_handle = DepthStencilBinding<DSFormat>::CollectRuntimeHandles(real.ds_binding);
                cmd->OMSetRenderTargets(static_cast<UINT>(rtv_handles.size()), rtv_ptr, FALSE, &dsv_handle);
            } else {
                cmd->OMSetRenderTargets(static_cast<UINT>(rtv_handles.size()), rtv_ptr, FALSE, nullptr);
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

    template<typename... StaticSamplerBindings>
    struct GraphicsPipelineStaticSamplerDependencies {
        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return { StaticSamplerBindings::MakeStaticSamplerDesc()... };
        }
    };

    template<typename TargetDependencies, typename IADependencies, typename ResourceDependencies, typename StaticSamplerDependencies>
    struct GraphicsPipelineBindings {

    };

    template<typename DepthStencilBinding, typename RenderTargetBinding, typename... IABindings, typename... ResourceBindings, typename... StaticSamplerBindings>
    struct GraphicsPipelineBindings<
        GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>,
        GraphicsPipelineIADependencies<IABindings...>,
        GraphicsPipelineResourceDependencies<ResourceBindings...>,
        GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>
    > {
        static std::vector<D3D12_INPUT_ELEMENT_DESC> BindInputElements() {
            return GraphicsPipelineIADependencies<IABindings...>::BindInputElements();
        }

        static std::vector<D3D12_ROOT_PARAMETER> BindRootParams() {
            return GraphicsPipelineResourceDependencies<ResourceBindings...>::BindRootParams();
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

        GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding> target_dependencies;
        GraphicsPipelineIADependencies<IABindings...> ia_dependencies;
        GraphicsPipelineResourceDependencies<ResourceBindings...> resource_dependencies;

        std::vector<ResourceUsage> CollectResourcesUsages() {
            std::vector<ResourceUsage> usages;
            GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>::CollectResourcesUsages(usages, target_dependencies);
            GraphicsPipelineIADependencies<IABindings...>::CollectResourcesUsages(usages, ia_dependencies);
            GraphicsPipelineResourceDependencies<ResourceBindings...>::CollectResourcesUsages(usages, resource_dependencies);
            return usages;
        }

        void PrefillGraphicsTargetBindingCommands(ID3D12GraphicsCommandList* cmd) {
            GraphicsPipelineTargetDependencies<DepthStencilBinding, RenderTargetBinding>::BindGraphicsCommands(cmd, target_dependencies);
        }

        void PrefillGraphicsResourceBindingCommands(ID3D12GraphicsCommandList* cmd) {
            GraphicsPipelineResourceDependencies<ResourceBindings...>::BindGraphicsCommands(cmd, resource_dependencies);
        }

        void PrefillGraphicsIABindingCommands(ID3D12GraphicsCommandList* cmd) {
            GraphicsPipelineIADependencies<IABindings...>::BindGraphicsCommands(cmd, ia_dependencies);
        }

    };

    template<typename Bindings>
    struct GraphicsPipeline {
        using PipelineBindings = Bindings;

        const std::string& GetPSOName() {
            return pso_name;
        }

        ID3D12PipelineState* operator->() const {
            return pso.Get();
        }

        operator ID3D12PipelineState*() const {
            return pso.Get();
        }

        void PrefillCommands(ID3D12GraphicsCommandList* list, Bindings& bound) const {
            list->SetPipelineState(pso.Get());
            list->SetGraphicsRootSignature(signature.Get());
            bound.PrefillGraphicsTargetBindingCommands(list);
            bound.PrefillGraphicsIABindingCommands(list);
            bound.PrefillGraphicsResourceBindingCommands(list);
        }

        std::vector<ResourceUsage> CollectResourcesUsages(Bindings& bound) const {
            return bound.CollectResourcesUsages();
        }

        GraphicsPipeline(DXDevice& device, const std::string& name, const std::function<void(D3D12_GRAPHICS_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            pso_name = name;
            bindings_type = std::type_index(typeid(Bindings));
            std::vector<D3D12_INPUT_ELEMENT_DESC> input_elements = Bindings::BindInputElements();
            std::vector<D3D12_ROOT_PARAMETER> root_params = Bindings::BindRootParams();
            std::vector<D3D12_STATIC_SAMPLER_DESC> static_samplers = Bindings::BindStaticSamplers();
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
            auto rtv_formats = Bindings::CollectRTFormats();
            desc.NumRenderTargets = static_cast<UINT>(rtv_formats.size());
            for (size_t i = 0; i < rtv_formats.size(); ++i) {
                desc.RTVFormats[i] = rtv_formats[i];
            }
            desc.DSVFormat = Bindings::CollectDSFormat();
            desc.pRootSignature = signature.Get();
            desc.InputLayout = {
                .pInputElementDescs = input_elements.empty() ? nullptr : input_elements.data(),
                .NumElements = static_cast<uint32_t>(input_elements.size())
            };
            DXASSERT(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)));
        }
    private:
        std::string pso_name;
        ComPtr<ID3D12PipelineState> pso;
        ComPtr<ID3D12RootSignature> signature;
        std::type_index bindings_type = typeid(void);
    };

    template<typename Bindings>
    using GraphicsPipelineHandle = GraphicsPipeline<Bindings>*;

    template<typename Pipeline>
    struct GraphicsDrawcall {
        using PipelineBindings = Pipeline::PipelineBindings;

        Pipeline pipeline;
        std::function<void(RenderContext&, ID3D12GraphicsCommandList*)> exec;
    };



    class GraphicsPipelineManager {
        DXDevice& device_;
        std::map<std::string, void*> pipeline_handles_;
    public:
        GraphicsPipelineManager(DXDevice& device) : device_(device) {}

        template<typename Bindings>
        GraphicsPipelineHandle<Bindings> CreatePipeline(const std::string& name, const std::function<void(D3D12_GRAPHICS_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            auto h = new GraphicsPipeline<Bindings>(device_, name, desc_mod_fn);
            pipeline_handles_.insert_or_assign(name, h);
            return h;
        }

        template<typename Bindings>
        GraphicsPipelineHandle<Bindings> GetPipeline(const std::string& name) const {
            auto it = pipeline_handles_.find(name);
            if (it == pipeline_handles_.end()) {
                LFATAL("cannot find graphics pipeline '{}'", name);
            }
            GraphicsPipelineHandle<Bindings> h = *it;
            if (h->layout_type != typeid(Bindings)) {
                LFATAL("bindings type of graphics pipeline '{}' not satisfied", name);
            }
            return h;
        }
    };
}
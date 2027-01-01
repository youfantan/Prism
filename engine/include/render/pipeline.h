#pragma once

#include <array>
#include <tuple>
#include <vector>

#include "resource.h"
#include "../base.h"
#include "../types.h"
#include "../unicmd/compute_cmd_list.h"
#include "../unicmd/graphics_cmd_list.h"


namespace Prism {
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

        static void BindComputeCommands(UniComputeCommandList& cmdlist, uint32_t rpi, const ConstantBufferBinding& real) {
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
            uint64_t offset { 0 };
            UniResourceStates required_states { UniResourceStates::UNDEFINED };
        } binding;

        ReadOnlySSBOBinding(VirtualResourceHandle handle, uint64_t offset = 0, UniResourceStates required_states = UniResourceStates::UNDEFINED)
            : binding { handle, offset, required_states } {}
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
            cmdlist.BindReadOnlySSBO(rpi, real.binding.res_handle,
                real.binding.required_states == UniResourceStates::UNDEFINED ? DefaultStates() : real.binding.required_states, real.binding.offset);
        }

        static void BindComputeCommands(UniComputeCommandList& cmdlist, uint32_t rpi, const ReadOnlySSBOBinding& real) {
            cmdlist.BindReadOnlySSBO(rpi, real.binding.res_handle,
                real.binding.required_states == UniResourceStates::UNDEFINED ? UniResourceStates::COMPUTE_SHADER_RESOURCE : real.binding.required_states, real.binding.offset);
        }
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct AccelerationStructureBinding {
        constexpr static uint32_t BaseReg = BaseShaderReg;
        constexpr static uint32_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static bool OccupiesRootParam = true;
        constexpr static bool BindBeforeRootSignature = false;
        constexpr static D3D12_ROOT_SIGNATURE_FLAGS RootSignatureFlags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
        constexpr static UniResourceStates DefaultStates() {
            return UniResourceStates::ACCELERATION_STRUCTURE_READ;
        }

        struct RuntimeBinding {
            VirtualResourceHandle res_handle;
            uint64_t offset { 0 };
            UniResourceStates required_states { UniResourceStates::UNDEFINED };
        } binding;

        AccelerationStructureBinding(VirtualResourceHandle handle, uint64_t offset = 0, UniResourceStates required_states = UniResourceStates::UNDEFINED)
            : binding { handle, offset, required_states } {}
        AccelerationStructureBinding(const AccelerationStructureBinding&) = delete;
        AccelerationStructureBinding(AccelerationStructureBinding&& other) noexcept : binding(std::move(other.binding)) {
            other.binding.res_handle = nullptr;
        }
        NO_COPY_MOVE_ASSIGNOP(AccelerationStructureBinding);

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

        static void BindGraphicsCommands(UniGraphicsCommandList& cmdlist, uint32_t rpi, const AccelerationStructureBinding& real) {
            cmdlist.BindReadOnlySSBO(rpi, real.binding.res_handle,
                DefaultStates());
        }

        static void BindComputeCommands(UniComputeCommandList& cmdlist, uint32_t rpi, const AccelerationStructureBinding& real) {
            cmdlist.BindReadOnlySSBO(rpi, real.binding.res_handle,
                DefaultStates());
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

        static void BindComputeCommands(UniComputeCommandList& cmdlist, uint32_t rpi, const ReadWriteSSBOBinding& real) {
            cmdlist.BindReadWriteSSBO(rpi, real.binding.res_handle,
                real.binding.required_states == UniResourceStates::UNDEFINED ? UniResourceStates::COMPUTE_UAV : real.binding.required_states);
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

        static void BindComputeCommands(UniComputeCommandList& cmdlist, uint32_t, const BindlessHeapBinding& real) {
            cmdlist.BindBindlessHeap(real.binding.heap, real.binding.ref_handles,
                real.binding.required_states == UniResourceStates::UNDEFINED ? UniResourceStates::COMPUTE_SHADER_RESOURCE : real.binding.required_states);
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

        static void BindComputeCommands(UniComputeCommandList& cmdlist, uint32_t rpi, const Const32BitsBinding& real) {
            if (real.binding.prefill) cmdlist.BindPushConstants(rpi, real.binding.value);
        }
    };

    template<typename... ResourceBindings>
    struct PipelineResourceDependencies {
        std::tuple<ResourceBindings...> storage;

        PipelineResourceDependencies(ResourceBindings&&... bindings) : storage { std::move(bindings)... } {}
        PipelineResourceDependencies(const PipelineResourceDependencies&) = delete;
        PipelineResourceDependencies(PipelineResourceDependencies&& other) noexcept : storage(std::move(other.storage)) {}
        NO_COPY_MOVE_ASSIGNOP(PipelineResourceDependencies);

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
            static_assert((std::is_same_v<Target, ResourceBindings> || ...), "Target binding is not declared in PipelineResourceDependencies");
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

        static void BindGraphicsPrePipelineCommands(UniGraphicsCommandList& cmdlist, const PipelineResourceDependencies& real) {
            BindPrePipelineCommands(cmdlist, real);
        }

        static void BindGraphicsPipelineCommands(UniGraphicsCommandList& cmdlist, const PipelineResourceDependencies& real) {
            BindPipelineCommands(cmdlist, real);
        }

        static void BindComputePrePipelineCommands(UniComputeCommandList& cmdlist, const PipelineResourceDependencies& real) {
            BindPrePipelineCommands(cmdlist, real);
        }

        static void BindComputePipelineCommands(UniComputeCommandList& cmdlist, const PipelineResourceDependencies& real) {
            BindPipelineCommands(cmdlist, real);
        }

    private:
        template<typename CmdList>
        static void BindPrePipelineCommands(CmdList& cmdlist, const PipelineResourceDependencies& real) {
            auto bind = [&cmdlist]<typename Binding>(const Binding& binding) {
                if constexpr (Binding::BindBeforeRootSignature) {
                    if constexpr (std::is_same_v<CmdList, UniComputeCommandList>) {
                        Binding::BindComputeCommands(cmdlist, 0, binding);
                    } else {
                        Binding::BindGraphicsCommands(cmdlist, 0, binding);
                    }
                }
            };
            std::apply([&](const auto&... values) {
                (bind(values), ...);
            }, real.storage);
        }

        template<typename CmdList>
        static void BindPipelineCommands(CmdList& cmdlist, const PipelineResourceDependencies& real) {
            uint32_t rpi {};
            auto bind = [&cmdlist, &rpi]<typename Binding>(const Binding& binding) {
                if constexpr (!Binding::BindBeforeRootSignature) {
                    if constexpr (std::is_same_v<CmdList, UniComputeCommandList>) {
                        Binding::BindComputeCommands(cmdlist, rpi, binding);
                    } else {
                        Binding::BindGraphicsCommands(cmdlist, rpi, binding);
                    }
                }
                if constexpr (Binding::OccupiesRootParam) ++rpi;
            };
            std::apply([&](const auto&... values) {
                (bind(values), ...);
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
    struct PipelineStaticSamplerDependencies {
        static std::vector<D3D12_STATIC_SAMPLER_DESC> BindStaticSamplers() {
            return { StaticSamplerBindings::MakeStaticSamplerDesc()... };
        }
    };

    template<typename... ResourceBindings>
    using GraphicsPipelineResourceDependencies = PipelineResourceDependencies<ResourceBindings...>;
    template<typename... StaticSamplerBindings>
    using GraphicsPipelineStaticSamplerDependencies = PipelineStaticSamplerDependencies<StaticSamplerBindings...>;
    template<typename... ResourceBindings>
    using ComputePipelineResourceDependencies = PipelineResourceDependencies<ResourceBindings...>;
    template<typename... StaticSamplerBindings>
    using ComputePipelineStaticSamplerDependencies = PipelineStaticSamplerDependencies<StaticSamplerBindings...>;
}
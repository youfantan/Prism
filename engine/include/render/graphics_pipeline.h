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
    template<size_t ShaderReg, size_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct CBVBinding {
        constexpr static size_t Reg = ShaderReg;
        constexpr static size_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        using ArgType = ResourceHandle;

        static D3D12_ROOT_PARAMETER MakeRootParam() {
            return {
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV,
                .Descriptor = {
                    .ShaderRegister = static_cast<UINT>(ShaderReg),
                    .RegisterSpace = static_cast<UINT>(ShaderRegSpace)
                },
                .ShaderVisibility = ShaderVisibility
            };
        }

        static void Bind(ID3D12GraphicsCommandList* cmd, UINT rootIndex, ArgType res) {
            cmd->SetGraphicsRootConstantBufferView(rootIndex, (*res)[0]->GetGPUVirtualAddress());
        }
    };

    template<size_t ShaderReg, size_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct SRVBinding {
        constexpr static size_t Reg = ShaderReg;
        constexpr static size_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        using ArgType = ResourceHandle;

        static D3D12_ROOT_PARAMETER MakeRootParam() {
            return {
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV,
                .Descriptor = {
                    .ShaderRegister = static_cast<UINT>(ShaderReg),
                    .RegisterSpace = static_cast<UINT>(ShaderRegSpace)
                },
                .ShaderVisibility = ShaderVisibility
            };
        }

        static void Bind(ID3D12GraphicsCommandList* cmd, UINT rootIndex, ArgType res) {
            cmd->SetGraphicsRootShaderResourceView(rootIndex, (*res)[0]->GetGPUVirtualAddress());
        }
    };

    enum class UAVUsage {
        READ,
        WRITE,
        READWRITE
    };

    template<size_t ShaderReg, size_t ShaderRegSpace, UAVUsage ResUsage, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct UAVBinding {
        constexpr static size_t Reg = ShaderReg;
        constexpr static size_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static UAVUsage Usage = ResUsage;
        using ArgType = ResourceHandle;

        static D3D12_ROOT_PARAMETER MakeRootParam() {
            return {
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
                .Descriptor = {
                    .ShaderRegister = static_cast<UINT>(ShaderReg),
                    .RegisterSpace = static_cast<UINT>(ShaderRegSpace)
                },
                .ShaderVisibility = ShaderVisibility
            };
        }

        static void Bind(ID3D12GraphicsCommandList* cmd, UINT rootIndex, ArgType res) {
            cmd->SetGraphicsRootUnorderedAccessView(rootIndex, (*res)[0]->GetGPUVirtualAddress());
        }
    };

    struct HeapRange {
        D3D12_DESCRIPTOR_RANGE_TYPE RangeType;
        size_t DescriptorSize;
        size_t BaseShaderReg;
        size_t RegSpace;
        size_t Offset = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    };

    template<D3D12_DESCRIPTOR_HEAP_TYPE HeapType, D3D12_SHADER_VISIBILITY ShaderVisibility, HeapRange... HeapRanges>
    requires (sizeof...(HeapRanges) >= 1)
    struct HeapBinding {
        constexpr static D3D12_DESCRIPTOR_HEAP_TYPE Type = HeapType;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static std::array<HeapRange, sizeof...(HeapRanges)> Ranges { HeapRanges... };
        constexpr static std::array<D3D12_DESCRIPTOR_RANGE, sizeof...(HeapRanges)> D3D12Ranges {
            D3D12_DESCRIPTOR_RANGE {
                .RangeType = HeapRanges.RangeType,
                .NumDescriptors = static_cast<UINT>(HeapRanges.DescriptorSize),
                .BaseShaderRegister = static_cast<UINT>(HeapRanges.BaseShaderReg),
                .RegisterSpace = static_cast<UINT>(HeapRanges.RegSpace),
                .OffsetInDescriptorsFromTableStart = static_cast<UINT>(HeapRanges.Offset)
            }...
        };
        using ArgType = D3D12_GPU_DESCRIPTOR_HANDLE;

        template<size_t I>
        constexpr static auto GetRange() {
            static_assert(I < sizeof...(HeapRanges), "HeapRange index out of bounds");
            return Ranges[I];
        }

        static D3D12_ROOT_PARAMETER MakeRootParam() {
            return {
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                .DescriptorTable = {
                    .NumDescriptorRanges = static_cast<UINT>(sizeof...(HeapRanges)),
                    .pDescriptorRanges = D3D12Ranges.data()
                },
                .ShaderVisibility = ShaderVisibility
            };
        }

        static void Bind(ID3D12GraphicsCommandList* cmd, UINT rootIndex, ArgType handle) {
            cmd->SetGraphicsRootDescriptorTable(rootIndex, handle);
        }
    };

    template<typename T, size_t ShaderReg, size_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    requires (sizeof(T) % 4 == 0)
    struct Const32BitBinding {
        constexpr static size_t Reg = ShaderReg;
        constexpr static size_t RegSpace = ShaderRegSpace;
        constexpr static D3D12_SHADER_VISIBILITY Visibility = ShaderVisibility;
        constexpr static UINT Num32BitValues = static_cast<UINT>(sizeof(T) / 4);
        using ArgType = const T&;

        static D3D12_ROOT_PARAMETER MakeRootParam() {
            return {
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
                .Constants = {
                    .ShaderRegister = static_cast<UINT>(ShaderReg),
                    .RegisterSpace = static_cast<UINT>(ShaderRegSpace),
                    .Num32BitValues = Num32BitValues
                },
                .ShaderVisibility = ShaderVisibility
            };
        }

        static void Bind(ID3D12GraphicsCommandList* cmd, UINT rootIndex, ArgType data) {
            cmd->SetGraphicsRoot32BitConstants(rootIndex, Num32BitValues, &data, 0);
        }
    };

    template<size_t N>
    struct FixedString {
        char value[N] {};

        constexpr FixedString(const char (&str)[N]) {
            std::copy_n(str, N, value);
        }

        constexpr const char* c_str() const {
            return value;
        }

        constexpr std::string_view view() const {
            return { value, N > 0 ? N - 1 : 0 };
        }
    };

    template<FixedString Semantic, DXGI_FORMAT Format, UINT SemanticIndex = 0, UINT Offset = D3D12_APPEND_ALIGNED_ELEMENT>
    struct IAElement {
        constexpr static FixedString Name = Semantic;
        constexpr static DXGI_FORMAT ElementFormat = Format;
        constexpr static UINT Index = SemanticIndex;
        constexpr static UINT ByteOffset = Offset;

        constexpr static D3D12_INPUT_ELEMENT_DESC MakeDesc(
            UINT slot,
            D3D12_INPUT_CLASSIFICATION slotClass,
            UINT stepRate
        ) {
            return {
                .SemanticName = Name.c_str(),
                .SemanticIndex = SemanticIndex,
                .Format = Format,
                .InputSlot = slot,
                .AlignedByteOffset = Offset,
                .InputSlotClass = slotClass,
                .InstanceDataStepRate = stepRate
            };
        }
    };

    template<
        UINT Slot,
        D3D12_INPUT_CLASSIFICATION SlotClass,
        UINT StepRate,
        typename... Elements
    >
    requires (sizeof...(Elements) >= 1)
    struct VertexSlotBinding {
        constexpr static UINT InputSlot = Slot;
        constexpr static D3D12_INPUT_CLASSIFICATION Classification = SlotClass;
        constexpr static UINT InstanceStepRate = StepRate;
        using ArgType = D3D12_VERTEX_BUFFER_VIEW;

        static void CollectElements(std::vector<D3D12_INPUT_ELEMENT_DESC>& out) {
            (out.push_back(Elements::MakeDesc(Slot, SlotClass, StepRate)), ...);
        }

        static void Bind(ID3D12GraphicsCommandList* cmd, const ArgType& vbv) {
            cmd->IASetVertexBuffers(Slot, 1, &vbv);
        }
    };

    template<UINT Slot, typename... Elements>
    using PerVertexSlot = VertexSlotBinding<Slot, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0, Elements...>;

    template<UINT Slot, UINT StepRate, typename... Elements>
    using PerInstanceSlot = VertexSlotBinding<Slot, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, StepRate, Elements...>;

    template<DXGI_FORMAT Format = DXGI_FORMAT_R32_UINT>
    struct IndexBufferBinding {
        constexpr static DXGI_FORMAT IndexFormat = Format;
        using ArgType = D3D12_INDEX_BUFFER_VIEW;

        static void CollectElements(std::vector<D3D12_INPUT_ELEMENT_DESC>&) {}

        static void Bind(ID3D12GraphicsCommandList* cmd, const ArgType& ibv) {
            cmd->IASetIndexBuffer(&ibv);
        }
    };

    template<typename... IABindings>
    struct GraphicsPipelineIADependencies {
        using StorageTuple = std::tuple<std::decay_t<typename IABindings::ArgType>...>;

        static std::vector<D3D12_INPUT_ELEMENT_DESC> BuildInputElements() {
            std::vector<D3D12_INPUT_ELEMENT_DESC> elements;
            (IABindings::CollectElements(elements), ...);
            return elements;
        }

        static void BindToCommandList(ID3D12GraphicsCommandList* cmd, const StorageTuple& storage) {
            [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                (IABindings::Bind(cmd, std::get<Is>(storage)), ...);
            }(std::index_sequence_for<IABindings...>{});
        }
    };

    template<typename... ResourceBindings>
    struct GraphicsPipelineResourceDependencies {
        using StorageTuple = std::tuple<std::decay_t<typename ResourceBindings::ArgType>...>;

        static std::vector<D3D12_ROOT_PARAMETER> BuildRootParams() {
            return { ResourceBindings::MakeRootParam()... };
        }

        static void BindToCommandList(ID3D12GraphicsCommandList* cmd, const StorageTuple& storage) {
            [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                (ResourceBindings::Bind(cmd, static_cast<UINT>(Is), std::get<Is>(storage)), ...);
            }(std::index_sequence_for<ResourceBindings...>{});
        }
    };

    struct StaticSamplerConfig {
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

    template<
        size_t ShaderReg,
        size_t ShaderRegSpace,
        StaticSamplerConfig Config = {},
        D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL
    >
    struct StaticSamplerBinding {
        constexpr static size_t Reg = ShaderReg;
        constexpr static size_t RegSpace = ShaderRegSpace;
        constexpr static StaticSamplerConfig SamplerConfig = Config;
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
        StaticSamplerConfig {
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
        StaticSamplerConfig {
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
        StaticSamplerConfig {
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
        StaticSamplerConfig {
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
        StaticSamplerConfig {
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
        StaticSamplerConfig {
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
        static std::vector<D3D12_STATIC_SAMPLER_DESC> BuildStaticSamplers() {
            return { StaticSamplerBindings::MakeStaticSamplerDesc()... };
        }
    };

    template<typename IADependencies, typename ResourceDependencies, typename StaticSamplerDependencies>
    struct GraphicsPipelineLayout;

    template<typename... IABindings, typename... ResourceBindings, typename... StaticSamplerBindings>
    struct GraphicsPipelineLayout<
        GraphicsPipelineIADependencies<IABindings...>,
        GraphicsPipelineResourceDependencies<ResourceBindings...>,
        GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>
    > {
        using IAStorage = typename GraphicsPipelineIADependencies<IABindings...>::StorageTuple;
        using ResourceStorage = typename GraphicsPipelineResourceDependencies<ResourceBindings...>::StorageTuple;

        static std::vector<D3D12_INPUT_ELEMENT_DESC> BuildInputElements() {
            return GraphicsPipelineIADependencies<IABindings...>::BuildInputElements();
        }

        static std::vector<D3D12_ROOT_PARAMETER> BuildRootParams() {
            return GraphicsPipelineResourceDependencies<ResourceBindings...>::BuildRootParams();
        }

        static std::vector<D3D12_STATIC_SAMPLER_DESC> BuildStaticSamplers() {
            return GraphicsPipelineStaticSamplerDependencies<StaticSamplerBindings...>::BuildStaticSamplers();
        }

        void BindIA(typename IABindings::ArgType... args) {
            ia_bindings_ = IAStorage { args... };
        }

        template<size_t I>
        const auto& GetIA() const {
            static_assert(I < sizeof...(IABindings), "IA binding index out of bounds");
            return std::get<I>(ia_bindings_);
        }

        const IAStorage& GetIAs() const {
            return ia_bindings_;
        }

        void BindResources(typename ResourceBindings::ArgType... args) {
            resources_ = ResourceStorage { args... };
        }

        template<size_t I>
        const auto& GetResource() const {
            static_assert(I < sizeof...(ResourceBindings), "Resource index out of bounds");
            return std::get<I>(resources_);
        }

        const ResourceStorage& GetResources() const {
            return resources_;
        }

        void ApplyIA(ID3D12GraphicsCommandList* cmd) const {
            GraphicsPipelineIADependencies<IABindings...>::BindToCommandList(cmd, ia_bindings_);
        }

        void ApplyResources(ID3D12GraphicsCommandList* cmd) const {
            GraphicsPipelineResourceDependencies<ResourceBindings...>::BindToCommandList(cmd, resources_);
        }

    private:
        IAStorage ia_bindings_ {};
        ResourceStorage resources_ {};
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
            if (pso) {
                list->SetPipelineState(pso.Get());
            }
            list->SetGraphicsRootSignature(signature.Get());
            bound.ApplyIA(list);
            bound.ApplyResources(list);
        }

        explicit GraphicsPipelineHandle(const GraphicsPipelineHandleStorage& storage)
            : GraphicsPipelineHandleStorage(storage) {
            if (layout_type != std::type_index(typeid(Layout))) {
                LFATAL("GraphicsPipelineHandle layout type mismatch: stored '{}', requested '{}'",
                    layout_type.name(), typeid(Layout).name());
            }
        }

        GraphicsPipelineHandle(DXDevice& device, const std::function<void(D3D12_GRAPHICS_PIPELINE_STATE_DESC&)>& desc_mod_fn) {
            layout_type = std::type_index(typeid(Layout));
            std::vector<D3D12_INPUT_ELEMENT_DESC> input_elements = Layout::BuildInputElements();
            std::vector<D3D12_ROOT_PARAMETER> root_params = Layout::BuildRootParams();
            std::vector<D3D12_STATIC_SAMPLER_DESC> static_samplers = Layout::BuildStaticSamplers();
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

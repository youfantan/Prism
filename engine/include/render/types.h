#pragma once

namespace Prism {
    enum class ResourceMemoryType {
        UPLOAD,
        REMOTE,
        READBACK,
    };

    enum class ResourceLifetimeType {
        PERSIST,
        TRANSIENT,
    };

    class Resource;
    using ResourceHandle = Resource*;

    struct VirtualResource {
        std::string alias;
        D3D12_RESOURCE_DESC desc;
        ResourceLifetimeType lifetime_type;
        ResourceMemoryType mem_type;
        uint64_t layers;
        ResourceHandle real_handle;

        bool operator==(const VirtualResource& other) const {
            return alias == other.alias;
        }
    };
    using VirtualResourceHandle = VirtualResource*;

    enum class ResourceAccess : uint8_t {
        READ,
        WRITE,
        READWRITE
    };

    struct ResourceUsage {
        D3D12_RESOURCE_STATES state;
        VirtualResourceHandle handle;
        ResourceAccess access;
    };

    enum class CopyType {
        UPLOAD,
        COPY,
        READBACK
    };

    template<typename RAMAlloc, typename ResAlloc>
    class ResourceManager;

    template<D3D12_DESCRIPTOR_HEAP_TYPE Type>
    class DescriptorsHeap;

    using TextureHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV>;
    using RTVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_RTV>;
    using DSVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_DSV>;


    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ConstantBufferBinding;

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadOnlySSBOBinding;

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadWriteSSBOBinding;

    template<uint64_t BaseShaderReg, uint64_t ShaderRegSpace, uint64_t HeapSize, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct TextureHeapBinding;

    template<FixedString Semantic, DXGI_FORMAT Format, uint32_t SemanticIndex, uint32_t Offset = D3D12_APPEND_ALIGNED_ELEMENT>
    struct IAElement;

    template<uint32_t Slot, D3D12_INPUT_CLASSIFICATION SlotClass, uint32_t StepRate, typename... Elements>
    requires (sizeof...(Elements) >= 1)
    struct VertexSlotBinding;

    template<UINT Slot, typename... Elements>
    using PerVertexSlotBinding = VertexSlotBinding<Slot, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0, Elements...>;

    template<UINT Slot, UINT StepRate, typename... Elements>
    using PerInstanceSlotBinding = VertexSlotBinding<Slot, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, StepRate, Elements...>;

    template<DXGI_FORMAT Format = DXGI_FORMAT_R32_UINT>
    struct IndexBufferBinding;

    struct RenderTargetElement {
        DXGI_FORMAT Format;

        constexpr RenderTargetElement(DXGI_FORMAT Format) : Format(Format) {}
    };

    template<RenderTargetElement... RTElements>
    requires (sizeof...(RTElements) <= D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT)
    struct RenderTargetBinding;

    template<DXGI_FORMAT DSFormat>
    struct DepthStencilBinding;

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
    struct StaticSamplerBinding;

    template<typename TargetDependencies, typename IADependencies, typename ResourceDependencies, typename StaticSamplerDependencies>
    struct GraphicsPipelineBindings {};

    struct GraphicsPipelineStorage {
        ID3D12PipelineState* pso;
        ID3D12RootSignature* signature;
    };

    struct GraphicsProgram;
    using GraphicsProgramHandle = GraphicsProgram*;

    template<typename Bindings>
    struct GraphicsDrawcall;

    class GraphicsPipelineManager;


    struct UniCommandList;
    struct UniGraphicsCommandList;

    class UniGraphicsCommandTranspilerD3D12;
}
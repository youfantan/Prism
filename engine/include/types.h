#pragma once

#include <array>

#include "base.h"
#include "utils.h"


namespace Prism {
    class RenderGraph;

    enum class ResourceMemoryType;
    enum class ResourceLifetimeType : uint8_t;
    enum class UniResourceStates : uint32_t;
    enum class UniResourceAccess : uint8_t;
    enum class CopyType : uint8_t;

    class ResourceManager;

    struct UploadRingBuffer;
    enum class ResidencyState : uint8_t;
    struct ResidencyLoadAssets;
    struct ResidencyUploadAssets;
    class ResidencyManager;

    struct VirtualResource;
    using VirtualResourceHandle = VirtualResource*;



    template<D3D12_DESCRIPTOR_HEAP_TYPE Type>
    class DescriptorsHeap;
    using RTVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_RTV>;
    using DSVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_DSV>;

    class BindlessHeap;


    enum class UniLoadOp : uint8_t;
    enum class UniStoreOp : uint8_t;
    enum class UniPrimitiveTopology : uint8_t;
    enum class UniIndexFormat : uint8_t;

    struct UniResourceTransitionBarrier;
    struct UniColorAttachment;
    struct UniDepthStencilAttachment;
    struct UniViewport;
    struct UniRect;
    struct UniVertexBufferBinding;
    struct UniBufferCopyRegion;
    struct UniTextureCopyRegion;

    struct UniCommandList;
    struct UniGraphicsCommandList;
    struct UniCopyCommandList;
    struct UniComputeCommandList;
    template<typename CommandListType>
    struct UniCommandTranspilerD3D12;
    class UniGraphicsCommandTranspilerD3D12;
    class UniCopyCommandTranspilerD3D12;



    template<typename UniCommandListType>
    requires (std::is_same_v<UniCommandListType, UniGraphicsCommandList> ||
        std::is_same_v<UniCommandListType, UniCopyCommandList> ||
        std::is_same_v<UniCommandListType, UniComputeCommandList>)
    class CommandQueue;
    using GraphicsCommandQueue = CommandQueue<UniGraphicsCommandList>;
    using CopyCommandQueue = CommandQueue<UniCopyCommandList>;
    using ComputeCommandQueue = CommandQueue<UniComputeCommandList>;



    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ConstantBufferBinding;
    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadOnlySSBOBinding;
    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadWriteSSBOBinding;
    template<D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct BindlessHeapBinding;
    template<typename T, uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    requires (sizeof(T) > 0 && sizeof(T) % 4 == 0 && std::is_trivially_copyable_v<T>)
    struct Const32BitsBinding;
    template<fixed_string_view Semantic, DXGI_FORMAT Format, uint32_t SemanticIndex, uint32_t Offset = D3D12_APPEND_ALIGNED_ELEMENT>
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
    struct StaticSamplerDesc;
    template<typename TargetDependencies, typename IADependencies, typename ResourceDependencies, typename StaticSamplerDependencies>
    struct GraphicsPipelineBindings {};
    struct GraphicsPipelineStorage {
        ID3D12PipelineState* pso;
        ID3D12RootSignature* signature;
    };
    struct GraphicsPSO;
    using GraphicsPSOHandle = GraphicsPSO*;
    class GraphicsPipelineManager;



    using copy_mask_t = uint64_t;
}

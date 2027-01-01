#pragma once

#include "base.h"
#include "utils.h"

namespace Prism {
    constexpr static uint32_t kMaxLayers = 3;

    class RenderGraph;

    enum class ResourceMemoryType;
    enum class ResourceLifetimeType : uint8_t;
    enum class UniResourceAccess : uint8_t;
    enum class CopyType : uint8_t;

    struct VirtualResource;
    using VirtualResourceHandle = VirtualResource*;
    struct PersistResource;
    using PersistResourceHandle = PersistResource*;
    struct TransientResource;
    using TransientResourceHandle = TransientResource*;
    struct ResidentResource;
    using ResidentResourceHandle = ResidentResource*;

    enum class UniResourceStates : uint32_t {
        UNDEFINED = 0,
        COMMON = 1u << 0,
        /* ReadOnly States */
        VERTEX_BUFFER = 1u << 1,
        INDEX_BUFFER = 1u << 2,
        CONSTANT_BUFFER = 1u << 3,
        INDIRECT_DRAW = 1u << 4,
        PIXEL_SHADER_RESOURCES = 1u << 5,
        NON_PIXEL_SHADER_RESOURCES = 1u << 6,
        COMPUTE_SHADER_RESOURCE = 1u << 7,
        DEPTH_READ = 1u << 8,
        COPY_SOURCE = 1u << 9,
        RESOLVE_SOURCE = 1u << 10,
        ACCELERATION_STRUCTURE_READ = 1u << 11,
        /* WriteOnly States */
        RENDER_TARGET = 1u << 16,
        DEPTH_WRITE = 1u << 17,
        GRAPHICS_UAV = 1u << 18,
        COMPUTE_UAV = 1u << 19,
        COPY_DESTINATION = 1u << 20,
        RESOLVE_DESTINATION = 1u << 21,
        PRESENT = 1u << 22,
        ACCELERATION_STRUCTURE_WRITE = 1u << 23,
    };

    struct UniResourceTransitionBarrier {
        UniResourceStates before;
        UniResourceStates after;
        VirtualResourceHandle ref_resource;
    };

    struct UniResourceAliasingBarrier {
        VirtualResourceHandle before;
        VirtualResourceHandle after;
    };

    constexpr UniResourceStates operator|(UniResourceStates a, UniResourceStates b) noexcept { return static_cast<UniResourceStates>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b)); }
    constexpr UniResourceStates operator&(UniResourceStates a, UniResourceStates b) noexcept { return static_cast<UniResourceStates>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b)); }
    constexpr UniResourceStates operator~(UniResourceStates a) noexcept { return static_cast<UniResourceStates>(~static_cast<uint32_t>(a)); }
    constexpr UniResourceStates& operator|=(UniResourceStates& a, UniResourceStates b) noexcept { return a = a | b; }
    constexpr bool HasAnyState(UniResourceStates s, UniResourceStates mask) noexcept { return (static_cast<uint32_t>(s) & static_cast<uint32_t>(mask)) != 0; }

    class PersistResourceManager;
    class TransientResourceManager;
    class ResidentResourceManager;

    class GraphicsEngine;
    class DMACopyEngine;
    class FileSource;
    class StreamingAssetsManager;

    struct UploadRingBuffer;
    enum class ResidencyState : uint8_t;
    struct ResidencyLoadAssets;
    struct ResidencyUploadAssets;
    class ResidencyManager;



    template<D3D12_DESCRIPTOR_HEAP_TYPE Type>
    requires (Type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV || Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV)
    class DescriptorHeap;
    using RTVHeap = DescriptorHeap<D3D12_DESCRIPTOR_HEAP_TYPE_RTV>;
    using DSVHeap = DescriptorHeap<D3D12_DESCRIPTOR_HEAP_TYPE_DSV>;

    class BindlessHeap;


    enum class UniLoadOp : uint8_t;
    enum class UniStoreOp : uint8_t;
    enum class UniPrimitiveTopology : uint8_t;
    enum class UniIndexFormat : uint8_t;

    struct UniColorAttachment;
    struct UniDepthStencilAttachment;
    struct UniViewport;
    struct UniRect;
    struct UniVertexBufferBinding;
    struct UniBufferCopyRegion;
    struct UniTextureCopyRegion;
    struct UniBLASBuildDesc;
    struct UniTLASBuildDesc;

    struct UniCommandList;
    struct UniGraphicsCommandList;
    struct UniCopyCommandList;
    struct UniComputeCommandList;
    template<typename CommandListType>
    struct UniCommandTranspilerD3D12;
    class UniGraphicsCommandTranspilerD3D12;
    class UniCopyCommandTranspilerD3D12;
    class UniComputeCommandTranspilerD3D12;



    template<typename UniCommandListType>
    requires (std::is_same_v<UniCommandListType, UniGraphicsCommandList> ||
        std::is_same_v<UniCommandListType, UniCopyCommandList> ||
        std::is_same_v<UniCommandListType, UniComputeCommandList>)
    class CommandQueue;
    using GraphicsCommandQueue = CommandQueue<UniGraphicsCommandList>;
    using CopyCommandQueue = CommandQueue<UniCopyCommandList>;
    using ComputeCommandQueue = CommandQueue<UniComputeCommandList>;



    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct ConstantBufferBinding;
    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct ReadOnlySSBOBinding;
    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct ReadWriteSSBOBinding;
    template<D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
    struct BindlessHeapBinding;
    template<typename T, uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL>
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
    template<typename ResourceDependencies, typename StaticSamplerDependencies>
    struct ComputePipelineBindings {};
    struct GraphicsPipelineStorage {
        ID3D12PipelineState* pso;
        ID3D12RootSignature* signature;
    };
    struct ComputePipelineStorage {
        ID3D12PipelineState* pso;
        ID3D12RootSignature* signature;
    };
    struct GraphicsPSO;
    using GraphicsPSOHandle = GraphicsPSO*;
    class GraphicsPipelineManager;
    struct ComputePSO;
    using ComputePSOHandle = ComputePSO*;
    class ComputePipelineManager;



    using copy_mask_t = uint64_t;
}

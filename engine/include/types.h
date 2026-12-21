#pragma once

#include <bit>

#include "base.h"
#include "utils.h"
#include <optional>


namespace Prism {
    enum class ResourceMemoryType {
        UPLOAD,
        REMOTE,
        READBACK,
        HOSTED_REMOTE,
    };

    constexpr bool IsRemoteMemory(ResourceMemoryType mt) noexcept {
        return mt == ResourceMemoryType::REMOTE || mt == ResourceMemoryType::HOSTED_REMOTE;
    }

    enum class ResourceLifetimeType {
        PERSIST,
        TRANSIENT,
    };

    class Resource;
    using ResourceHandle = Resource*;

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
        /* WriteOnly States */
        RENDER_TARGET = 1u << 16,
        DEPTH_WRITE = 1u << 17,
        GRAPHICS_UAV = 1u << 18,
        COMPUTE_UAV = 1u << 19,
        COPY_DESTINATION = 1u << 20,
        RESOLVE_DESTINATION = 1u << 21,
        PRESENT = 1u << 22,
    };

    enum class UniResourceAccess {
        NONE,
        READ,
        WRITE,
        READWRITE
    };

    struct VirtualResource {
        std::string alias;
        D3D12_RESOURCE_DESC desc;
        ResourceLifetimeType lifetime_type;
        ResourceMemoryType mem_type;
        uint64_t layers;
        std::vector<UniResourceStates> track_states;
        ResourceHandle real_handle;
        std::optional<D3D12_CLEAR_VALUE> clear_value;

        VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lt, ResourceMemoryType mt, uint64_t layers, UniResourceStates create_states, ResourceHandle real, std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt)
            : alias(alias), desc(desc), lifetime_type(lt), mem_type(mt), layers(layers), track_states(layers), real_handle(real), clear_value(clear_value) {
            for (auto& state : track_states) state = create_states;
        }

        VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc, ResourceLifetimeType lt, ResourceMemoryType mt, uint64_t layers, UniResourceStates create_states, std::optional<D3D12_CLEAR_VALUE> clear_value = std::nullopt)
            : VirtualResource(alias, desc, lt, mt, layers, create_states, nullptr, clear_value) {
        }

        VirtualResource(const std::string& alias)
            : VirtualResource(alias, {}, {}, {}, 1, {}, nullptr) {}

        UniResourceStates& GetTrackStates(uint64_t i) {
            return track_states[layers == 1 ? 0 : i];
        }

        bool operator==(const VirtualResource& other) const {
            return alias == other.alias;
        }
    };
    using VirtualResourceHandle = VirtualResource*;

    struct UniResourceBarrier {
        UniResourceStates before;
        UniResourceStates after;
        VirtualResourceHandle ref_resource;
    };

    enum class CopyType {
        UPLOAD,
        COPY,
        READBACK
    };

    class ResourceManager;

    template<D3D12_DESCRIPTOR_HEAP_TYPE Type>
    class DescriptorsHeap;

    using TextureHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV>;
    using RTVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_RTV>;
    using DSVHeap = DescriptorsHeap<D3D12_DESCRIPTOR_HEAP_TYPE_DSV>;


    enum class UniLoadOp : uint8_t { LOAD, CLEAR, DONT_CARE };
    enum class UniStoreOp : uint8_t { STORE, DONT_CARE };

    enum class UniPrimitiveTopology : uint8_t {
        POINT_LIST,
        LINE_LIST,
        LINE_STRIP,
        TRIANGLE_LIST,
        TRIANGLE_STRIP,
    };

    enum class UniIndexFormat : uint8_t { UINT16, UINT32 };

    struct UniColorAttachment {
        RTVHeap* heap {};
        uint64_t handle {};
        UniLoadOp load_op { UniLoadOp::LOAD };
        UniStoreOp store_op { UniStoreOp::STORE };
        float clear_color[4] { 0.0f, 0.0f, 0.0f, 1.0f };
    };

    struct UniDepthStencilAttachment {
        DSVHeap* heap {};
        uint64_t handle {};
        UniLoadOp depth_load_op { UniLoadOp::LOAD };
        UniStoreOp depth_store_op { UniStoreOp::STORE };
        UniLoadOp stencil_load_op { UniLoadOp::DONT_CARE };
        UniStoreOp stencil_store_op { UniStoreOp::DONT_CARE };
        float clear_depth { 1.0f };
        uint8_t clear_stencil { 0 };
        UniResourceStates states { UniResourceStates::DEPTH_WRITE };
    };

    struct UniViewport {
        float x {}, y {}, width {}, height {};
        float min_depth { 0.0f }, max_depth { 1.0f };
    };

    struct UniRect {
        int32_t left {}, top {}, right {}, bottom {};
    };

    struct UniVertexBufferBinding {
        VirtualResourceHandle handle {};
        uint64_t offset {};
        uint32_t size {};
        uint32_t stride {};
        UniResourceStates states { UniResourceStates::VERTEX_BUFFER };
    };

    struct UniBufferCopyRegion {
        VirtualResourceHandle src {};
        VirtualResourceHandle dst {};
        uint64_t src_offset {};
        uint64_t dst_offset {};
        uint64_t size {};
        uint64_t copy_mask {};
    };

    struct UniTextureCopyRegion {
        VirtualResourceHandle src {};
        VirtualResourceHandle dst {};
        uint32_t src_subresource {}, dst_subresource {};
        uint32_t src_x {}, src_y {}, src_z {};
        uint32_t dst_x {}, dst_y {}, dst_z {};
        uint32_t width {}, height {}, depth {};
        uint64_t buffer_offset {};
        uint64_t copy_mask {};
    };

    enum class UniDataFormat {
        R16_FLOAT,
        R32_FLOAT,
        D32_FLOAT,
        R8G8B8A8_UNORM,
        R8G8B8A8_UNORM_SRGB,
        R8G8B8A8_UINT,
        R16G16B16A16_FLOAT,
        BC4_UNORM,
        BC5_UNORM,
        BC7_UNORM,
        BC7_UNORM_SRGB,
    };

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ConstantBufferBinding;

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadOnlySSBOBinding;

    template<uint32_t BaseShaderReg, uint32_t ShaderRegSpace, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct ReadWriteSSBOBinding;

    template<uint64_t BaseShaderReg, uint64_t ShaderRegSpace, uint64_t HeapSize, D3D12_SHADER_VISIBILITY ShaderVisibility>
    struct TextureHeapBinding;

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
    struct UniCopyCommandList;
    struct UniComputeCommandList;

    template<typename UniCommandListType>
    requires (std::is_same_v<UniCommandListType, UniGraphicsCommandList> ||
        std::is_same_v<UniCommandListType, UniCopyCommandList> ||
        std::is_same_v<UniCommandListType, UniComputeCommandList>)
    class CommandQueue;

    class UniGraphicsCommandTranspilerD3D12;
    class UniCopyCommandTranspilerD3D12;

    using copy_mask_t = uint64_t;

    static bool CopyMaskX(copy_mask_t mask, uint64_t i) {
        return (mask & (1ull << i)) != 0;
    }

    static uint64_t CopyMaskTotal(copy_mask_t mask) {
        return static_cast<uint64_t>(std::popcount(mask));
    }

    template<typename Rp>
    requires (requires(const Rp& rp, uint64_t i)
    {
        rp(i);
    })
    static void ApplyCopyMask(copy_mask_t mask, const Rp& pred) {
        for (uint64_t i = 0; i < 64; ++i) {
            if (CopyMaskX(mask, i)) {
                pred(i);
            }
        }
    }
}

#include "../../include/render/resource.h"
#include "../../include/types.h"

namespace Prism {
    VirtualResource::VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc,
        ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type, uint32_t layers,
        UniResourceStates initial_states, std::optional<D3D12_CLEAR_VALUE>&& clear_value)
        : alias(alias), desc(desc), lifetime_type(lifetime_type), mem_type(mem_type), clear_value(std::move(clear_value)), layers(layers),
          track_states(union_init_array<kMaxLayers>(initial_states)), d3d12_resources {}, instanced(false),
          graphics_fence_values {}, copy_fence_values {}, compute_fence_values {} {}

    VirtualResource::VirtualResource(const std::string& alias, const D3D12_RESOURCE_DESC& desc,
        ResourceLifetimeType lifetime_type, ResourceMemoryType mem_type, uint32_t layers, UniResourceStates initial_states,
        const std::vector<ID3D12Resource*>& r)
        : alias(alias), desc(desc), lifetime_type(lifetime_type), mem_type(mem_type), clear_value(std::nullopt), layers(layers),
          track_states(union_init_array<kMaxLayers>(initial_states)), d3d12_resources(vector_to_array<ID3D12Resource*, kMaxLayers>(r)),
          instanced(true), graphics_fence_values {}, copy_fence_values {}, compute_fence_values {} {}

    VirtualResource::VirtualResource(const std::string& alias)
        : VirtualResource(alias, {}, ResourceLifetimeType::TRANSIENT, ResourceMemoryType::UPLOAD, 0) {}

    UniResourceStates& VirtualResource::GetTrackStates(uint32_t i) { return track_states[layers == 1 ? 0 : i]; }
    const UniResourceStates& VirtualResource::GetTrackStates(uint32_t i) const { return track_states[layers == 1 ? 0 : i]; }
    uint64_t VirtualResource::GetGraphicsFenceValue(uint32_t i) const { return graphics_fence_values[layers == 1 ? 0 : i].load(); }
    uint64_t VirtualResource::GetCopyFenceValue(uint32_t i) const { return copy_fence_values[layers == 1 ? 0 : i].load(); }
    uint64_t VirtualResource::GetComputeFenceValue(uint32_t i) const { return compute_fence_values[layers == 1 ? 0 : i].load(); }
    void VirtualResource::SetGraphicsFenceValue(uint64_t val, uint32_t i) { graphics_fence_values[layers == 1 ? 0 : i].store(val); }
    void VirtualResource::SetCopyFenceValue(uint64_t val, uint32_t i) { copy_fence_values[layers == 1 ? 0 : i].store(val); }
    void VirtualResource::SetComputeFenceValue(uint64_t val, uint32_t i) { compute_fence_values[layers == 1 ? 0 : i].store(val); }
    ID3D12Resource* VirtualResource::GetResourcePtr(uint32_t layer) { return d3d12_resources[layers == 1 ? 0 : layer]; }
    const ID3D12Resource* VirtualResource::GetResourcePtr(uint32_t layer) const { return d3d12_resources[layers == 1 ? 0 : layer]; }
    void* VirtualResource::GetMapped(uint32_t layer) const { return mapped[layers == 1 ? 0 : layer]; }
    bool VirtualResource::Instanced() const { return instanced; }
    VirtualResource::operator bool() const { return instanced; }
    bool VirtualResource::operator==(const VirtualResource& other) const { return alias == other.alias; }
}


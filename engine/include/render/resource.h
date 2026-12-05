#pragma once

#include <bitset>
#include <functional>
#include <string>
#include <vector>

#include "framework.h"
#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"

namespace Prism
{
    class ResourceAllocator;

    enum class ResourceMemoryType {
        RAM,
        GRAM
    };

    class Resource {
        friend ResourceAllocator;
        D3D12_RESOURCE_DESC create_desc;
        ResourceMemoryType memtype;
        std::vector<ComPtr<ID3D12Resource>> resource_handles;
        uint64_t render_fence_value {};
        uint64_t compute_fence_value {};
        uint64_t copy_fence_value {};
        uint32_t layers;
        std::string alias;

    public:
        Resource(const D3D12_RESOURCE_DESC& desc, ResourceMemoryType memtype,
            std::vector<ComPtr<ID3D12Resource>>&& handles, const std::string& alias) :
        create_desc(desc), memtype(memtype), resource_handles(std::move(handles)),
        layers(resource_handles.size()), alias(alias) {

        }
        Resource(const Resource& other) = delete;
        Resource(Resource&& other)  noexcept : create_desc(other.create_desc), memtype(other.memtype),
        resource_handles(std::move(other.resource_handles)), render_fence_value(other.render_fence_value),
        compute_fence_value(other.compute_fence_value), copy_fence_value(other.copy_fence_value),
        layers(other.layers), alias(std::move(other.alias)) {

        }
        Resource& operator=(const Resource&) = delete;
        Resource& operator=(Resource&& other) noexcept {
            if (this == &other) return *this;
            create_desc = other.create_desc;
            memtype = other.memtype;
            resource_handles = std::move(other.resource_handles);
            render_fence_value = other.render_fence_value;
            compute_fence_value = other.compute_fence_value;
            copy_fence_value = other.copy_fence_value;
            layers = other.layers;
            alias = std::move(other.alias);
            return *this;
        }

        bool Invalid() const {
            return resource_handles.empty();
        }

        ComPtr<ID3D12Resource> operator[](uint64_t i) {
            if (i >= resource_handles.size()) {
                LFATAL("cannot get the resource (alias '{}') at index {}: out of bounds", alias, i);
            }
            return resource_handles[i];
        }

        ~Resource();
    };

    using ResourceHandle = Resource*;

    class ResourceAllocator {
        struct GCContext {
            std::mutex mtx;
            std::vector<Resource> dying_resources;
        };

        std::function<void(void*)> GCThread = [](void* p) {
            auto* context = static_cast<GCContext*>(p);
        };

        std::vector<Resource> resources_;
        uint64_t unique_ids_ {};

        uint64_t AllocateUniqueId() {
            return unique_ids_++;
        }
    public:

        ResourceAllocator() {

        }

    };


    class ResourceMap {

    };
}

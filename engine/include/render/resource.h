#pragma once

#include <functional>
#include <string>
#include <vector>

#include "../base.h"
#include "../microtrace.h"

namespace Prism
{
    class ResourceAllocator;

    struct Resource {
        std::vector<ComPtr<ID3D12Resource>> resource_handles {};
        std::string alias {};
        ResourceAllocator* allocator {};

    public:
        Resource() = default;
        Resource(std::vector<ComPtr<ID3D12Resource>>&& r, std::string&& a, ResourceAllocator* ra)
        : resource_handles(std::move(r)), alias(std::move(a)), allocator(ra) {

        }
        Resource(const Resource& other);
        Resource(Resource&& other) noexcept;
        Resource& operator=(const Resource&);
        Resource& operator=(Resource&&) noexcept;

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

    class ResourceAllocator {
        struct GCContext {
            std::mutex mtx;
            std::vector<Resource> dying_resources;
        };

        std::function<void(void*)> GCThread = [](void* p) {
            auto* context = static_cast<GCContext*>(p);
        };

        ResourceAllocator() {
        }
    };

    class DescriptorsHeap {

    };

    class ResourceMap {

    };
}

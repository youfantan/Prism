#pragma once

#include "../base.h"
#include "../types.h"

namespace Prism {
    constexpr static uint32_t kInvalidU32 = std::numeric_limits<uint32_t>::max();

    enum class AlphaMode : uint16_t {
        A_OPAQUE = 0, // Fuck microsoft
        A_MASK = 1,
        A_BLEND = 2,
    };

    /* GPU side SSBO bindings */

    struct PrimitiveDesc {
        /* Basic Attributes */
        uint32_t pos_offset { kInvalidU32 };
        uint32_t normal_offset { kInvalidU32 };
        uint32_t tangent_offset { kInvalidU32 };
        uint32_t uv0_offset { kInvalidU32 };
        uint32_t uv1_offset { kInvalidU32 };
        uint32_t color0_offset { kInvalidU32 };
        uint32_t material_index { kInvalidU32 };
        /* Optional Attributes */
        uint32_t color1_offset { kInvalidU32 };
        uint32_t uv2_offset { kInvalidU32 };
        uint32_t uv3_offset { kInvalidU32 };
        float _padding[2];
    };

    struct MaterialDesc {
        uint32_t base_color_image_index { kInvalidU32 };
        uint32_t base_color_image_sampler_index { 0 };
        uint32_t base_color_texcoord_index { 0 };
        uint32_t metallic_roughness_image_index { kInvalidU32 };
        uint32_t metallic_roughness_image_sampler_index { 0 };
        uint32_t metallic_roughness_texcoord_index { 0 };
        uint32_t normal_image_index { kInvalidU32 };
        uint32_t normal_image_sampler_index { 0 };
        uint32_t normal_texcoord_index { 0 };
        uint32_t occlusion_image_index { kInvalidU32 };
        uint32_t occlusion_image_sampler_index { 0 };
        uint32_t occlusion_texcoord_index { 0 };
        uint32_t emissive_image_index { kInvalidU32 };
        uint32_t emissive_image_sampler_index { 0 };
        uint32_t emissive_texcoord_index { 0 };
        uint32_t alpha_mode { static_cast<uint32_t>(AlphaMode::A_OPAQUE) };
        uint32_t double_sided { 0 };
        Vec4DFP32 base_color_factor { 1.0f, 1.0f, 1.0f, 1.0f };
        Vec3DFP32 emissive_factor { 0.0f, 0.0f, 0.0f };
        float emissive_strength { 1.0f };
        float metallic_factor { 1.0f };
        float roughness_factor { 1.0f };
        float normal_scale { 1.0f };
        float occlusion_strength { 1.0f };
        float alpha_cutoff { 0.5f };
        float _padding[2] {};
    };

    /* CPU side constant bindings */

    struct PrismModelSerialize {
        using PrismModelDesc = struct PrismModelDesc {
            char magic[6] { 'P', 'R', 'I', 'S', 'M', 0x00 };
            char name[32];
            uint16_t version;
            uint32_t image_desc_count;
            uint32_t sampler_desc_count;
            uint32_t material_desc_count;
            uint32_t drawable_primitive_count;
            uint32_t drawable_instance_count;
            uint32_t image_buffer_offset;
            uint32_t image_buffer_length;
            uint32_t vertex_buffer_offset;
            uint32_t vertex_buffer_length;
            uint32_t index_buffer_offset;
            uint32_t index_buffer_length;
        };

        using PrismModelImageDesc = struct PrismModelImageDesc {
            UniDataFormat format;
            uint16_t mip_count;
            uint32_t width;
            uint32_t height;
            uint32_t length;
            uint32_t offset;
        };

        using PrismModelSamplerDesc = struct {
            enum class Filter : uint32_t {
                NEAREST,
                LINEAR,
                NEAREST_MIPMAP_NEAREST,
                LINEAR_MIPMAP_NEAREST,
                NEAREST_MIPMAP_LINEAR,
                LINEAR_MIPMAP_LINEAR,
                FILTER_SIZE,
            };

            enum class Wrap : uint32_t {
                REPEAT,
                CLAMP_TO_EDGE,
                MIRRORED_REPEAT,
                WRAP_SIZE
            };

            Filter mag;
            Filter min;
            Wrap wrap_s;
            Wrap wrap_t;
        };

        using PrismModelMaterialDesc = MaterialDesc;

        using PrismModelPrimitiveDesc = struct PrismModelPrimitive {
            PrimitiveDesc primitive_desc;
            uint32_t indices_offset;
            uint32_t indices_count;
            Mat4DFP32 transform;
        };

        using PrismModelInstanceDesc = struct {
            uint64_t instance_id;
            uint32_t primitives_count;
        };
    };

    class PrismModelLoader {
    public:
        struct Model {
            struct Primitive {
                PrimitiveDesc primitive_desc;
                uint32_t indices_offset;
                uint32_t indices_count;
                Mat4DFP32 transform;
            };

            struct Sampler {
                enum class Filter : uint32_t {
                    NEAREST,
                    LINEAR,
                    NEAREST_MIPMAP_NEAREST,
                    LINEAR_MIPMAP_NEAREST,
                    NEAREST_MIPMAP_LINEAR,
                    LINEAR_MIPMAP_LINEAR,
                    FILTER_SIZE,
                };

                enum class Wrap : uint32_t {
                    REPEAT,
                    CLAMP_TO_EDGE,
                    MIRRORED_REPEAT,
                    WRAP_SIZE
                };

                Filter mag;
                Filter min;
                Wrap wrap_s;
                Wrap wrap_t;
            };

            struct Instance {
                std::vector<Primitive> primitives;
                uint64_t id;
            };

            struct Image {
                UniDataFormat format;
                uint16_t mip_count;
                uint32_t width;
                uint32_t height;
                ByteBufferSpanView buffer;
            };

            std::string name;
            FixedByteBuffer model_buffer;
            std::vector<Image> images;
            std::vector<Sampler> samplers;
            std::vector<MaterialDesc> materials;
            std::vector<Instance> instances;
            ByteBufferSpanView vertex_buffer;
            ByteBufferSpanView index_buffer;
        };
    private:
        BufferAllocator& allocator_;


    public:
        PrismModelLoader(BufferAllocator& allocator) : allocator_(allocator) {}

        Model LoadModel(const std::string& path) {
            auto model_buffer_opt = ReadFileIntoBuffer(allocator_, path);
            if (!model_buffer_opt) LFATAL("Failed while loading model {}: file not exists", path);
            ByteBufferInputStream model_view(model_buffer_opt.value(), 0, path);
            const auto desc = model_view.Fetch<PrismModelSerialize::PrismModelDesc>();
            auto image_desc = model_view.FetchVector<PrismModelSerialize::PrismModelImageDesc>(desc.image_desc_count);
            auto sampler_desc = model_view.FetchVector<Model::Sampler>(desc.sampler_desc_count);
            auto material_desc = model_view.FetchVector<PrismModelSerialize::PrismModelMaterialDesc>(desc.material_desc_count);
            auto primitive_desc = model_view.FetchVector<PrismModelSerialize::PrismModelPrimitiveDesc>(desc.drawable_primitive_count);
            auto instance_desc = model_view.FetchVector<PrismModelSerialize::PrismModelInstanceDesc>(desc.drawable_instance_count);
            std::vector<Model::Instance> instances(instance_desc.size());
            for (uint64_t current_instance_idx = 0, i = 0; i < instances.size(); ++i) {
                instances[i].id = instance_desc[i].instance_id;
                instances[i].primitives.resize(instance_desc[i].primitives_count);
                for (uint64_t j = 0; j < instance_desc[i].primitives_count; ++j) {
                    instances[i].primitives[j] = {
                        .primitive_desc = primitive_desc[current_instance_idx + j].primitive_desc,
                        .indices_offset = primitive_desc[current_instance_idx + j].indices_offset,
                        .indices_count = primitive_desc[current_instance_idx + j].indices_count,
                        .transform = primitive_desc[current_instance_idx + j].transform
                    };
                }
                current_instance_idx += instance_desc[i].primitives_count;
            }
            ByteBufferSpanView image_buffer(model_buffer_opt.value(), desc.image_buffer_offset, desc.image_buffer_length);
            ByteBufferSpanView vertex_buffer(model_buffer_opt.value(), desc.vertex_buffer_offset, desc.vertex_buffer_length);
            ByteBufferSpanView index_buffer(model_buffer_opt.value(), desc.index_buffer_offset, desc.index_buffer_length);
            std::vector<Model::Image> images;
            images.reserve(image_desc.size());
            for (auto& i : image_desc) {
                images.emplace_back(i.format, i.mip_count, i.width, i.height, image_buffer.Subspan(i.offset, i.length));
            }
            return {
                .name = desc.name,
                .model_buffer = std::move(model_buffer_opt.value()),
                .images = images,
                .samplers = sampler_desc,
                .materials = material_desc,
                .instances = instances,
                .vertex_buffer = vertex_buffer,
                .index_buffer = index_buffer
            };
        }


    };


}
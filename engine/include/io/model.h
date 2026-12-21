#pragma once

#include "image.h"
#include "../base.h"

namespace Prism {
    constexpr static uint32_t kInvalidOffset = std::numeric_limits<uint32_t>::max();
    constexpr static int32_t kInvalidIndex = -1;
    constexpr static int32_t kDefaultIndex = 0;

    enum class AlphaMode : uint32_t {
        A_OPAQUE = 0, // Fuck microsoft
        A_MASK = 1,
        A_BLEND = 2,
    };
    /* GPU side SSBO bindings */
    struct PrimitiveDesc {
        /* Basic Attributes */
        uint32_t pos_offset { kInvalidOffset };
        uint32_t normal_offset { kInvalidOffset };
        uint32_t tangent_offset { kInvalidOffset };
        uint32_t uv0_offset { kInvalidOffset };
        uint32_t uv1_offset { kInvalidOffset };
        uint32_t color0_offset { kInvalidOffset };
        uint32_t material_index { kInvalidOffset };
        /* Optional Attributes */
        uint32_t color1_offset { kInvalidOffset };
        uint32_t uv2_offset { kInvalidOffset };
        uint32_t uv3_offset { kInvalidOffset };
    };

    struct MaterialDesc {
        int32_t base_color_texture_index { kInvalidIndex };
        int32_t base_color_texture_sampler_index { kInvalidIndex };
        int32_t metallic_roughness_texture_index { kInvalidIndex };
        int32_t metallic_roughness_texture_sampler_index { kInvalidIndex };
        int32_t normal_texture_index { kInvalidIndex };
        int32_t normal_texture_sampler_index { kInvalidIndex };
        int32_t occlusion_texture_index { kInvalidIndex };
        int32_t occlusion_texture_sampler_index { kInvalidIndex };
        int32_t emissive_texture_index { kInvalidIndex };
        int32_t emissive_texture_sampler_index { kInvalidIndex };

        uint32_t base_color_texcoord_index { kDefaultIndex };
        uint32_t metallic_roughness_texcoord_index { kDefaultIndex };
        uint32_t normal_texcoord_index { kDefaultIndex };
        uint32_t occlusion_texcoord_index { kDefaultIndex };
        uint32_t emissive_texcoord_index { kDefaultIndex };
        uint32_t alpha_mode { static_cast<uint32_t>(AlphaMode::A_OPAQUE) };

        Vec4DFP32 base_color_factor { 1.0f, 1.0f, 1.0f, 1.0f };
        Vec4DFP32 emissive_factor { 0.0f, 0.0f, 0.0f, 1.0f };

        float metallic_factor { 1.0f };
        float roughness_factor { 1.0f };
        float normal_scale { 1.0f };
        float occlusion_strength { 1.0f };

        float alpha_cutoff { 0.5f };
        uint32_t double_sided { 0 };
        uint32_t _pad[2] {};
    };

    struct SamplerDesc {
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

        Filter mag { Filter::LINEAR };
        Filter min { Filter::LINEAR_MIPMAP_LINEAR };
        Wrap wrap_s { Wrap::REPEAT };
        Wrap wrap_t { Wrap::REPEAT };
    };

    /* CPU side constant bindings */

    struct Primitive {
        uint32_t primitive_id { 0 };
        uint32_t primitive_desc_index { kDefaultIndex };
        int32_t material_desc_index { kInvalidIndex };
        uint32_t index_offset { kInvalidOffset };
        uint32_t index_count { 0 };
    };

    struct Instance {
        std::vector<Primitive> primitives;
        Mat4DFP32 model_transform;
    };

    struct PrismModelHeader {
        char magic[6] { 'P', 'R', 'I', 'S', 'M', 0x00 };
        uint16_t version;
        uint64_t textures_count;
        uint64_t samplers_count;
        uint64_t instances_count;
        uint64_t materials_count;
    };

    struct PrismModelTextureHeader {
        UniDataFormat format;
        ColorSpace color_space;
        GammaCurve gamma_curve;
        uint16_t mip_count;
        uint32_t width;
        uint32_t height;
        uint64_t offset;
    };
}
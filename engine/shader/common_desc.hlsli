static const uint INVALID_OFFSET = 0xFFFFFFFFu;

struct PMPrimitiveDesc {
    uint pos_offset;
    uint normal_offset;
    uint tangent_offset;
    uint uv0_offset;
    uint uv1_offset;
    uint color0_offset;
    uint material_index;
    uint color1_offset;
    uint uv2_offset;
    uint uv3_offset;
    uint vertices_count;
    uint indices_count;
};

struct PMMaterialDesc {
    uint base_color_image_index;
    uint base_color_image_sampler_index;
    uint base_color_texcoord_index;
    uint metallic_roughness_image_index;
    uint metallic_roughness_image_sampler_index;
    uint metallic_roughness_texcoord_index;
    uint normal_image_index;
    uint normal_image_sampler_index;
    uint normal_texcoord_index;
    uint occlusion_image_index;
    uint occlusion_image_sampler_index;
    uint occlusion_texcoord_index;
    uint emissive_image_index;
    uint emissive_image_sampler_index;
    uint emissive_texcoord_index;
    uint alpha_mode;
    uint double_sided;
    float4 base_color_factor;
    float3 emissive_factor;
    float emissive_strength;
    float metallic_factor;
    float roughness_factor;
    float normal_scale;
    float occlusion_strength;
    float alpha_cutoff;
    float2 _padding;
};

struct PMMotionDesc {
    float4x4 base_transform;
};

struct PMLightDesc {
    float3 color;
    float intensity;
    float3 direction;
    uint bindless_shadow_map_index;
    float3 position;
    float range;
    float4x4 shadow_vp;
    float shadow_bias;
    float shadow_normal_bias;
    float shadow_texel_size;
    float inner_cone_angle;
    float outer_cone_angle;
    uint type;
    float2 _padding;
};

static const uint LIGHT_TYPE_DIRECTIONAL = 0u;
static const uint LIGHT_TYPE_POINT = 1u;
static const uint LIGHT_TYPE_SPOT = 2u;

struct PMDrawConsts {
    uint primitive_id;
    uint bindless_slot_start;
    uint2 _padding;
    float4x4 world_transform;
};

struct FreeCameraConsts {
    float4x4 vp_matrix;
    float4x4 inv_vp_matrix;
    float4 camera_pos;
    float4 lookat_pos;
    uint screen_width;
    uint screen_height;
    float aspect;
    float fov;
    float ev100;
    float exposure;
    float shutter_time;
    float iso;
    float aperture;
    float focal_length;
    float focus_distance;
    float sensor_height;
    float nearz;
    float farz;
};
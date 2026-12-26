static const uint INVALID_OFFSET = 0xFFFFFFFFu;

struct PrimitiveDesc {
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
    float2 _padding;
};

struct MaterialDesc {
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

struct MotionDesc {
    float4x4 base_transform;
};

cbuffer DrawConstants : register(b0, space0) {
    uint primitive_id;
    uint bindless_slot_start;
};

cbuffer CameraConstants : register(b1, space0) {
    float4x4 world_matrix;
    float4x4 vp_matrix;
    float4 camera_pos;
    float4 lookat_pos;
    uint screen_width;
    uint screen_height;
    float aspect;
    float fov;
};

ByteAddressBuffer vertex_buffer : register(t0, space0);
StructuredBuffer<PrimitiveDesc> primitive_descs : register(t1, space0);
StructuredBuffer<MaterialDesc> material_descs : register(t2, space0);
StructuredBuffer<MotionDesc> motion_descs : register(t3, space0);

SamplerState default_sampler : register(s0, space0);

struct PSIn {
    float4 pos : SV_Position;
    float4 world_pos : POSITION0;
    float3 normal : NORMAL0;
    float4 tan : TANGENT0;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float2 uv2 : TEXCOORD2;
    float2 uv3 : TEXCOORD3;
    float4 color0 : COLOR0;
    float4 color1 : COLOR1;
    nointerpolation uint material_index : MATERIAL_INDEX;
};

PSIn VSMain(uint vid : SV_VertexID) {
    PrimitiveDesc p_desc = primitive_descs[primitive_id];
    float3 pos = asfloat(vertex_buffer.Load3(p_desc.pos_offset + vid * 12));
    float3 normal = p_desc.normal_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load3(p_desc.normal_offset + vid * 12)) : float3(0.0f, 1.0f, 0.0f);
    float4 tan = p_desc.tangent_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load4(p_desc.tangent_offset + vid * 16)) : float4(0.0f, 0.0f, 0.0f, 1.0f);
    float2 uv0 = p_desc.uv0_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load2(p_desc.uv0_offset + vid * 8)) : float2(0.0f, 0.0f);
    float2 uv1 = p_desc.uv1_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load2(p_desc.uv1_offset + vid * 8)) : float2(0.0f, 0.0f);
    float4 color0 = p_desc.color0_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load4(p_desc.color0_offset + vid * 16)) : float4(1.0f, 1.0f, 1.0f, 1.0f);
    float4 color1 = p_desc.color1_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load4(p_desc.color1_offset + vid * 16)) : float4(1.0f, 1.0f, 1.0f, 1.0f);
    float2 uv2 = p_desc.uv2_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load2(p_desc.uv2_offset + vid * 8)) : float2(0.0f, 0.0f);
    float2 uv3 = p_desc.uv3_offset != INVALID_OFFSET ? asfloat(vertex_buffer.Load2(p_desc.uv3_offset + vid * 8)) : float2(0.0f, 0.0f);
    MotionDesc motion = motion_descs[primitive_id];
    PSIn output;
    output.world_pos = mul(motion.base_transform, float4(pos, 1.0f));
    output.pos = mul(vp_matrix, output.world_pos);
    output.normal = normal;
    output.tan = tan;
    output.uv0 = uv0;
    output.uv1 = uv1;
    output.uv2 = uv2;
    output.uv3 = uv3;
    output.color0 = color0;
    output.color1 = color1;
    output.material_index = p_desc.material_index;
    return output;
}

float2 PickUV(uint idx, float2 uv0, float2 uv1, float2 uv2, float2 uv3) {
    if (idx == 0)
        return uv0;
    else if (idx == 1)
        return uv1;
    else if (idx == 2)
        return uv2;
    else if (idx == 3)
        return uv3;
    return uv0;
}

float4 PSMain(PSIn i) : SV_Target {
    if (i.material_index == INVALID_OFFSET) return i.color0;
    MaterialDesc material_desc = material_descs[i.material_index];
    float4 color = material_desc.base_color_factor * i.color0;
    if (material_desc.base_color_image_index != INVALID_OFFSET) {
        Texture2D tex = ResourceDescriptorHeap[bindless_slot_start + material_desc.base_color_image_index];
        float2 uv = PickUV(material_desc.base_color_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
        color *= tex.Sample(default_sampler, uv);
    }
    if (material_desc.alpha_mode == 1 && color.a < material_desc.alpha_cutoff) discard;
    return color;
}
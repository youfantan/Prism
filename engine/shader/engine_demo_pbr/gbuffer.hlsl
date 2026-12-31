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
    uint2 _padding;
    float4x4 world_transform;
};

cbuffer CameraConstants : register(b1, space0) {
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

float3 TransformWorldNormal(float4x4 local_transform, float3 local_normal) {
    float3 lx = float3(local_transform[0][0], local_transform[1][0], local_transform[2][0]);
    float3 ly = float3(local_transform[0][1], local_transform[1][1], local_transform[2][1]);
    float3 lz = float3(local_transform[0][2], local_transform[1][2], local_transform[2][2]);
    float3 cross_yz = cross(ly, lz);
    float3 cross_zx = cross(lz, lx);
    float3 cross_xy = cross(lx, ly);
    float3 world_normal = local_normal.x * cross_yz + local_normal.y * cross_zx + local_normal.z * cross_xy;
    float det_sign = dot(lx, cross_yz) < 0.0f ? -1.0f : 1.0f;
    return normalize(world_normal * det_sign);
}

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
    float4x4 local_transform = mul(world_transform, motion.base_transform);
    PSIn output;
    output.world_pos = mul(local_transform, float4(pos, 1.0f));
    output.pos = mul(vp_matrix, output.world_pos);
    output.normal = TransformWorldNormal(local_transform, normal);
    float3 t_world = mul((float3x3) local_transform, tan.xyz);
    output.tan = float4(length(t_world) > 1e-6f ? normalize(t_world) : float3(1.0f, 0.0f, 0.0f), tan.w);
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

struct GBufferOut {
    float4 rt0 : SV_Target0; // RGB: Albedo, A: AO
    float4 rt1 : SV_Target1; // RGB: World Normal, A: Roughness
    float4 rt2 : SV_Target2; // RGB: Emissive, A: Metallic
};

GBufferOut PSMain(PSIn i, bool is_front_face : SV_IsFrontFace)
{
    GBufferOut go;
    float3 N = normalize(i.normal);
    if (!is_front_face)
        N = -N;
    if (i.material_index == INVALID_OFFSET)
    {
        go.rt0 = float4(i.color0.rgb, 1.0f);
        go.rt1 = float4(N, 0.5f);
        go.rt2 = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return go;
    }

    MaterialDesc mat = material_descs[i.material_index];
    if (mat.alpha_mode == 2)
        discard;
    float4 base_color = mat.base_color_factor * i.color0;
    if (mat.base_color_image_index != INVALID_OFFSET)
    {
        Texture2D tex = ResourceDescriptorHeap[bindless_slot_start + mat.base_color_image_index];
        float2 uv = PickUV(mat.base_color_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
        base_color *= tex.Sample(default_sampler, uv);
    }
    if (mat.alpha_mode == 1 && base_color.a < mat.alpha_cutoff)
        discard;
    if (mat.normal_image_index != INVALID_OFFSET)
    {
        Texture2D norm_tex = ResourceDescriptorHeap[bindless_slot_start + mat.normal_image_index];
        float2 uv = PickUV(mat.normal_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
        float2 norm_xy = (norm_tex.Sample(default_sampler, uv).rg * 2.0f - 1.0f) * mat.normal_scale;
        float norm_z = sqrt(saturate(1.0f - dot(norm_xy, norm_xy)));
        float3 T = normalize(i.tan.xyz - dot(i.tan.xyz, N) * N);
        float3 B = cross(N, T) * i.tan.w;
        N = normalize(norm_xy.x * T + norm_xy.y * B + norm_z * N);
    }
    
    float roughness = mat.roughness_factor;
    float metallic = mat.metallic_factor;
    if (mat.metallic_roughness_image_index != INVALID_OFFSET)
    {
        Texture2D mr_tex = ResourceDescriptorHeap[bindless_slot_start + mat.metallic_roughness_image_index];
        float2 uv = PickUV(mat.metallic_roughness_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
        float4 mr = mr_tex.Sample(default_sampler, uv);
        roughness *= mr.g;
        metallic *= mr.b;
    }
    roughness = clamp(roughness, 0.04f, 1.0f);

    float ao = 1.0f;
    if (mat.occlusion_image_index != INVALID_OFFSET)
    {
        Texture2D ao_tex = ResourceDescriptorHeap[bindless_slot_start + mat.occlusion_image_index];
        float2 uv = PickUV(mat.occlusion_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
        ao = lerp(1.0f, ao_tex.Sample(default_sampler, uv).r, mat.occlusion_strength);
    }

    float3 emissive = mat.emissive_factor * mat.emissive_strength;
    if (mat.emissive_image_index != INVALID_OFFSET)
    {
        Texture2D em_tex = ResourceDescriptorHeap[bindless_slot_start + mat.emissive_image_index];
        float2 uv = PickUV(mat.emissive_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
        emissive *= em_tex.Sample(default_sampler, uv).rgb;
    }
    go.rt0 = float4(base_color.rgb, ao);
    go.rt1 = float4(N, roughness);
    go.rt2 = float4(emissive, metallic);
    return go;
}
static const uint INVALID_OFFSET = 0xFFFFFFFFu;
static const float PI = 3.14159265359f;
static const uint LIGHT_TYPE_DIRECTIONAL = 0u;
static const uint LIGHT_TYPE_POINT       = 1u;
static const uint LIGHT_TYPE_SPOT        = 2u;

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

struct LightDesc {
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

cbuffer DrawConstants : register(b0, space0) {
    uint primitive_id;
    uint bindless_slot_start;
    uint draw_light_count;
    uint _padding;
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

cbuffer LightConstants : register(b2, space0) {
    float3 ambient_color;
    float ambient_intensity;
    float3 sky_color;
    uint light_count;
    uint irradiance_tex_offset;
    uint prefiltered_tex_offset;
    float prefiltered_max_mip;
    float ibl_intensity;
};

ByteAddressBuffer vertex_buffer : register(t0, space0);
StructuredBuffer<PrimitiveDesc> primitive_descs : register(t1, space0);
StructuredBuffer<MaterialDesc> material_descs : register(t2, space0);
StructuredBuffer<MotionDesc> motion_descs : register(t3, space0);
StructuredBuffer<LightDesc> light_descs : register(t4, space0);

SamplerState default_sampler : register(s0, space0);
SamplerComparisonState shadow_sampler : register(s1, space0);
SamplerState ibl_sampler : register(s2, space0);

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
    if (idx == 0) return uv0;
    if (idx == 1) return uv1;
    if (idx == 2) return uv2;
    if (idx == 3) return uv3;
    return uv0;
}

float DistributionGGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    return a2 / max(PI * denom * denom, 1e-12f);
}

float GeometrySchlickGGX(float NdotX, float roughness) {
    float r = roughness + 1.0f;
    float k = (r * r) / 8.0f;
    return NdotX / (NdotX * (1.0f - k) + k);
}

float GeometrySmith(float NdotV, float NdotL, float roughness) {
    return GeometrySchlickGGX(NdotV, roughness) * GeometrySchlickGGX(NdotL, roughness);
}

float3 FresnelSchlick(float HdotV, float3 F0) {
    float x = saturate(1.0f - HdotV);
    float x2 = x * x;
    return F0 + (1.0f - F0) * (x2 * x2 * x);
}

float3 FresnelSchlickRoughness(float cos_theta, float3 F0, float roughness) {
    float x = saturate(1.0f - cos_theta);
    float x2 = x * x;
    float3 max_f = max(float3(1.0f - roughness, 1.0f - roughness, 1.0f - roughness), F0);
    return F0 + (max_f - F0) * (x2 * x2 * x);
}

void EvaluateDirectBRDF(float3 N, float3 V, float3 L, float3 albedo, float roughness, float metallic, float3 F0,
                        out float3 out_diffuse, out float3 out_specular) {
    float NdotL = saturate(dot(N, L));
    if (NdotL <= 0.0f) {
        out_diffuse = float3(0.0f, 0.0f, 0.0f);
        out_specular = float3(0.0f, 0.0f, 0.0f);
        return;
    }
    float NdotV = max(dot(N, V), 1e-4f);
    float3 H = normalize(V + L);
    float NdotH = saturate(dot(N, H));
    float HdotV = saturate(dot(H, V));

    float D = DistributionGGX(NdotH, roughness);
    float G = GeometrySmith(NdotV, NdotL, roughness);
    float3 F = FresnelSchlick(HdotV, F0);

    float3 specular = (D * G * F) / max(4.0f * NdotV * NdotL, 1e-5f);
    float3 k_d = (1.0f - F) * (1.0f - metallic);
    float3 diffuse = k_d * albedo / PI;

    out_diffuse = diffuse * NdotL;
    out_specular = specular * NdotL;
}

float SampleDirectionalShadow(Texture2D<float> shadow_map, LightDesc light, float3 world_pos, float3 N, float3 L) {
    float NdotL = saturate(dot(N, L));
    float normal_offset = light.shadow_normal_bias * (1.0f - NdotL * 0.5f);
    float3 biased_pos = world_pos + N * normal_offset;

    float4 light_clip = mul(light.shadow_vp, float4(biased_pos, 1.0f));
    float3 light_ndc = light_clip.xyz / light_clip.w;
    float2 shadow_uv = float2(light_ndc.x * 0.5f + 0.5f, 0.5f - light_ndc.y * 0.5f);

    if (shadow_uv.x <= 0.0f || shadow_uv.x >= 1.0f || shadow_uv.y <= 0.0f || shadow_uv.y >= 1.0f || light_ndc.z <= 0.0f || light_ndc.z >= 1.0f) {
        return 1.0f;
    }

    float compare_depth = light_ndc.z - light.shadow_bias;
    float shadow = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            float2 offset = float2(x, y) * light.shadow_texel_size;
            shadow += shadow_map.SampleCmpLevelZero(shadow_sampler, shadow_uv + offset, compare_depth);
        }
    }
    return shadow / 9.0f;
}

float4 PSMain(PSIn i, bool is_front_face : SV_IsFrontFace) : SV_Target0 {
    float3 N = normalize(i.normal);
    if (!is_front_face) N = -N;

    float4 base_color = i.color0;
    float roughness = 0.5f;
    float metallic = 0.0f;
    float ao = 1.0f;
    float3 emissive = float3(0.0f, 0.0f, 0.0f);

    if (i.material_index != INVALID_OFFSET) {
        MaterialDesc mat = material_descs[i.material_index];
        base_color = mat.base_color_factor * i.color0;
        if (mat.base_color_image_index != INVALID_OFFSET) {
            Texture2D tex = ResourceDescriptorHeap[bindless_slot_start + mat.base_color_image_index];
            float2 uv = PickUV(mat.base_color_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
            base_color *= tex.Sample(default_sampler, uv);
        }
        if (mat.normal_image_index != INVALID_OFFSET) {
            Texture2D norm_tex = ResourceDescriptorHeap[bindless_slot_start + mat.normal_image_index];
            float2 uv = PickUV(mat.normal_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
            float2 norm_xy = (norm_tex.Sample(default_sampler, uv).rg * 2.0f - 1.0f) * mat.normal_scale;
            float norm_z = sqrt(saturate(1.0f - dot(norm_xy, norm_xy)));
            float3 T = normalize(i.tan.xyz - dot(i.tan.xyz, N) * N);
            float3 B = cross(N, T) * i.tan.w;
            N = normalize(norm_xy.x * T + norm_xy.y * B + norm_z * N);
        }
        roughness = mat.roughness_factor;
        metallic = mat.metallic_factor;
        if (mat.metallic_roughness_image_index != INVALID_OFFSET) {
            Texture2D mr_tex = ResourceDescriptorHeap[bindless_slot_start + mat.metallic_roughness_image_index];
            float2 uv = PickUV(mat.metallic_roughness_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
            float4 mr = mr_tex.Sample(default_sampler, uv);
            roughness *= mr.g;
            metallic *= mr.b;
        }
        if (mat.occlusion_image_index != INVALID_OFFSET) {
            Texture2D ao_tex = ResourceDescriptorHeap[bindless_slot_start + mat.occlusion_image_index];
            float2 uv = PickUV(mat.occlusion_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
            ao = lerp(1.0f, ao_tex.Sample(default_sampler, uv).r, mat.occlusion_strength);
        }
        emissive = mat.emissive_factor * mat.emissive_strength;
        if (mat.emissive_image_index != INVALID_OFFSET) {
            Texture2D em_tex = ResourceDescriptorHeap[bindless_slot_start + mat.emissive_image_index];
            float2 uv = PickUV(mat.emissive_texcoord_index, i.uv0, i.uv1, i.uv2, i.uv3);
            emissive *= em_tex.Sample(default_sampler, uv).rgb;
        }
    }

    float3 albedo = base_color.rgb;
    float alpha = saturate(base_color.a);
    roughness = clamp(roughness, 0.04f, 1.0f);
    metallic = saturate(metallic);

    float3 world_pos = i.world_pos.xyz;
    float3 V = normalize(camera_pos.xyz - world_pos);
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);

    float3 direct_diff = float3(0.0f, 0.0f, 0.0f);
    float3 direct_spec = float3(0.0f, 0.0f, 0.0f);

    for (uint idx = 0; idx < light_count; ++idx) {
        LightDesc light = light_descs[idx];
        if (light.intensity <= 0.0f) continue;

        if (light.type == LIGHT_TYPE_DIRECTIONAL) {
            float3 L = normalize(-light.direction);
            float shadow = 1.0f;
            if (light.bindless_shadow_map_index != INVALID_OFFSET) {
                Texture2D<float> shadow_map = ResourceDescriptorHeap[light.bindless_shadow_map_index];
                shadow = SampleDirectionalShadow(shadow_map, light, world_pos, N, L);
            }
            float3 d, s;
            EvaluateDirectBRDF(N, V, L, albedo, roughness, metallic, F0, d, s);
            float3 radiance = light.color * light.intensity * shadow;
            direct_diff += d * radiance;
            direct_spec += s * radiance;
        } else {
            float3 to_light = light.position - world_pos;
            float dist_sq = dot(to_light, to_light);
            float attenuation = 1.0f / max(dist_sq, 0.01f);
            if (light.range > 0.0f) {
                float range_sq = light.range * light.range;
                if (dist_sq >= range_sq) continue;
                float ratio2 = dist_sq / range_sq;
                float window = saturate(1.0f - ratio2 * ratio2);
                attenuation *= window * window;
            }
            float dist = sqrt(max(dist_sq, 1e-6f));
            float3 L = to_light / dist;

            if (light.type == LIGHT_TYPE_SPOT) {
                float3 spot_dir = normalize(light.direction);
                float cos_theta = dot(-L, spot_dir);
                float cos_outer = cos(light.outer_cone_angle);
                float cos_inner = cos(light.inner_cone_angle);
                float spot_atten = saturate((cos_theta - cos_outer) / max(cos_inner - cos_outer, 1e-4f));
                attenuation *= spot_atten * spot_atten;
                if (attenuation <= 0.0f) continue;
            }
            float3 d, s;
            EvaluateDirectBRDF(N, V, L, albedo, roughness, metallic, F0, d, s);
            float3 radiance = light.color * (light.intensity * attenuation);
            direct_diff += d * radiance;
            direct_spec += s * radiance;
        }
    }

    float NdotV = max(dot(N, V), 1e-4f);
    float3 F_ibl = FresnelSchlickRoughness(NdotV, F0, roughness);

    float3 ambient_diff;
    if (irradiance_tex_offset != INVALID_OFFSET) {
        TextureCube<float4> irradiance_map = ResourceDescriptorHeap[irradiance_tex_offset];
        float3 k_d = (1.0f - F_ibl) * (1.0f - metallic);
        float3 irradiance = irradiance_map.SampleLevel(ibl_sampler, N, 0.0f).rgb;
        ambient_diff = k_d * albedo * irradiance * ibl_intensity * ao;
    } else {
        ambient_diff = ambient_color * ambient_intensity * albedo * (1.0f - metallic) * ao;
    }

    float3 ambient_spec;
    if (prefiltered_tex_offset != INVALID_OFFSET) {
        TextureCube<float4> prefiltered_map = ResourceDescriptorHeap[prefiltered_tex_offset];
        float3 R = reflect(-V, N);
        float3 prefiltered = prefiltered_map.SampleLevel(ibl_sampler, R, roughness * prefiltered_max_mip).rgb;
        float spec_ao = saturate(pow(NdotV + ao, exp2(-16.0f * roughness - 1.0f)) - 1.0f + ao);
        ambient_spec = prefiltered * F_ibl * ibl_intensity * spec_ao;
    } else {
        ambient_spec = ambient_color * ambient_intensity * F0 * (1.0f - roughness) * 0.25f * ao;
    }

    float fresnel_max = max(F_ibl.r, max(F_ibl.g, F_ibl.b));
    float out_alpha = saturate(alpha + (1.0f - alpha) * fresnel_max);
    float3 luminance = alpha * (direct_diff + ambient_diff) + (direct_spec + ambient_spec) + emissive;
    return float4(luminance * exposure, out_alpha);
}

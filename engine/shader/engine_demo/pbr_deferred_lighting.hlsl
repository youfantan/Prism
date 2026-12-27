static const uint INVALID_OFFSET = 0xFFFFFFFFu;
static const float PI = 3.14159265359f;
static const uint MAX_POINT_LIGHTS = 16;

cbuffer GBufferOutput : register(b0, space0) {
    uint albedo_ao_tex_offset;
    uint normal_roughness_tex_offset;
    uint emissive_metal_tex_offset;
    uint depth_stencil_tex_offset;
    uint shadow_map_tex_offset;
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
};

struct DirectionalLight {
    float4x4 light_vp;
    float3 direction;
    float intensity;
    float3 color;
    float shadow_bias;
    float shadow_normal_bias;
    float shadow_texel_size;
    float2 _pad;
};

struct PointLight {
    float3 position;
    float radius;
    float3 color;
    float intensity;
};

cbuffer LightConstants : register(b2, space0) {
    DirectionalLight sun;
    float3 ambient_color;
    float ambient_intensity;
    float3 sky_color;
    uint point_light_count;
    PointLight point_lights[MAX_POINT_LIGHTS];
};

SamplerComparisonState shadow_sampler : register(s0, space0);

struct PSIn {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

PSIn VSMain(uint vid : SV_VertexID) {
    PSIn o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.uv  = uv;
    o.pos = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
    return o;
}

float3 ReconstructWorldPos(float2 uv, float depth) {
    float2 ndc_xy = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 world_h = mul(inv_vp_matrix, float4(ndc_xy, depth, 1.0f));
    return world_h.xyz / world_h.w;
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

float3 EvaluateDirectBRDF(float3 N, float3 V, float3 L, float3 albedo, float roughness, float metallic, float3 F0) {
    float NdotL = saturate(dot(N, L));
    if (NdotL <= 0.0f) return float3(0.0f, 0.0f, 0.0f);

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

    return (diffuse + specular) * NdotL;
}

float3 ACESFilm(float3 x) {
    return saturate((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}

float3 LinearToSRGB(float3 c) {
    return pow(max(c, 0.0f), 1.0f / 2.2f);
}

float SampleDirectionalShadow(Texture2D<float> shadow_map, float3 world_pos, float3 N, float3 L) {
    float NdotL = saturate(dot(N, L));
    float normal_offset = sun.shadow_normal_bias * (1.0f - NdotL * 0.5f);
    float3 biased_pos = world_pos + N * normal_offset;

    float4 light_clip = mul(sun.light_vp, float4(biased_pos, 1.0f));
    float3 light_ndc = light_clip.xyz / light_clip.w;
    float2 shadow_uv = float2(light_ndc.x * 0.5f + 0.5f, 0.5f - light_ndc.y * 0.5f);

    if (shadow_uv.x <= 0.0f || shadow_uv.x >= 1.0f || shadow_uv.y <= 0.0f || shadow_uv.y >= 1.0f || light_ndc.z <= 0.0f || light_ndc.z >= 1.0f) {
        return 1.0f;
    }

    float compare_depth = light_ndc.z - sun.shadow_bias;
    float shadow = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            float2 offset = float2(x, y) * sun.shadow_texel_size;
            shadow += shadow_map.SampleCmpLevelZero(shadow_sampler, shadow_uv + offset, compare_depth);
        }
    }
    return shadow / 9.0f;
}

float4 PSMain(PSIn i) : SV_Target0 {
    Texture2D<float4> rt0_tex = ResourceDescriptorHeap[albedo_ao_tex_offset];
    Texture2D<float4> rt1_tex = ResourceDescriptorHeap[normal_roughness_tex_offset];
    Texture2D<float4> rt2_tex = ResourceDescriptorHeap[emissive_metal_tex_offset];
    Texture2D<float>  depth_tex = ResourceDescriptorHeap[depth_stencil_tex_offset];

    int3 pixel = int3(int2(i.pos.xy), 0);
    float depth = depth_tex.Load(pixel);

    if (depth >= 1.0f) {
        return float4(LinearToSRGB(ACESFilm(sky_color)), 1.0f);
    }

    float4 rt0 = rt0_tex.Load(pixel);
    float4 rt1 = rt1_tex.Load(pixel);
    float4 rt2 = rt2_tex.Load(pixel);

    float3 albedo = rt0.rgb;
    float  ao = rt0.a;
    float3 N = normalize(rt1.rgb);
    float roughness = clamp(rt1.a, 0.04f, 1.0f);
    float3 emissive = rt2.rgb;
    float  metallic = saturate(rt2.a);

    float3 world_pos = ReconstructWorldPos(i.uv, depth);
    float3 V = normalize(camera_pos.xyz - world_pos);
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);

    float3 Lo = float3(0.0f, 0.0f, 0.0f);

    if (sun.intensity > 0.0f) {
        float3 L = normalize(-sun.direction);
        float shadow = 1.0f;
        if (shadow_map_tex_offset != INVALID_OFFSET) {
            Texture2D<float> shadow_map = ResourceDescriptorHeap[shadow_map_tex_offset];
            shadow = SampleDirectionalShadow(shadow_map, world_pos, N, L);
        }
        Lo += EvaluateDirectBRDF(N, V, L, albedo, roughness, metallic, F0) * (sun.color * sun.intensity) * shadow;
    }

    uint count = min(point_light_count, MAX_POINT_LIGHTS);
    for (uint idx = 0; idx < count; ++idx) {
        PointLight pl = point_lights[idx];
        float3 to_light = pl.position - world_pos;
        float dist_sq = dot(to_light, to_light);
        float radius_sq = pl.radius * pl.radius;
        if (dist_sq >= radius_sq) continue;

        float dist = sqrt(max(dist_sq, 1e-6f));
        float3 L = to_light / dist;
        float ratio2 = dist_sq / radius_sq;
        float window = saturate(1.0f - ratio2 * ratio2);
        float attenuation = (window * window) / (dist_sq + 1.0f);

        Lo += EvaluateDirectBRDF(N, V, L, albedo, roughness, metallic, F0) * (pl.color * pl.intensity * attenuation);
    }

    float3 ambient_diff = ambient_color * ambient_intensity * albedo * (1.0f - metallic) * ao;
    float3 ambient_spec = ambient_color * ambient_intensity * F0 * (1.0f - roughness) * 0.25f * ao;
    float3 hdr_color = Lo + ambient_diff + ambient_spec + emissive;

    return float4(LinearToSRGB(ACESFilm(hdr_color)), 1.0f);
}
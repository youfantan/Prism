static const float PI = 3.14159265359f;
static const uint INVALID_OFFSET = 0xFFFFFFFFu;
static const uint ALPHA_MASK = 1u;

struct PrimitiveDesc {
    uint pos_offset;
    uint normal_offset;
    uint tangent_offset;
    uint uv0_offset;
    uint uv1_offset;
    uint color0_offset;
    uint material_index;
    uint _pad;
};

struct MaterialDesc {
    int base_color_texture_index;
    int base_color_texture_sampler_index;
    int metallic_roughness_texture_index;
    int metallic_roughness_texture_sampler_index;
    int normal_texture_index;
    int normal_texture_sampler_index;
    int occlusion_texture_index;
    int occlusion_texture_sampler_index;
    int emissive_texture_index;
    int emissive_texture_sampler_index;

    uint base_color_texcoord_index;
    uint metallic_roughness_texcoord_index;
    uint normal_texcoord_index;
    uint occlusion_texcoord_index;
    uint emissive_texcoord_index;
    uint alpha_mode;

    float4 base_color_factor;
    float4 emissive_factor;

    float metallic_factor;
    float roughness_factor;
    float normal_scale;
    float occlusion_strength;

    float alpha_cutoff;
    uint double_sided;
    uint2 _pad;
};

cbuffer DrawConst : register(b0, space0) {
    float4x4 g_vp;
    float4 g_camera_pos;
    uint g_primitive_id;
    uint g_instance_id;
};

ByteAddressBuffer g_vertex_buf : register(t0, space0);
StructuredBuffer<PrimitiveDesc> g_primitives : register(t1, space0);
StructuredBuffer<float4x4> g_transforms : register(t2, space0);
StructuredBuffer<MaterialDesc> g_materials : register(t3, space0);
Texture2D g_textures[64] : register(t0, space1);
SamplerState g_sampler : register(s0, space0);

struct PSIn {
    float4 pos : SV_POSITION;
    float3 world_pos : POSITION0;
    float3 normal : NORMAL0;
    float4 tangent : TANGENT0;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float4 color0 : COLOR0;
    nointerpolation uint material_index : TEXCOORD2;
};

float3 TransformNormal(float3x3 m, float3 n) {
    float3 c0 = float3(m[0][0], m[1][0], m[2][0]);
    float3 c1 = float3(m[0][1], m[1][1], m[2][1]);
    float3 c2 = float3(m[0][2], m[1][2], m[2][2]);
    float3 adj0 = cross(c1, c2);
    float3 adj1 = cross(c2, c0);
    float3 adj2 = cross(c0, c1);
    float det = dot(c0, adj0);
    float3 wn = n.x * adj0 + n.y * adj1 + n.z * adj2;
    return normalize(det < 0.0f ? -wn : wn);
}

PSIn VSMain(uint vid : SV_VertexID) {
    PrimitiveDesc prim = g_primitives[g_primitive_id];
    float3 pos = asfloat(g_vertex_buf.Load3(prim.pos_offset + vid * 12));
    float3 nrm = (prim.normal_offset != INVALID_OFFSET)
        ? asfloat(g_vertex_buf.Load3(prim.normal_offset + vid * 12))
        : float3(0.0f, 1.0f, 0.0f);
    float4 tan = (prim.tangent_offset != INVALID_OFFSET)
        ? asfloat(g_vertex_buf.Load4(prim.tangent_offset + vid * 16))
        : float4(0.0f, 0.0f, 0.0f, 1.0f);
    float2 uv0 = (prim.uv0_offset != INVALID_OFFSET)
        ? asfloat(g_vertex_buf.Load2(prim.uv0_offset + vid * 8))
        : float2(0.0f, 0.0f);
    float2 uv1 = (prim.uv1_offset != INVALID_OFFSET)
        ? asfloat(g_vertex_buf.Load2(prim.uv1_offset + vid * 8))
        : uv0;
    float4 col0 = (prim.color0_offset != INVALID_OFFSET)
        ? asfloat(g_vertex_buf.Load4(prim.color0_offset + vid * 16))
        : float4(1.0f, 1.0f, 1.0f, 1.0f);

    float4x4 world = g_transforms[g_instance_id];
    float4 world_pos = mul(world, float4(pos, 1.0f));
    float3x3 world3x3 = (float3x3)world;

    PSIn o;
    o.pos = mul(g_vp, world_pos);
    o.world_pos = world_pos.xyz;
    o.normal = TransformNormal(world3x3, nrm);
    float3 wtan = mul(world3x3, tan.xyz);
    o.tangent = float4(dot(wtan, wtan) > 1e-6f ? normalize(wtan) : float3(0.0f, 0.0f, 0.0f), tan.w);
    o.uv0 = uv0;
    o.uv1 = uv1;
    o.color0 = col0;
    o.material_index = prim.material_index;
    return o;
}

MaterialDesc DefaultMaterial() {
    MaterialDesc m;
    m.base_color_texture_index = -1;
    m.base_color_texture_sampler_index = -1;
    m.metallic_roughness_texture_index = -1;
    m.metallic_roughness_texture_sampler_index = -1;
    m.normal_texture_index = -1;
    m.normal_texture_sampler_index = -1;
    m.occlusion_texture_index = -1;
    m.occlusion_texture_sampler_index = -1;
    m.emissive_texture_index = -1;
    m.emissive_texture_sampler_index = -1;
    m.base_color_texcoord_index = 0;
    m.metallic_roughness_texcoord_index = 0;
    m.normal_texcoord_index = 0;
    m.occlusion_texcoord_index = 0;
    m.emissive_texcoord_index = 0;
    m.alpha_mode = 0;
    m.base_color_factor = float4(0.8f, 0.8f, 0.8f, 1.0f);
    m.emissive_factor = float4(0.0f, 0.0f, 0.0f, 1.0f);
    m.metallic_factor = 0.0f;
    m.roughness_factor = 0.5f;
    m.normal_scale = 1.0f;
    m.occlusion_strength = 1.0f;
    m.alpha_cutoff = 0.5f;
    m.double_sided = 0;
    m._pad = uint2(0, 0);
    return m;
}

float2 PickUV(uint idx, float2 uv0, float2 uv1) {
    return idx == 1u ? uv1 : uv0;
}

float DistributionGGX(float ndh, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float denom = ndh * ndh * (a2 - 1.0f) + 1.0f;
    return a2 / max(PI * denom * denom, 1e-6f);
}

float GeometrySchlickGGX(float ndx, float k) {
    return ndx / max(ndx * (1.0f - k) + k, 1e-6f);
}

float GeometrySmith(float ndv, float ndl, float roughness) {
    float r = roughness + 1.0f;
    float k = (r * r) / 8.0f;
    return GeometrySchlickGGX(ndv, k) * GeometrySchlickGGX(ndl, k);
}

float3 FresnelSchlick(float cos_theta, float3 f0) {
    return f0 + (1.0f - f0) * pow(saturate(1.0f - cos_theta), 5.0f);
}

float3 FresnelSchlickRoughness(float cos_theta, float3 f0, float roughness) {
    return f0 + (max(float3(1.0f - roughness, 1.0f - roughness, 1.0f - roughness), f0) - f0) * pow(saturate(1.0f - cos_theta), 5.0f);
}

float3 EvalDirectLight(float3 N, float3 V, float3 L, float3 radiance, float3 albedo, float metallic, float roughness, float3 f0) {
    float ndl = max(dot(N, L), 0.0f);
    if (ndl <= 0.0f) return float3(0.0f, 0.0f, 0.0f);
    float ndv = max(dot(N, V), 1e-4f);
    float3 H = normalize(V + L);
    float ndh = max(dot(N, H), 0.0f);
    float hdv = max(dot(H, V), 0.0f);

    float D = DistributionGGX(ndh, roughness);
    float G = GeometrySmith(ndv, ndl, roughness);
    float3 F = FresnelSchlick(hdv, f0);

    float3 spec = (D * G * F) / max(4.0f * ndv * ndl, 1e-4f);
    float3 kd = (1.0f - F) * (1.0f - metallic);
    float3 diff = kd * albedo / PI;
    return (diff + spec) * radiance * ndl;
}

float3 EvalPointLight(float3 world_pos, float3 N, float3 V, float3 light_pos, float3 light_color, float intensity, float3 albedo, float metallic, float roughness, float3 f0) {
    float3 to_light = light_pos - world_pos;
    float dist2 = max(dot(to_light, to_light), 0.04f);
    float3 L = to_light * rsqrt(dist2);
    float3 radiance = light_color * (intensity / dist2);
    return EvalDirectLight(N, V, L, radiance, albedo, metallic, roughness, f0);
}

float3 ACESFilm(float3 x) {
    const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float4 PSMain(PSIn i, bool is_front : SV_IsFrontFace) : SV_TARGET {
    MaterialDesc mat = DefaultMaterial();
    if (i.material_index != INVALID_OFFSET) mat = g_materials[i.material_index];

    float4 base_color = mat.base_color_factor * i.color0;
    if (mat.base_color_texture_index >= 0) {
        float2 uv = PickUV(mat.base_color_texcoord_index, i.uv0, i.uv1);
        base_color *= g_textures[NonUniformResourceIndex(mat.base_color_texture_index)].Sample(g_sampler, uv);
    }
    if (mat.alpha_mode == ALPHA_MASK && base_color.a < mat.alpha_cutoff) discard;

    float metallic = mat.metallic_factor;
    float roughness = mat.roughness_factor;
    if (mat.metallic_roughness_texture_index >= 0) {
        float2 uv = PickUV(mat.metallic_roughness_texcoord_index, i.uv0, i.uv1);
        float4 mr = g_textures[NonUniformResourceIndex(mat.metallic_roughness_texture_index)].Sample(g_sampler, uv);
        roughness *= mr.g;
        metallic *= mr.b;
    }
    metallic = saturate(metallic);
    roughness = clamp(roughness, 0.045f, 1.0f);

    float ao = 1.0f;
    if (mat.occlusion_texture_index >= 0) {
        float2 uv = PickUV(mat.occlusion_texcoord_index, i.uv0, i.uv1);
        float occ = g_textures[NonUniformResourceIndex(mat.occlusion_texture_index)].Sample(g_sampler, uv).r;
        ao = lerp(1.0f, occ, mat.occlusion_strength);
    }

    float3 emissive = mat.emissive_factor.rgb * mat.emissive_factor.a;
    if (mat.emissive_texture_index >= 0) {
        float2 uv = PickUV(mat.emissive_texcoord_index, i.uv0, i.uv1);
        emissive *= g_textures[NonUniformResourceIndex(mat.emissive_texture_index)].Sample(g_sampler, uv).rgb;
    }

    float3 N = normalize(i.normal);
    if (!is_front) N = -N;
    if (mat.normal_texture_index >= 0 && dot(i.tangent.xyz, i.tangent.xyz) > 1e-6f) {
        float2 uv = PickUV(mat.normal_texcoord_index, i.uv0, i.uv1);
        float3 T = normalize(i.tangent.xyz - N * dot(N, i.tangent.xyz));
        float3 B = cross(N, T) * i.tangent.w;
        float3 tn = g_textures[NonUniformResourceIndex(mat.normal_texture_index)].Sample(g_sampler, uv).xyz * 2.0f - 1.0f;
        tn.xy *= mat.normal_scale;
        tn = normalize(tn);
        N = normalize(T * tn.x + B * tn.y + N * tn.z);
    }

    float3 V = normalize(g_camera_pos.xyz - i.world_pos);
    float3 albedo = base_color.rgb;
    float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);

    float3 lo = float3(0.0f, 0.0f, 0.0f);
    lo += EvalDirectLight(N, V, normalize(float3(0.55f, 0.72f, 0.42f)), float3(1.0f, 0.95f, 0.86f) * 2.2f, albedo, metallic, roughness, f0);
    lo += EvalPointLight(i.world_pos, N, V, float3(0.0f, 4.6f, 0.0f), float3(1.0f, 0.94f, 0.86f), 26.0f, albedo, metallic, roughness, f0);
    lo += EvalPointLight(i.world_pos, N, V, float3(-3.8f, 2.8f, 0.5f), float3(0.35f, 0.88f, 1.0f), 10.0f, albedo, metallic, roughness, f0);
    lo += EvalPointLight(i.world_pos, N, V, float3(0.0f, 4.4f, -7.2f), float3(0.95f, 0.97f, 1.0f), 22.0f, albedo, metallic, roughness, f0);
    lo += EvalPointLight(i.world_pos, N, V, float3(3.8f, 2.8f, -3.5f), float3(1.0f, 0.45f, 0.72f), 10.0f, albedo, metallic, roughness, f0);

    float ndv = max(dot(N, V), 0.0f);
    float3 sky_col = float3(0.28f, 0.38f, 0.58f);
    float3 ground_col = float3(0.10f, 0.09f, 0.08f);
    float3 hemi = lerp(ground_col, sky_col, N.y * 0.5f + 0.5f);
    float3 f_env = FresnelSchlickRoughness(ndv, f0, roughness);
    float3 R = reflect(-V, N);
    float3 env_spec = lerp(ground_col, sky_col * 1.4f, R.y * 0.5f + 0.5f);
    float3 ambient = ((1.0f - f_env) * (1.0f - metallic) * albedo * hemi + f_env * env_spec * (1.0f - roughness * 0.7f)) * ao * 0.55f;

    float3 color = lo + ambient + emissive;
    color = ACESFilm(color);
    color = pow(saturate(color), 1.0f / 2.2f);
    return float4(color, base_color.a);
}

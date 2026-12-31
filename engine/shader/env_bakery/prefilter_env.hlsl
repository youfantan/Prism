static const float PI     = 3.14159265359f;
static const float TWO_PI = 6.28318530718f;

cbuffer PrefilterBakeConsts : register(b0, space0) {
    uint src_cubemap_offset;
    uint src_cubemap_size;
    uint dst_prefilter_offset;
    uint mip_size;
    float roughness;
    uint sample_count;
};

SamplerState linear_clamp_sampler : register(s0, space0);

float3 CubeFaceToDir(uint face, float a, float b) {
    float3 dir;
    switch (face) {
        case 0u: dir = float3( 1.0f, -b,    -a   ); break; // +X
        case 1u: dir = float3(-1.0f, -b,     a   ); break; // -X
        case 2u: dir = float3( a,     1.0f,  b   ); break; // +Y
        case 3u: dir = float3( a,    -1.0f, -b   ); break; // -Y
        case 4u: dir = float3( a,    -b,     1.0f); break; // +Z
        default: dir = float3(-a,    -b,    -1.0f); break; // -Z
    }
    return normalize(dir);
}

float SanitizeChannel(float v) {
    if (isnan(v)) return 0.0f;
    if (isinf(v)) return v > 0.0f ? 65504.0f : 0.0f;
    return clamp(v, 0.0f, 65504.0f);
}

float RadicalInverseVdC(uint bits) {
    return float(reversebits(bits)) * 2.3283064365386963e-10f;
}

float2 Hammersley(uint i, uint N) {
    return float2(float(i) / float(N), RadicalInverseVdC(i));
}

float DistributionGGX(float NdotH, float r) {
    float a = r * r;
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    return a2 / max(PI * denom * denom, 1e-12f);
}

float3 ImportanceSampleGGX(float2 Xi, float3 N, float r) {
    float a = r * r;
    float phi = TWO_PI * Xi.x;
    float cos_theta = sqrt((1.0f - Xi.y) / (1.0f + (a * a - 1.0f) * Xi.y));
    float sin_theta = sqrt(saturate(1.0f - cos_theta * cos_theta));

    float3 H_local = float3(cos(phi) * sin_theta, sin(phi) * sin_theta, cos_theta);

    float3 up_ref = abs(N.y) < 0.999f ? float3(0.0f, 1.0f, 0.0f) : float3(0.0f, 0.0f, 1.0f);
    float3 right  = normalize(cross(up_ref, N));
    float3 up     = cross(N, right);

    return normalize(H_local.x * right + H_local.y * up + H_local.z * N);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= mip_size || dtid.y >= mip_size || dtid.z >= 6u) return;

    float2 uv_face = (float2(dtid.xy) + 0.5f) / float(mip_size);
    float3 N = CubeFaceToDir(dtid.z, uv_face.x * 2.0f - 1.0f, uv_face.y * 2.0f - 1.0f);

    TextureCube<float4> src_cube = ResourceDescriptorHeap[src_cubemap_offset];
    RWTexture2DArray<float4> dst_prefilter = ResourceDescriptorHeap[dst_prefilter_offset];

    float3 color;
    if (roughness <= 1e-4f) {
        float base_mip = max(0.0f, log2(float(src_cubemap_size) / float(mip_size)));
        color = src_cube.SampleLevel(linear_clamp_sampler, N, base_mip).rgb;
    } else {
        float3 V = N;
        float omega_p = (4.0f * PI) / (6.0f * float(src_cubemap_size) * float(src_cubemap_size));
        float3 acc = float3(0.0f, 0.0f, 0.0f);
        float weight_sum = 0.0f;

        for (uint i = 0u; i < sample_count; ++i) {
            float2 Xi = Hammersley(i, sample_count);
            float3 H = ImportanceSampleGGX(Xi, N, roughness);
            float3 L = normalize(2.0f * dot(V, H) * H - V);

            float NdotL = dot(N, L);
            if (NdotL > 0.0f) {
                float NdotH = saturate(dot(N, H));
                float HdotV = max(dot(H, V), 1e-4f);
                float D = DistributionGGX(NdotH, roughness);
                float pdf = max((D * NdotH) / (4.0f * HdotV), 1e-6f);
                float omega_s = 1.0f / (float(sample_count) * pdf);
                float mip_level = max(0.0f, 0.5f * log2(max(omega_s / omega_p, 1.0f)));

                acc += src_cube.SampleLevel(linear_clamp_sampler, L, mip_level).rgb * NdotL;
                weight_sum += NdotL;
            }
        }
        color = acc / max(weight_sum, 1e-6f);
    }

    color = float3(SanitizeChannel(color.x), SanitizeChannel(color.y), SanitizeChannel(color.z));
    dst_prefilter[dtid] = float4(color, 1.0f);
}

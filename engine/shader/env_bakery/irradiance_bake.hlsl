static const float PI      = 3.14159265359f;
static const float TWO_PI  = 6.28318530718f;
static const float HALF_PI = 1.57079632679f;
static const uint  PHI_STEPS   = 256u;
static const uint  THETA_STEPS = 64u;

cbuffer IrradianceBakeConsts : register(b0, space0) {
    uint src_cubemap_offset;
    uint src_cubemap_size;
    uint dst_irradiance_offset;
    uint irradiance_size;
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

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= irradiance_size || dtid.y >= irradiance_size || dtid.z >= 6u) return;

    float2 uv_face = (float2(dtid.xy) + 0.5f) / float(irradiance_size);
    float3 N = CubeFaceToDir(dtid.z, uv_face.x * 2.0f - 1.0f, uv_face.y * 2.0f - 1.0f);

    float3 up_ref = abs(N.y) < 0.999f ? float3(0.0f, 1.0f, 0.0f) : float3(0.0f, 0.0f, 1.0f);
    float3 right  = normalize(cross(up_ref, N));
    float3 up     = cross(N, right);

    TextureCube<float4> src_cube = ResourceDescriptorHeap[src_cubemap_offset];
    RWTexture2DArray<float4> dst_irr = ResourceDescriptorHeap[dst_irradiance_offset];

    float d_phi   = TWO_PI / float(PHI_STEPS);
    float d_theta = HALF_PI / float(THETA_STEPS);
    float omega_p = (4.0f * PI) / (6.0f * float(src_cubemap_size) * float(src_cubemap_size));
    float max_step = max(d_theta, d_phi);
    float sample_mip = max(0.0f, 0.5f * log2(max((max_step * max_step) / omega_p, 1.0f)) + 0.5f);

    float3 acc = float3(0.0f, 0.0f, 0.0f);
    float weight_sum = 0.0f;

    for (uint ti = 0u; ti < THETA_STEPS; ++ti) {
        float theta = (float(ti) + 0.5f) * d_theta;
        float sin_t = sin(theta);
        float cos_t = cos(theta);
        float weight = cos_t * sin_t;

        for (uint pi = 0u; pi < PHI_STEPS; ++pi) {
            float phi = (float(pi) + 0.5f) * d_phi;
            float3 dir = sin_t * cos(phi) * right + sin_t * sin(phi) * up + cos_t * N;
            float3 radiance = src_cube.SampleLevel(linear_clamp_sampler, dir, sample_mip).rgb;
            acc += radiance * weight;
            weight_sum += weight;
        }
    }

    float3 irr = acc / max(weight_sum, 1e-6f);
    irr = float3(SanitizeChannel(irr.x), SanitizeChannel(irr.y), SanitizeChannel(irr.z));
    dst_irr[dtid] = float4(irr, 1.0f);
}
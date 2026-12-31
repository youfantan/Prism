static const uint OUTPUT_SDR_SRGB  = 0u;
static const uint OUTPUT_HDR_SCRGB = 1u;
static const uint OUTPUT_HDR10_PQ  = 2u;

cbuffer ToneMappingConsts : register(b0, space0) {
    uint hdr_tex_offset;
    uint output_mode;
    float paper_white_nits;
    float max_display_nits;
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

struct PSIn {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

PSIn VSMain(uint vid : SV_VertexID) {
    PSIn o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.uv  = uv;
    o.pos = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
    return o;
}

float3 ACESFilm(float3 x) {
    return saturate((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}

float3 LinearToSRGB(float3 c) {
    c = saturate(c);
    float3 lo = c * 12.92f;
    float3 hi = 1.055f * pow(max(c, 1e-6f), 1.0f / 2.4f) - 0.055f;
    return lerp(hi, lo, step(c, 0.0031308f));
}

// Smooth C1 highlight roll-off for HDR displays:
// Linear below shoulder_start, smoothly asymptotes to max_peak above it.
float3 ToneMapHDR(float3 x, float max_peak) {
    float shoulder_start = min(0.8f, max_peak * 0.5f);
    float range = max(max_peak - shoulder_start, 1e-4f);
    float3 compressed = shoulder_start + range * tanh(max(x - shoulder_start, 0.0f) / range);
    return lerp(compressed, x, step(x, shoulder_start));
}

float3 Rec709ToRec2020(float3 c) {
    static const float3x3 m = float3x3(
        0.6274040f, 0.3292820f, 0.0433136f,
        0.0690970f, 0.9195400f, 0.0113612f,
        0.0163916f, 0.0880132f, 0.8955950f
    );
    return max(mul(m, c), 0.0f);
}

// ST.2084 (PQ) OETF: maps absolute luminance in [0, 10000] nits to [0, 1].
float3 LinearNitsToPQ(float3 nits) {
    static const float m1 = 2610.0f / 16384.0f;
    static const float m2 = (2523.0f / 4096.0f) * 128.0f;
    static const float c1 = 3424.0f / 4096.0f;
    static const float c2 = (2413.0f / 4096.0f) * 32.0f;
    static const float c3 = (2392.0f / 4096.0f) * 32.0f;
    float3 y = saturate(nits / 10000.0f);
    float3 ym1 = pow(y, m1);
    return pow((c1 + c2 * ym1) / (1.0f + c3 * ym1), m2);
}

float4 PSMain(PSIn i) : SV_Target0 {
    Texture2D<float4> hdr_tex = ResourceDescriptorHeap[hdr_tex_offset];
    float3 hdr = max(hdr_tex.Load(int3(int2(i.pos.xy), 0)).rgb, 0.0f);

    if (output_mode == OUTPUT_HDR_SCRGB) {
        float max_peak = max_display_nits / max(paper_white_nits, 1.0f);
        float3 mapped = ToneMapHDR(hdr, max_peak);
        return float4(mapped * (paper_white_nits / 80.0f), 1.0f);
    }

    if (output_mode == OUTPUT_HDR10_PQ) {
        float max_peak = max_display_nits / max(paper_white_nits, 1.0f);
        float3 mapped = ToneMapHDR(hdr, max_peak);
        float3 nits = mapped * paper_white_nits;
        return float4(LinearNitsToPQ(Rec709ToRec2020(nits)), 1.0f);
    }

    return float4(LinearToSRGB(ACESFilm(hdr)), 1.0f);
}

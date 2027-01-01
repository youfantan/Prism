#include "../common_desc.hlsli"

cbuffer ToneMappingConsts : register(b0, space0) {
    uint hdr_tex_offset;
};

struct PSIn {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

PSIn VSMain(uint vid : SV_VertexID) {
    PSIn o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.uv = uv;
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

float4 PSMain(PSIn i) : SV_Target0 {
    Texture2D<float4> hdr_tex = ResourceDescriptorHeap[hdr_tex_offset];
    float3 hdr = max(hdr_tex.Load(int3(int2(i.pos.xy), 0)).rgb, 0.0f);
    return float4(LinearToSRGB(ACESFilm(hdr)), 1.0f);
}

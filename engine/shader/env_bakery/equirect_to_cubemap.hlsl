static const float INV_PI  = 0.31830988618f;
static const float INV_2PI = 0.15915494309f;

cbuffer CubeMapBakeConsts : register(b0, space0) {
    uint input_bindless_offset;
    uint output_bindless_offset;
    uint mip_size;
    float hdr_mip_level;
};

SamplerState equirect_sampler : register(s0, space0);

// D3D12 TextureCube convention:
//   face 0..5 = +X, -X, +Y, -Y, +Z, -Z
//   a in [-1, 1] left -> right (+u), b in [-1, 1] top -> bottom (+v)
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

// Right-handed world (+Y up, -Z forward, +X right):
//   -Z -> u = 0.5 (center), +X -> u = 0.75 (right), -X -> u = 0.25 (left), +Z -> u = 0/1 (back)
//   +Y -> v = 0.0 (top),     0 -> v = 0.5 (horizon), -Y -> v = 1.0 (bottom)
float2 DirToEquirectUV(float3 dir) {
    float phi = atan2(dir.x, -dir.z);
    float theta = asin(clamp(dir.y, -1.0f, 1.0f));
    return float2(phi * INV_2PI + 0.5f, 0.5f - theta * INV_PI);
}

float SanitizeChannel(float v) {
    if (isnan(v)) return 0.0f;
    if (isinf(v)) return v > 0.0f ? 65504.0f : 0.0f;
    return clamp(v, 0.0f, 65504.0f);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= mip_size || dtid.y >= mip_size || dtid.z >= 6u) return;

    float2 uv_face = (float2(dtid.xy) + 0.5f) / float(mip_size);
    float a = uv_face.x * 2.0f - 1.0f;
    float b = uv_face.y * 2.0f - 1.0f;

    float3 dir = CubeFaceToDir(dtid.z, a, b);
    float2 equirect_uv = DirToEquirectUV(dir);

    Texture2D<float4> hdr_tex = ResourceDescriptorHeap[input_bindless_offset];
    RWTexture2DArray<float4> cubemap_out = ResourceDescriptorHeap[output_bindless_offset];

    float3 color = hdr_tex.SampleLevel(equirect_sampler, equirect_uv, hdr_mip_level).rgb;
    color = float3(SanitizeChannel(color.x), SanitizeChannel(color.y), SanitizeChannel(color.z));
    cubemap_out[dtid] = float4(color, 1.0f);
}

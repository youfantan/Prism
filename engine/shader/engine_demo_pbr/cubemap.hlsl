#include "../common_desc.hlsli"

cbuffer CubeMapConsts : register(b0, space0) {
    float4x4 cubemap_transform;
    uint cubemap_bindless_index;
    float intensity;
};

ConstantBuffer<FreeCameraConsts> camera_consts : register(b1, space0);

SamplerState linear_clamp_sampler : register(s0, space0);

struct VSIn {
    float3 position : POSITION0;
};

struct PSIn {
    float4 position : SV_Position;
    float3 dir : TEXCOORD0;
};

PSIn VSMain(VSIn vin) {
    PSIn vo;
    float4 world_pos = mul(cubemap_transform, float4(vin.position, 1.0f));
    float4 clip_pos = mul(camera_consts.vp_matrix, world_pos);
    vo.position = clip_pos.xyww;
    vo.dir = vin.position;
    return vo;
}

float4 PSMain(PSIn pin) : SV_Target0 {
    TextureCube<float4> cubemap = ResourceDescriptorHeap[cubemap_bindless_index];
    float3 color = cubemap.SampleLevel(linear_clamp_sampler, pin.dir, 0.0f).rgb;
    return float4(color * intensity * camera_consts.exposure, 1.0f);
}

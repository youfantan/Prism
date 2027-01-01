#include "../common_desc.hlsli"

#define GROUP_SIZE 8

cbuffer RTShadowConsts : register(b0, space0) {
    uint normal_roughness_tex_offset;
    uint depth_tex_offset;
    uint shadow_mask_uav_offset;
    uint light_count;
};

ConstantBuffer<FreeCameraConsts> camera_consts : register(b1, space0);
RaytracingAccelerationStructure scene_tlas : register(t0, space0);
StructuredBuffer<PMLightDesc> light_descs : register(t1, space0);

float3 ReconstructWorldPos(float2 uv, float depth) {
    float2 ndc_xy = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 world_h = mul(camera_consts.inv_vp_matrix, float4(ndc_xy, depth, 1.0f));
    return world_h.xyz / world_h.w;
}

[numthreads(GROUP_SIZE, GROUP_SIZE, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= camera_consts.screen_width || dtid.y >= camera_consts.screen_height) return;

    Texture2D<float4> normal_tex = ResourceDescriptorHeap[normal_roughness_tex_offset];
    Texture2D<float> depth_tex = ResourceDescriptorHeap[depth_tex_offset];
    RWTexture2D<uint> shadow_mask_uav = ResourceDescriptorHeap[shadow_mask_uav_offset];

    int3 pixel = int3(dtid.xy, 0);
    float depth = depth_tex.Load(pixel);
    if (depth >= 1.0f) {
        shadow_mask_uav[dtid.xy] = 0xFFFFFFFFu;
        return;
    }

    float2 uv = (float2(dtid.xy) + 0.5f) / float2(camera_consts.screen_width, camera_consts.screen_height);
    float3 world_pos = ReconstructWorldPos(uv, depth);
    float3 N = normalize(normal_tex.Load(pixel).rgb);

    float cam_dist = length(camera_consts.camera_pos.xyz - world_pos);
    float bias = max(0.005f, cam_dist * 0.001f);
    float3 ray_origin = world_pos + N * bias;

    uint count = min(light_count, 32u);
    uint visibility_mask = 0u;

    for (uint idx = 0; idx < count; ++idx) {
        PMLightDesc light = light_descs[idx];
        if (light.intensity <= 0.0f) continue;

        float3 L;
        float t_max;
        if (light.type == LIGHT_TYPE_DIRECTIONAL) {
            L = normalize(-light.direction);
            t_max = 1000.0f;
        } else {
            float3 to_light = light.position - world_pos;
            float dist_sq = dot(to_light, to_light);
            if (light.range > 0.0f && dist_sq >= light.range * light.range) continue;
            float dist = sqrt(max(dist_sq, 1e-6f));
            L = to_light / dist;
            if (light.type == LIGHT_TYPE_SPOT) {
                float cos_theta = dot(-L, normalize(light.direction));
                if (cos_theta <= cos(light.outer_cone_angle)) continue;
            }
            t_max = max(dist - bias, 0.001f);
        }

        if (dot(N, L) <= 0.0f) continue;

        RayDesc ray;
        ray.Origin = ray_origin;
        ray.Direction = L;
        ray.TMin = 0.001f;
        ray.TMax = t_max;

        RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> q;
        q.TraceRayInline(scene_tlas, RAY_FLAG_NONE, 0x01, ray);
        q.Proceed();
        if (q.CommittedStatus() == COMMITTED_NOTHING) {
            visibility_mask |= (1u << idx);
        }
    }

    shadow_mask_uav[dtid.xy] = visibility_mask;
}

#include "../common_desc.hlsli"

ByteAddressBuffer vertex_buffer : register(t0, space0);
StructuredBuffer<PMPrimitiveDesc> primitive_descs : register(t1, space0);
StructuredBuffer<PMMotionDesc> motion_descs : register(t2, space0);
StructuredBuffer<PMLightDesc> light_descs : register(t3, space0);

cbuffer DrawConstants : register(b0, space0)
{
    uint primitive_id;
    uint bindless_slot_start;
    uint light_count;
    uint _padding;
    float4x4 world_transform;
};

cbuffer LightConstants : register(b1, space0)
{
    uint light_desc_index;
};

struct VSOut
{
    float4 pos : SV_Position;
};

VSOut VSMain(uint vid : SV_VertexID)
{
    PMPrimitiveDesc p_desc = primitive_descs[primitive_id];
    PMMotionDesc m_desc = motion_descs[primitive_id];
    PMLightDesc l_desc = light_descs[light_desc_index];
    float3 pos = asfloat(vertex_buffer.Load3(p_desc.pos_offset + vid * 12));
    float4 model_pos = mul(m_desc.base_transform, float4(pos.xyz, 1.0f));
    float4 world_pos = mul(world_transform, model_pos);
    VSOut vo;
    vo.pos = mul(l_desc.shadow_vp, world_pos);
    return vo;
}
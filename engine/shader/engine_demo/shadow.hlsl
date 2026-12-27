struct PrimitiveDesc {
    uint pos_offset;
    uint normal_offset;
    uint tangent_offset;
    uint uv0_offset;
    uint uv1_offset;
    uint color0_offset;
    uint material_index;
    uint color1_offset;
    uint uv2_offset;
    uint uv3_offset;
    float2 _padding;
};

struct MotionDesc
{
    float4x4 base_transform;
};

ByteAddressBuffer vertex_buffer : register(t0, space0);
StructuredBuffer<PrimitiveDesc> primitive_descs : register(t1, space0);
StructuredBuffer<MotionDesc> motion_descs : register(t2, space0);

cbuffer DrawConstants : register(b0, space0)
{
    uint primitive_id;
    uint bindless_slot_start;
    uint2 _padding;
    float4x4 world_transform;
};

cbuffer ShadowConstants : register(b1, space0)
{
    float4x4 light_vp;
}

struct VSOut
{
    float4 pos : SV_Position;
};

VSOut VSMain(uint vid : SV_VertexID)
{
    PrimitiveDesc p_desc = primitive_descs[primitive_id];
    MotionDesc m_desc = motion_descs[primitive_id];
    float3 pos = asfloat(vertex_buffer.Load3(p_desc.pos_offset + vid * 12));
    float4 model_pos = mul(m_desc.base_transform, float4(pos.xyz, 1.0f));
    float4 world_pos = mul(world_transform, model_pos);
    VSOut vo;
    vo.pos = mul(light_vp, world_pos);
    return vo;
}
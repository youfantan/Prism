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

cbuffer BlurConsts : register(b0, space0) {
    uint depth_buffer_bindless_offset;
    uint back_buffer_bindless_offset;
    uint blur_buffer_bindless_offset;
    uint pick_x;
    uint pick_y;
};

#define GROUP_SIZE 8

static const uint SAMPLE_COUNT = 12;
static const float GOLDEN_ANGLE = 2.39996323f;
static const float TWO_PI = 6.28318531f;
static const float FOCUS_DEADZONE = 0.5f;
static const float FOCUS_RANGE = 8.0f;
static const float MAX_BLUR_RADIUS = 10.0f;

SamplerState linear_clamp_sampler : register(s0, space0);

float LinearizeDepth(float z) {
    return (nearz * farz) / max(farz - z * (farz - nearz), 1e-6f);
}

float CalcCoC(float linear_depth, float focus_depth) {
    float diff = abs(linear_depth - focus_depth);
    return smoothstep(FOCUS_DEADZONE, FOCUS_DEADZONE + FOCUS_RANGE, diff);
}

float InterleavedGradientNoise(float2 pos) {
    return frac(52.9829189f * frac(dot(pos, float2(0.06711056f, 0.00583715f))));
}

[numthreads(GROUP_SIZE, GROUP_SIZE, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= screen_width || dtid.y >= screen_height) return;

    Texture2D<float> depth_tex = ResourceDescriptorHeap[depth_buffer_bindless_offset];
    Texture2D<float4> color_tex = ResourceDescriptorHeap[back_buffer_bindless_offset];
    RWTexture2D<float4> target_tex = ResourceDescriptorHeap[blur_buffer_bindless_offset];

    const uint2 clamped_pick = uint2(min(pick_x, screen_width - 1), min(pick_y, screen_height - 1));
    const float d_pick = LinearizeDepth(depth_tex.Load(int3(clamped_pick, 0)));

    const float4 center_color = color_tex.Load(int3(dtid.xy, 0));
    const float d_curr = LinearizeDepth(depth_tex.Load(int3(dtid.xy, 0)));
    const float coc = CalcCoC(d_curr, d_pick);
    const float radius = coc * MAX_BLUR_RADIUS;

    if (radius < 0.5f) {
        target_tex[dtid.xy] = center_color;
        return;
    }

    const float2 inv_screen = float2(1.0f / (float)screen_width, 1.0f / (float)screen_height);
    const float2 center_uv = (float2(dtid.xy) + 0.5f) * inv_screen;
    const float angle_offset = InterleavedGradientNoise(float2(dtid.xy)) * TWO_PI;

    float4 acc_color = center_color;
    float acc_weight = 1.0f;

    [unroll]
    for (uint i = 0; i < SAMPLE_COUNT; ++i) {
        const float r = sqrt((i + 0.5f) / (float)SAMPLE_COUNT);
        const float theta = i * GOLDEN_ANGLE + angle_offset;
        float s, c;
        sincos(theta, s, c);

        const float2 sample_uv = center_uv + float2(c, s) * (r * radius) * inv_screen;
        const float d_sample = LinearizeDepth(depth_tex.SampleLevel(linear_clamp_sampler, sample_uv, 0.0f));
        const float sample_coc = CalcCoC(d_sample, d_pick);

        const float depth_weight = (d_sample >= d_curr) ? 1.0f : sample_coc;
        const float radial_weight = exp(-2.0f * r * r);
        const float w = depth_weight * radial_weight;

        acc_color += color_tex.SampleLevel(linear_clamp_sampler, sample_uv, 0.0f) * w;
        acc_weight += w;
    }

    target_tex[dtid.xy] = acc_color / acc_weight;
}


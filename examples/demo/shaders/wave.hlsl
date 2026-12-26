// a ring that runs through the window and bends whatever is under it, like a stone that fell into it

#include "effect.hlsli"

parameter(float2, from, float2(0.5, 0.5))
parameter(float, age, 0.0)      // 0 to 1, how far it got
parameter(float, strength, 1.0)
parameter(color, light, accent)

float4 effect_main(float2 uv, float2 pixel)
{
    float2 away = (uv - from) * size;
    float far_off = length(away);
    float ring = age * length(size) * 1.05, wide = (60.0 + 120.0 * age) * scale;
    float across = (far_off - ring) / wide;
    float bump = exp(-across * across * 3.0) * (1.0 - age) * strength;
    float2 moved = away / max(far_off, 1.0) * bump * across * 70.0 * scale / size;

    float4 color = behind(uv - moved);
    color.r = behind(uv - moved * 1.25).r; // each color bends a little differently
    color.b = behind(uv - moved * 0.75).b;
    color.rgb += light.rgb * bump * exp(-across * across * 40.0) * 0.28;
    return color;
}

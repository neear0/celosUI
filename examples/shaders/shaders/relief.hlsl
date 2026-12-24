// glass with a picture pressed into it: what's behind it is bent where the picture gets lighter or darker, and it catches
// light there

#include "effect.hlsli"

parameter(float, depth, 14.0)  // how far it bends, in pixels
parameter(float, shine, 0.6)
parameter(float, tint, 0.15)   // how much of the picture's own colors
parameter(color, rim, text)

float height(float2 uv) { return dot(image(uv).rgb, float3(0.3, 0.6, 0.1)); }

float4 effect_main(float2 uv, float2 pixel)
{
    float2 next = 1.5 * scale / size;
    float2 slope = float2(height(uv + float2(next.x, 0.0)) - height(uv - float2(next.x, 0.0)), height(uv + float2(0.0, next.y)) - height(uv - float2(0.0, next.y)));
    float4 color = behind(uv + slope * depth * scale / size);
    color.rgb = lerp(color.rgb, image(uv).rgb, tint);
    color.rgb += dot(slope, float2(-0.7, -0.7)) * shine; // the light comes from the top left
    color.rgb = lerp(color.rgb, rim.rgb, 0.04 + 0.3 * saturate(1.5 * scale + from_edge));
    return color;
}

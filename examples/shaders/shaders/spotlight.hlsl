// a light that follows the mouse over a dark surface, brighter while it's hovered. made for buttons and panels

#include "effect.hlsli"

parameter(color, surface, panel)
parameter(color, light, accent)
parameter(pixels, radius, 90)

float4 effect_main(float2 uv, float2 pixel)
{
    float away = length(pixel - mouse * size) / radius;
    float lit = exp(-away * away * 2.0);
    float amount = lit * (0.25 + 0.45 * hovered) + 0.25 * held;
    return float4(lerp(surface.rgb, light.rgb, saturate(amount)), 1.0);
}

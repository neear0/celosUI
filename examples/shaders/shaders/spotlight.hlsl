// a light that follows the mouse over the color a widget has by itself, brighter while it's hovered. made for buttons and panels

#include "effect.hlsli"

parameter(color, surface, own) // what's there without the shader, a red button stays red
parameter(color, light, accent)
parameter(pixels, radius, 90)

float4 effect_main(float2 uv, float2 pixel)
{
    float away = length(pixel - mouse * size) / radius;
    float lit = exp(-away * away * 2.0);
    float amount = lit * (0.25 + 0.45 * hovered) + 0.25 * held;
    return lerp(surface, light, saturate(amount));
}

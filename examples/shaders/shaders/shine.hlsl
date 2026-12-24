// a light that slides over text, or whatever else it's on

#include "effect.hlsli"

parameter(color, color_a, text)
parameter(color, light, accent)
parameter(float, speed, 0.4) // times a second
parameter(float, width, 0.25)

float4 effect_main(float2 uv, float2 pixel)
{
    float at = frac(time * speed) * (1.0 + 2.0 * width) - width;
    float away = (uv.x + (uv.y - 0.5) * 0.1 - at) / width; // leans a little
    return lerp(color_a, light, exp(-4.0 * away * away));
}

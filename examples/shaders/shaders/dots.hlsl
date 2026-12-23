// a grid of dots that grow around the mouse

#include "effect.hlsli"

parameter(color, surface, background)
parameter(color, dot_color, accent)
parameter(pixels, spacing, 14)
parameter(pixels, radius, 80) // around the mouse

float4 effect_main(float2 uv, float2 pixel)
{
    float2 cell = (floor(pixel / spacing) + 0.5) * spacing;
    float near = saturate(1.0 - length(cell - mouse * size) / radius);
    float dot_size = lerp(0.08, 0.38, near * near) * spacing;
    float covered = coverage(length(pixel - cell) - dot_size);
    return float4(lerp(surface.rgb, dot_color.rgb, covered * lerp(0.35, 1.0, near)), 1.0);
}

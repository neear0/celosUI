// a holographic card: what color it has depends on where the mouse is

#include "effect.hlsli"

parameter(color, paper, panel)
parameter(float, rainbow, 0.75) // 0 to 1
parameter(float, bands, 2.5)    // 1 to 10
parameter(pixels, pattern, 26)  // 8 to 80

float3 rainbow_at(float at) { return 0.5 + 0.5 * cos(6.2831853 * (at + float3(0.0, 0.33, 0.67))); }

float4 effect_main(float2 uv, float2 pixel)
{
    float2 light = mouse.x < -5.0 ? float2(0.5 + 0.4 * sin(time * 0.7), 0.5 + 0.3 * cos(time * 0.9)) : mouse;
    float2 cell = frac(pixel / pattern) - 0.5;
    float facet = (abs(cell.x) + abs(cell.y) < 0.5) ? 0.12 : 0.0; // diamonds that catch the light a bit later
    float along = dot(uv - light, float2(0.8, 0.6)) * bands + facet;

    float glare = exp(-dot(uv - light, uv - light) * 5.0);
    float3 color = lerp(paper.rgb, rainbow_at(along), rainbow * (0.5 + 0.5 * glare));
    color += glare * 0.18;
    color *= 1.0 - 0.25 * smoothstep(0.42, 0.5, max(abs(cell.x), abs(cell.y)));
    return float4(color, 1.0);
}

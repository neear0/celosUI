// a line of light along the edge with a brighter spot running around it, that shines past the shape. brighter while it's
// hovered. made for buttons

#include "effect.hlsli"

parameter(color, surface, panel)
parameter(color, light, accent)
parameter(pixels, tube, 1.5)     // how thick the line is
parameter(pixels, outside, 14)   // a parameter with this name is how far past its shape the shader draws
parameter(float, rounds, 0.25)   // a second

float4 effect_main(float2 uv, float2 pixel)
{
    float2 out_of_middle = (uv - 0.5) * size;
    float angle = atan2(out_of_middle.y, out_of_middle.x) / 6.2831853 - time * rounds;
    float spot = pow(0.5 + 0.5 * cos(angle * 6.2831853), 8.0);
    float bright = saturate(0.35 + 0.35 * hovered + 0.65 * spot + 0.2 * held);

    float inside = coverage(from_edge);                                       // from_edge is in pixels, negative inside the shape
    float on_line = coverage(abs(from_edge + tube * 0.5) - tube * 0.5);
    float falloff = abs(from_edge) / outside;
    float glow = exp(-5.0 * falloff) * saturate(1.0 - falloff) * bright * 0.7; // on both sides of it

    float3 body = lerp(surface.rgb, light.rgb, saturate(glow * 0.5));
    float3 color = lerp(body, lerp(light.rgb, 1.0, spot * 0.6), on_line * bright);
    return lerp(float4(light.rgb, glow), float4(color, 1.0), inside);
}

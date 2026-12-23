// thick glass: bends what's behind it towards its edges, splits the colors there a little and catches light on the rim

#include "effect.hlsli"

parameter(pixels, thickness, 22) // of the edge that bends
parameter(float, bend, 0.6)
parameter(color, rim, text)

float4 effect_main(float2 uv, float2 pixel)
{
    float inside = -rounded_rect_distance(pixel + effect_rect.xy, effect_rect, rounding);
    float edge = saturate(1.0 - inside / thickness);
    float push = edge * edge * edge * bend * thickness;
    float2 inwards = normalize(size * 0.5 - pixel + 0.001) * push / size;

    float4 color = behind(uv + inwards);
    color.r = behind(uv + inwards * 1.15).r;
    color.b = behind(uv + inwards * 0.85).b;
    color.rgb = lerp(color.rgb, rim.rgb, 0.05 + 0.35 * saturate(1.5 * scale - inside) + 0.1 * edge * (1.0 - uv.y));
    return color;
}

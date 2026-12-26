// a black hole that bends what's drawn behind it. it goes where the mouse is

#include "effect.hlsli"

parameter(color, glow, accent_end)
parameter(color, ring, float4(1.0, 0.85, 0.6, 1.0))
parameter(float, mass, 0.14)   // 0.02 to 0.3
parameter(float, spin, 1.0)    // -4 to 4

float4 effect_main(float2 uv, float2 pixel)
{
    float2 wide = float2(size.x / size.y, 1.0);
    float2 middle = mouse.x < -5.0 ? float2(0.5 + 0.12 * sin(time * 0.5), 0.5 + 0.08 * cos(time * 0.7)) : clamp(mouse, 0.0, 1.0);
    float2 p = (uv - middle) * wide;
    float away = max(length(p), 0.001);
    float2 bent = uv - p / away * mass * mass / away * 1.6 / wide;
    float4 color = behind(clamp(bent, 0.0, 1.0));
    color.a = 1.0;

    float around = atan2(p.y, p.x);
    float disc = away / mass;
    float swirl = 0.6 + 0.4 * sin(around * 3.0 + disc * 7.0 - time * spin * 4.0);
    float light = exp(-pow((disc - 1.25) * 3.2, 2.0)) * swirl * (1.0 - 0.45 * sin(around + time * spin * 0.3));
    color.rgb = color.rgb * smoothstep(0.85, 1.35, disc) + ring.rgb * light;
    color.rgb += glow.rgb * exp(-disc * 1.1) * smoothstep(0.9, 1.1, disc) * 0.9;
    return color;
}

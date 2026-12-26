// driving into a sunset that never ends

#include "effect.hlsli"

parameter(color, sun, accent_end)
parameter(color, road, accent)
parameter(color, night, background)
parameter(float, speed, 1.0)  // 0 to 4
parameter(float, stripes, 9.0) // 0 to 20

float4 effect_main(float2 uv, float2 pixel)
{
    float2 p = float2((uv.x - 0.5) * size.x / size.y, uv.y - 0.56);
    float3 color;
    if (p.y < 0.0) {
        color = lerp(road.rgb * 0.5, night.rgb, saturate(-p.y * 2.2));
        float2 to_sun = p - float2(0.0, -0.13);
        float away = length(to_sun);
        float cut = step(0.0, sin(to_sun.y * stripes * 14.0 - time * speed) + 0.9 - to_sun.y * 6.0);
        float disc = smoothstep(0.264, 0.26, away) * lerp(1.0, cut, step(-0.02, to_sun.y));
        color = lerp(color, lerp(float3(1.0, 0.9, 0.55), sun.rgb, saturate(to_sun.y * 2.2 + 0.55)), disc);
        color += sun.rgb * exp(-away * 5.0) * 0.45;
    }
    else {
        float deep = 0.16 / (p.y + 0.012);
        float2 at = float2(p.x * deep * 5.0, deep * 2.0 + time * speed);
        float2 thin = abs(frac(at) - 0.5), blur_by = float2(0.02 + deep * 0.012, 0.03 + deep * 0.03);
        float grid = max(smoothstep(0.5 - blur_by.x * 1.5, 0.5, thin.x), smoothstep(0.5 - blur_by.y * 1.5, 0.5, thin.y));
        color = lerp(night.rgb * 0.6, road.rgb, grid * exp(-deep * 0.18));
        color += sun.rgb * exp(-abs(p.x) * 5.0 - p.y * 7.0) * 0.5; // it shines on the road
    }
    return float4(color, 1.0);
}

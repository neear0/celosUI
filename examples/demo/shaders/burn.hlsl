// flames that come up from the bottom of a button, higher while the mouse is on it

#include "effect.hlsli"

parameter(color, low, accent_end)
parameter(color, high, accent)
parameter(float, speed, 1.0)

float grain(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
float smoke(float2 p)
{
    float2 cell = floor(p), at = frac(p);
    at = at * at * (3.0 - 2.0 * at);
    return lerp(lerp(grain(cell), grain(cell + float2(1, 0)), at.x), lerp(grain(cell + float2(0, 1)), grain(cell + float2(1, 1)), at.x), at.y);
}

float4 effect_main(float2 uv, float2 pixel)
{
    float2 p = pixel / (13.0 * scale);
    float t = time * speed, up = 1.0 - uv.y;
    float near_mouse = exp(-abs(uv.x - mouse.x) * 3.0) * hovered;
    float bent = smoke(float2(p.x * 0.7 + 3.0, p.y * 0.5 + t * 1.6));
    float flame = smoke(float2(p.x + bent * 1.6, p.y * 0.55 + t * 2.2)) * 0.65 + smoke(float2(p.x * 2.3 + bent * 2.0, p.y * 1.1 + t * 3.6)) * 0.35;
    float tall = 0.3 + 0.35 * hovered + 0.35 * near_mouse - 0.15 * held;
    float heat = smoothstep(0.0, 1.0, saturate((tall + (flame - 0.5) * 1.1 - up) * 1.9));
    float3 color = lerp(high.rgb, low.rgb, heat);
    color += 0.12 * heat * heat;
    return float4(color, 1.0);
}

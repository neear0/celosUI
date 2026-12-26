// a wall of flames: noise that bends noise, and rises

#include "effect.hlsli"

parameter(color, embers, accent)
parameter(color, hot, float4(1.0, 0.72, 0.38, 1.0))
parameter(float, speed, 1.0)    // 0 to 3
parameter(float, height, 0.75)  // 0.2 to 1.5
parameter(float, flicker, 1.0)  // 0 to 2

float grain(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
float noise(float2 p)
{
    float2 cell = floor(p), at = frac(p);
    at = at * at * (3.0 - 2.0 * at);
    return lerp(lerp(grain(cell), grain(cell + float2(1, 0)), at.x), lerp(grain(cell + float2(0, 1)), grain(cell + float2(1, 1)), at.x), at.y);
}
float smoke(float2 p)
{
    float sum = 0.0, much = 0.5;
    [unroll]
    for (int i = 0; i < 4; i++) {
        sum += noise(p) * much;
        p = float2(1.6 * p.x + 1.2 * p.y, 1.6 * p.y - 1.2 * p.x) + 3.7; // turned a little each time, so its grid doesn't show
        much *= 0.5;
    }
    return sum;
}

float4 effect_main(float2 uv, float2 pixel)
{
    float t = time * speed, up = (1.0 - uv.y) / height;
    float2 p = float2(uv.x * size.x / size.y * 4.5, uv.y * 2.4 + t * 1.3);
    float aside = uv.x - mouse.x;
    p.x += aside * exp(-abs(aside) * 8.0) * step(0.0, mouse.y) * 5.0; // the mouse parts them
    up += exp(-aside * aside * 60.0) * step(0.0, mouse.y) * 0.45;

    float bent = smoke(p * 0.9 + float2(0.0, t * 0.7));
    float flame = smoke(p + float2(bent * 2.2 - 1.0, bent * 0.8));
    float heat = saturate(0.95 - up * 1.15 + (flame - 0.5) * 2.6 * flicker * (0.35 + up));
    float3 color = embers.rgb * smoothstep(0.0, 0.5, heat);
    color = lerp(color, hot.rgb, smoothstep(0.35, 0.8, heat));
    color = lerp(color, 1.0, smoothstep(0.8, 1.05, heat) * 0.75);
    return float4(color, 1.0);
}

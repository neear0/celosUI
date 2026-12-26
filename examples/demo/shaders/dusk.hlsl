// what's behind everything: a dark sky with the light of the flower in it, that drifts like smoke

#include "effect.hlsli"

parameter(color, sky, background)
parameter(color, light, accent)
parameter(color, warm, accent_end)
parameter(float2, place, float2(0.5, 0.5))  // where the light is
parameter(float, strength, 0.6)    // 0 to 1
parameter(float, speed, 0.12)

float grain(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
float smoke(float2 p)
{
    float2 cell = floor(p), at = frac(p);
    at = at * at * (3.0 - 2.0 * at);
    return lerp(lerp(grain(cell), grain(cell + float2(1, 0)), at.x), lerp(grain(cell + float2(0, 1)), grain(cell + float2(1, 1)), at.x), at.y);
}

float4 effect_main(float2 uv, float2 pixel)
{
    float2 wide = float2(size.x / size.y, 1.0);
    float2 p = uv * wide * 2.2;
    float t = time * speed;
    float2 bent = float2(smoke(p + t), smoke(p + 5.2 - t));
    float cloud = smoke(p * 1.3 + bent * 2.4 + float2(0, t * 2.0)) * 0.65 + smoke(p * 3.1 + bent * 3.0) * 0.35;

    float2 away = (uv - place) * wide;
    float close = exp(-dot(away, away) * 3.2);
    float core = exp(-dot(away, away) * 13.0);
    float3 color = sky.rgb;
    color += light.rgb * close * (0.25 + 0.6 * cloud) * strength * 0.55;
    color += warm.rgb * core * (0.4 + cloud) * strength * 0.3;
    color += light.rgb * pow(cloud, 3.0) * 0.10 * strength;
    return float4(color, 1.0);
}

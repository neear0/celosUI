// folds of cloth in the wind: sines that bend each other, and light that falls on them from the side

#include "effect.hlsli"

parameter(color, cloth, accent)
parameter(color, shine, accent_end)
parameter(float, folds, 3.0)   // 1 to 8
parameter(float, speed, 0.35)  // 0 to 2
parameter(float, gloss, 0.6)   // 0 to 1

float cloth_height(float2 p)
{
    float t = time * speed;
    [unroll]
    for (int i = 1; i < 5; i++) {
        p.x += 0.45 / i * sin(i * 1.7 * p.y + t + i);
        p.y += 0.45 / i * cos(i * 1.4 * p.x + t * 1.3);
    }
    return sin(p.x + p.y) * 0.5 + 0.5;
}

float4 effect_main(float2 uv, float2 pixel)
{
    float2 p = uv * float2(size.x / size.y, 1.0) * folds;
    float height = cloth_height(p);
    float2 slope = float2(cloth_height(p + float2(0.02, 0.0)), cloth_height(p + float2(0.0, 0.02))) - height;
    float light = saturate(0.5 + dot(slope, float2(-16.0, -12.0)));
    float glint = pow(light, 9.0) * gloss;
    float3 color = lerp(cloth.rgb * 0.06, cloth.rgb, light * (0.35 + 0.65 * height));
    return float4(color + shine.rgb * glint * 1.3, 1.0);
}

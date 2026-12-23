// curtains of light waving over the background, moved with sines

#include "effect.hlsli"

parameter(color, sky, background)
parameter(color, color_a, accent)
parameter(color, color_b, accent_end)
parameter(float, speed, 0.5)
parameter(float, strength, 0.7) // how bright the light is, 0 to 1

float4 effect_main(float2 uv, float2 pixel)
{
    float3 color = sky.rgb;
    [unroll]
    for (int i = 0; i < 3; i++) {
        float x = uv.x * (2.0 + i) + time * speed * (0.6 + 0.3 * i) + i * 2.1;
        float height = 0.45 + 0.14 * i + 0.12 * sin(x) + 0.06 * sin(x * 2.3 + 1.0);
        float curtain = smoothstep(0.35, 0.0, abs(uv.y - height)) * (0.6 + 0.4 * sin(x * 3.0)); // soft around its middle
        color = lerp(color, lerp(color_a.rgb, color_b.rgb, i * 0.5), curtain * strength);
    }
    return float4(color, 1.0);
}

// rain on a window. each drop is a lens, what's behind it is upside down in there

#include "effect.hlsli"

parameter(float, amount, 0.6)  // 0 to 1
parameter(pixels, drops, 44)   // 16 to 120
parameter(float, speed, 0.5)   // 0 to 2
parameter(float, fog, 0.5)    // 0 to 1
parameter(color, mist, text)

float2 scatter(float2 p) { return frac(sin(float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)))) * 43758.5453); }

float3 drop_at(float2 p, float falls) // where it bends to, and how much of a drop there is
{
    p.y -= time * speed * falls;
    float2 cell = floor(p), dice = scatter(cell);
    float2 to = frac(p) - 0.25 - 0.5 * dice;
    to.y *= 0.8;
    float wide = 0.1 + 0.25 * dice.y, there = step(dice.x, amount) * (0.75 + 0.25 * sin(time * speed + dice.y * 30.0));
    float drop = smoothstep(wide * there, wide * there - 0.05, length(to));
    return float3(to / wide, drop);
}

float4 effect_main(float2 uv, float2 pixel)
{
    float3 large = drop_at(pixel / drops, 0.35), little = drop_at(pixel / drops * 2.3 + 9.0, 0.0);
    float3 drop = large.z > 0.0 ? large : little;
    float2 moved = -drop.xy * drop.z * drops * 0.9 / size;

    float4 color = behind(clamp(uv + moved, 0.0, 1.0));
    float3 fogged = 0.0;
    [unroll]
    for (int i = 0; i < 8; i++) {
        float2 to = float2(cos(i * 2.4), sin(i * 2.4)) * sqrt(i + 0.5) * 3.2 * scale / size;
        fogged += behind(clamp(uv + to, 0.0, 1.0)).rgb / 8.0;
    }
    fogged = lerp(fogged, mist.rgb, fog * 0.1);
    color.rgb = lerp(lerp(color.rgb, fogged, saturate(fog * 2.0)), color.rgb, drop.z);
    color.rgb += drop.z * 0.55 * smoothstep(0.35, 0.0, length(drop.xy - float2(-0.35, -0.4))); // the sky in it
    color.rgb *= 1.0 - drop.z * 0.25 * smoothstep(0.5, 1.0, length(drop.xy));
    color.a = 1.0;
    return color;
}

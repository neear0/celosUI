// a skin of living cells, the ones around the mouse wake up

#include "effect.hlsli"

parameter(color, inside, background)
parameter(color, wall, accent)
parameter(color, awake, accent_end)
parameter(pixels, across, 46)  // 16 to 160
parameter(float, speed, 0.6)   // 0 to 3

float2 scatter(float2 p) { return frac(sin(float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)))) * 43758.5453); }

float2 way_to(float2 cell) { return cell + 0.5 + 0.4 * sin(time * speed + 6.2831853 * scatter(cell)); } // where its middle is

float4 effect_main(float2 uv, float2 pixel)
{
    float2 p = pixel / across, cell = floor(p), to = 0.0, middle = 0.0;
    float nearest = 8.0, edge = 8.0;
    [unroll]
    for (int i = 0; i < 9; i++) { // whose cell this is
        float2 next = cell + float2(i % 3, i / 3) - 1.0, away = way_to(next) - p;
        if (dot(away, away) < nearest) {
            nearest = dot(away, away);
            to = away;
            middle = next;
        }
    }
    [unroll]
    for (int k = 0; k < 25; k++) { // and how far it is to the next one
        float2 away = way_to(middle + float2(k % 5, k / 5) - 2.0) - p, apart = away - to;
        if (dot(apart, apart) > 0.0001)
            edge = min(edge, dot(0.5 * (to + away), normalize(apart)));
    }
    float2 from_mouse = (uv - mouse) * float2(size.x / size.y, 1.0);
    float wake = exp(-dot(from_mouse, from_mouse) * 9.0);
    float beat = 0.5 + 0.5 * sin(time * 2.0 + scatter(middle).x * 40.0);

    float3 color = lerp(inside.rgb, wall.rgb, 0.08 + 0.12 * beat);
    color = lerp(color, awake.rgb, wake * (0.35 + 0.5 * beat));
    color += wall.rgb * smoothstep(0.07, 0.0, edge) * (0.55 + wake);
    return float4(color, 1.0);
}

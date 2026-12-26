// the shaders in examples/demo/shaders, written by ui/resources/embed_resources.cmake, don't edit by hand

#include "shader_text.h"

const std::string_view demo::shader_text::cells = R"~(// a skin of living cells, the ones around the mouse wake up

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
)~";

const std::string_view demo::shader_text::dusk = R"~(// what's behind everything: a dark sky with the light of the flower in it, that drifts like smoke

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
)~";

const std::string_view demo::shader_text::fire = R"~(// a wall of flames: noise that bends noise, and rises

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
)~";

const std::string_view demo::shader_text::foil = R"~(// a holographic card: what color it has depends on where the mouse is

#include "effect.hlsli"

parameter(color, paper, panel)
parameter(float, rainbow, 0.75) // 0 to 1
parameter(float, bands, 2.5)    // 1 to 10
parameter(pixels, pattern, 26)  // 8 to 80

float3 rainbow_at(float at) { return 0.5 + 0.5 * cos(6.2831853 * (at + float3(0.0, 0.33, 0.67))); }

float4 effect_main(float2 uv, float2 pixel)
{
    float2 light = mouse.x < -5.0 ? float2(0.5 + 0.4 * sin(time * 0.7), 0.5 + 0.3 * cos(time * 0.9)) : mouse;
    float2 cell = frac(pixel / pattern) - 0.5;
    float facet = (abs(cell.x) + abs(cell.y) < 0.5) ? 0.12 : 0.0; // diamonds that catch the light a bit later
    float along = dot(uv - light, float2(0.8, 0.6)) * bands + facet;

    float glare = exp(-dot(uv - light, uv - light) * 5.0);
    float3 color = lerp(paper.rgb, rainbow_at(along), rainbow * (0.5 + 0.5 * glare));
    color += glare * 0.18;
    color *= 1.0 - 0.25 * smoothstep(0.42, 0.5, max(abs(cell.x), abs(cell.y)));
    return float4(color, 1.0);
}
)~";

const std::string_view demo::shader_text::hole = R"~(// a black hole that bends what's drawn behind it. it goes where the mouse is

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
)~";

const std::string_view demo::shader_text::horizon = R"~(// driving into a sunset that never ends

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
)~";

const std::string_view demo::shader_text::rain = R"~(// rain on a window. each drop is a lens, what's behind it is upside down in there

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
)~";

const std::string_view demo::shader_text::silk = R"~(// folds of cloth in the wind: sines that bend each other, and light that falls on them from the side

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
)~";

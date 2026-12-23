#ifndef CELOSUI_BATCHED
#define CELOSUI_BATCHED

// the effects that only need a rect, two colors and four numbers. drawing.hlsl has all of them, so they're drawn along with
// everything else. each is a shader by itself as well, see gradient.hlsl, glow.hlsl and noise.hlsl
// p is the pixel's center in framebuffer pixels, alpha fades it

#include "effect.hlsli"

// two color gradient with rounded corners, optionally sliding back and forth
// a -> b, params: x rounding, y angle in radians, z speed (0 = still), w time in seconds
float4 gradient(float2 p, float4 rect, float4 a, float4 b, float4 params, float alpha)
{
    float2 direction = float2(cos(params.y), sin(params.y));
    float extent = abs(direction.x) + abs(direction.y); // how far the rect reaches along the direction, in 0-1 rect space
    float2 local = (p - rect.xy) / max(rect.zw - rect.xy, 1.0);
    float t = dot(local - 0.5, direction) / extent + 0.5;
    t = 0.5 - 0.5 * cos(3.14159265 * (t + params.w * params.z)); // eased, and slides when animated

    float4 color = lerp(a, b, t);
    color.rgb += dither(p);
    color.a *= coverage(rounded_rect_distance(p, rect, params.x)) * alpha;
    return color;
}

// soft glow around a rect, drawn on geometry that reaches params.y pixels past it. nothing is drawn inside the rect itself
// params: x rounding, y radius in pixels
float4 glow(float2 p, float4 rect, float4 color, float4 params, float alpha)
{
    float distance = rounded_rect_distance(p, rect, params.x);
    float falloff = distance / max(params.y, 1.0);
    float strength = exp(-4.0 * falloff * falloff) * saturate(distance + 0.5); // fades out by the radius, cut off inside
    return float4(color.rgb, color.a * strength * alpha);
}

float hash(float2 cell, float seed) { // 0 to 1, integer hashing because sin() based hashes fall apart at large coordinates
    uint3 v = uint3(int3(int2(cell), int(seed)) + 0x8000);
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    return float(v.x & 0xffffu) / 65535.0;
}

float value_noise(float2 p, float seed) { // smoothly blends between random values on a grid, grains bigger than a pixel stay soft
    float2 cell = floor(p);
    float2 f = p - cell;
    f = f * f * (3.0 - 2.0 * f);
    float a = hash(cell, seed), b = hash(cell + float2(1, 0), seed);
    float c = hash(cell + float2(0, 1), seed), d = hash(cell + float2(1, 1), seed);
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

// film grain over what's already drawn: lightens and darkens pixels at random, evenly in both directions so the area
// keeps its brightness. params: x rounding, y grain size in pixels, z strength (0 to 1), w seed (changes the pattern)
float4 grain(float2 p, float4 rect, float4 params, float alpha)
{
    float2 local = p - rect.xy; // the grain sticks to the rect, not the window
    float size = max(params.y, 1.0);
    float n;
    [branch]
    if (size <= 1.0)
        n = hash(floor(local), params.w);
    else
        n = value_noise(local / size, params.w);
    n = n * 2.0 - 1.0;

    // white over the light grains, black over the dark ones
    float strength = abs(n) * params.z * coverage(rounded_rect_distance(p, rect, params.x)) * alpha;
    return float4(n > 0.0 ? float3(1, 1, 1) : float3(0, 0, 0), strength);
}

#endif

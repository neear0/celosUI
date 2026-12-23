// diagonal stripes sliding along, like a progress bar's

#include "effect.hlsli"

parameter(color, color_a, accent)
parameter(color, color_b, accent_end)
parameter(pixels, width, 10)
parameter(float, speed, 1.0) // stripes a second

float4 effect_main(float2 uv, float2 pixel)
{
    float x = (pixel.x + pixel.y) / width - time * speed;
    float edge = abs(frac(x * 0.5) - 0.5) * 2.0 * width; // pixels to the middle of a stripe
    float t = saturate(edge - width * 0.5 + 0.5);          // a pixel of blending where they meet
    return lerp(color_a, color_b, t);
}

// a picture seen through water, waves run out from the mouse

#include "effect.hlsli"

parameter(float, strength, 0.012)
parameter(float, waves, 40.0)
parameter(float, speed, 5.0)

float4 effect_main(float2 uv, float2 pixel)
{
    float2 from_mouse = (uv - mouse) * float2(size.x / size.y, 1.0); // round waves on a wide picture
    float away = length(from_mouse);
    float wave = sin(away * waves - time * speed) * exp(-away * 4.0);
    float2 moved = uv + from_mouse / max(away, 0.001) * wave * strength;
    float4 color = image(clamp(moved, 0.002, 0.998)); // it repeats past its edges
    color.rgb += wave * 0.08;                           // the side of a wave that faces the light
    return color;
}

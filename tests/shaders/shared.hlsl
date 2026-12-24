#include "effect.hlsli"
#include "parts/clock.hlsli" // what a shader includes can use things and have parameters too

parameter(float, green, 0.25)

float4 effect_main(float2 uv, float2 pixel)
{
    return clock(green);
}

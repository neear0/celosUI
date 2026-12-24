#include "effect.hlsli"

parameter(float, fps, 10)

float4 effect_main(float2 uv, float2 pixel)
{
    return float4(frac(time), 0.0, 0.0, 1.0);
}

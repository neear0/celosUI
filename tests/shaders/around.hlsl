// for checks.cpp: a color inside of its shape and one around it

parameter(color, inner, float4(0.0, 0.0, 1.0, 1.0))
parameter(color, outer, float4(0.0, 1.0, 0.0, 1.0))
parameter(pixels, outside, 20)

float4 effect_main(float2 uv, float2 pixel) { return from_edge < 0.0 ? inner : outer; }

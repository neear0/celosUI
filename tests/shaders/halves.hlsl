// for checks.cpp: two pictures

parameter(image, left, none)
parameter(float, middle, 0.5)
parameter(image, right, none) // (the other one)

float4 effect_main(float2 uv, float2 pixel) { return uv.x < middle ? left(uv) : right(uv); }

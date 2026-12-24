#include "parts/blue.hlsli" // from where the shader is

parameter(float, red, 0.5)

float4 clock(float green) { return float4(red, green, blue(frac(time)), 1.0); }

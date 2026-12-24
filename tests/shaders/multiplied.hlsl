// for checks.cpp: a picture and what's behind it

float4 effect_main(float2 uv, float2 pixel) { return float4(image(uv).rgb * behind(uv).rgb, 1.0); }

// for dragging.cpp: every pixel of it is another one

float4 effect_main(float2 uv, float2 pixel) { return float4(uv.x, uv.y, 0.5, 1.0); }

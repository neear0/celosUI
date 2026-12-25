// for tools.cpp: a picture that moves

parameter(image, photo, none)
parameter(float, tempo, 1.0)

float4 effect_main(float2 uv, float2 pixel) { return float4(frac(time * tempo), photo(uv).gb, 1.0); }

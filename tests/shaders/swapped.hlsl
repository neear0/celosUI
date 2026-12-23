float4 effect_main(float2 uv, float2 pixel) { return float4(behind(uv).gbr, 1.0); }

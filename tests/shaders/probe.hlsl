// for checks.cpp: shows its parameters as colors, a band for each kind. they're in an order that needs gaps between them

parameter(float, one, 0.25)
parameter(float2, two, float2(0.5, 0.75)) // (two of them)
parameter(bool, yes, true)
parameter(float4, four, float4(0.1, 0.2, 0.3, 1.0))
parameter(int, count, 3)
parameter(color, tint, accent)
parameter(pixels, wide, 10)
/* parameter(float, not_one, 1.0) and no time either */

float4 effect_main(float2 uv, float2 pixel)
{
    if (pixel.y < 10.0) return float4(one, two, 1.0);
    if (pixel.y < 20.0) return float4(yes ? 1.0 : 0.0, count / 10.0, wide / 100.0, 1.0);
    if (pixel.y < 30.0) return four;
    if (pixel.y < 40.0) return tint;
    if (pixel.y < 50.0) return float4(right_to_left, lerp(uv.x, 1.0 - uv.x, right_to_left), 0.0, 1.0);
    return float4(uv.x, hovered, held, 1.0);
}

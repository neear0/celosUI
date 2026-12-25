// for tools.cpp: one of each kind of parameter

parameter(color, tint, accent)
parameter(float, amount, 0.5) // how bright it is, 0 to 2
parameter(float2, two, float2(0.0, 1.0))
parameter(float4, four, float4(0.0, 0.0, 1.0, 1.0))
parameter(int, steps, 4) // up to 8
parameter(bool, turned, false)
parameter(pixels, edge, 10)

float4 effect_main(float2 uv, float2 pixel)
{
    if (turned)
        return four;
    if (pixel.y < edge)
        return float4(two, steps / 10.0, 1.0);
    return float4(tint.rgb * amount, 1.0);
}

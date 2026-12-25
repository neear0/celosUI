// vertex shader of everything in the draw lists: puts what's in pixels where it is on the screen

#define EFFECT_NONE
#include "effect.hlsli"

#ifdef VULKAN
[[vk::push_constant]] cbuffer placing // matches the renderer's push constants
#else
cbuffer placing : register(b0)
#endif
{
    float2 scale; // from pixels to the screen's -1 to 1
    float2 offset;
};

struct vs_input { // matches celosia::t_vertex
    vk_location(0) float2 pos : POSITION;
    vk_location(1) float2 uv : TEXCOORD0;
    vk_location(2) float4 col : COLOR0;
};

ps_input main(vs_input input)
{
    ps_input output;
    output.pos = float4(input.pos * scale + offset, 0.0, 1.0);
    output.col = input.col;
    output.uv = input.uv;
    return output;
}

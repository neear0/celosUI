// what everything in the draw lists is drawn with that has no shader of its own: text, images and filled shapes, which
// are the vertex color times the texture, and the effects of batched.hlsli. one shader for all of them so that a draw
// isn't interrupted by an effect

#define EFFECT_NONE
#include "effect.hlsli"
#include "batched.hlsli"

struct batched { // matches celosia::effects::t_batched
    float4 rect;
    float4 color_a;
    float4 color_b;
    float4 params;
};
#ifdef VULKAN
[[vk::binding(0, 1)]] cbuffer batch
#else
cbuffer batch : register(b1) // b0 is for an effect with its own shader
#endif
{
    batched effects[256]; // celosia::effects::max_batched
};

float4 main(ps_input input) : SV_Target
{
    float4 texel = source_texture.Sample(source_sampler, input.uv); // out here, sampling can't be in a branch
    [branch]
    if (input.uv.x < 65535.5) // celosia::effects::batched_uv
        return input.col * texel;

    batched e = effects[(uint)(input.uv.x - 65535.5) & 255u];
    [branch]
    if (input.uv.y < 0.5)
        return gradient(input.pos.xy, e.rect, e.color_a, e.color_b, e.params, input.col.a);
    [branch]
    if (input.uv.y < 1.5)
        return glow(input.pos.xy, e.rect, e.color_a, e.params, input.col.a);
    return grain(input.pos.xy, e.rect, e.params, input.col.a);
}

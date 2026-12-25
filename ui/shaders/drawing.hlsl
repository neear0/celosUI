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

// how much of the pixel is in a round corner, see t_drawlist::round(): the texture coordinate is how far it's into it, 1 at the
// edge. moved by how much from one pixel to the next: pixel, that says how large the corner is
float round_corner(float2 uv, float pixel)
{
    float kind = floor(uv.y / 8.0 + 0.5); // round_step
    float2 into = float2(uv.x + 1024.0, uv.y - kind * 8.0); // round_uv
    float thickness = floor(kind / 2.0) / 8.0;
    float from_edge = ((kind - 2.0 * floor(kind / 2.0) > 0.5 ? max(into.x, into.y) : length(into)) - 1.0) / max(pixel, 0.000001);
    return coverage(from_edge) - (thickness > 0.0 ? coverage(from_edge + thickness) : 0.0);
}

float4 main(ps_input input) : SV_Target
{
    float2 right = ddx(input.uv), down = ddy(input.uv);
    [branch]
    if (input.uv.x < -1536.0) // plain_uv, all of it
        return input.col;
    [branch]
    if (input.uv.x < -512.0)
        return float4(input.col.rgb, input.col.a * round_corner(input.uv, sqrt(max(dot(right, right), dot(down, down)))));
    [branch]
    if (input.uv.x < 65535.5) { // celosia::effects::batched_uv
        float4 texel = source_texture.SampleLevel(source_sampler, input.uv, 0); // there's only the one, and Sample() can't be in a branch
#ifdef MASK
        texel.rgb = 1.0; // it's black there
#endif
        return input.col * texel;
    }

    batched e = effects[(uint)(input.uv.x - 65535.5) & 255u];
    [branch]
    if (input.uv.y < 0.5)
        return gradient(input.pos.xy, e.rect, e.color_a, e.color_b, e.params, input.col.a);
    [branch]
    if (input.uv.y < 1.5)
        return glow(input.pos.xy, e.rect, e.color_a, e.params, input.col.a);
    return grain(input.pos.xy, e.rect, e.params, input.col.a);
}

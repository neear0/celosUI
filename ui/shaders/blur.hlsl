// frosted glass: tints what was drawn before it and has been blurred. the texture is a copy of the frame so far, with the
// blur in one of its smaller levels (soften.hlsl put it there). a blur has nothing finer than the level's pixels, so
// that costs a few samples here instead of a whole kernel, and looks the same.
// color_a tint (alpha = how much of it), params: x rounding, y radius in pixels, z the level.
// drawn without blending: blended over the frame, a see-through frame (over the os blur) would keep showing through
// sharp. the copy has what's under each pixel too, so the shader mixes the glass into it at the edges and fades itself

#include "effect.hlsli"

float4 smooth_sample(float2 pos, float level) { // cubic b-spline, plain linear sampling would show the big pixels. pos in framebuffer pixels
    float2 size;
    float levels;
    source_texture.GetDimensions((uint)level, size.x, size.y, levels);
    float2 p = pos / exp2(level) - 0.5;
    float2 f = frac(p);
    p -= f;

    float2 w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0; // of the four pixels in each direction
    float2 w1 = 2.0 / 3.0 - f * f * (1.0 - f * 0.5);
    float2 w3 = f * f * f / 6.0;
    float2 low = w0 + w1, high = 1.0 - low;
    float2 a = (p - 0.5 + w1 / low) / size; // linear sampling reads two of them at once
    float2 b = (p + 1.5 + w3 / high) / size;
    return (source_texture.SampleLevel(source_sampler, a, level) * low.x + source_texture.SampleLevel(source_sampler, float2(b.x, a.y), level) * high.x) * low.y +
        (source_texture.SampleLevel(source_sampler, float2(a.x, b.y), level) * low.x + source_texture.SampleLevel(source_sampler, b, level) * high.x) * high.y;
}

float4 main(ps_input input) : SV_Target
{
    float4 under = source_texture.Load(int3(input.pos.xy, 0)); // what's there now, unblurred
    float4 blurred = lerp(under, smooth_sample(input.pos.xy, effect.params.z), saturate(effect.params.y / 3.0)); // the smallest level blurs a little by itself

    // the frame holds colors already multiplied by their alpha (ImGui's blending onto a cleared frame does that), the tint goes over them the same way
    float4 glass = float4(lerp(blurred.rgb, effect.color_a.rgb, effect.color_a.a) + dither(input.pos.xy), lerp(blurred.a, 1.0, effect.color_a.a));
    return lerp(under, glass, coverage(rounded_rect_distance(input.pos.xy, effect.rect, effect.params.x)) * input.col.a);
}

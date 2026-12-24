// the entry point of a shader made of an effect_main(): cuts off the corners, smooths the edges, evens out banding and
// fades it with what it's drawn on. its generated file includes effect.hlsli, the shader and then this, see celosui_add_shader()

float4 main(ps_input input) : SV_Target
{
    from_edge = rounded_rect_distance(input.pos.xy, effect_rect, rounding);
    float4 color = effect_main(local_position(input.pos.xy), input.pos.xy - effect_rect.xy);
    color.rgb += dither(input.pos.xy);
#ifdef EFFECT_OUTSIDE // it goes on past the edge, for as many pixels as its parameter says
    float shape = coverage(from_edge - outside);
#else
    float shape = coverage(from_edge);
#endif
    [branch]
    if (effect_own_shape > 0.0)
        shape = source_texture.SampleLevel(source_sampler, input.uv, 0).a; // of the glyph. what isn't text has all of it
    shape *= input.col.a * effect_alpha;
#ifdef EFFECT_BEHIND // drawn without blending, what it returns takes the place of what's there. see blur.hlsl
    color = float4(saturate(color.rgb) * color.a, color.a);
    return lerp(behind_texture.Load(int3(input.pos.xy, 0)), color, shape);
#else
    return float4(color.rgb, color.a * shape);
#endif
}

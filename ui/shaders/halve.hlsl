// one level of the copy of the frame into the next smaller one: each pixel is the average of four, linear sampling
// between them does that. what soften.hlsl reads for a big blur

#include "effect.hlsli"

float4 main(float4 pos : SV_POSITION) : SV_Target
{
    float2 size;
    source_texture.GetDimensions(size.x, size.y);
    return source_texture.SampleLevel(source_sampler, pos.xy * 2.0 / size, 0);
}

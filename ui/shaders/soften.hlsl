// the blur of the frosted glass: from one level of the copy of the frame into the next smaller one, where blur.hlsl
// takes it from. the renderers run it for the part of the frame that's behind glass, with the glass's constants.
// params: w how far it blurs in pixels of the level it reads

#include "effect.hlsli"

#define SAMPLES 48

float4 main(float4 pos : SV_POSITION) : SV_Target
{
    float2 size;
    source_texture.GetDimensions(size.x, size.y);
    float2 center = pos.xy * 2.0;
    float4 sum = 0.0;
    float weight_sum = 0.0;

    [unroll]
    for (int i = 0; i < SAMPLES; i++) { // points spread evenly over a disc (golden angle spiral), weighted towards the middle
        float r = sqrt((i + 0.5) / SAMPLES);
        float angle = i * 2.39996323;
        float weight = exp(-2.0 * r * r);
        sum += source_texture.SampleLevel(source_sampler, (center + float2(cos(angle), sin(angle)) * r * effect.params.w) / size, 0) * weight;
        weight_sum += weight;
    }
    return sum / weight_sum + float4((float3)dither(pos.xy), 0.0); // stored with 8 bits, smooth gradients would get steps
}

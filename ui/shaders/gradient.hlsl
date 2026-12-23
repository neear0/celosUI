// the gradient of batched.hlsli by itself, for effects::draw(), once its file was changed while running and when a frame
// has more effects than fit in one batch
#include "batched.hlsli"

float4 main(ps_input input) : SV_Target
{
    return gradient(input.pos.xy, effect.rect, effect.color_a, effect.color_b, effect.params, input.col.a);
}

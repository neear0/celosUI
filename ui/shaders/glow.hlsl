// the glow of batched.hlsli by itself, for effects::draw(), once its file was changed while running and when a frame
// has more effects than fit in one batch
#include "batched.hlsli"

float4 main(ps_input input) : SV_Target
{
    return glow(input.pos.xy, effect.rect, effect.color_a, effect.params, input.col.a);
}

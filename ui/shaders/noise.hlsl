// the noise of batched.hlsli by itself, for effects::draw(), once its file was changed while running and when a frame
// has more effects than fit in one batch
#include "batched.hlsli"

float4 main(ps_input input) : SV_Target
{
    return grain(input.pos.xy, effect.rect, effect.params, input.col.a);
}

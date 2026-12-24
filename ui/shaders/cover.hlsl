// vertex shader of a triangle that covers everything, for halve.hlsl, soften.hlsl and clear.hlsl. it needs no vertices
float4 main(uint index : SV_VertexID) : SV_POSITION
{
    return float4(index == 1 ? 3.0 : -1.0, index == 2 ? 3.0 : -1.0, 0.0, 1.0);
}

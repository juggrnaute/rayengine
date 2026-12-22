// A triangle from the vertex index alone: no buffers or textures, so only the pipeline and the copy back are tested.
struct Varyings
{
    float4 position : SV_Position;
    float3 color : COLOR;
};

Varyings MainVs(uint index : SV_VertexID)
{
    const float2 positions[3] = { float2(-0.7, -0.6), float2(0.0, 0.7), float2(0.7, -0.6) };
    const float3 colors[3] = { float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1) };
    Varyings result;
    result.position = float4(positions[index], 0, 1);
    result.color = colors[index];
    return result;
}

float4 MainFs(Varyings input) : SV_Target
{
    return float4(input.color, 1);
}

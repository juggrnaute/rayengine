// Interface.cpp's compute pass: red across, green down, blue from the frame's settings.
cbuffer Settings : register(b0) { float4 g_Settings; };
RWTexture2D<float4> t_Out : register(u0);

[numthreads(8, 8, 1)]
void Fill(uint2 id : SV_DispatchThreadID)
{
    t_Out[id] = float4((float2(id) + 0.5) / 128.0, g_Settings.x, 1.0);
}

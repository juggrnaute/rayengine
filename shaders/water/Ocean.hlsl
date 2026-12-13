// RayEngine - the simulated ocean, every frame (Water Realistic, R1; water/OceanSpectrum.h): for
// each cascade, the starting waves turned to this moment (Evolve), inverse FFTs along the rows then
// the columns (FftRows, FftColumns: one group a line, the line in groupshared memory), then the
// heights, sideways movement and slopes written out (Assemble) with their smaller levels (Downsample),
// for water shaders to read (surface/Ocean.hlsli).
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "water/OceanSpectrum.h"

struct OceanPassConstants
{
    float size;         // the cascade's size, metres
    float cycle;        // the time as a fraction of the sea's repeat, 0 to 1 (OceanPhase)
    float choppiness;   // the sideways movement's scale
    uint pad;
};

VK_PUSH_CONSTANT ConstantBuffer<OceanPassConstants> g_Ocean : register(b0);

Texture2D<float4> t_Start          : register(t0);   // Evolve: the starting waves; Downsample: the level above's displacement
Texture2D<float4> t_Slopes         : register(t1);   // Downsample: the level above's slopes
// (Read and written: their formats said for Vulkan.)
#ifdef SPIRV
#define OCEAN_FORMAT(f) [[vk::image_format(f)]]
#else
#define OCEAN_FORMAT(f)
#endif
OCEAN_FORMAT("rgba32f") RWTexture2D<float4> u_Packed0 : register(u0);        // two complex fields each (OceanEvolve)
OCEAN_FORMAT("rgba32f") RWTexture2D<float4> u_Packed1 : register(u1);
OCEAN_FORMAT("rgba16f") RWTexture2D<float4> u_Displacement : register(u2);   // sideways x, height, sideways z, d(sideways x)/dz
OCEAN_FORMAT("rgba16f") RWTexture2D<float4> u_SlopesOut : register(u3);      // d(height)/dx, d(height)/dz, d(sideways x)/dx, d(sideways z)/dz

[numthreads(16, 16, 1)]
void Evolve(uint2 cell : SV_DispatchThreadID)
{
    if (any(cell >= uint2(OCEAN_N, OCEAN_N)))
        return;
    float4 a, b;
    OceanEvolve(t_Start.Load(int3(cell, 0)), OceanWaveNumber(int(cell.x), int(cell.y), g_Ocean.size), g_Ocean.cycle, a, b);
    u_Packed0[cell] = a;
    u_Packed1[cell] = b;
}

// One line of OCEAN_N values, four complex fields each, transformed in groupshared memory by
// OCEAN_N / 2 threads (each one butterfly a stage).
groupshared float4 s_Line0[OCEAN_N];
groupshared float4 s_Line1[OCEAN_N];

float4 Butterfly(float4 top, float4 bottom, float2 twiddle, bool plus)
{
    const float2 b0 = OceanComplexMul(bottom.xy, twiddle);
    const float2 b1 = OceanComplexMul(bottom.zw, twiddle);
    return plus ? float4(top.xy + b0, top.zw + b1) : float4(top.xy - b0, top.zw - b1);
}

void TransformLine(uint thread)
{
    for (uint length = 2u; length <= uint(OCEAN_N); length *= 2u)
    {
        GroupMemoryBarrierWithGroupSync();
        uint first, second;
        float2 twiddle;
        OceanButterfly(thread, length, first, second, twiddle);
        const float4 top0 = s_Line0[first], bottom0 = s_Line0[second];
        const float4 top1 = s_Line1[first], bottom1 = s_Line1[second];
        GroupMemoryBarrierWithGroupSync();
        s_Line0[first] = Butterfly(top0, bottom0, twiddle, true);
        s_Line0[second] = Butterfly(top0, bottom0, twiddle, false);
        s_Line1[first] = Butterfly(top1, bottom1, twiddle, true);
        s_Line1[second] = Butterfly(top1, bottom1, twiddle, false);
    }
    GroupMemoryBarrierWithGroupSync();
}

[numthreads(OCEAN_N / 2, 1, 1)]
void FftRows(uint thread : SV_GroupThreadID, uint row : SV_GroupID)
{
    for (uint i = thread; i < uint(OCEAN_N); i += uint(OCEAN_N) / 2u)
    {
        s_Line0[OceanBitReverse(i)] = u_Packed0[uint2(i, row)];
        s_Line1[OceanBitReverse(i)] = u_Packed1[uint2(i, row)];
    }
    TransformLine(thread);
    for (uint j = thread; j < uint(OCEAN_N); j += uint(OCEAN_N) / 2u)
    {
        u_Packed0[uint2(j, row)] = s_Line0[j];
        u_Packed1[uint2(j, row)] = s_Line1[j];
    }
}

[numthreads(OCEAN_N / 2, 1, 1)]
void FftColumns(uint thread : SV_GroupThreadID, uint column : SV_GroupID)
{
    for (uint i = thread; i < uint(OCEAN_N); i += uint(OCEAN_N) / 2u)
    {
        s_Line0[OceanBitReverse(i)] = u_Packed0[uint2(column, i)];
        s_Line1[OceanBitReverse(i)] = u_Packed1[uint2(column, i)];
    }
    TransformLine(thread);
    for (uint j = thread; j < uint(OCEAN_N); j += uint(OCEAN_N) / 2u)
    {
        u_Packed0[uint2(column, j)] = s_Line0[j];
        u_Packed1[uint2(column, j)] = s_Line1[j];
    }
}

[numthreads(16, 16, 1)]
void Assemble(uint2 cell : SV_DispatchThreadID)
{
    if (any(cell >= uint2(OCEAN_N, OCEAN_N)))
        return;
    const float sign = OceanGridSign(cell.x, cell.y);
    const float4 a = u_Packed0[cell] * sign;
    const float4 b = u_Packed1[cell] * sign;
    const float chop = g_Ocean.choppiness;
    // (Each field is real: the real and imaginary parts of the packed pairs.)
    u_Displacement[cell] = float4(a.x * chop, a.z, a.y * chop, a.w * chop);
    u_SlopesOut[cell] = float4(b.x, b.y, b.z * chop, b.w * chop);
}

// The next smaller level: each texel the average of four (the waves wrap, so the edges do too).
[numthreads(8, 8, 1)]
void Downsample(uint2 cell : SV_DispatchThreadID)
{
    uint width, height;
    u_Displacement.GetDimensions(width, height);
    if (any(cell >= uint2(width, height)))
        return;
    const int2 p = int2(cell) * 2;
    u_Displacement[cell] = 0.25 * (t_Start.Load(int3(p, 0)) + t_Start.Load(int3(p + int2(1, 0), 0)) + t_Start.Load(int3(p + int2(0, 1), 0))
        + t_Start.Load(int3(p + int2(1, 1), 0)));
    u_SlopesOut[cell] = 0.25 * (t_Slopes.Load(int3(p, 0)) + t_Slopes.Load(int3(p + int2(1, 0), 0)) + t_Slopes.Load(int3(p + int2(0, 1), 0))
        + t_Slopes.Load(int3(p + int2(1, 1), 0)));
}

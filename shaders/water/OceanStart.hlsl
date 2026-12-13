// RayEngine - the simulated ocean's starting waves, made on the GPU whenever the Water's settings or
// the wind change (water R7, 2026-10-22: "I do want to vary wind realtime"; water/OceanSpectrum.h):
//   Start: each grid cell's starting wave (OceanStartingWave) for one cascade.
//   SlopeRows: for each row of cells, its waves' slopes (OceanCellSlopeCovariance) added up by the
//     smaller level of the textures that averages them away (OceanLostLevel).
//   SlopeTable: the rows added up, and level by level onwards: the slopes every level has lost, the
//     sun's glitter table the water shaders read (surface/Ocean.hlsli's OceanUnseenSlopes).
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "water/OceanSpectrum.h"

VK_PUSH_CONSTANT ConstantBuffer<OceanSpectrumParameters> g_Spectrum : register(b0);

#ifdef SPIRV
#define OCEAN_FORMAT(f) [[vk::image_format(f)]]
#else
#define OCEAN_FORMAT(f)
#endif
OCEAN_FORMAT("rgba32f") RWTexture2D<float4> u_Start : register(u0);   // the cascade's starting waves
OCEAN_FORMAT("rgba32f") RWTexture2D<float4> u_Rows : register(u1);    // x: the level, y: the row; x x, z z, x z slopes
OCEAN_FORMAT("rgba32f") RWTexture2D<float4> u_Table : register(u2);   // x: the level, y: the cascade

static const uint c_Levels = uint(OCEAN_LOG2_N) + 1u;

[numthreads(16, 16, 1)]
void Start(uint2 cell : SV_DispatchThreadID)
{
    if (any(cell >= uint2(OCEAN_N, OCEAN_N)))
        return;
    u_Start[cell] = OceanStartingWave(int(cell.x), int(cell.y), g_Spectrum);
}

// One group a row, one thread a cell: each cell's slopes, then the first few threads each add up one
// level's (from groupshared memory).
groupshared float3 s_Covariance[OCEAN_N];
groupshared uint s_Level[OCEAN_N];

[numthreads(OCEAN_N, 1, 1)]
void SlopeRows(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID)
{
    const uint row = group.x;
    const int n = int(thread.x);
    s_Level[n] = OceanLostLevel(n, int(row));
    s_Covariance[n] = OceanCellSlopeCovariance(n, int(row), g_Spectrum);
    GroupMemoryBarrierWithGroupSync();
    if (thread.x < c_Levels)
    {
        float3 lost = 0.0;
        for (uint i = 0u; i < uint(OCEAN_N); ++i)
            if (s_Level[i] == thread.x)
                lost += s_Covariance[i];
        u_Rows[uint2(thread.x, row)] = float4(lost, 0.0);
    }
}

// One group of OCEAN_N threads: each row's sums added up per level (each thread a row, in
// groupshared halves), then level by level onwards.
groupshared float3 s_Sums[OCEAN_N];

[numthreads(OCEAN_N, 1, 1)]
void SlopeTable(uint3 thread : SV_GroupThreadID)
{
    // (The capillary ripples: shorter than any cascade's waves, lost from the full-size level on.)
    float3 total = g_Spectrum.cascade == uint(OCEAN_CASCADES - 1)
        ? float3(g_Spectrum.capillaryXX, g_Spectrum.capillaryZZ, g_Spectrum.capillaryXZ) : 0.0;
    for (uint level = 0u; level < c_Levels; ++level)
    {
        s_Sums[thread.x] = u_Rows[uint2(level, thread.x)].xyz;
        GroupMemoryBarrierWithGroupSync();
        for (uint stride = uint(OCEAN_N) / 2u; stride > 0u; stride /= 2u)
        {
            if (thread.x < stride)
                s_Sums[thread.x] += s_Sums[thread.x + stride];
            GroupMemoryBarrierWithGroupSync();
        }
        // (Every wave this level or a bigger one before it averages away: this level loses those too.)
        total += s_Sums[0];
        if (thread.x == 0u)
        {
            u_Table[uint2(level, g_Spectrum.cascade)] = float4(total, 0.0);
            // (Past the levels: the measured sea's slopes, the glitter's scale's target; the Wave Detail.)
            if (level == 0u)
                u_Table[uint2(c_Levels, g_Spectrum.cascade)] = float4(g_Spectrum.measuredSlopes, g_Spectrum.waveDetail, g_Spectrum.glints, 0.0);
        }
        GroupMemoryBarrierWithGroupSync();
    }
}

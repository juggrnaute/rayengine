// RayEngine - froxel fog debug (FOG_DEBUG_SPIKES): the grid's cell that stands out most, from the
// columns' (FogIntegrate), into one record the CPU reads back and the Console prints.
// Copyright (c) 2026 RayEngine contributors.

#include "fog/FogCommon.hlsli"

#define REDUCE_THREADS 256
groupshared float s_Ratio[REDUCE_THREADS];
groupshared uint s_Index[REDUCE_THREADS];

[numthreads(REDUCE_THREADS, 1, 1)]
void main(uint thread : SV_GroupIndex)
{
    const uint columns = g_Fog.gridSize.x * g_Fog.gridSize.y;
    float bestRatio = -1.0;
    uint bestIndex = 0;
    for (uint i = thread; i < columns; i += REDUCE_THREADS)
    {
        const float ratio = u_Spikes[i].excess;   // the one that would show most
        if (ratio > bestRatio)
        {
            bestRatio = ratio;
            bestIndex = i;
        }
    }
    s_Ratio[thread] = bestRatio;
    s_Index[thread] = bestIndex;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = REDUCE_THREADS / 2; stride > 0; stride /= 2)
    {
        if (thread < stride && s_Ratio[thread + stride] > s_Ratio[thread])
        {
            s_Ratio[thread] = s_Ratio[thread + stride];
            s_Index[thread] = s_Index[thread + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (thread == 0)
        u_SpikeResult[0] = u_Spikes[s_Index[0]];
}

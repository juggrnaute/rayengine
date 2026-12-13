// RayEngine - spray and mist, every frame (water realism R5; water/Spray.h): each column of the spray
// grid finds once whether the shore's waves beneath it are breaking (water/ShoreWaves.hlsli's
// ShoreSurf: their lips curling, their crests past breaking) and where their crest's surface is; then
// each cell up the column takes the spray carried to it (from where the wind and its fall bring it,
// last frame's grid read there), spreads out a little and fades, and gets more over a breaking crest.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "water/Spray.h"
#include "water/ShoreWaves.hlsli"

VK_PUSH_CONSTANT ConstantBuffer<SprayPassConstants> g_Spray : register(b0);

Texture3D<float> t_Previous : register(t0);   // last frame's spray
Texture2D<float4> t_Shore : register(t1);     // the shore map (ShorePass)
SamplerState s_Clamp : register(s0);
#ifdef SPIRV
[[vk::image_format("r16f")]]
#endif
RWTexture3D<float> u_Spray : register(u0);

static const float3 c_Size = float3(SPRAY_NX, SPRAY_NY, SPRAY_NZ) * SPRAY_CELL;

// Last frame's spray at `p` (a world position): 0 outside its grid.
float Previous(float3 p)
{
    const float3 uvw = (p - g_Spray.previousOrigin) / c_Size;
    if (any(uvw < 0.0) || any(uvw > 1.0))
        return 0.0;
    return t_Previous.SampleLevel(s_Clamp, uvw, 0);
}

// The shore's waves at the still water's point `position`: how hard they crash there (0 to 1) and
// their surface's height from the water's level, and the water's sideways movement there.
float Crashing(float2 position, ShoreParameters shore, out float surface, out float2 moved)
{
    surface = 0.0;
    moved = 0.0;
    const float2 uv = (position - shore.origin) / SHORE_AREA;
    if (any(uv < 0.0) || any(uv > 1.0))
        return 0.0;
    const ShoreHere here = ShoreFromSample(t_Shore.SampleLevel(s_Clamp, uv, 0), true);
    float3 offset, fold;
    float2 slope;
    float breaking, lip;
    ShoreSurf(here, shore, position, g_Spray.time, SPRAY_CELL, g_Spray.curlFootprint, g_Spray.curlFootprint, offset, slope, fold, breaking, lip);
    surface = offset.y;
    moved = offset.xz;
    return max(lip, 0.5 * saturate((breaking - 0.9) / 0.1));
}

[numthreads(8, 1, 8)]
void main(uint3 column : SV_DispatchThreadID)
{
    if (column.x >= uint(SPRAY_NX) || column.z >= uint(SPRAY_NZ))
        return;
    const float2 xz = g_Spray.origin.xz + (float2(column.xz) + 0.5) * SPRAY_CELL;

    // The waves beneath, once for the column: the still water's point whose water is here now (the
    // waves, and a curling lip most of all, move it sideways: one step back finds it).
    float crashing = 0.0, surface = 0.0, height = 0.0;
    if (g_Spray.amount > 0.0 && g_Spray.dt > 0.0 && g_Spray.shoreOmega > 0.0)
    {
        ShoreParameters shore;
        shore.origin = g_Spray.shoreOrigin;
        shore.omega = g_Spray.shoreOmega;
        shore.amplitude = g_Spray.shoreAmplitude;
        shore.swellWay = g_Spray.shoreSwellWay;
        float2 moved;
        Crashing(xz, shore, surface, moved);
        crashing = Crashing(xz - moved, shore, surface, moved);
        height = 2.6 * shore.amplitude;   // (the waves' height near breaking, shoaled)
    }

    const float3 velocity = float3(g_Spray.wind.x * SPRAY_WIND_SHARE, -SPRAY_FALL, g_Spray.wind.y * SPRAY_WIND_SHARE);
    for (uint y = 0; y < uint(SPRAY_NY); ++y)
    {
        const uint3 cell = uint3(column.x, y, column.z);
        const float3 p = g_Spray.origin + (float3(cell) + 0.5) * SPRAY_CELL;
        float carried = 0.0, neighbours = 0.0;
        if (g_Spray.fresh == 0u)
        {
            // Carried here: from where the wind (the drops lag it) and the drops' fall bring it.
            const float3 from = p - velocity * g_Spray.dt;
            carried = Previous(from);
            const float c = SPRAY_CELL;
            neighbours = (Previous(from + float3(c, 0, 0)) + Previous(from - float3(c, 0, 0)) + Previous(from + float3(0, c, 0))
                + Previous(from - float3(0, c, 0)) + Previous(from + float3(0, 0, c)) + Previous(from - float3(0, 0, c))) / 6.0;
        }
        const float source = SpraySource(crashing, p.y - (g_Spray.waterLevel + surface), height, g_Spray.amount);
        u_Spray[cell] = SprayStep(carried, neighbours, source, g_Spray.dt);
    }
}

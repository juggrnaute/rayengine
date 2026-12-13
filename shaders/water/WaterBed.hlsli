// RayEngine - what's under the water at a point, for the shore map (water/Shore.hlsl) and the swash
// (water/Swash.hlsl): rays straight down through the scene, passing things in the open air above the
// water's level (water/Shore.h's ShoreBedHit says how: by counting the surfaces crossed).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_WATER_BED_HLSLI
#define RAY_WATER_BED_HLSLI

#include "water/Shore.h"

// The height of the bed under the water's level `waterLevel` at `position` (x, z): the bottom there,
// or, where something solid stands at the water's level, as high as it reaches; no bottom found,
// SHORE_BED_NONE under the water's level. Only solid things count (see-through ones, the water
// itself among them, are passed).
float WaterBedHeight(RaytracingAccelerationStructure scene, float2 position, float waterLevel)
{
    RayDesc ray;
    ray.Origin = float3(position.x, waterLevel + 200.0, position.y);
    ray.Direction = float3(0.0, -1.0, 0.0);
    ray.TMin = 0.0;
    ray.TMax = 200.0 + SHORE_BED_NONE;
    int above = 0;
    float top = 0.0, lowest = 0.0;
    for (int i = 0; i < SHORE_BED_HITS; ++i)
    {
        RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
        query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);
        query.Proceed();
        if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
            break;
        const float t = query.CommittedRayT();
        float bed;
        if (ShoreBedHit(ray.Origin.y - t, waterLevel, above, top, lowest, bed))
            return bed;
        ray.TMin = t + 1e-3;   // (on past it)
    }
    return ShoreBedMissed(above, top, lowest, waterLevel);
}

#endif // RAY_WATER_BED_HLSLI

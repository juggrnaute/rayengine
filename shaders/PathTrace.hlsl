// RayEngine - reference path tracer.
// Brute-force multi-bounce path tracing with progressive accumulation. It is the
// ground-truth view for checking the real-time renderer: same materials (Brdf.hlsli,
// Lambert diffuse plus GGX specular), no reuse, no denoiser, just many samples.
// Emissive surfaces and the sky are the light sources; paths find them only by
// bouncing (no light sampling), which is slow to converge but has no bias.
// The height fog (step F3 of the fog spike) is true volumetric fog here, the ground truth for the
// real-time froxel grid: paths scatter in it at random distances (FogScatterDistance), as often as
// its thickness says, everywhere (not only within Max Distance) and on every bounce, so fog shows
// in reflections and is lit by bounce light. At each scattering point the lights are sampled
// directly with a shadow ray (paths would almost never find a light by chance in the fog); the
// light a scattered path then reaches by chance is left out, as it is counted that way.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces clouds sky volumes

#ifndef RAY_RUNS_VOLUMES   // (the Fog's Shader)
#define RAY_RUNS_VOLUMES
#endif

#pragma pack_matrix(row_major)

#define CLOUDS_FULL_SHADER   // (it walks through the volumetric clouds: sky/Clouds.hlsli)
#include "pathtrace/PathTraceCommon.hlsli"

// Inline ray queries: the hit's surface worked out here, its shader looked up from the material.
TracedSurface TraceSurface(float3 origin, float3 dir, float coneWidth, float coneSpread)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = 1.0e30;

    RayQuery<RAY_FLAG_NONE, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
    RAY_QUERY_PROCEED(query, coneWidth, coneSpread)
    TracedSurface traced = (TracedSurface)0;
    traced.hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (traced.hit)
    {
        traced.t = query.CommittedRayT();
        traced.surface = GetSurfaceHit(query.CommittedInstanceID(), query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(),
            query.CommittedTriangleBarycentrics(), dir, coneWidth + traced.t * coneSpread);
    }
    return traced;
}

#include "pathtrace/PathTracePath.hlsli"

[numthreads(PATH_TRACE_GROUP_SIZE, PATH_TRACE_GROUP_SIZE, 1)]
void main(uint2 thread : SV_DispatchThreadID)
{
    ShadePixel(thread);   // (a pixel of the thread's block; off the screen's edge: nothing)
}

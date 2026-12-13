// RayEngine - Deform's measurement (D0, docs/plans/deform.md; --deform-bench): one ray per pixel
// from a camera above a field of instances, closest hit only, so its time is what the BLASes cost
// to trace (built at rest, refitted after bending, or rebuilt bent). The hit distances are summed
// so the work can't be skipped.
// Copyright (c) 2026 RayEngine contributors.

#include "bench/DeformBenchParameters.h"
#include <donut/shaders/binding_helpers.hlsli>

VK_PUSH_CONSTANT ConstantBuffer<DeformBenchConstants> g_Bench : register(b0);
RaytracingAccelerationStructure t_Scene : register(t0);
RWStructuredBuffer<uint> u_Sum : register(u0);

[numthreads(DEFORM_BENCH_GROUP_SIZE, DEFORM_BENCH_GROUP_SIZE, 1)]
void Trace(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Bench.size))
        return;
    const float2 ndc = (float2(pixel) + 0.5) / float2(g_Bench.size) * 2.0 - 1.0;
    RayDesc ray;
    ray.Origin = g_Bench.origin;
    ray.Direction = normalize(g_Bench.forward + ndc.x * g_Bench.right - ndc.y * g_Bench.up);
    ray.TMin = 0.0;
    ray.TMax = 1.0e6;

    RayQuery<RAY_FLAG_FORCE_OPAQUE, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_Scene, RAY_FLAG_NONE, 0xFF, ray);
    query.Proceed();
    const float t = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? query.CommittedRayT() : 0.0;
    if (t > 1.0e5)   // (never: keeps the sum from being optimised away)
        InterlockedAdd(u_Sum[0], 1u);
}

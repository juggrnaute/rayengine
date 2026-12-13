// RayEngine - editor picking: what is under the cursor (a click), or under a brush's sample points
// (placing on surfaces, the scatter brush). Rays traced through the same acceleration structure the
// renderer uses, so what is hit is exactly what is seen; instances in the ignore list are passed
// through (the prefab being dragged in, the selection being snapped).
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/bindless.h>
#include <donut/shaders/binding_helpers.hlsli>
#include "SceneTypes.h"
#include "EditorParameters.h"

VK_PUSH_CONSTANT ConstantBuffer<PickConstants> g_Const : register(b0);
RaytracingAccelerationStructure t_SceneBVH : register(t0);
StructuredBuffer<GpuInstance> t_Instances  : register(t1);
ByteAddressBuffer t_GeometryData           : register(t2);
StructuredBuffer<PickRay> t_Rays           : register(t3);
StructuredBuffer<uint> t_Ignore            : register(t4);
RWStructuredBuffer<PickResult> u_Result    : register(u0);

VK_BINDING(0, 1) ByteAddressBuffer t_BindlessBuffers[] : register(t0, space1);

bool Ignored(uint instanceIndex)
{
    const uint word = instanceIndex >> 5;
    return word < g_Const.ignoreWords && (t_Ignore[word] & (1u << (instanceIndex & 31))) != 0;
}

// The hit triangle's normal in the world, facing the ray.
float3 TriangleNormal(uint instanceIndex, uint geometryInBlas, uint primitiveIndex, float3 rayDir)
{
    GpuInstance instance = t_Instances[instanceIndex];
    GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + geometryInBlas) * c_SizeOfGeometryData);
    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];
    uint3 indices = indexBuffer.Load3(geometry.indexOffset + primitiveIndex * c_SizeOfTriangleIndices);
    float3 p0 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition)), 1.0));
    float3 p1 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition)), 1.0));
    float3 p2 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition)), 1.0));
    float3 n = cross(p1 - p0, p2 - p0);
    const float len = length(n);
    n = len > 0.0 ? n / len : -rayDir;
    return dot(n, rayDir) > 0.0 ? -n : n;
}

[numthreads(PICK_GROUP_SIZE, 1, 1)]
void main(uint index : SV_DispatchThreadID)
{
    if (index >= g_Const.rayCount)
        return;
    const PickRay input = t_Rays[index];
    RayDesc ray;
    ray.Origin = input.origin;
    ray.Direction = input.direction;
    ray.TMin = 0.0;
    ray.TMax = 1.0e30;

    // Every triangle comes back as a candidate (forced non-opaque), so ignored instances can be
    // passed through.
    RayQuery<RAY_FLAG_FORCE_NON_OPAQUE, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_FORCE_NON_OPAQUE, 0xFF, ray);
    while (query.Proceed())
    {
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && !Ignored(query.CandidateInstanceID()))
            query.CommitNonOpaqueTriangleHit();
    }

    PickResult result = (PickResult)0;
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        result.hit = 1;
        result.instanceIndex = query.CommittedInstanceID();
        result.distance = query.CommittedRayT();
        result.geometryIndex = query.CommittedGeometryIndex();
        result.normal = TriangleNormal(result.instanceIndex, result.geometryIndex, query.CommittedPrimitiveIndex(), input.direction);
    }
    u_Result[index] = result;
}

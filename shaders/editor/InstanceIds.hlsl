// RayEngine - editor selection outline, pass 1: which instance each pixel of the Scene panel
// shows (TLAS instance index + 1; 0 for none). Pixel-centre rays from the same camera as the
// renderers, so the outline sits exactly on the image. Runs only while something is selected.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "EditorParameters.h"

VK_PUSH_CONSTANT ConstantBuffer<OutlineConstants> g_Const : register(b0);
RaytracingAccelerationStructure t_SceneBVH : register(t0);
StructuredBuffer<uint> t_Masks : register(t1);   // the selection's bits, the colliders', then glass geometries' (SelectionOutline.hlsl)
RWTexture2D<uint> u_Ids : register(u0);

bool Bit(uint mask, uint words, uint index)
{
    return (t_Masks[mask * words + (index >> 5)] >> (index & 31)) & 1;
}

// Whether a ray for the outline goes on through this candidate: glass (not opaque, and the
// Transparent model) that isn't itself selected or outlined as a collider. Cut-out leaves stop it.
bool PassesThrough(uint instance, uint geometry)
{
    const uint words = (g_Const.instanceCount + 31u) / 32u;
    if (geometry >= g_Const.geometryCount || instance >= g_Const.instanceCount)
        return false;
    if ((t_Masks[2u * words + (geometry >> 5)] >> (geometry & 31)) & 1)
        return !Bit(0u, words, instance) && !Bit(1u, words, instance);
    return false;
}

[numthreads(OUTLINE_GROUP_SIZE, OUTLINE_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (pixel.x >= g_Const.width || pixel.y >= g_Const.height)
        return;
    const float2 uv = (float2(pixel) + 0.5) / float2(g_Const.width, g_Const.height);
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);

    RayDesc ray;
    ray.Origin = g_Const.cameraPosition;
    ray.Direction = normalize(g_Const.cameraForward + ndc.x * g_Const.cameraRight + ndc.y * g_Const.cameraUp);
    ray.TMin = 0.0;
    ray.TMax = 1.0e30;

    RayQuery<RAY_FLAG_NONE, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
    while (query.Proceed())
    {
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE
            && !PassesThrough(query.CandidateInstanceID(), query.CandidateInstanceContributionToHitGroupIndex() + query.CandidateGeometryIndex()))
            query.CommitNonOpaqueTriangleHit();
    }
    u_Ids[pixel] = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? query.CommittedInstanceID() + 1 : 0;
}

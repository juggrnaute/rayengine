// RayEngine - the deform pass (Deform D2, docs/plans/deform.md): every vertex of a deforming mesh
// moved by its material's shader's `Deform`, from the rest pose, every frame, before the mesh's
// BLAS is refitted and any ray is traced. Last frame's place goes into the previous-position range,
// so motion vectors follow the vertices (GBufferInitial reads it through the geometry table's
// prevPositionOffset): what the vertex buffer holds from last frame when the mesh was moved then
// (water R7: running the shader again for last frame's time cost as much as this frame's), else
// the shader run for last frame's time.
// Including SceneAccess.hlsli brings in the surface shaders, so when the editor compiles a
// project's shaders this pass is compiled again with them (ShaderBuild's SurfaceShaderPasses).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "SceneAccess.hlsli"
#include "deform/DeformParameters.h"

VK_PUSH_CONSTANT ConstantBuffer<DeformConstants> g_Deform : register(b0);
ByteAddressBuffer t_Rest        : register(t3);   // the rest pose, in the same layout
RWByteAddressBuffer u_Vertices  : register(u0);   // the mesh's vertex buffer (what rays see)

// The inverse of a 3x3 (rotation and scale); the identity when it has none (a zero scale).
float3x3 InverseOf(float3x3 m)
{
    const float3 c0 = cross(m[1], m[2]);
    const float3 c1 = cross(m[2], m[0]);
    const float3 c2 = cross(m[0], m[1]);
    const float det = dot(m[0], c0);
    if (abs(det) < 1e-12)
        return float3x3(1, 0, 0, 0, 1, 0, 0, 0, 1);
    return transpose(float3x3(c0, c1, c2)) / det;
}

DeformVertex Deformed(DeformVertex rest, float2 uv, float time, float3x3 objectToWorld, float3x3 worldToObject)
{
    DeformInput input;
    input.uv = uv;
    input.worldPosition = mul(objectToWorld, rest.position) + float3(g_Deform.toWorld0.w, g_Deform.toWorld1.w, g_Deform.toWorld2.w);
    input.objectToWorld = objectToWorld;
    input.worldToObject = worldToObject;
    input.time = time;
    input.wind = WindAt(input.worldPosition, time);
    input.phase = g_Deform.phase;
    input.boundsMin = g_Deform.boundsMin.xyz;
    input.boundsMax = g_Deform.boundsMax.xyz;
    input.origin = float3(g_Deform.toWorld0.w, g_Deform.toWorld1.w, g_Deform.toWorld2.w);
    input.vertexCount = g_Deform.vertexCount;
    DeformVertex v = rest;
    RunDeform(g_Deform.shader, v, input);
    // A shader's mistake (NaN, infinity) leaves the vertex where it was rather than poisoning the BLAS.
    if (!all(isfinite(v.position)) || !all(isfinite(v.normal)) || !all(isfinite(v.tangent)) || !all(isfinite(v.uv)))
        return rest;
    return v;
}

[numthreads(DEFORM_GROUP_SIZE, 1, 1)]
void main(uint vertex : SV_DispatchThreadID)
{
    if (vertex >= g_Deform.vertexCount)
        return;
    // Held this frame (Bend Copies in Turn): it doesn't move, so last frame's place is where it is
    // (no motion for DLSS to follow), and its ray tracing structure isn't refitted.
    if (g_Deform.previousValid == DEFORM_HOLD)
    {
        u_Vertices.Store3(g_Deform.prevPositionOffset + vertex * 12, u_Vertices.Load3(g_Deform.positionOffset + vertex * 12));
        return;
    }
    // A part whose material doesn't deform (a tree's trunk under swaying leaves) stays as it was
    // made: its vertices were written at rest and are never written again.
    if (g_Deform.maskOffset != DEFORM_NO_OFFSET && (t_Rest.Load(g_Deform.maskOffset + (vertex / 32) * 4) & (1u << (vertex % 32))) == 0)
        return;
    s_SurfaceBlock = g_Deform.materialBlock;

    DeformVertex rest;
    rest.position = asfloat(t_Rest.Load3(g_Deform.positionOffset + vertex * 12));
    rest.normal = g_Deform.normalOffset != DEFORM_NO_OFFSET ? Unpack_RGB8_SNORM(t_Rest.Load(g_Deform.normalOffset + vertex * 4)) : float3(0.0, 1.0, 0.0);
    rest.tangent = g_Deform.tangentOffset != DEFORM_NO_OFFSET ? Unpack_RGBA8_SNORM(t_Rest.Load(g_Deform.tangentOffset + vertex * 4)) : 0.0;
    const float2 uv = g_Deform.texCoordOffset != DEFORM_NO_OFFSET ? asfloat(t_Rest.Load2(g_Deform.texCoordOffset + vertex * 8)) : 0.0;
    rest.uv = uv;

    const float3x3 objectToWorld = float3x3(g_Deform.toWorld0.xyz, g_Deform.toWorld1.xyz, g_Deform.toWorld2.xyz);
    const float3x3 worldToObject = InverseOf(objectToWorld);
    // Last frame's place: as last frame left it (read before this frame's is written over it), or
    // worked out again.
    const bool frozen = g_Deform.frozenTime != 0u;   // (Freeze Wind: a measurement)
    const float3 before = g_Deform.previousValid != 0u ? asfloat(u_Vertices.Load3(g_Deform.positionOffset + vertex * 12))
                                                        : Deformed(rest, uv, frozen ? asfloat(g_Deform.frozenTime) : SurfacePreviousTime(),
                                                              objectToWorld, worldToObject).position;
    const DeformVertex now = Deformed(rest, uv, frozen ? asfloat(g_Deform.frozenTime) : SurfaceTime(), objectToWorld, worldToObject);

    u_Vertices.Store3(g_Deform.positionOffset + vertex * 12, asuint(now.position));
    u_Vertices.Store3(g_Deform.prevPositionOffset + vertex * 12, asuint(before));
    if (g_Deform.texCoordOffset != DEFORM_NO_OFFSET)
        u_Vertices.Store2(g_Deform.texCoordOffset + vertex * 8, asuint(now.uv));
    if (g_Deform.normalOffset != DEFORM_NO_OFFSET)
    {
        const float3 n = dot(now.normal, now.normal) > 0.0 ? normalize(now.normal) : rest.normal;
        u_Vertices.Store(g_Deform.normalOffset + vertex * 4, Pack_RGB8_SNORM(n));
    }
    if (g_Deform.tangentOffset != DEFORM_NO_OFFSET)
    {
        const float3 t = dot(now.tangent.xyz, now.tangent.xyz) > 0.0 ? normalize(now.tangent.xyz) : rest.tangent.xyz;
        u_Vertices.Store(g_Deform.tangentOffset + vertex * 4, Pack_RGBA8_SNORM(float4(t, rest.tangent.w < 0.0 ? -1.0 : 1.0)));
    }
}

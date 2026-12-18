// RayEngine - the lean pass (Deform D1, docs/plans/deform.md): every instance of a mesh whose
// material's shader has a `Lean` function tilts about its pivot as the function says, every frame,
// before any ray is traced. Its transform in the instance buffer (which every pass reads) and in
// the TLAS's instance list (built from that buffer right after) both get the leaned one; its
// previous transform gets the lean of last frame's time, so motion vectors follow the sway. The
// ECS keeps the authored transforms: a saved scene never holds a lean.
// Including SceneAccess.hlsli brings in the surface shaders, so when the editor compiles a
// project's shaders this pass is compiled again with them (ShaderBuild's SurfaceShaderPasses).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "SceneAccess.hlsli"
#include "deform/LeanParameters.h"

// One TLAS instance as the hardware reads it (nvrhi::rt::InstanceDesc, 64 bytes): the transform's
// three rows, then the ID, mask, hit group offset, flags and BLAS address, left as they are.
struct TlasInstance
{
    float4 row0;
    float4 row1;
    float4 row2;
    uint4 rest;
};

VK_PUSH_CONSTANT ConstantBuffer<LeanConstants> g_Lean : register(b0);
StructuredBuffer<GpuInstance> t_RestInstances    : register(t3);   // the leaning instances as placed, in list order
StructuredBuffer<uint> t_LeanList                : register(t4);   // their indices in the instance buffer
RWStructuredBuffer<GpuInstance> u_Instances      : register(u0);
RWStructuredBuffer<TlasInstance> u_TlasInstances : register(u1);

// The rotation by `angle` (radians) about unit `axis`.
float3x3 Rotation(float3 axis, float angle)
{
    const float s = sin(angle);
    const float c = cos(angle);
    const float t = 1.0 - c;
    return float3x3(
        t * axis.x * axis.x + c,          t * axis.x * axis.y - s * axis.z, t * axis.x * axis.z + s * axis.y,
        t * axis.x * axis.y + s * axis.z, t * axis.y * axis.y + c,          t * axis.y * axis.z - s * axis.x,
        t * axis.x * axis.z - s * axis.y, t * axis.y * axis.z + s * axis.x, t * axis.z * axis.z + c);
}

// `placed` tilted about its pivot as shader `shader`'s Lean says at `time`.
// How much an instance at `pivot` leans for a view (LeanConstants): 1 near, 0 past the Sway Distance.
float SwayFade(float3 pivot, float4 view)
{
    if (view.w <= 0.0)
        return 1.0;
    return saturate((view.w - distance(pivot, view.xyz)) / (0.2 * view.w));
}

float3x4 Leaned(float3x4 placed, uint shader, float time, float fade)
{
    const float3 pivot = float3(placed[0][3], placed[1][3], placed[2][3]);
    const float3 upAxis = float3(placed[0][1], placed[1][1], placed[2][1]);
    const float height = length(upAxis);
    if (height <= 0.0 || fade <= 0.0)
        return placed;
    LeanInput input;
    input.pivot = pivot;
    input.up = upAxis / height;
    input.height = height;
    input.time = time;
    input.wind = WindAt(pivot, time);
    float3 tilt = RunLean(shader, input) * fade;
    tilt -= input.up * dot(tilt, input.up);   // (only sideways: leaning, not stretching)
    const float amount = length(tilt);
    if (!(amount > 1e-6) || !all(isfinite(tilt)))   // (also NaN from a shader's mistake: stays upright)
        return placed;
    const float angle = atan(min(amount, LEAN_MAX_ANGLE_TAN));
    const float3x3 rotation = Rotation(normalize(cross(input.up, tilt / amount)), angle);
    const float3x3 basis = mul(rotation, (float3x3)placed);
    return float3x4(float4(basis[0], pivot.x), float4(basis[1], pivot.y), float4(basis[2], pivot.z));
}

[numthreads(LEAN_GROUP_SIZE, 1, 1)]
void main(uint id : SV_DispatchThreadID)
{
    if (id >= g_Lean.count)
        return;
    const uint index = t_LeanList[id];
    const GpuInstance placed = t_RestInstances[id];

    // Past the Sway Distance now and for the two dispatches before: already upright, nothing to write.
    const float3 pivot = float3(placed.transform[0][3], placed.transform[1][3], placed.transform[2][3]);
    const float3 pivotBefore = float3(placed.prevTransform[0][3], placed.prevTransform[1][3], placed.prevTransform[2][3]);
    const float fade = SwayFade(pivot, g_Lean.view);
    const float fadeBefore = SwayFade(pivotBefore, g_Lean.viewBefore);
    if (fade <= 0.0 && fadeBefore <= 0.0 && SwayFade(pivotBefore, g_Lean.viewEarlier) <= 0.0)
        return;

    // Its shader: the first of its mesh's materials whose shader leans (one object tilts one way).
    uint shader = 0xFFFFFFFFu;
    for (uint g = 0; g < placed.geometryCount && shader == 0xFFFFFFFFu; ++g)
    {
        const GeometryData geometry = LoadGeometryData(t_GeometryData, (placed.firstGeometryIndex + g) * c_SizeOfGeometryData);
        const uint block = SurfaceBlockOf(geometry.materialIndex);
        const uint candidate = t_SurfaceProperties.Load(block);
        if (SurfaceShaderLeans(candidate))
        {
            shader = candidate;
            s_SurfaceBlock = block;
        }
    }

    float3x4 now = placed.transform;
    float3x4 before = placed.prevTransform;
    if (shader != 0xFFFFFFFFu)
    {
        // (Freeze Wind holds the lean's time as it holds the deform's: it held only the deform, and frozen grass still
        // swayed by its lean, moving foliage's history in a still view (2026-12-18).)
        const bool frozen = g_Lean.frozenTime != 0u;
        now = Leaned(placed.transform, shader, frozen ? asfloat(g_Lean.frozenTime) : SurfaceTime(), fade);
        before = Leaned(placed.prevTransform, shader, frozen ? asfloat(g_Lean.frozenTime) : SurfacePreviousTime(), fadeBefore);
    }
    u_Instances[index].transform = now;
    u_Instances[index].prevTransform = before;
    const uint flags = u_Instances[index].flags;
    u_Instances[index].flags = shader != 0xFFFFFFFFu ? flags | GPU_INSTANCE_LEANS : flags & ~GPU_INSTANCE_LEANS;
    u_TlasInstances[index].row0 = now[0];
    u_TlasInstances[index].row1 = now[1];
    u_TlasInstances[index].row2 = now[2];
}

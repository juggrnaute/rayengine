// RayEngine - the place pass (deform/PlaceParameters.h): each listed instance's transform into the
// instance buffer (now and before: a jump), its TLAS entry (with its BLAS, or none: inactive) and,
// if it leans, the lean pass's placed list. Runs right before the lean pass.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "SceneTypes.h"
#include "deform/PlaceParameters.h"

// One TLAS instance as the hardware reads it (nvrhi::rt::InstanceDesc, 64 bytes), as deform/Lean.hlsl.
struct TlasInstance
{
    float4 row0;
    float4 row1;
    float4 row2;
    uint4 rest;     // x: instance ID and mask; y: hit group offset and flags; zw: the BLAS's address
};

VK_PUSH_CONSTANT ConstantBuffer<PlaceConstants> g_Place : register(b0);
StructuredBuffer<PlacedInstance> t_Placed : register(t0);
RWStructuredBuffer<GpuInstance> u_Instances : register(u0);
RWStructuredBuffer<TlasInstance> u_TlasInstances : register(u1);
RWStructuredBuffer<GpuInstance> u_LeanPlaced : register(u2);

[numthreads(PLACE_GROUP_SIZE, 1, 1)]
void main(uint id : SV_DispatchThreadID)
{
    if (id >= g_Place.count)
        return;
    const PlacedInstance p = t_Placed[id];
    const float3x4 transform = float3x4(p.row0, p.row1, p.row2);
    u_Instances[p.instance].transform = transform;
    u_Instances[p.instance].prevTransform = transform;
    u_TlasInstances[p.instance].row0 = p.row0;
    u_TlasInstances[p.instance].row1 = p.row1;
    u_TlasInstances[p.instance].row2 = p.row2;
    u_TlasInstances[p.instance].rest.zw = uint2(p.blasLow, p.blasHigh);
    if (p.leanSlot != PLACE_NOT_LEANING)
    {
        u_LeanPlaced[p.leanSlot].transform = transform;
        u_LeanPlaced[p.leanSlot].prevTransform = transform;
    }
}

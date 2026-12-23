// RayEngine - fills a Volume's cells (decision 0025, step 2): the component's Volume shader run once at the middle of each cell, faded
// towards the box's sides, its answers kept in the Volumes' texture: thickness and colour, and glow. A run a box, and only when
// something about the box changed or its shader moves (render/VolumePass).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] volumes

#ifndef RAY_RUNS_VOLUMES
#define RAY_RUNS_VOLUMES
#endif

#include <donut/shaders/binding_helpers.hlsli>
#include "VolumeBoxes.h"
// (As fog/FogVolume.hlsl: the shader's textures and settings, nothing else of the scene.)
#define SCENE_ACCESS_OWN_BVH
RaytracingAccelerationStructure t_SceneBVH : register(t0);
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
#include "SceneAccess.hlsli"
#include "fog/VolumeRun.hlsli"

VK_PUSH_CONSTANT ConstantBuffer<VolumeFillConstants> g_Fill : register(b0);
RWByteAddressBuffer u_VolumeMost   : register(u9);    // each box's thickest cell (float bits), for the Reference renderer
RWTexture3D<float4> u_VolumeShape  : register(u10);
RWTexture3D<float4> u_VolumeGlow   : register(u11);

[numthreads(VOLUME_GROUP, VOLUME_GROUP, VOLUME_GROUP)]
void main(uint3 cell : SV_DispatchThreadID)
{
    if (any(cell >= g_Fill.cells))
        return;
    const float3 local = (float3(cell) + 0.5) / float3(g_Fill.cells);
    VolumeInput input;
    input.position = float3(dot(g_Fill.toWorldX.xyz, local) + g_Fill.toWorldX.w, dot(g_Fill.toWorldY.xyz, local) + g_Fill.toWorldY.w,
        dot(g_Fill.toWorldZ.xyz, local) + g_Fill.toWorldZ.w);
    input.local = local;
    input.footprint = g_Fill.footprint;
    input.density = g_Fill.density;
    input.color = g_Fill.color;
    input.time = SurfaceTime();
    const VolumeOutput o = RunVolumeAt(g_Fill.block * SURFACE_BLOCK_BYTES, input);
    // (Thinner towards each side: no hard edge where the box ends.)
    const float3 in3 = min(local, 1.0 - local);
    const float3 fade3 = smoothstep(0.0, 1.0, in3 / max(g_Fill.edge, 1e-6));
    const float fade = fade3.x * fade3.y * fade3.z;
    const float density = o.density * fade;
    const uint3 at = g_Fill.atlasAt + cell;
    u_VolumeShape[at] = float4(density, o.color * density);
    u_VolumeGlow[at] = float4(o.emission * fade, 0.0);
    if (density > 0.0)
    {
        // (Rounded up past half precision's rounding, so it stays a bound on what the texture holds.)
        uint previous;
        u_VolumeMost.InterlockedMax(g_Fill.slot * 4u, asuint(density * 1.002 + 1e-4), previous);
    }
}

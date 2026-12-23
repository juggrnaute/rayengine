// RayEngine - shared by the froxel fog passes (step F2): resources, the grid's geometry, random
// numbers.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_FOG_COMMON_HLSLI
#define RAY_FOG_COMMON_HLSLI

#include "FogPassParameters.h"
#include "LightPick.h"
#include "water/Spray.h"
#include "particles/Particles.h"   // (FOG_SMOKE_*)

ConstantBuffer<FogPassConstants> g_Fog     : register(b0);
RaytracingAccelerationStructure t_SceneBVH : register(t0);
StructuredBuffer<TriangleLight> t_Lights   : register(t1);
StructuredBuffer<float> t_LightCdf         : register(t4);   // the lights' running power totals (LightPick.h)
// The light arriving at each cell is kept in two grids (FogInScattered): S0 (rgb; a: in the raw
// grid, shadow rays that got through) and S1 (xyz).
Texture3D<float4> t_History                : register(t2);   // last frame's result, S0
Texture3D<float4> t_Scatter                : register(t3);   // the previous pass's output (raw light, or the result), S0
Texture3D<float4> t_History1               : register(t5);   // last frame's result, S1
Texture3D<float4> t_Scatter1               : register(t6);   // the previous pass's output, S1
SamplerState s_Linear                      : register(s0);
RWStructuredBuffer<FogSpike> u_Spikes      : register(u2);   // FOG_DEBUG_SPIKES: one per column
RWStructuredBuffer<FogSpike> u_SpikeResult : register(u3);   // FOG_DEBUG_SPIKES: the grid's worst
RWTexture3D<float4> u_Scatter              : register(u0);   // this pass's output (raw light, or the result), S0
RWTexture3D<float4> u_Scatter1             : register(u4);   // this pass's output, S1
RWTexture3D<float4> u_Integrated           : register(u1);   // light gathered (rgb) and transmittance (a) up to each slice's far side
// F4e: per column of the grid, the farthest surface its pixels show (x) and that of it and the
// columns beside it (y), in metres along the camera's axis (FogTileDepth.hlsl).
Texture2D<float2> t_TileDepth              : register(t7);
Texture2D<float> t_ViewZ                   : register(t8);   // the G-buffer's depth per pixel (FogTileDepth only)
RWTexture2D<float2> u_TileDepth            : register(u5);
Texture3D<float> t_Spray                   : register(t11);  // spray over the surf (water R5: SprayPass), extinction per metre
// Lit particles (particles P2a): the cells they're in (1), marked by FogParticles.hlsl, lit by
// FogLight even without fog.
Texture3D<uint> t_ParticleCells            : register(t13);
RWTexture3D<uint> u_ParticleCells          : register(u6);
// Smoke (particles P3): soft particles added up in the smoke's volume (smokeCells cells a side,
// fixed in the world, FogPassConstants.smokeOrigin and smokeCell): FogSmoke adds them into u_Smoke
// (four words a cell, fixed point, FOG_SMOKE_SCALE per unit: extinction, colour times it), and
// FogSmokeResolve makes t_SmokeVolume of it (r: extinction per metre; gba: colour times it), read
// smoothly between cells.
RWByteAddressBuffer u_Smoke                : register(u7);
Texture3D<float4> t_SmokeVolume            : register(t16);
RWTexture3D<float4> u_SmokeVolume          : register(u8);
// The Fog's own Shader over the grid (decision 0025; fog/FogVolume.hlsl), while it has one
// (g_Fog.fog.shaded): the colour (rgb) and thickness (a) at each cell's middle, and its glow.
Texture3D<float4> t_FogShader              : register(t19);
Texture3D<float4> t_FogGlow                : register(t20);
RWTexture3D<float4> u_FogShader            : register(u10);
RWTexture3D<float4> u_FogGlow              : register(u11);
#define FOG_SMOKE_SCALE 4096.0
#define FOG_SMOKE_MOST 1000.0     // (per metre: the most a cell holds, so the sums never wrap)

// The spray's extinction (per metre) at a world position: 0 outside its grid, fading out over its
// sides and top (SprayEdgeFade), none under the fog's floor (the sea's surface: under it is water).
float SprayAt(float3 p)
{
    if (g_Fog.sprayOn == 0u || (g_Fog.fog.hasFloor != 0u && p.y < g_Fog.fog.floorHeight))
        return 0.0;
    const float3 size = float3(SPRAY_NX, SPRAY_NY, SPRAY_NZ) * SPRAY_CELL;
    const float3 local = p - g_Fog.sprayOrigin;
    if (any(local < 0.0) || any(local > size))
        return 0.0;
    const float inward = min(min(min(local.x, size.x - local.x), min(local.z, size.z - local.z)), size.y - local.y);
    return t_Spray.SampleLevel(s_Linear, local / size, 0) * SprayEdgeFade(inward);
}

// The camera's ray through a point of the screen (uv 0..1 from the top left).
float3 CameraDirection(CameraConstants cam, float2 uv)
{
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
}

// The camera's ray through a point of the grid (cell coordinates, fractional), towards the scene.
float3 GridViewDirection(float3 cell)
{
    return CameraDirection(g_Fog.camera, cell.xy / float2(g_Fog.gridSize.xy));
}

// A point in the grid (cell coordinates, fractional) as a position in the world.
float3 GridToWorld(float3 cell)
{
    const CameraConstants cam = g_Fog.camera;
    const float3 dir = CameraDirection(cam, cell.xy / float2(g_Fog.gridSize.xy));
    const float depth = FogSliceDepth(cell.z, g_Fog.fog.maxDistance, float(g_Fog.gridSize.z));
    return cam.position + dir * (depth / max(dot(dir, cam.forward), 1e-3));
}

// A position in the world as cell coordinates of this frame's grid (fractional; outside 0..gridSize:
// not in it; behind the camera: -1).
float3 WorldToGrid(float3 position)
{
    const CameraConstants cam = g_Fog.camera;
    const float3 d = position - cam.position;
    const float depth = dot(d, cam.forward);
    if (depth <= 1e-3)
        return float3(-1.0, -1.0, -1.0);
    const float x = dot(d, cam.right) / (depth * cam.tanHalfFovY * cam.aspect);
    const float y = dot(d, cam.up) / (depth * cam.tanHalfFovY);
    // (Beyond Max Distance: past the last slice, so out of the grid.)
    const float t = depth / max(g_Fog.fog.maxDistance, 1e-3);
    return float3((x * 0.5 + 0.5) * float(g_Fog.gridSize.x), (0.5 - y * 0.5) * float(g_Fog.gridSize.y),
        float(g_Fog.gridSize.z) * sqrt(t));
}

// A position in the world as normalized coordinates of last frame's grid (outside 0..1: not in it).
float3 WorldToPrevGrid(float3 position)
{
    const CameraConstants cam = g_Fog.prevCamera;
    const float3 d = position - cam.position;
    const float depth = dot(d, cam.forward);
    if (depth <= 1e-3)
        return float3(-1.0, -1.0, -1.0);
    const float x = dot(d, cam.right) / (depth * cam.tanHalfFovY * cam.aspect);
    const float y = dot(d, cam.up) / (depth * cam.tanHalfFovY);
    return float3(x * 0.5 + 0.5, 0.5 - y * 0.5, FogDepthToSlice(depth, g_Fog.fog.maxDistance, float(g_Fog.gridSize.z)) / float(g_Fog.gridSize.z));
}

// The scene's Volumes: their light shadowed by each other and themselves, as the smoke's.
#define VOLUME_BOXES_REGISTER t21
#define VOLUME_SHAPE_REGISTER t22
#define VOLUME_SAMPLER s_Linear
#include "fog/VolumeBoxes.hlsli"

// The smoke at a world position: its extinction per metre (x) and colour (yzw); 0 outside its volume
// or with no smoke.
float4 SmokeAt(float3 position)
{
    if (g_Fog.smokeOn == 0u)
        return 0.0;
    const float3 uvw = (position - g_Fog.smokeOrigin) / (g_Fog.smokeCell * float(g_Fog.smokeCells));
    if (any(uvw <= 0.0) || any(uvw >= 1.0))
        return 0.0;
    const float4 v = t_SmokeVolume.SampleLevel(s_Linear, uvw, 0);
    return v.x > 1e-6 ? float4(v.x, saturate(v.yzw / v.x)) : 0.0;
}

float SmokeDensityAt(float3 position)
{
    return SmokeAt(position).x;
}

// Whether the box from `low` to `high` (world) meets the smoke's volume at all.
bool SmokeBoxMeets(float3 low, float3 high)
{
    if (g_Fog.smokeOn == 0u)
        return false;
    const float3 lowSmoke = g_Fog.smokeOrigin;
    const float3 highSmoke = g_Fog.smokeOrigin + g_Fog.smokeCell * float(g_Fog.smokeCells);
    return all(high >= lowSmoke) && all(low <= highSmoke);
}

// Whether a cell of the fog's grid, its corner `cell`, has any of a Volume in it: looked for at its corners, through its middle and
// across it, in the Volumes it reaches.
bool VolumesInCell(uint3 cell, float3 low, float3 high)
{
    const float3 middle = 0.5 * (low + high);
    const float radius = 0.5 * length(high - low);
    for (uint i = 0; i < g_Fog.volumeCount; ++i)
    {
        const VolumeBox box = t_VolumeBoxes[i];
        const float3 reach = radius * float3(length(box.toLocalX.xyz), length(box.toLocalY.xyz), length(box.toLocalZ.xyz));
        const float3 at = VolumeLocal(box, middle);
        if (any(at < -reach) || any(at > 1.0 + reach))
            continue;
        for (uint m = 0; m < 27u; ++m)
        {
            const float3 local = VolumeLocal(box, GridToWorld(float3(cell) + float3(float(m % 3u), float((m / 3u) % 3u), float(m / 9u)) * 0.5));
            if (all(local > 0.0) && all(local < 1.0) && VolumeShapeAt(box, local).x > 1e-4)
                return true;
        }
    }
    return false;
}

// How much light gets through the smoke from `position` along `dir` over `distance` metres (at most
// FOG_SMOKE_SHADOW metres of it, in FOG_SMOKE_SHADOW_STEPS steps): the smoke's shadow on itself and on
// the fog (P3), and the Volumes'. 1 with neither.
#define FOG_SMOKE_SHADOW 8.0
#define FOG_SMOKE_SHADOW_STEPS 6
float SmokeTransmittance(float3 position, float3 dir, float distance)
{
    const float volumes = g_Fog.volumeCount == 0u ? 1.0 : VolumesThrough(g_Fog.volumeCount, position, dir, distance, 8u, 0.5);
    if (g_Fog.smokeOn == 0u)
        return volumes;
    const float reach = min(distance, FOG_SMOKE_SHADOW);
    const float step = reach / float(FOG_SMOKE_SHADOW_STEPS);
    float depth = 0.0;
    for (int i = 0; i < FOG_SMOKE_SHADOW_STEPS; ++i)
        depth += SmokeDensityAt(position + dir * (step * (float(i) + 0.5))) * step;
    return exp(-depth) * volumes;
}

// The fog's transmittance from `position` along `dir` over `distance` metres, its Shader's shape in it
// (decision 0025): the even fog's, exact over the whole way, put right by how far the grid's thickness
// differs from it over the first FOG_SHADER_SHADOW metres (out of the grid it isn't known: even). So
// thick patches shade themselves and the fog under them.
#define FOG_SHADER_SHADOW 64.0
#define FOG_SHADER_SHADOW_STEPS 8
float FogTransmittanceShaded(float3 position, float3 dir, float distance)
{
    if (g_Fog.fog.shaded == 0u)
        return FogTransmittance(g_Fog.fog, position, dir, distance);
    float depth = FogOpticalDepth(g_Fog.fog, position, dir, distance);
    const float reach = min(distance, FOG_SHADER_SHADOW);
    for (int i = 0; i < FOG_SHADER_SHADOW_STEPS; ++i)
    {
        // (Steps growing with distance: what's close matters most.)
        const float f = (float(i) + 0.5) / float(FOG_SHADER_SHADOW_STEPS);
        const float3 p = position + dir * (reach * f * f);
        const float3 uvw = WorldToGrid(p) / float3(g_Fog.gridSize);
        if (any(uvw < 0.0) || any(uvw >= 1.0))
            continue;
        depth += (t_FogShader.SampleLevel(s_Linear, uvw, 0).a - FogDensityAt(g_Fog.fog, p.y)) * (reach * 2.0 * f / float(FOG_SHADER_SHADOW_STEPS));
    }
    return exp(-max(depth, 0.0));
}

uint FogHash(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float FogRandom(inout uint state)
{
    state = FogHash(state);
    return float(state >> 8) * (1.0 / 16777216.0);
}

float FogLuminance(float3 c)
{
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

#endif // RAY_FOG_COMMON_HLSLI

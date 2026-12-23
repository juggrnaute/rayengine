// RayEngine - the Fog's own Shader over the fog's grid (decision 0025): run once at the middle of each
// cell, before the grid is lit, and kept in two grids the fog's passes read in place of the even fog:
// colour and thickness, and glow. Only runs while a Fog has a Shader. Cells behind every surface hold
// the even fog (nobody sees them; the light's way through them is then as without a shader).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] volumes

#ifndef RAY_RUNS_VOLUMES
#define RAY_RUNS_VOLUMES
#endif

#include "fog/FogCommon.hlsli"
// The shader's textures and settings are the scene's (bindless, the property buffer); nothing else of
// the scene is used: its geometry is declared out of the way, never bound.
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
#include "SceneAccess.hlsli"
#include "fog/FogShader.hlsli"

[numthreads(FOG_GROUP_XYZ, FOG_GROUP_XYZ, FOG_GROUP_XYZ)]
void main(uint3 cell : SV_DispatchThreadID)
{
    if (any(cell >= g_Fog.gridSize))
        return;
    const float slices = float(g_Fog.gridSize.z);
    const float3 centre = GridToWorld(float3(cell) + 0.5);
    if (g_Fog.skipHidden != 0)
    {
        // (As FogLight leaves them out.)
        const float farthest = t_TileDepth[cell.xy].y;
        if (FogCellHidden(float(cell.z), FogDepthToSlice(farthest, g_Fog.fog.maxDistance, slices) + (farthest >= g_Fog.fog.maxDistance ? slices : 0.0)))
        {
            u_FogShader[cell] = float4(g_Fog.fog.albedo, FogDensityAt(g_Fog.fog, centre.y));
            u_FogGlow[cell] = 0.0;
            return;
        }
    }
    // The cell's size: the larger of its depth along the view and its width across it.
    const float nearDepth = FogSliceDepth(float(cell.z), g_Fog.fog.maxDistance, slices);
    const float farDepth = FogSliceDepth(float(cell.z + 1u), g_Fog.fog.maxDistance, slices);
    const float across = (nearDepth + farDepth) * g_Fog.camera.tanHalfFovY / float(g_Fog.gridSize.y);
    const VolumeOutput o = FogShaderAt(g_Fog.fog, centre, max(farDepth - nearDepth, across));
    u_FogShader[cell] = float4(o.color, o.density);
    u_FogGlow[cell] = float4(o.emission, 0.0);
}

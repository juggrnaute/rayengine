// RayEngine - the Fog's own Shader (a Volume shader, decision 0025), run at a point: what the fog is
// there. For the pass that fills the fog's grid with it (fog/FogVolume.hlsl) and the Reference
// renderer (pathtrace/ReferenceFog.hlsli); include after SceneAccess.hlsli. Its number and settings are
// in the scene's property buffer (VOLUME_BLOCK).
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_FOG_SHADER_HLSLI
#define RAY_FOG_SHADER_HLSLI

#include "fog/VolumeRun.hlsli"

VolumeOutput FogShaderAt(FogConstants fog, float3 position, float footprint)
{
    VolumeInput input;
    input.position = position;
    input.local = 0.5;   // (a box's: Volumes only)
    input.footprint = footprint;
    input.density = FogDensityAt(fog, position.y);
    input.color = fog.albedo;
    input.time = SurfaceTime();
    VolumeOutput o = RunVolumeAt(VOLUME_BLOCK, input);
    if (fog.hasFloor != 0u && position.y < fog.floorHeight)   // (none under an Ocean's surface)
    {
        o.density = 0.0;
        o.emission = 0.0;
    }
    return o;
}

#endif // RAY_FOG_SHADER_HLSLI

// RayEngine - running a Volume shader at a point and keeping its answer sane: for the Fog's Shader (fog/FogShader.hlsli) and the Volumes
// (fog/VolumeFill.hlsl). Include after SceneAccess.hlsli.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_VOLUME_RUN_HLSLI
#define RAY_VOLUME_RUN_HLSLI

#define FOG_SHADER_MOST 1000.0   // (per metre: the thickest an answer counts as)

// `block`: where its number and settings are in the property buffer, in bytes.
VolumeOutput RunVolumeAt(uint block, VolumeInput input)
{
    VolumeOutput o;
    o.density = input.density;
    o.color = input.color;
    o.emission = 0.0;
    // (The settings its properties read; the surface being shaded, if there is one, put back after.)
    const uint surfaceBlock = s_SurfaceBlock;
    s_SurfaceBlock = block;
    RunVolumeShader(t_SurfaceProperties.Load(block), input, o);
    s_SurfaceBlock = surfaceBlock;
    // (A bad number would spread through the grid: none there instead.)
    o.density = isnan(o.density) ? 0.0 : clamp(o.density, 0.0, FOG_SHADER_MOST);
    o.color = any(isnan(o.color)) ? 0.0 : saturate(o.color);
    o.emission = any(isnan(o.emission)) ? 0.0 : clamp(o.emission, 0.0, 30000.0);
    return o;
}

#endif // RAY_VOLUME_RUN_HLSLI

// RayEngine - the Sky shader's detail (2026-11-26): what its SkyDetail function adds to the sky along
// one ray. The sky's own light is drawn into a map (sky/Sky.hlsl), too coarse for anything small:
// a texel of it is wider than the moon. A Sky shader with `detail` on its [Shader] line also has
// `float3 SkyDetail(SkyInput input)`, run here for each ray that reaches the sky and is looked at (the
// camera's, a mirror's or still water's), behind the clouds: stars, a moon. Never part of the map, so
// never part of the sky's light on the scene (points of light in the sky are what a path tracer turns
// into noise), and a change of its settings doesn't draw the map again.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SKY_DETAIL_HLSLI
#define RAY_SKY_DETAIL_HLSLI

// The detail along `dir` (unit length). `atmosphere`: the sky's own light there, without clouds, as
// the map has it (the shader can fade into it). `pixelAngle`: the angle a pixel covers along this ray,
// radians (the shader keeps what it draws at least that wide). Black when the Sky's shader has no
// SkyDetail (the block says so: one read).
float3 SkyDetailRadiance(float3 dir, float3 atmosphere, float pixelAngle, float3 sunDirection, float3 sunColor)
{
    const uint shader = SkyDetailShader();
    if (shader == SKY_DETAIL_NONE)
        return 0.0;
    const uint saved = s_SurfaceBlock;
    s_SurfaceBlock = SKY_BLOCK;
    SkyInput input;
    input.direction = dir;
    input.sunDirection = sunDirection;
    input.sunColor = sunColor;
    input.atmosphere = atmosphere;
    input.time = SurfaceTime();
    input.pixelAngle = pixelAngle;
    const float3 detail = RunSkyDetail(shader, input);
    s_SurfaceBlock = saved;
    return any(isnan(detail)) ? 0.0 : clamp(detail, 0.0, 60000.0);
}

#endif // RAY_SKY_DETAIL_HLSLI

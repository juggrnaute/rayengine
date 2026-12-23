// RayEngine - fog with a Shader of its own in the Reference renderer (decision 0025): the shader run
// along each path, not read from the real-time grid, so the Reference checks it. The even fog's sums are
// exact (FogScatterDistance); a shader's are added up in steps, each at a random point of its step, a
// share of the distance so far. With no Shader every function here is the even fog's own, taking no
// random numbers: the picture is as it was, number for number.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_REFERENCE_FOG_HLSLI
#define RAY_REFERENCE_FOG_HLSLI

#include "fog/FogShader.hlsli"

static const uint c_FogShaderSteps = 256;   // (a guard: 10 km takes about 170)

// A step's length at `t` along a ray: a quarter of a metre at first, then `share` of the way so far.
float FogShaderStep(float t, float share)
{
    return max(0.25, t * share);
}

// Where a path scatters along a ray, and the fog's colour there; -1: it gets through. (As
// FogScatterDistance; `tau` drawn the same way.) `glows`: some of the way has light of its own.
float ReferenceFogScatter(float3 origin, float3 dir, float distance, float tau, inout Rng rng, out float3 color, out bool glows)
{
    color = g_Scene.fog.albedo;
    glows = false;
    if (g_Scene.fog.shaded == 0u)
        return FogScatterDistance(g_Scene.fog, origin, dir, distance, tau);
    float depth = 0.0;
    float t = 0.0;
    for (uint i = 0; i < c_FogShaderSteps && t < distance; ++i)
    {
        const float step = min(FogShaderStep(t, 0.05), distance - t);
        const VolumeOutput o = FogShaderAt(g_Scene.fog, origin + dir * (t + step * NextFloat(rng)), 0.0);
        glows = glows || any(o.emission > 0.0);
        if (depth + o.density * step > tau)
        {
            color = o.color;
            return t + (tau - depth) / o.density;
        }
        depth += o.density * step;
        t += step;
    }
    return -1.0;
}

// The fog's own light along a path's stretch, up to where it stops. (Not dimmed by the fog on the way:
// where the path stops was drawn by that already.)
float3 ReferenceFogGlow(float3 origin, float3 dir, float distance, inout Rng rng)
{
    float3 light = 0.0;
    float t = 0.0;
    for (uint i = 0; i < c_FogShaderSteps && t < distance; ++i)
    {
        const float step = min(FogShaderStep(t, 0.05), distance - t);
        light += FogShaderAt(g_Scene.fog, origin + dir * (t + step * NextFloat(rng)), 0.0).emission * step;
        t += step;
    }
    return light;
}

// How much light gets through the fog along a ray (shadow rays: longer steps).
float ReferenceFogTransmittance(float3 origin, float3 dir, float distance, inout Rng rng)
{
    if (g_Scene.fog.shaded == 0u)
        return FogTransmittance(g_Scene.fog, origin, dir, distance);
    float depth = 0.0;
    float t = 0.0;
    for (uint i = 0; i < c_FogShaderSteps && t < distance && depth < 12.0; ++i)
    {
        const float step = min(FogShaderStep(t, 0.1), distance - t);
        depth += FogShaderAt(g_Scene.fog, origin + dir * (t + step * NextFloat(rng)), 0.0).density * step;
        t += step;
    }
    return exp(-depth);
}

#endif // RAY_REFERENCE_FOG_HLSLI

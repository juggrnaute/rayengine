// RayEngine - smoke in the Reference renderer (particles P5d, docs/plans/particles.md): soft
// particles' smoke as a medium the paths go through, the truth the real-time smoke is measured
// against. The smoke's volume is the real-time renderer's (filled by FogPass::FillSmoke from the
// puffs, standing still while the reference runs: extinction per metre and its colour); a path's ray
// stops in it by chance (delta tracking, bounded by its thickest cell, FogPass::SmokeMost),
// scatters there as the real-time smoke does (its colour, FOG_SMOKE_ANISOTROPY's phase), the sun
// and the lights sampled there; and every shadow ray is dimmed by it (ratio tracking): the smoke's
// shadows on itself, the fog and the ground (P3b's truth). The fog's own medium is separate (each
// draws its own distance; the nearer stop wins).
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_REFERENCE_SMOKE_HLSLI
#define RAY_REFERENCE_SMOKE_HLSLI

#include "particles/Particles.h"   // (FOG_SMOKE_ANISOTROPY)

Texture3D<float4> t_RefSmokeVolume : register(t34);   // x: extinction per metre; yzw: colour times it
ByteAddressBuffer t_RefSmokeMost   : register(t35);   // its thickest cell's extinction (float bits)
SamplerState s_RefSmoke            : register(s2);    // (linear, clamped)

// The most tentative stops a ray's tracking takes (a guard: a thick plume crossed lengthwise takes
// hundreds; past it the light is taken as gone).
static const uint c_SmokeSteps = 2048;

// Where the ray from `origin` (unit `dir`) is inside the smoke's volume, up to `reach`.
bool SmokeSpan(float3 origin, float3 dir, float reach, out float t0, out float t1, out float most)
{
    t0 = 0.0;
    t1 = 0.0;
    most = 0.0;
    if (g_Scene.smokeOn == 0u)
        return false;
    most = asfloat(t_RefSmokeMost.Load(0));
    if (!(most > 1e-5))
        return false;
    const float3 size = g_Scene.smokeCell * float(g_Scene.smokeCells);
    const float3 inv = 1.0 / select(abs(dir) > 1e-8, dir, 1e-8);
    const float3 tA = (g_Scene.smokeOrigin - origin) * inv;
    const float3 tB = (g_Scene.smokeOrigin + size - origin) * inv;
    const float3 low = min(tA, tB);
    const float3 high = max(tA, tB);
    t0 = max(max(low.x, max(low.y, low.z)), 0.0);
    t1 = min(min(high.x, min(high.y, high.z)), reach);
    return t1 > t0;
}

// The smoke at `p`: its extinction per metre (x) and colour (yzw), as the real-time smoke reads it.
float4 ReferenceSmokeAt(float3 p)
{
    const float3 uvw = (p - g_Scene.smokeOrigin) / (g_Scene.smokeCell * float(g_Scene.smokeCells));
    const float4 v = t_RefSmokeVolume.SampleLevel(s_RefSmoke, uvw, 0);
    return v.x > 1e-6 ? float4(v.x, saturate(v.yzw / v.x)) : 0.0;
}

// Where the path stops in the smoke before `reach` (delta tracking), its colour there in `colour`;
// -1: it gets through.
float SmokeCollision(float3 origin, float3 dir, float reach, inout Rng rng, out float3 colour)
{
    colour = 0.0;
    float t0, t1, most;
    if (!SmokeSpan(origin, dir, reach, t0, t1, most))
        return -1.0;
    float t = t0;
    for (uint i = 0; i < c_SmokeSteps; ++i)
    {
        t -= log(1.0 - NextFloat(rng)) / most;
        if (t >= t1)
            return -1.0;
        const float4 smoke = ReferenceSmokeAt(origin + dir * t);
        if (NextFloat(rng) * most < smoke.x)
        {
            colour = smoke.yzw;
            return t;
        }
    }
    return -1.0;
}

// How much light gets through the smoke from `origin` along `dir` over (0, `reach`) (ratio tracking:
// unbiased, never quite 0).
float SmokeTransmittanceTraced(float3 origin, float3 dir, float reach, inout Rng rng)
{
    float t0, t1, most;
    if (!SmokeSpan(origin, dir, reach, t0, t1, most))
        return 1.0;
    float through = 1.0;
    float t = t0;
    for (uint i = 0; i < c_SmokeSteps; ++i)
    {
        t -= log(1.0 - NextFloat(rng)) / most;
        if (t >= t1)
            return through;
        through *= 1.0 - saturate(ReferenceSmokeAt(origin + dir * t).x / most);
        if (through < 1e-4)
            return 0.0;
    }
    return 0.0;
}

// ---- Volumes (decision 0025, step 2) ----------------------------------------------------------
// The same for each of the scene's Volumes, from the cells real time draws, bounded by each one's thickest.
#define VOLUME_BOXES_REGISTER t36
#define VOLUME_SHAPE_REGISTER t37
#define VOLUME_GLOW_REGISTER t38
#define VOLUME_SAMPLER s_RefSmoke
#include "fog/VolumeBoxes.hlsli"
ByteAddressBuffer t_RefVolumeMost : register(t39);

// Where the path stops in the smoke or a Volume before `reach`, the nearest; negative: it doesn't.
float MediumCollision(float3 origin, float3 dir, float reach, inout Rng rng, out float3 colour)
{
    float found = SmokeCollision(origin, dir, reach, rng, colour);
    for (uint v = 0; v < g_Scene.volumeCount; ++v)
    {
        const VolumeBox box = t_VolumeBoxes[v];
        const float most = asfloat(t_RefVolumeMost.Load(v * 4u)) * box.strength;
        float t0, t1;
        float3 start, way;
        if (!(most > 0.0) || !VolumeSpan(box, origin, dir, found >= 0.0 ? found : reach, t0, t1, start, way))
            continue;
        float t = t0;
        for (uint i = 0; i < c_SmokeSteps; ++i)
        {
            t -= log(1.0 - NextFloat(rng)) / most;
            if (t >= t1)
                break;
            const float4 there = VolumeShapeAt(box, start + way * t);
            if (NextFloat(rng) * most < there.x)
            {
                found = t;
                colour = saturate(there.yzw / max(there.x, 1e-6));
                break;
            }
        }
    }
    return found;
}

// How much light gets through the smoke and the Volumes.
float MediumTransmittanceTraced(float3 origin, float3 dir, float reach, inout Rng rng)
{
    float through = SmokeTransmittanceTraced(origin, dir, reach, rng);
    for (uint v = 0; v < g_Scene.volumeCount && through > 0.0; ++v)
    {
        const VolumeBox box = t_VolumeBoxes[v];
        const float most = asfloat(t_RefVolumeMost.Load(v * 4u)) * box.strength;
        float t0, t1;
        float3 start, way;
        if (!(most > 0.0) || !VolumeSpan(box, origin, dir, reach, t0, t1, start, way))
            continue;
        float t = t0;
        for (uint i = 0; i < c_SmokeSteps; ++i)
        {
            t -= log(1.0 - NextFloat(rng)) / most;
            if (t >= t1)
                break;
            through *= 1.0 - saturate(VolumeShapeAt(box, start + way * t).x / most);
            if (through < 1e-4)
            {
                through = 0.0;
                break;
            }
        }
    }
    return through;
}

// The Volumes' own light along the ray, up to where the path stops (what is thick has already stopped it as often as it should).
float3 VolumesGlow(float3 origin, float3 dir, float reach, inout Rng rng)
{
    float3 glow = 0.0;
    for (uint v = 0; v < g_Scene.volumeCount; ++v)
    {
        const VolumeBox box = t_VolumeBoxes[v];
        float t0, t1;
        float3 start, way;
        if (!VolumeSpan(box, origin, dir, reach, t0, t1, start, way))
            continue;
        const uint looks = 16u;
        const float step = (t1 - t0) / float(looks);
        const float jitter = NextFloat(rng);
        float3 sum = 0.0;
        for (uint i = 0; i < looks; ++i)
            sum += t_VolumeGlow.SampleLevel(VOLUME_SAMPLER, VolumeAtlas(box, start + way * (t0 + step * (float(i) + jitter))), 0).rgb;
        glow += sum * step * box.strength;
    }
    return glow;
}

#endif // RAY_REFERENCE_SMOKE_HLSLI

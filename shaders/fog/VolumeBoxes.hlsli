// RayEngine - looking through the scene's Volumes (VolumeBoxes.h): for the passes that draw them, their shadows, the light in
// them and the Reference renderer. Define where they are bound (VOLUME_BOXES_REGISTER, VOLUME_SHAPE_REGISTER,
// and VOLUME_GLOW_REGISTER where their glow is read) and VOLUME_SAMPLER, a smooth, clamping sampler, then include.
// With none in the scene (a count of 0) every function here is one comparison.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_VOLUME_BOXES_HLSLI
#define RAY_VOLUME_BOXES_HLSLI

#include "VolumeBoxes.h"

StructuredBuffer<VolumeBox> t_VolumeBoxes : register(VOLUME_BOXES_REGISTER);
Texture3D<float4> t_VolumeShape : register(VOLUME_SHAPE_REGISTER);   // r: extinction per metre; gba: colour times it (as the smoke's)
#ifdef VOLUME_GLOW_REGISTER
Texture3D<float4> t_VolumeGlow : register(VOLUME_GLOW_REGISTER);     // rgb: light given off per metre
#endif

float3 VolumeLocal(VolumeBox box, float3 position)
{
    return float3(dot(box.toLocalX.xyz, position) + box.toLocalX.w, dot(box.toLocalY.xyz, position) + box.toLocalY.w,
        dot(box.toLocalZ.xyz, position) + box.toLocalZ.w);
}
float3 VolumeLocalWay(VolumeBox box, float3 dir)
{
    return float3(dot(box.toLocalX.xyz, dir), dot(box.toLocalY.xyz, dir), dot(box.toLocalZ.xyz, dir));
}

// Where in the texture a point of the box (0 to 1) is.
float3 VolumeAtlas(VolumeBox box, float3 local)
{
    return box.atlasAt + clamp(local * box.atlasSize, box.halfCell, box.atlasSize - box.halfCell);
}

float4 VolumeShapeAt(VolumeBox box, float3 local)
{
    return t_VolumeShape.SampleLevel(VOLUME_SAMPLER, VolumeAtlas(box, local), 0) * box.strength;
}

// Where the ray from `origin` along `dir` (unit) is inside the box, up to `reach` metres; `start` and `way`: the ray in the box.
bool VolumeSpan(VolumeBox box, float3 origin, float3 dir, float reach, out float t0, out float t1, out float3 start, out float3 way)
{
    start = VolumeLocal(box, origin);
    way = VolumeLocalWay(box, dir);
    const float3 inv = 1.0 / select(abs(way) > 1e-8, way, 1e-8);
    const float3 a = -start * inv, b = (1.0 - start) * inv;
    const float3 low = min(a, b), high = max(a, b);
    t0 = max(max(low.x, max(low.y, low.z)), 0.0);
    t1 = min(min(high.x, min(high.y, high.z)), reach);
    return t1 > t0;
}

// How much light gets through every Volume from `origin` along `dir` over `reach` metres: at most `most` looks into each,
// about one every two cells.
float VolumesThrough(uint count, float3 origin, float3 dir, float reach, uint most, float jitter)
{
    float depth = 0.0;
    for (uint i = 0; i < count; ++i)
    {
        const VolumeBox box = t_VolumeBoxes[i];
        float t0, t1;
        float3 start, way;
        if (!VolumeSpan(box, origin, dir, reach, t0, t1, start, way))
            continue;
        const uint steps = clamp(uint(ceil((t1 - t0) * length(way * box.cells) * 0.5)), min(4u, most), most);
        const float step = (t1 - t0) / float(steps);
        float sum = 0.0;
        for (uint s = 0; s < steps; ++s)
            sum += VolumeShapeAt(box, start + way * (t0 + step * (float(s) + jitter))).x;
        depth += sum * step;
    }
    return exp(-depth);
}

// How much more light there is at `position` for light scattering again and again inside the Volumes: 1 outside them, and more the
// harder it is to get out and the less is soaked up on the way (pale mist is as bright as it is for this; dark smoke
// barely changes). Each time light scatters, a share 1 - P is caught again, P being how likely it is to escape, and
// the color says how much of that goes on: summed over every bounce, 1 / (1 - color (1 - P)). (The usual closed form for
// multiple scattering, as the sky's here, after Hillaire 2020; P looked for in four directions, two opposite pairs at right
// angles, `random` turning them. As if as much light arrived all round as here: real light spreads a little further.)
#define VOLUME_FORWARD 0.3   // (FOG_SMOKE_ANISOTROPY, particles/Particles.h: light that goes on forwards has hardly been turned)
float3 VolumesScatteredAgain(uint count, float3 position, float2 random)
{
    float4 shape = 0.0;
    for (uint i = 0; i < count; ++i)
    {
        const VolumeBox box = t_VolumeBoxes[i];
        const float3 local = VolumeLocal(box, position);
        if (all(local > 0.0) && all(local < 1.0))
            shape += VolumeShapeAt(box, local);
    }
    if (!(shape.x > 1e-4))
        return 1.0;
    const float y = 2.0 * random.x - 1.0, phi = 6.28318531 * random.y;
    const float across = sqrt(max(1.0 - y * y, 0.0));
    const float3 a = float3(across * cos(phi), y, across * sin(phi));
    const float3 b = normalize(abs(a.y) < 0.9 ? float3(a.z, 0.0, -a.x) : float3(0.0, -a.z, a.y));
    const float4 through = float4(VolumesThrough(count, position, a, 1.0e4, 4u, 0.5), VolumesThrough(count, position, -a, 1.0e4, 4u, 0.5),
        VolumesThrough(count, position, b, 1.0e4, 4u, 0.5), VolumesThrough(count, position, -b, 1.0e4, 4u, 0.5));
    const float escapes = dot(pow(max(through, 1e-6), 1.0 - VOLUME_FORWARD), 0.25);
    return 1.0 / (1.0 - min(shape.yzw / shape.x, 0.98) * (1.0 - escapes));
}

#endif // RAY_VOLUME_BOXES_HLSLI

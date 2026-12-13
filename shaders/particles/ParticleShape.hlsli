// RayEngine - a sharp particle met by a ray (particles P6, P5): how much of it the ray passes through,
// where, and its flipbook's colour there; as particles/Draw.hlsl draws it on screen, facing the ray.
// Shared by the real-time renderer's mirror rays (particles/ParticleShapes.hlsli) and the Reference
// renderer (pathtrace/ReferenceParticles.hlsli). Needs the scene's bindless textures and sampler
// (SceneAccess.hlsli) included first.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_PARTICLE_SHAPE_HLSLI
#define RAY_PARTICLE_SHAPE_HLSLI

#include "particles/Particles.h"

// A flipbook's colour and alpha at `uv` (0 to 1 over the frame), as particles/Draw.hlsl's
// FlipbookSample: frame `frame` of a `grid` sheet (columns low 16 bits, rows high), the next blended in.
float4 ParticleFlipbookOnRay(int texture, uint grid, float frame, float2 uv)
{
    const uint columns = max(grid & 0xFFFFu, 1u);
    const uint rows = max(grid >> 16, 1u);
    const uint count = columns * rows;
    const uint first = uint(floor(frame)) % count;
    const uint second = (first + 1u) % count;
    const float blend = frac(frame);
    const float2 cell = 1.0 / float2(columns, rows);
    // (Kept half a texel inside its frame: the scene's sampler wraps, and the next frame is next door.)
    Texture2D sheet = t_BindlessTextures[NonUniformResourceIndex(uint(texture))];
    float2 size;
    sheet.GetDimensions(size.x, size.y);
    const float2 inside = clamp(uv * cell, 0.5 / size, cell - 0.5 / size);
    // (The full-size picture: a ray has no neighbours to tell how small the particle shows. Flipbook
    // frames are small, and DLSS-RR smooths what a far one's picture sparkles.)
    const float level = 0.0;
    const float4 a = sheet.SampleLevel(s_MaterialSampler, float2(first % columns, first / columns) * cell + inside, level);
    if (blend <= 1e-3 || count == 1u)
        return a;
    const float4 b = sheet.SampleLevel(s_MaterialSampler, float2(second % columns, second / columns) * cell + inside, level);
    return lerp(a, b, blend);
}

// How much of particle `p` the ray (`origin`, unit `dir`) passes through, 0 to 1 (a), and where along
// it; rgb: its flipbook's colour there (1 without one).
float4 ParticleShapeOnRay(Particle p, float3 origin, float3 dir, out float t)
{
    const float radius = max(0.5 * p.size, 1e-5);
    if (p.texture >= 0)
    {
        // A flipbook: a picture facing the ray, as particles/Draw.hlsl faces the camera: drawn out
        // along its movement across the ray, else upright (the world's up), turned by its rotation.
        const float3 motion = p.velocity * p.stretch;
        const float3 across = motion - dot(motion, dir) * dir;
        const float streak = length(across);
        float3 axisA, axisB;
        float3 centre = p.position;
        if (streak > 1e-4)
        {
            axisA = across / streak;
            axisB = normalize(cross(dir, axisA));
            centre -= 0.5 * across;
        }
        else
        {
            const float3 up = abs(dir.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
            axisA = normalize(cross(dir, up));
            axisB = cross(axisA, dir);
        }
        t = dot(centre - origin, dir);
        const float3 onPlane = origin + dir * t - centre;
        const float2 span = float2(0.5 * streak + radius, radius);
        float2 xy = float2(dot(onPlane, axisA), dot(onPlane, axisB)) / span;   // (-1 to 1 over the picture)
        if (any(abs(xy) > 1.4143))
            return 0.0;
        const float2 turn = float2(cos(p.rotation), sin(p.rotation));
        xy = float2(xy.x * turn.x - xy.y * turn.y, xy.x * turn.y + xy.y * turn.x);
        if (any(abs(xy) > 1.0))
            return 0.0;
        const float4 picture = ParticleFlipbookOnRay(p.texture, p.grid, p.frame, float2(xy.x, -xy.y) * 0.5 + 0.5);
        // (The faintest alpha taken as none, as on screen: no square round the picture.)
        return float4(picture.rgb, saturate((picture.a - 0.02) / 0.98));
    }
    // Its streak, from where it was `stretch` seconds ago to where it is (as Draw.hlsl draws it).
    const float3 tail = p.position - p.velocity * p.stretch;
    const float3 along = p.position - tail;
    // The ray's point nearest the streak, then the streak's point nearest that.
    const float3 w0 = origin - tail;
    const float b = dot(dir, along), c = dot(along, along), d = dot(dir, w0), e = dot(along, w0);
    const float denominator = c - b * b;
    const float s = denominator > 1e-8 ? saturate((e - b * d) / denominator) : 0.0;
    t = dot(tail + along * s - origin, dir);
    const float3 onRay = origin + dir * t;
    const float onStreak = c > 1e-8 ? saturate(dot(onRay - tail, along) / c) : 0.0;
    const float q = length(onRay - (tail + along * onStreak)) / radius;
    const float edge = max(p.softness, 0.04);
    return float4(1.0, 1.0, 1.0, smoothstep(0.0, 1.0, saturate((1.0 - q) / edge)));
}

#endif // RAY_PARTICLE_SHAPE_HLSLI

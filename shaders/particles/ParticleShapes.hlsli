// RayEngine - sharp particles in mirrors and through glass and water (particles P6,
// docs/plans/particles.md, decision 5). Sharp particles are drawn over the image, so no ray finds
// them; for the rays that leave a mirror or go through glass or water (the camera's pass, its
// primary surface replacement, and the reflection layer's mirror ray), each frame's reflected sharp
// particles are also boxes in a ray-tracing structure of their own (render/ParticlePass: one box per
// slot, particles/Shapes.hlsl), which only these rays test: the cost falls on the pixels that show
// a mirror, glass or water. Bounce and shadow rays never see it.
//
// Each particle the ray passes adds its glow (and a lit one its colour times the sun and the sky,
// without shadows: the fog grid's light is the camera's, not the reflection's), as a round spot
// facing the ray, drawn out along its movement as on screen, and hides what's behind as much as it
// covers. One with a flipbook (P5) shows its picture instead of the round spot, facing the ray and
// turned as on screen (2026-11-03: it showed the round spot, the author).
// Needs the scene's bindless textures (SceneAccess.hlsli, through Bridge.hlsli) included first. Added up in any order (the light's sum, the cover's product): close enough for glowing
// sparks and flames, which barely cover anything.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_PARTICLE_SHAPES_HLSLI
#define RAY_PARTICLE_SHAPES_HLSLI

#include "particles/Particles.h"
#include "FogParameters.h"   // (FogPhase)
#include "particles/ParticleShape.hlsli"   // (ParticleShapeOnRay)

RaytracingAccelerationStructure t_ParticleShapes : register(t31);
StructuredBuffer<Particle> t_ParticleShapePool   : register(t32);
ByteAddressBuffer t_ParticleShapeChunks          : register(t33);   // the simulation's chunk list (box i: chunk i / 64, slot i % 64)

struct ParticlesOnRay
{
    float3 light;     // the light they send back along the ray
    float through;    // how much of what's behind gets through them
};

// The reflected sharp particles along the ray from `origin` over (0, `distance`).
ParticlesOnRay ParticlesAlong(float3 origin, float3 dir, float distance)
{
    ParticlesOnRay r;
    r.light = 0.0;
    r.through = 1.0;
    if (g_Const.particleShapes == 0u)
        return r;
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = distance;
    RayQuery<RAY_FLAG_SKIP_TRIANGLES> query;
    query.TraceRayInline(t_ParticleShapes, RAY_FLAG_NONE, 0xFF, ray);
    // (The far light, as lit sharp particles beyond the fog's grid take it.)
    const float3 sky = 0.5 * max(t_SkyAverage.Load(int3(0, 0, 0)).rgb, 0.0);
    while (query.Proceed())
    {
        if (query.CandidateType() != CANDIDATE_PROCEDURAL_PRIMITIVE)
            continue;
        const uint box = query.CandidatePrimitiveIndex();
        const uint entry = t_ParticleShapeChunks.Load((box / PARTICLE_CHUNK) * 4u);
        const Particle p = t_ParticleShapePool[(entry & 0xFFFFu) * PARTICLE_CHUNK + box % PARTICLE_CHUNK];
        if (p.reflected < 0.5 || p.lifetime <= 0.0 || p.size <= 0.0)
            continue;
        float t;
        const float4 picture = ParticleShapeOnRay(p, origin, dir, t);
        const float shape = picture.a;
        if (shape <= 0.0 || t <= 0.0 || t >= distance)
            continue;
        // (The same light spread over a longer streak, as on screen.)
        const float streak = length(p.velocity * p.stretch);
        const float spread = p.size / (p.size + streak);
        float3 lit = 0.0;
        if (any(p.albedo > 0.0))
        {
            lit = sky;
            if (SunEnabled(g_Const.sun))
                lit += g_Const.sun.irradiance * FogPhase(dot(g_Const.sun.direction, dir), p.forward);
            lit *= p.albedo;
        }
        // (Never committed: every box the ray passes is looked at.)
        r.light += (p.glow + lit) * picture.rgb * (spread * shape);
        r.through *= 1.0 - saturate(p.cover * spread * shape);
    }
    return r;
}

#endif // RAY_PARTICLE_SHAPES_HLSLI

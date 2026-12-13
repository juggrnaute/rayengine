// RayEngine - sharp particles in the Reference renderer (particles P5d, docs/plans/particles.md):
// the real-time renderer's sparks, embers and dust, traced for real. Each frame's sharp particles
// are boxes in a ray-tracing structure (render/ParticlePass::BuildShapes, every sharp particle's);
// a path's ray finds the ones it passes, nearest first, each a picture facing the ray as on screen
// (particles/ParticleShape.hlsli: the round spot or its flipbook).
//
// Seen as the real-time renderer sees them: from the camera, and, the ones whose Reflected is on, in
// mirrors and through glass and water (a path that hasn't scattered yet); not by bounce light, and they
// cast no shadows. At each one the path passes:
// - its glow is added (as on screen; the scene is lit by glowing particles through their Lights,
//   the light list, as in real time);
// - it goes on through it, dimmed by its cover; or, in the share a lit particle's colour asks for,
//   scatters off it (Forward Scattering its Henyey-Greenstein g), the sun and the lights sampled
//   there with shadow rays: lit by everything, shadowed, bounce light too, where the real-time
//   renderer has the fog grid's light (on screen) or the sun and sky without shadows (in mirrors).
// The two together, chosen by chance and weighted: unbiased for the real-time model's light (its
// glow, plus its colour times the light arriving, plus what's behind times what gets through).
// At most REFERENCE_PARTICLES_ON_RAY particles a ray (the nearest).
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_REFERENCE_PARTICLES_HLSLI
#define RAY_REFERENCE_PARTICLES_HLSLI

#include "particles/ParticleShape.hlsli"

RaytracingAccelerationStructure t_ParticleShapes : register(t31);
StructuredBuffer<Particle> t_ParticleShapePool   : register(t32);
ByteAddressBuffer t_ParticleShapeChunks          : register(t33);   // the simulation's chunk list (box i: chunk i / 64, slot i % 64)

#define REFERENCE_PARTICLES_ON_RAY 8u

// Where a path stopped at a particle (scattered off it).
struct ParticleScatter
{
    bool scattered;
    float t;           // how far along the ray
    float forward;     // its Forward Scattering (Henyey-Greenstein g)
};

// The particles along the ray from `origin` (unit `dir`) up to `reach`: their glow added to
// `radiance`, what gets through them into `throughput`, and maybe a stop at one. `direct`: the ray
// from the camera (every particle seen); else only the reflected ones.
ParticleScatter ReferenceParticlesAlong(float3 origin, float3 dir, float reach, bool direct, inout float3 throughput,
    inout float3 radiance, inout Rng rng)
{
    ParticleScatter stop;
    stop.scattered = false;
    stop.t = 0.0;
    stop.forward = 0.0;
    if (g_Scene.particleShapes == 0u)
        return stop;
    // The nearest few, in order (a short list kept sorted as they're found).
    float nearT[REFERENCE_PARTICLES_ON_RAY];
    uint nearSlot[REFERENCE_PARTICLES_ON_RAY];
    uint count = 0;
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = reach;
    RayQuery<RAY_FLAG_SKIP_TRIANGLES> query;
    query.TraceRayInline(t_ParticleShapes, RAY_FLAG_NONE, 0xFF, ray);
    while (query.Proceed())
    {
        if (query.CandidateType() != CANDIDATE_PROCEDURAL_PRIMITIVE)
            continue;
        const uint box = query.CandidatePrimitiveIndex();
        const uint entry = t_ParticleShapeChunks.Load((box / PARTICLE_CHUNK) * 4u);
        const uint slot = (entry & 0xFFFFu) * PARTICLE_CHUNK + box % PARTICLE_CHUNK;
        const Particle p = t_ParticleShapePool[slot];
        if (p.kind != PARTICLE_KIND_SHARP || p.lifetime <= 0.0 || p.size <= 0.0 || (!direct && p.reflected < 0.5))
            continue;
        // (Where the ray is nearest it: the shape itself is looked at in order, below.)
        const float t = dot(p.position - origin, dir);
        if (t <= 0.0 || t >= reach)
            continue;
        if (count == REFERENCE_PARTICLES_ON_RAY && t >= nearT[count - 1u])
            continue;
        uint at = min(count, REFERENCE_PARTICLES_ON_RAY - 1u);
        while (at > 0u && nearT[at - 1u] > t)
        {
            nearT[at] = nearT[at - 1u];
            nearSlot[at] = nearSlot[at - 1u];
            --at;
        }
        nearT[at] = t;
        nearSlot[at] = slot;
        count = min(count + 1u, REFERENCE_PARTICLES_ON_RAY);
    }
    for (uint i = 0; i < count; ++i)
    {
        const Particle p = t_ParticleShapePool[nearSlot[i]];
        float t;
        const float4 picture = ParticleShapeOnRay(p, origin, dir, t);
        if (picture.a <= 0.0 || t <= 0.0 || t >= reach)
            continue;
        // (The same light spread over a longer streak, as on screen.)
        const float spread = p.size / (p.size + length(p.velocity * p.stretch));
        const float seen = spread * picture.a;
        radiance += throughput * p.glow * picture.rgb * seen;
        const float cover = saturate(p.cover * seen);
        const float3 scatters = max(p.albedo, 0.0) * picture.rgb * seen;   // (its colour times the light arriving)
        const float through = 1.0 - cover;
        const float lit = Luminance(scatters);
        const float chance = lit > 0.0 ? lit / (lit + through) : 0.0;
        if (chance > 0.0 && NextFloat(rng) < chance)
        {
            throughput *= scatters / chance;
            stop.scattered = true;
            stop.t = t;
            stop.forward = p.forward;
            return stop;
        }
        throughput *= through / (1.0 - chance);
        if (all(throughput <= 0.0))
            return stop;
    }
    return stop;
}

// The sun's light scattered at a lit particle towards -`dir` (its Forward Scattering `g`): a point
// of its disc, a shadow ray, the fog on the way (SunArriving).
float3 SunAtParticle(float3 position, float3 dir, float g, inout Rng rng)
{
    const float3 wi = SampleSunDirection(g_Scene.sun, float2(NextFloat(rng), NextFloat(rng)));
    return SunArriving(position, wi, rng) * FogPhase(dot(wi, dir), g);
}

#endif // RAY_REFERENCE_PARTICLES_HLSLI

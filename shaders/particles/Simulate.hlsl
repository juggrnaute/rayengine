// RayEngine - the particles' simulation (particles P1, docs/plans/particles.md; render/ParticlePass):
// one thread a slot, a thread group a chunk of PARTICLE_CHUNK slots, over the chunks the emitters
// near enough to the camera hold (the chunk list). A slot whose turn it is this frame gets a new
// particle; a living one moves (gravity, drag, the scene's Wind, turbulence) and ages; then its
// emitter's Particles shader says how it looks now (surface/Particle.hlsli), which the drawing pass
// (particles/Draw.hlsl) draws.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] particles

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "particles/Particles.h"

// The shaders live beside the scene's surface shaders and read the engine's block (t17) as they do.
// Solid particles (P4b) collide with the scene: last frame's TLAS (t8), its instances (t9) and the
// geometry (t10, with the bindless buffers) for the surface's normal where they hit.
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
RaytracingAccelerationStructure t_SceneBVH : register(t8);
#include "SceneAccess.hlsli"

VK_PUSH_CONSTANT ConstantBuffer<ParticleSimulateConstants> g_Simulate : register(b0);
StructuredBuffer<ParticleEmitterData> t_Emitters : register(t0);
// Each chunk simulated: its emitter's number in the high 16 bits, its chunk of the pool in the low.
ByteAddressBuffer t_Chunks : register(t1);
RWStructuredBuffer<Particle> u_Particles : register(u0);

uint ParticleHash(uint x)
{
    // (PCG's output step: well mixed for neighbouring numbers.)
    x = x * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    return (x >> 22u) ^ x;
}

float ParticleRandom(uint seed, uint which)
{
    return float(ParticleHash(seed * 16u + which) >> 8) * (1.0 / 16777216.0);
}

// A newborn particle: where and how fast it leaves, `age` seconds ago, `along` (0 to 1) of the way
// from last frame's place of the emitter to this frame's.
Particle Born(ParticleEmitterData e, uint seed, float age, float along)
{
    Particle p;
    p.seed = seed;
    p.forward = 0.0;
    p.albedo = 0.0;
    p.cover = 0.0;
    p.density = 0.0;
    p.kind = e.kind;
    p.spin = 0.0;
    p.scale = 0.0;
    p.restAge = 0.0;
    p.bounce = 0.3;
    p.friction = 0.4;
    p.texture = -1;
    p.grid = 0x10001u;
    p.frame = 0.0;
    p.rotation = 0.0;
    p.reflected = 0.0;
    p.age = age;
    p.lifetime = max(e.lifetime * (1.0 - e.lifetimeVariety * ParticleRandom(seed, 0u)), 0.001);
    // Within Spread of the up axis: even over the cone's cap.
    const float cosTheta = lerp(1.0, e.cosSpread, ParticleRandom(seed, 1u));
    const float sinTheta = sqrt(saturate(1.0 - cosTheta * cosTheta));
    const float phi = 6.2831853 * ParticleRandom(seed, 2u);
    const float3 direction = e.axisX * (sinTheta * cos(phi)) + e.axisY * cosTheta + e.axisZ * (sinTheta * sin(phi));
    const float speed = e.speed * (1.0 - e.speedVariety * ParticleRandom(seed, 3u));
    p.velocity = direction * speed;
    // Anywhere in the ball of Radius (evenly through it).
    float3 offset = 0.0;
    if (e.radius > 0.0)
    {
        const float z = ParticleRandom(seed, 4u) * 2.0 - 1.0;
        const float a = 6.2831853 * ParticleRandom(seed, 5u);
        const float r = e.radius * pow(ParticleRandom(seed, 6u), 1.0 / 3.0);
        const float s = sqrt(saturate(1.0 - z * z));
        offset = (e.axisX * (s * cos(a)) + e.axisY * z + e.axisZ * (s * sin(a))) * r;
    }
    // (Born part way through the frame's move; with Move With Emitter, carried on with it for the rest.)
    p.position = lerp(e.previousPosition, e.position, lerp(along, 1.0, e.follow)) + offset + p.velocity * age;
    p.glow = 0.0;
    p.size = 0.0;
    p.stretch = 0.0;
    p.softness = 1.0;
    return p;
}

// `dt` seconds of moving: gravity and turbulence push it; drag pulls it towards still air, Wind
// towards the wind's speed.
void Move(inout Particle p, ParticleEmitterData e, float dt, float time)
{
    float3 push = float3(0.0, -9.81 * e.gravity, 0.0);
    if (e.turbulence > 0.0)
    {
        // Swirling air: a slowly changing pattern about a metre across, the same for neighbours.
        const float3 q = p.position * 1.3 + float3(0.0, -time * 1.7, time * 0.6);
        push += (float3(ValueNoise3D(q), ValueNoise3D(q + 31.7), ValueNoise3D(q + 63.1)) * 2.0 - 1.0) * e.turbulence;
    }
    p.velocity += push * dt;
    const float pull = e.drag + e.wind;
    if (pull > 0.0)
    {
        const float3 air = e.wind > 0.0 ? WindAt(p.position, time) : 0.0;
        const float3 settled = air * (e.wind / pull);   // (where the two pulls balance)
        p.velocity = settled + (p.velocity - settled) * exp(-pull * dt);
    }
    p.position += p.velocity * dt;
    p.age += dt;
}

// The mask a collision ray uses: everything but the solid particles themselves (their slots' 0x02,
// particles/SolidInstances.hlsl).
#define SOLID_COLLISION_MASK 0xFDu
#define SOLID_REST_SPEED 0.25       // metres a second: slower than this on ground facing up, it settles
#define SOLID_REST_SLOPE 0.6        // the ground it settles on faces up at least this much (cosine: about 53 degrees)

// The surface's own normal (its triangle's, facing the ray) where `query` hit.
float3 HitNormal(RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query, float3 dir)
{
    const GpuInstance instance = t_Instances[query.CommittedInstanceID()];
    const GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + query.CommittedGeometryIndex()) * c_SizeOfGeometryData);
    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];
    const uint3 indices = indexBuffer.Load3(geometry.indexOffset + query.CommittedPrimitiveIndex() * c_SizeOfTriangleIndices);
    const float3 p0 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition)), 1.0));
    const float3 p1 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition)), 1.0));
    const float3 p2 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition)), 1.0));
    float3 n = cross(p1 - p0, p2 - p0);
    n = dot(n, n) > 0.0 ? normalize(n) : -dir;
    return dot(n, dir) > 0.0 ? -n : n;
}

// A solid particle's step (P4b): moved as the others, along a ray from where it was; a surface on the
// way (only solid ones: glass, water and cut-out leaves are passed) stops it `radius` short and bounces
// it off (its `bounce` of the speed into it kept, its `friction` of the speed along it lost). Slow
// enough on ground facing up, it settles there: it stops moving (and costs no more rays).
void MoveSolid(inout Particle p, ParticleEmitterData e, float dt, float time)
{
    if (p.restAge > 0.0)
    {
        p.age += dt;
        return;
    }
    const float3 from = p.position;
    Move(p, e, dt, time);
    if (g_Simulate.collide == 0u || dt <= 0.0)
        return;
    const float3 step = p.position - from;
    const float travelled = length(step);
    const float radius = max(e.collisionRadius * p.scale, 0.005);
    // (Still: a look straight down for the ground it may rest on.)
    const float3 dir = travelled > 1e-6 ? step / travelled : float3(0.0, -1.0, 0.0);
    RayDesc ray;
    ray.Origin = from;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = travelled + radius;
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, SOLID_COLLISION_MASK, ray);
    query.Proceed();
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return;
    const float3 n = HitNormal(query, dir);
    p.position = from + dir * max(query.CommittedRayT() - radius, 0.0) + n * 1e-3;
    const float into = dot(p.velocity, n);
    if (into < 0.0)
    {
        const float3 along = p.velocity - n * into;
        p.velocity = along * (1.0 - saturate(p.friction)) - n * into * saturate(p.bounce);
    }
    if (n.y >= SOLID_REST_SLOPE && length(p.velocity) < SOLID_REST_SPEED)
    {
        p.velocity = 0.0;
        p.restAge = max(p.age, 1e-4);
    }
}

[numthreads(PARTICLE_CHUNK, 1, 1)]
void main(uint group : SV_GroupID, uint lane : SV_GroupThreadID)
{
    if (group >= g_Simulate.chunkCount)
        return;
    const uint entry = t_Chunks.Load(group * 4u);
    const ParticleEmitterData e = t_Emitters[entry >> 16];
    const uint slot = (entry & 0xFFFFu) * PARTICLE_CHUNK + lane;
    const uint local = slot - e.first;
    const float dt = g_Simulate.dt;
    const float time = g_Simulate.time;

    Particle p = u_Particles[slot];
    if (e.fresh != 0u)
        p.lifetime = 0.0;
    // Born this frame? Spawn numbers go round the emitter's slots in turn.
    const uint turn = (local + e.capacity - e.spawnSlot % e.capacity) % e.capacity;
    if (turn < e.spawnCount)
    {
        // (A burst's, P5: all together; then Rate's, the first born this frame the oldest.)
        const float age = turn < e.burstCount ? e.burstAge
                                              : e.newestAge + float(e.spawnCount - 1u - turn) * e.spawnInterval;
        const float along = dt > 0.0 ? saturate(1.0 - age / dt) : 1.0;
        p = Born(e, e.seed + turn, age, along);
    }
    else if (p.lifetime > 0.0)
    {
        // Move With Emitter: the living ones carried along by that share of the emitter's move this frame
        // (not solid ones: they've landed on things).
        if (e.follow > 0.0 && e.kind != PARTICLE_KIND_SOLID)
            p.position += (e.position - e.previousPosition) * e.follow;
        if (e.kind == PARTICLE_KIND_SOLID)
            MoveSolid(p, e, dt, time);
        else
            Move(p, e, dt, time);
    }
    if (p.lifetime > 0.0 && p.age >= p.lifetime)
        p.lifetime = 0.0;

    if (p.lifetime > 0.0)
    {
        ParticleInput input;
        input.age = p.age;
        input.life = saturate(p.age / p.lifetime);
        input.lifetime = p.lifetime;
        input.random = float4(ParticleRandom(p.seed, 7u), ParticleRandom(p.seed, 8u), ParticleRandom(p.seed, 9u), ParticleRandom(p.seed, 10u));
        input.position = p.position;
        input.velocity = p.velocity;
        input.time = time;
        ParticleOutput o = DefaultParticleOutput();
        s_SurfaceBlock = SurfaceBlockOf(e.block);
        RunParticleShader(e.shader, input, o);
        const float3 glow = max(o.color, 0.0) * saturate(o.opacity) * e.fade;
        // (A shader's NaN or infinity: not drawn, rather than a black or white square.)
        const bool bad = any(isnan(glow)) || any(isinf(glow)) || isnan(o.size) || isinf(o.size);
        p.glow = bad ? 0.0 : glow;
        // (Scaled with its object, 2026-11-18: SceneParticles' size scale, in pad0.)
        const float sizeScale = asfloat(e.pad0) > 0.0 ? asfloat(e.pad0) : 1.0;
        p.size = bad ? 0.0 : max(o.size, 0.0) * sizeScale;
        p.stretch = isfinite(o.stretch) ? max(o.stretch, 0.0) : 0.0;
        p.softness = isfinite(o.softness) ? saturate(o.softness) : 1.0;
        // Lit (P2a): its colour and cover, faded as its glow is.
        const float shown = saturate(o.opacity) * e.fade;
        // (A soft particle's colour stays whole: its fading is in its density.)
        const float3 albedo = saturate(o.albedo) * (e.kind == PARTICLE_KIND_SOFT ? 1.0 : shown);
        p.albedo = bad || any(isnan(albedo)) ? 0.0 : albedo;
        p.cover = isfinite(o.cover) && !bad ? saturate(o.cover) * shown : 0.0;
        p.forward = isfinite(o.forward) ? clamp(o.forward, -0.95, 0.95) : 0.0;
        // Soft (P3): its thickness, faded as the rest.
        p.density = isfinite(o.density) && !bad ? max(o.density, 0.0) * shown : 0.0;
        p.reflected = e.kind == PARTICLE_KIND_SHARP && o.reflected > 0.5 ? 1.0 : 0.0;
        // Its picture (P5: a flipbook; sharp ones only).
        p.texture = e.kind == PARTICLE_KIND_SHARP && o.flipbook.index >= 0 ? o.flipbook.index : -1;
        p.grid = clamp(o.columns, 1u, 256u) | (clamp(o.rows, 1u, 256u) << 16);
        p.frame = isfinite(o.frame) ? max(o.frame, 0.0) : 0.0;
        p.rotation = isfinite(o.rotation) ? radians(o.rotation) : 0.0;
        // Solid (P4): a mesh in the scene, not a sprite: its size is the mesh's scale, faded out with
        // the distance fade (as the others' glow), and none of the sprite's or the fog's.
        p.scale = 0.0;
        p.spin = 0.0;
        if (e.kind == PARTICLE_KIND_SOLID)
        {
            p.scale = bad ? 0.0 : max(o.size, 0.0) * sizeScale * e.fade;
            p.spin = isfinite(o.spin) ? radians(o.spin) : 0.0;
            p.bounce = isfinite(o.bounce) ? saturate(o.bounce) : 0.3;
            p.friction = isfinite(o.friction) ? saturate(o.friction) : 0.4;
            p.size = 0.0;
            p.glow = 0.0;
            p.albedo = 0.0;
            p.cover = 0.0;
            p.density = 0.0;
        }
    }
    else
    {
        p.glow = 0.0;
        p.size = 0.0;
        p.albedo = 0.0;
        p.cover = 0.0;
        p.density = 0.0;
        p.reflected = 0.0;
        p.scale = 0.0;
    }
    p.kind = e.kind;
    u_Particles[slot] = p;
}

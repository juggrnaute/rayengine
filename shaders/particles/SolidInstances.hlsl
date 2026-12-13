// RayEngine - solid particles into the scene (particles P4, docs/plans/particles.md): each solid
// emitter's slots are instances of its prefab's mesh at the end of the GPU scene's instance list
// (render/GpuScene); this pass, between the instances and the TLAS build, puts each living particle's
// transform into the instance buffer (which every pass reads) and the TLAS's instance list (built
// from it right after), and last frame's into the previous transform, for motion vectors. An empty
// slot, or one too small to see, is left out of every ray (its mask 0).
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "SceneTypes.h"
#include "particles/Particles.h"

// One TLAS instance as the hardware reads it (nvrhi::rt::InstanceDesc, 64 bytes), as deform/Lean.hlsl.
struct TlasInstance
{
    float4 row0;
    float4 row1;
    float4 row2;
    uint4 rest;     // x: the instance ID (low 24 bits) and mask (high 8); the rest left as it is
};

VK_PUSH_CONSTANT ConstantBuffer<SolidInstanceConstants> g_Solid : register(b0);
StructuredBuffer<SolidParticleEmitter> t_SolidEmitters : register(t0);
StructuredBuffer<Particle> t_Particles : register(t1);
RWStructuredBuffer<GpuInstance> u_Instances : register(u0);
RWStructuredBuffer<TlasInstance> u_TlasInstances : register(u1);

// The mask a living solid particle has: every ray finds it (as the scene's own instances) except the
// particles' own collision rays (P4b), which leave this bit out.
#define SOLID_PARTICLE_MASK 0x02u

uint SolidHash(uint x)
{
    x = x * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    return (x >> 22u) ^ x;
}

float SolidRandom(uint seed, uint which)
{
    return float(SolidHash(seed * 16u + which) >> 8) * (1.0 / 16777216.0);
}

// The rotation by `angle` (radians) about unit `axis`.
float3x3 Rotation(float3 axis, float angle)
{
    const float s = sin(angle);
    const float c = cos(angle);
    const float t = 1.0 - c;
    return float3x3(
        t * axis.x * axis.x + c,          t * axis.x * axis.y - s * axis.z, t * axis.x * axis.z + s * axis.y,
        t * axis.x * axis.y + s * axis.z, t * axis.y * axis.y + c,          t * axis.y * axis.z - s * axis.x,
        t * axis.x * axis.z - s * axis.y, t * axis.y * axis.z + s * axis.x, t * axis.z * axis.z + c);
}

// A unit vector from two random numbers (evenly over the sphere).
float3 RandomAxis(float u, float v)
{
    const float z = u * 2.0 - 1.0;
    const float a = 6.2831853 * v;
    const float r = sqrt(saturate(1.0 - z * z));
    return float3(r * cos(a), z, r * sin(a));
}

[numthreads(64, 1, 1)]
void main(uint thread : SV_DispatchThreadID)
{
    if (thread >= g_Solid.slotCount)
        return;
    // Which emitter's slot (a few emitters: walked in turn).
    uint e = 0;
    uint within = thread;
    while (e < g_Solid.emitterCount && within >= t_SolidEmitters[e].capacity)
    {
        within -= t_SolidEmitters[e].capacity;
        ++e;
    }
    if (e >= g_Solid.emitterCount)
        return;
    const SolidParticleEmitter emitter = t_SolidEmitters[e];
    const uint index = emitter.instance + within;
    const Particle p = t_Particles[emitter.first + within];

    TlasInstance tlas = u_TlasInstances[index];
    const bool wasShown = (tlas.rest.x >> 24) != 0u;
    const bool shown = p.lifetime > 0.0 && p.kind == PARTICLE_KIND_SOLID && p.scale > 1e-4;
    float3x4 now = float3x4(0, 0, 0, p.position.x, 0, 0, 0, p.position.y, 0, 0, 0, p.position.z);
    if (shown)
    {
        // Its own turn, from its seed: a random start, then about a random axis at its spin.
        const float3x3 start = Rotation(RandomAxis(SolidRandom(p.seed, 11u), SolidRandom(p.seed, 12u)), 6.2831853 * SolidRandom(p.seed, 13u));
        const float3x3 turning = Rotation(RandomAxis(SolidRandom(p.seed, 14u), SolidRandom(p.seed, 15u)), p.spin * (p.restAge > 0.0 ? p.restAge : p.age));   // (settled: held as it landed, P4b)
        const float3x3 r = mul(turning, start) * p.scale;
        now = float3x4(r[0], p.position.x, r[1], p.position.y, r[2], p.position.z);
    }
    // (Just born, or back: no motion from where the slot was.)
    const float3x4 before = shown && wasShown ? u_Instances[index].transform : now;
    u_Instances[index].transform = now;
    u_Instances[index].prevTransform = before;
    tlas.row0 = now[0];
    tlas.row1 = now[1];
    tlas.row2 = now[2];
    tlas.rest.x = (tlas.rest.x & 0x00FFFFFFu) | ((shown ? SOLID_PARTICLE_MASK : 0u) << 24);
    u_TlasInstances[index] = tlas;
}

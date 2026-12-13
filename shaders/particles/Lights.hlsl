// RayEngine - glowing particles as lights (particles P2b, docs/plans/particles.md): each frame,
// after the simulation, the light-list records of every emitter whose Lights aren't None are written
// from its particles: one sphere light at the middle of its glowing particles (One for the Emitter:
// their light added up, the sphere as wide as they're spread), or one per particle (One per
// Particle: every `stride`th slot, standing for that many). They are sphere lights as Point Lights
// are (LocalLights.h), placed last in the list; the power table is made again after
// (lighting/LightPower.hlsl), so the direct light pass and PT, and the fog, pick them by how bright they are.
// A thread group per emitter.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "particles/Particles.h"
#include "LocalLights.h"

VK_PUSH_CONSTANT ConstantBuffer<ParticleLightConstants> g_Lights : register(b0);
StructuredBuffer<Particle> t_Particles : register(t0);
StructuredBuffer<ParticleLightEmitter> t_Emitters : register(t1);
RWStructuredBuffer<TriangleLight> u_Lights : register(u0);

groupshared float4 s_Light[PARTICLE_CHUNK];    // rgb: light (intensity); a: its luminance
groupshared float4 s_Where[PARTICLE_CHUNK];    // xyz: position x luminance; w: |position|^2 x luminance

float Luminance(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

// The light a particle gives a surface facing it 1 m away (a Point Light's Intensity, rgb): its glow
// over the disc it shows, less towards a soft edge (a soft blob's average is about a third of its middle).
float3 ParticleIntensity(Particle p)
{
    if (p.lifetime <= 0.0 || p.size <= 0.0)
        return 0.0;
    const float radius = 0.5 * p.size;
    return max(p.glow, 0.0) * (3.14159265 * radius * radius) * lerp(1.0, 0.3, saturate(p.softness));
}

// A sphere light's record (as MakeSphereLight, LocalLights.h): `intensity` rgb, all round.
TriangleLight SphereLight(float3 centre, float3 intensity, float radius)
{
    TriangleLight light;
    radius = max(radius, 0.001);
    light.base = centre;
    light.pad0 = LIGHT_TYPE_SPHERE;
    light.edge1 = float3(0.0, 0.0, -1.0);
    light.pad1 = asuint(radius);
    light.edge2 = float3(-2.0, -2.0, 0.0);   // (a point light: no cone)
    light.pad2 = 0u;
    const bool bad = any(isnan(intensity)) || any(isinf(intensity)) || any(isnan(centre)) || any(isinf(centre));
    intensity = bad ? 0.0 : max(intensity, 0.0);
    light.radiance = intensity / (3.14159265 * radius * radius);
    light.pad3 = asuint(Luminance(intensity) * 2.0);   // (its power, on the triangles' scale)
    return light;
}

[numthreads(PARTICLE_CHUNK, 1, 1)]
void main(uint group : SV_GroupID, uint lane : SV_GroupThreadID)
{
    if (group >= g_Lights.emitterCount)
        return;
    const ParticleLightEmitter e = t_Emitters[group];
    const uint firstLight = g_Lights.firstLight + e.light;
    if (e.mode == PARTICLE_LIGHTS_EACH)
    {
        for (uint k = lane; k < e.lightCount; k += PARTICLE_CHUNK)
        {
            const Particle p = t_Particles[e.first + min(k * e.stride, e.capacity - 1u)];
            u_Lights[firstLight + k] = SphereLight(p.position, ParticleIntensity(p) * e.strength, max(0.5 * p.size, 0.01));
        }
        return;
    }
    // One for the emitter: every particle's light added up, at their light's middle, as wide as they spread.
    float4 light = 0.0;
    float4 where = 0.0;
    for (uint slot = lane; slot < e.capacity; slot += PARTICLE_CHUNK)
    {
        const Particle p = t_Particles[e.first + slot];
        const float3 intensity = ParticleIntensity(p);
        const float weight = Luminance(intensity);
        if (!(weight > 0.0))
            continue;
        light += float4(intensity, weight);
        where += float4(p.position * weight, dot(p.position, p.position) * weight);
    }
    s_Light[lane] = light;
    s_Where[lane] = where;
    GroupMemoryBarrierWithGroupSync();
    for (uint width = PARTICLE_CHUNK / 2u; width > 0u; width /= 2u)
    {
        if (lane < width)
        {
            s_Light[lane] += s_Light[lane + width];
            s_Where[lane] += s_Where[lane + width];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane != 0u)
        return;
    const float4 total = s_Light[0];
    const float4 spread = s_Where[0];
    if (!(total.w > 0.0))
    {
        u_Lights[firstLight] = SphereLight(0.0, 0.0, 0.01);
        return;
    }
    const float3 centre = spread.xyz / total.w;
    // (The light's sphere as wide as the glow is spread, within reason: soft shadows from a fire.)
    const float radius = clamp(sqrt(max(spread.w / total.w - dot(centre, centre), 0.0)), 0.02, 2.0);
    u_Lights[firstLight] = SphereLight(centre, total.rgb * e.strength, radius);
}

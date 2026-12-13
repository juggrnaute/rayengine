// RayEngine - sharp particles' shapes for mirror rays (particles P6, docs/plans/particles.md): one box
// per slot of this frame's chunks (box i: chunk i / 64, slot i % 64), around a reflected sharp
// particle's streak and size, which render/ParticlePass builds a ray-tracing structure of; a slot
// with nothing to show there gets an empty box (NaN: the ray-tracing hardware skips it).
// particles/ParticleShapes.hlsli finds them along mirror rays. For the Reference renderer (P5d,
// pathtrace/ReferenceParticles.hlsli), every sharp particle's (`all`): it sees them from the camera too.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "particles/Particles.h"

struct ParticleBox
{
    float3 low;
    float3 high;
};

struct ShapesConstants
{
    uint all;   // 1: every sharp particle (the Reference renderer's); 0: the reflected ones
};
VK_PUSH_CONSTANT ConstantBuffer<ShapesConstants> g_Shapes : register(b0);
StructuredBuffer<Particle> t_Particles : register(t0);
ByteAddressBuffer t_Chunks : register(t1);
RWStructuredBuffer<ParticleBox> u_Boxes : register(u0);

[numthreads(PARTICLE_CHUNK, 1, 1)]
void main(uint group : SV_GroupID, uint lane : SV_GroupThreadID)
{
    const uint entry = t_Chunks.Load(group * 4u);
    const Particle p = t_Particles[(entry & 0xFFFFu) * PARTICLE_CHUNK + lane];
    ParticleBox box;
    const bool shown = p.kind == PARTICLE_KIND_SHARP && (p.reflected > 0.5 || g_Shapes.all != 0u) && p.lifetime > 0.0 && p.size > 0.0
        && (any(p.glow > 0.0) || any(p.albedo > 0.0) || p.cover > 0.0);
    if (shown)
    {
        const float3 tail = p.position - p.velocity * p.stretch;
        // (A turned flipbook's picture reaches past the round one: its corners, as Draw.hlsl grows its quad.)
        const float radius = 0.5 * p.size * (p.texture >= 0 ? 1.4143 : 1.0);
        box.low = min(tail, p.position) - radius;
        box.high = max(tail, p.position) + radius;
    }
    else
    {
        box.low = asfloat(0x7FC00000u);   // (NaN: an inactive box)
        box.high = asfloat(0x7FC00000u);
    }
    u_Boxes[group * PARTICLE_CHUNK + lane] = box;
}

// RayEngine - smoke into its volume (particles P3, docs/plans/particles.md): before the fog's grid is
// lit, each living soft particle (a `soft` Particles shader's: smoke, steam, dust clouds) adds its
// smoke to the smoke's volume, smokeCells small cells a side fixed in the world round the smoke's
// emitters (FogPassConstants.smokeOrigin, smokeCells, smokeCell: each axis's own size). A puff is a soft ball, `density` thick
// at its middle and thinning to nothing at its edge (size / 2): density x (1 - r^2/R^2)^2; one smaller
// than a cell puts all its smoke in the cell it's in. Added with atomics (four words a cell, fixed
// point); `Resolve` then makes the texture the fog's passes read smoothly (FogCommon.hlsli's SmokeAt).
// A thread group per particle (its cells shared among the group's threads).
// Copyright (c) 2026 RayEngine contributors.

#include "fog/FogCommon.hlsli"
#include "particles/Particles.h"

StructuredBuffer<Particle> t_Particles : register(t14);
RWByteAddressBuffer u_SmokeMost        : register(u9);   // the thickest cell's extinction (float bits: positive floats order as their bits), P5d
ByteAddressBuffer t_ParticleChunks     : register(t15);

void AddSmoke(uint3 cell, float density, float3 colour)
{
    const uint n = g_Fog.smokeCells;
    const uint at = (cell.x + n * (cell.y + n * cell.z)) * 16u;
    const float d = min(density, FOG_SMOKE_MOST);
    if (!(d * FOG_SMOKE_SCALE >= 0.5))
        return;
    uint previous;
    u_Smoke.InterlockedAdd(at, uint(d * FOG_SMOKE_SCALE + 0.5), previous);
    u_Smoke.InterlockedAdd(at + 4u, uint(d * colour.r * FOG_SMOKE_SCALE + 0.5), previous);
    u_Smoke.InterlockedAdd(at + 8u, uint(d * colour.g * FOG_SMOKE_SCALE + 0.5), previous);
    u_Smoke.InterlockedAdd(at + 12u, uint(d * colour.b * FOG_SMOKE_SCALE + 0.5), previous);
}

[numthreads(64, 1, 1)]
void main(uint2 particle : SV_GroupID, uint lane : SV_GroupThreadID)
{
    // (Groups: x the particle's slot in its chunk, y the chunk's place in the list.)
    if (particle.y >= g_Fog.particleChunks)
        return;
    const uint entry = t_ParticleChunks.Load(particle.y * 4u);
    const Particle p = t_Particles[(entry & 0xFFFFu) * PARTICLE_CHUNK + particle.x];
    if (p.kind != PARTICLE_KIND_SOFT || p.lifetime <= 0.0 || !(p.density > 0.0) || !(p.size > 0.0))
        return;
    const float3 cell = g_Fog.smokeCell;
    const float radius = 0.5 * p.size;
    const float3 colour = saturate(p.albedo);
    const float3 middle = (p.position - g_Fog.smokeOrigin) / cell;   // in cells
    const int last = int(g_Fog.smokeCells) - 1;
    if (radius < 0.75 * min(cell.x, min(cell.y, cell.z)))
    {
        // (Smaller than a cell: all its smoke, (32 pi / 105) R^3 of its middle's, in the cell it's in.)
        if (lane == 0u && all(middle >= 0.0) && all(middle < float(g_Fog.smokeCells)))
            AddSmoke(uint3(middle), p.density * (32.0 * 3.14159265 / 105.0) * radius * radius * radius / (cell.x * cell.y * cell.z), colour);
        return;
    }
    const int3 low = max(int3(floor(middle - radius / cell)), 0);
    const int3 high = min(int3(floor(middle + radius / cell)), last);
    if (any(high < low))
        return;   // (wholly outside the volume)
    const uint3 size = uint3(high - low + 1);
    const uint count = size.x * size.y * size.z;
    for (uint i = lane; i < count; i += 64u)
    {
        const uint3 at = uint3(i % size.x, (i / size.x) % size.y, i / (size.x * size.y));
        const uint3 c = uint3(low) + at;
        const float3 fromMiddle = (float3(c) + 0.5 - middle) * cell;
        const float d2 = dot(fromMiddle, fromMiddle) / (radius * radius);
        if (d2 < 1.0)
            AddSmoke(c, p.density * (1.0 - d2) * (1.0 - d2), colour);
    }
}

// The added-up words as the texture the passes read: extinction, and colour times it.
[numthreads(4, 4, 4)]
void Resolve(uint3 c : SV_DispatchThreadID)
{
    const uint n = g_Fog.smokeCells;
    if (any(c >= n))
        return;
    const uint at = (c.x + n * (c.y + n * c.z)) * 16u;
    const uint4 words = uint4(u_Smoke.Load(at), u_Smoke.Load(at + 4u), u_Smoke.Load(at + 8u), u_Smoke.Load(at + 12u));
    const float4 v = float4(words) / FOG_SMOKE_SCALE;
    u_SmokeVolume[c] = v;
    // (Rounded up past half precision's rounding, so it stays a bound on what the volume holds.)
    if (v.x > 0.0)
    {
        uint previous;
        u_SmokeMost.InterlockedMax(0u, asuint(v.x * 1.002 + 1e-4), previous);
    }
}

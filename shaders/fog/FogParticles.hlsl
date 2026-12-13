// RayEngine - lit particles in the fog's grid (particles P2a, docs/plans/particles.md): before the
// grid is lit, each living particle that takes the scene's light marks the cell it's in and those
// round it (t_ParticleCells), so FogLight lights them even where there is no fog (above its Maximum
// Height, or with no Fog at all: the grid then runs for the particles alone). The drawing pass reads
// the light there (particles/Draw.hlsl); the neighbours are marked so its smooth lookup never mixes
// in an unlit cell.
// Copyright (c) 2026 RayEngine contributors.

#include "fog/FogCommon.hlsli"
#include "particles/Particles.h"

StructuredBuffer<Particle> t_Particles : register(t14);
ByteAddressBuffer t_ParticleChunks     : register(t15);   // as the simulation's (particles/Simulate.hlsl)

[numthreads(PARTICLE_CHUNK, 1, 1)]
void main(uint group : SV_GroupID, uint lane : SV_GroupThreadID)
{
    if (group >= g_Fog.particleChunks)
        return;
    const uint entry = t_ParticleChunks.Load(group * 4u);
    const Particle p = t_Particles[(entry & 0xFFFFu) * PARTICLE_CHUNK + lane];
    if (p.kind == PARTICLE_KIND_SOFT || p.lifetime <= 0.0 || all(p.albedo <= 0.0))   // (soft ones: their cells hold smoke, lit anyway)
        return;
    const float3 at = WorldToGrid(p.position);
    if (any(at < 0.0) || any(at >= float3(g_Fog.gridSize)))
        return;
    const int3 cell = int3(at);
    const int3 last = int3(g_Fog.gridSize) - 1;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                u_ParticleCells[clamp(cell + int3(x, y, z), 0, last)] = 1u;
}

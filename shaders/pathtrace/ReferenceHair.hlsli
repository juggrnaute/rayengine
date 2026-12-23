// RayEngine - the Reference's hair (the Hair shading model, decision 0029): a ray that meets a strand is scattered as a round
// strand scatters it (HairStrands.hlsli, HairScatter.h), and goes on to the next strand, as many times as it takes: fair hair is
// fair because light passes through dozens before it comes out. The strand's mesh is a thin tube of three sides (ImportHair);
// where across its width the light met it is drawn at random, as at a strand's size nothing else can be seen.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_REFERENCE_HAIR_HLSLI
#define RAY_REFERENCE_HAIR_HLSLI

#include "HairStrands.hlsli"

static const uint c_HairMeetings = 200;   // strands a path meets at most (white hair's take some tens)

HairHit MeetStrand(SurfaceHit hit, float3 dir, inout Rng rng)
{
    // (The tube's flat side is half its corners' distance from the axis.)
    const float3 middle = hit.position - hit.geometryNormal * (hit.frontFace ? 0.5 : -0.5) * hit.transmissionDistance;
    const HairStrand strand = MakeHairStrand(HairColour(hit.material.diffuseAlbedo, hit.material.specularF0), hit.material.roughness,
        hit.scattering.x, hit.scattering.y);
    return MeetHairAt(strand, hit.transmission, middle, hit.transmissionDistance, dir, NextFloat(rng));
}

// The sun's and the Point and Spot lights' light it sends on towards the path, weighed against the strand's own directions
// that meet them (as SunAtSurface and LocalLightsAtSurface).
float3 SunAtHair(HairHit h, inout Rng rng)
{
    const float3 dir = SampleSunDirection(g_Scene.sun, float2(NextFloat(rng), NextFloat(rng)));
    float chance;
    const float3 f = HairScattered(h.strand, h.meeting, HairToStrand(h, dir), chance);
    if (all(f <= 0.0))
        return 0.0;
    return f * MisWeight(1.0 / g_Scene.sun.solidAngle, chance) * SunArriving(HairLeave(h, dir), dir, rng);
}

float3 LocalLightsAtHair(HairHit h, inout Rng rng)
{
    SphereLightSample s;
    float3 dir;
    float distance, neePdf;
    if (!LocalLightChosen(h.middle, rng, s, dir, distance, neePdf))
        return 0.0;
    float chance;
    const float3 f = HairScattered(h.strand, h.meeting, HairToStrand(h, dir), chance);
    if (all(f <= 0.0))
        return 0.0;
    return f * LocalLightArriving(HairLeave(h, dir), s, dir, distance, rng) * MisWeight(neePdf, chance) / neePdf;
}

#endif // RAY_REFERENCE_HAIR_HLSLI

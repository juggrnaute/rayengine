// RayEngine - a strand of hair a ray has met, in the world, for the Reference and for real time alike (decision 0029): the
// light at it is HairScatter.h's.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_HAIR_STRANDS_HLSLI
#define RAY_HAIR_STRANDS_HLSLI

#include "HairScatter.h"

struct HairHit
{
    HairStrand strand;
    HairMeeting meeting;
    float3 along, across, other;   // the strand's own frame, in the world
    float3 middle;                 // the point inside it, on its axis
    float radius;                  // of the tube's corners
};

float3 HairToStrand(HairHit h, float3 dir) { return float3(dot(dir, h.along), dot(dir, h.across), dot(dir, h.other)); }
float3 HairToWorld(HairHit h, float3 dir) { return h.along * dir.x + h.across * dir.y + h.other * dir.z; }

// Where a ray leaving in `dir` starts: just outside the strand on that side (light that went through it included).
float3 HairLeave(HairHit h, float3 dir)
{
    const float3 off = dir - h.along * dot(dir, h.along);
    const float l = length(off);
    return l > 1e-5 ? h.middle + off * (h.radius * 1.02 / l) : h.middle + dir * h.radius;
}

// `at`: where across its width the ray met it, 0 to 1, drawn at random.
HairHit MeetHairAt(HairStrand strand, float3 along, float3 middle, float radius, float3 rayDir, float at)
{
    HairHit h;
    h.along = along;
    h.radius = radius;
    h.middle = middle;
    ConstructONB(h.along, h.across, h.other);
    h.strand = strand;
    h.meeting = MeetHair(strand, HairToStrand(h, -rayDir), 1.0 - 2.0 * at);
    return h;
}

// The corners' distance from a tube's axis, from one of its triangles: the edge most across the strand is a side of it,
// root 3 times that.
float HairTubeRadius(float3 p0, float3 p1, float3 p2, float3 along)
{
    const float3 e0 = p1 - p0, e1 = p2 - p1, e2 = p0 - p2;
    const float a0 = abs(dot(e0, along)), a1 = abs(dot(e1, along)), a2 = abs(dot(e2, along));
    const float3 side = a0 <= a1 && a0 <= a2 ? e0 : a1 <= a2 ? e1 : e2;
    return max(length(side) * 0.57735, 1e-7);
}

// The hair's colour back from the surface's: ShadeSurface takes the shine's share out of it.
float3 HairColour(float3 diffuseAlbedo, float3 specularF0) { return saturate(diffuseAlbedo / max(1.0 - specularF0, 1e-3)); }

#endif // RAY_HAIR_STRANDS_HLSLI

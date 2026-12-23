// RayEngine - the Reference's skin (the Skin shading model, decision 0027): the light that isn't reflected goes
// in and takes a random walk under the surface, through the mesh as it is, so an ear lets the sun through and a
// nostril glows because light really got there. Nothing here is approximated but the inside being the same
// throughout. SkinWalk.h has what the walk's numbers mean; TracePath takes the steps (its one trace serves the
// walk too: a second copy of every surface shader was more than Vulkan's compiled form can hold).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_REFERENCE_SKIN_HLSLI
#define RAY_REFERENCE_SKIN_HLSLI

#include "SkinWalk.h"

static const uint c_SkinSteps = 256;      // stops a walk takes at most (pale skin's take some tens)
static const float c_SkinInset = 2.0e-5;  // metres inside the surface a walk starts (a step is a tenth of a millimetre and up)

// A walk under way.
struct SkinWalk
{
    bool on;
    float3 sigma;     // meetings per metre, per colour
    float3 share;     // of the light at each, what goes on
    float3 carried;   // what it still has of what went in
    uint steps;
};

// A direction spread by the cosine around `normal`.
float3 SkinCosineDirection(float3 normal, float2 u)
{
    const float r = sqrt(u.x), phi = 2.0 * c_Pi * u.y;
    float3 across, up;
    ConstructONB(normal, across, up);
    return normalize(across * (r * cos(phi)) + up * (r * sin(phi)) + normal * sqrt(max(1.0 - u.x, 0.0)));
}

// In through the surface: where the walk starts and which way.
SkinWalk SkinEnter(SurfaceHit skin, inout Rng rng, out float3 origin, out float3 dir)
{
    const float3 colour = saturate(skin.material.diffuseAlbedo / max(1.0 - skin.material.specularF0, 1e-3));
    SkinWalk walk;
    walk.on = true;
    walk.sigma = float3(SkinMeetingsPerMetre(colour.r, skin.transmission.r), SkinMeetingsPerMetre(colour.g, skin.transmission.g),
        SkinMeetingsPerMetre(colour.b, skin.transmission.b));
    walk.share = float3(SkinScatteredShare(colour.r), SkinScatteredShare(colour.g), SkinScatteredShare(colour.b));
    walk.carried = 1.0;
    walk.steps = 0;
    origin = skin.position - skin.geometryNormal * c_SkinInset;
    dir = SkinCosineDirection(-skin.smoothNormal, float2(NextFloat(rng), NextFloat(rng)));
    return walk;
}

// One step, `reach` metres free ahead: how far it goes (less than `reach`: it met something inside and turned),
// or -1: it ended there.
float SkinStep(inout SkinWalk walk, float reach, inout Rng rng, inout float3 dir)
{
    // How far, by one colour's distances, picked by what each still carries; weighed by all three's.
    const float3 left = walk.carried * walk.share;
    const float sum = left.r + left.g + left.b;
    if (!(sum > 0.0) || ++walk.steps > c_SkinSteps)
        return -1.0;
    const float3 pick = left / sum;
    const float which = NextFloat(rng);
    const float along = which < pick.r ? walk.sigma.r : (which < pick.r + pick.g ? walk.sigma.g : walk.sigma.b);
    const float t = -log(1.0 - NextFloat(rng)) / along;
    const bool through = t >= reach;
    const float3 kept = exp(-walk.sigma * min(t, reach));
    const float chance = through ? dot(pick, kept) : dot(pick, walk.sigma * kept);
    if (!(chance > 0.0))
        return -1.0;
    walk.carried *= through ? kept / chance : walk.share * walk.sigma * kept / chance;
    if (through)
        return reach;
    const float z = 1.0 - 2.0 * NextFloat(rng), phi = 2.0 * c_Pi * NextFloat(rng), r = sqrt(max(1.0 - z * z, 0.0));
    dir = float3(r * cos(phi), r * sin(phi), z);
    // (Ended by chance once little is left, the rest weighted up.)
    const float keep = 4.0 * max(walk.carried.r, max(walk.carried.g, walk.carried.b));
    if (keep < 1.0)
    {
        if (NextFloat(rng) >= keep)
            return -1.0;
        walk.carried /= keep;
    }
    return t;
}

#endif // RAY_REFERENCE_SKIN_HLSLI

// RayEngine - the swell near a shore (water realism R4a; water/Shore.h): from a texel of the shore
// map (depth, travel time to shore, the way crests travel), the shore's own waves and how much of
// the open sea's waves stay there. Shared by the water shaders (surface/Ocean.hlsli, with the
// engine's block) and the foam pass (water/Foam.hlsl, where the crests break).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SHORE_WAVES_HLSLI
#define RAY_SHORE_WAVES_HLSLI

#include "water/Shore.h"

// The swell as the shore map sees it (ShoreParameters): where the map lies, the swell's turning rate
// and deep-water amplitude, and the way it comes from far out (x, z).
struct ShoreParameters
{
    float2 origin;
    float omega;
    float amplitude;
    float2 swellWay;
};

// A texel of the shore map read at `position` (the still water's x, z): `known` whether the map
// covers it at all, `shore` whether a shore was found from it (its travel time and way hold).
struct ShoreHere
{
    bool known;
    bool shore;
    float weight;   // 0 to 1: how surely a shore's crests come through here (fading out between texels
                    // that know none, and where crests heading for two shores meet)
    float depth;
    float travel;
    float2 way;
};

ShoreHere ShoreFromSample(float4 texel, bool inside)
{
    ShoreHere s;
    s.known = inside;
    s.depth = inside ? texel.r : 1000.0;
    const float length2 = dot(texel.ba, texel.ba);
    s.weight = inside ? saturate((sqrt(length2) - 0.5) / 0.4) : 0.0;
    s.shore = s.weight > 0.0;
    // (Blended with texels knowing no shore, whose time and way are 0: back to a whole way and time.)
    const float scale = length2 > 1e-8 ? rsqrt(length2) : 0.0;
    s.way = texel.ba * scale;
    s.travel = texel.g * min(scale, 2.0);
    return s;
}

// How much of each cascade of the open sea's waves stays (x, y, z: the 512 m, 64 m and 8 m grids):
// the long ones handing over to the shore's waves where the water gets shallow for them
// (ShoreBlend); the shorter ones carrying on to the water's edge and a little past it, fading out
// over the first half metre above the water's level on the beach, so they still wash up the sand
// (2026-10-21: "the waves running up the dry beach was a lot more realistic": flattened at
// the edge, the water there was a still mirror). Within the swash's grid (R4b, Surf), its own water
// takes over (surface/Ocean.hlsli's OceanSwashChop).
float3 ShoreSeaShare(ShoreHere s, float omega)
{
    if (!s.known)
        return 1.0;
    const float wet = saturate((s.depth + 0.5) / 0.5);
    const float handed = s.shore && omega > 0.0 ? ShoreBlend(omega, s.depth) * s.weight : 0.0;
    return float3((1.0 - handed) * wet, wet, wet);
}

// The shore's waves at the still water's point `position` at `time`: three trains of the swell
// coming in along the travel time (a crest where omega x (time + travel time) is a whole turn),
// drifting in and out of step (sets, R8a: the big waves of a set break further out, the small ones
// later or not at all; where the swell comes in at an angle, each set's peak slides along the
// beach, so the break runs along the crest: peeling), grown by the shoaling and capped by the
// depth (ShoreAmplitude), their crests peaked as they near breaking (a second harmonic) and the
// water bunched towards them (sideways, as the open sea's choppiness).
// Out: how the point moves (x, up, z), the height's slope (x, z), the sideways movement's
// derivatives (d dx/dx, d dz/dz, d dx/dz: the fold's), and how close the crests are to breaking
// (1: at the limit) times how near a crest the point is (for the foam). `footprint`: metres a pixel
// or a vertex's spacing covers (waves too short for it fade out). `drawnFootprint`: the spacing of
// the vertices that draw the water there (at least `footprint`): the crests peak no narrower than
// they can draw (ShoreCrestDrawable), the same for the vertices and the pixels on them.
// With `curlFootprint` above 0 (R4c, Surf: `drawnFootprint` again), where the crests break they
// pitch forward, steepen and throw a lip that curls over into a tube (ShoreBreakerProfile, R8b),
// where the vertices are close enough together to draw it: `lip` gets how much the point is part
// of a curling lip (0 to 1), and the curl's movement, slope and fold are in the outs too.
void ShoreSurf(ShoreHere s, ShoreParameters p, float2 position, float time, float footprint, float drawnFootprint, float curlFootprint,
    out float3 offset, out float2 slope, out float3 fold, out float breaking, out float lip)
{
    offset = 0.0;
    slope = 0.0;
    fold = 0.0;
    breaking = 0.0;
    lip = 0.0;
    if (!s.shore || s.depth <= 0.0 || !(p.amplitude > 0.0) || !(p.omega > 0.0))
        return;
    const float handed = ShoreBlend(p.omega, s.depth) * s.weight;
    if (handed <= 0.0)
        return;
    // Leeward shores (facing away from the swell) get what bends round to them: a quarter.
    const float facing = 0.25 + 0.75 * saturate(dot(p.swellWay, s.way));
    // Three trains a little apart (the swell comes in sets, R8a), grown by the shoaling. Where each
    // is in its turning here and now (the group's offset along the crest for peeling), and how high
    // they add up to at this moment (their envelope): that, not the sum of their amplitudes, is
    // what the depth caps and what decides breaking, so the big wave of a set breaks further out
    // and curls, and the small ones between break later, or not at all.
    // The trains' sum is one wave whose height and turning are the envelope's (its wavenumber the
    // trains' by their energy): drawn once (ShoreTrain), so the curl rides the real crest.
    float2 envelope = 0.0;
    float energy = 0.0, kSum = 0.0;
    [unroll]
    for (int i = 0; i < SHORE_TRAINS; ++i)
    {
        const float omega = p.omega * ShoreTrainRate(i);
        const float k = ShoreWaveNumber(omega, s.depth);
        const float fade = saturate(2.0 - footprint * k / 3.14159265 * 2.0);
        const float grown = p.amplitude * facing * ShoreTrainShare(i) * ShoreShoaling(omega, s.depth) * fade;
        const float turn = frac((time + s.travel) * omega / 6.28318531 + ShoreGroupOffset(p.omega, i, position, p.swellWay) / 6.28318531);
        const float theta = 6.28318531 * turn;
        envelope += grown * float2(cos(theta), sin(theta));
        energy += grown * grown;
        kSum += grown * grown * k;
    }
    const float most = 0.5 * SHORE_BREAKING * max(s.depth, 0.0);
    const float height = length(envelope);
    if (!(height > 1e-5) || !(energy > 0.0))
        return;
    const float limit = most > 1e-4 ? height / most : 1.0;
    const float a = min(height, most) * handed;
    const float k = kSum / energy;
    const float theta = atan2(envelope.y, envelope.x);   // (-pi to pi, 0 the crest)
    const float stage = curlFootprint > 0.0 ? ShoreCurlStage(limit) : 0.0;
    // The curl (R4c) only where the vertices are close enough together to draw it (its width a couple
    // of their spacings): the pixels as the vertices, so they agree.
    const float curl = stage > 0.0 ? stage * saturate(2.0 - curlFootprint / (0.5 * ShoreLipSize(a))) : 0.0;
    float along, up, alongSlope, upSlope;
    ShoreTrain(theta < 0.0 ? theta + 6.28318531 : theta, a, k, s.depth, limit, curl, max(footprint, drawnFootprint), along, up, alongSlope, upSlope, lip);
    offset = float3(s.way.x * along, up, s.way.y * along);
    slope = s.way * upSlope;
    fold = float3(alongSlope * s.way.x * s.way.x, alongSlope * s.way.y * s.way.y, alongSlope * s.way.x * s.way.y);
    breaking = saturate(limit) * saturate(cos(theta));
}

// The shore's waves without the curl (ShoreSurf): for the foam, the swash's driving, and Surf off.
void ShoreWaves(ShoreHere s, ShoreParameters p, float2 position, float time, float footprint,
    out float3 offset, out float2 slope, out float3 fold, out float breaking)
{
    float lip;
    ShoreSurf(s, p, position, time, footprint, footprint, 0.0, offset, slope, fold, breaking, lip);
}

#endif // RAY_SHORE_WAVES_HLSLI

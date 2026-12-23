// RayEngine - the light on hair cards (the Hair Simple shading model, decision 0029): flat strips with a picture of many strands on them. A
// strand's two highlights, stretched along the strips' width as real hair's are: the white one off its outside, and the coloured one
// off its far wall. They are the Hair model's (HairScatter.h: Marschner and others, 2003; d'Eon and others, 2011; Chiang and
// others, 2016) averaged over a strand's width, as a card doesn't know where across a strand the light lands, and fitted by us to
// formulas without a loop (tests/BrdfHairTests.cpp checks them against the strand). The light a strand lets through, and all that
// goes from strand to strand, is the card's diffuse colour and the light it lets through from behind instead.
//
// It travels in the place of the clear coat, which hair never has, so it costs no other surface anything: the coat holds which
// way the strands run, the coat's roughness how strong the white highlight is, the reflection's colour the second highlight's.
// Shared by the C++ side (its tests) and the shaders (Brdf.hlsli).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_BRDF_HAIR_H
#define RAY_BRDF_HAIR_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define BRDF_HAIR_INLINE inline
using std::atan2; using std::cos; using std::exp; using std::log; using std::pow; using std::sin; using std::sqrt;
#else
#define BRDF_HAIR_INLINE
#endif

// The sleekest a card's highlight gets: under it, too narrow for the diffuse directions its light is looked for in.
#define BRDF_HAIR_MIN_ROUGHNESS 0.1f
#define BRDF_HAIR_TILT 0.035f        // how far a strand's scales lean, radians (a person's hair: 2 degrees)
#define BRDF_HAIR_TWO_PI 6.28318531f

// What stands in a surface's coat: -2 to -3 for hair cards, by the way the strands run (cloth: -1, BrdfCloth.h; a coat: 0 to 1).
BRDF_HAIR_INLINE bool BrdfIsHair(float coat) { return coat < -1.5f; }

// The way the strands run, as a turn about the surface's normal from a direction any two who know the normal agree on. (That
// direction swings round fast only near one odd direction, which no card is likely to face.)
BRDF_HAIR_INLINE float3 BrdfHairAcross(float3 normal)
{
    const float3 across = cross(float3(0.36f, 0.48f, 0.8f), normal);
    const float l = sqrt(dot(across, across));
    return l > 1e-5f ? across * (1.0f / l) : float3(0.8f, -0.6f, 0.0f);
}
BRDF_HAIR_INLINE float BrdfHairCoat(float3 normal, float3 along)
{
    const float3 a = BrdfHairAcross(normal), b = cross(normal, a);
    const float x = dot(along, a), y = dot(along, b);
    float turn = x * x + y * y > 1e-12f ? atan2(y, x) / BRDF_HAIR_TWO_PI : 0.0f;
    if (turn < 0.0f)
        turn += 1.0f;
    return -2.0f - turn;
}
BRDF_HAIR_INLINE float3 BrdfHairAlong(float3 normal, float coat)
{
    const float3 a = BrdfHairAcross(normal), b = cross(normal, a);
    const float turn = (-2.0f - coat) * BRDF_HAIR_TWO_PI;
    return a * cos(turn) + b * sin(turn);
}

// How widely the white highlight spreads along the strand (a variance; the second's is four times it): HairScatter.h's.
BRDF_HAIR_INLINE float BrdfHairSpread(float roughness)
{
    const float m = roughness < BRDF_HAIR_MIN_ROUGHNESS ? BRDF_HAIR_MIN_ROUGHNESS : (roughness > 1.0f ? 1.0f : roughness);
    const float s = 0.726f * m + 0.812f * m * m + 3.7f * pow(m, 20.0f);
    return s * s;
}

// The share of light at a height along the strand (HairScatter.h's HairAlong, its Bessel function by its far end's formula, kept
// finite at 0).
BRDF_HAIR_INLINE float BrdfHairAlongShare(float sinIn, float cosIn, float sinOut, float cosOut, float v)
{
    const float a = cosIn * cosOut / v;
    return exp(a - (sinIn * sinOut + 1.0f) / v) / (v * sqrt(1.0f + BRDF_HAIR_TWO_PI * a) * (1.0f - exp(-2.0f / v)));
}

// How much of the light a strand sends back in each highlight, seen from a height along it with this cosine: x the white one's
// (all round the strand), y the second's before the hair's colour.
BRDF_HAIR_INLINE float2 BrdfHairShares(float cosOut)
{
    const float up = 1.0f - (cosOut > 1.0f ? 1.0f : cosOut);
    return float2(0.073f + 0.55f * pow(up > 1e-6f ? up : 1e-6f, 2.35f), 0.055f + 0.147f * pow(up > 1e-6f ? up : 1e-6f, 1.7f));
}

// Both highlights (x white, y the second without its colour), as BRDF times cosine: from the sines of the light's and the view's
// heights along the strand and the cosine of the angle between the two round it.
BRDF_HAIR_INLINE float2 BrdfHairHighlights(float sinIn, float sinOut, float cosRound, float roughness)
{
    const float cosIn = sqrt(sinIn * sinIn < 1.0f ? 1.0f - sinIn * sinIn : 0.0f), cosOut = sqrt(sinOut * sinOut < 1.0f ? 1.0f - sinOut * sinOut : 0.0f);
    const float2 share = BrdfHairShares(cosOut);
    const float v = BrdfHairSpread(roughness);
    // (The scales' lean: the first highlight towards the root, the second towards the tip, twice as far.)
    const float c2 = cos(2.0f * BRDF_HAIR_TILT), s2 = sin(2.0f * BRDF_HAIR_TILT), c4 = cos(4.0f * BRDF_HAIR_TILT), s4 = sin(4.0f * BRDF_HAIR_TILT);
    const float cosFirst = cosOut * c2 + sinOut * s2, cosSecond = cosOut * c4 - sinOut * s4;
    const float first = BrdfHairAlongShare(sinIn, cosIn, sinOut * c2 - cosOut * s2, cosFirst < 0.0f ? -cosFirst : cosFirst, v);
    const float second = BrdfHairAlongShare(sinIn, cosIn, sinOut * c4 + cosOut * s4, cosSecond < 0.0f ? -cosSecond : cosSecond, 4.0f * v);
    // Round it: the first about even, the second back the way the light came, the narrower the squarer it is seen.
    const float k = 12.0f * cosOut - 2.0f > 1.0f ? 12.0f * cosOut - 2.0f : 1.0f;
    const float round = exp(k * (cosRound - 1.0f)) * sqrt(k / BRDF_HAIR_TWO_PI) / (1.0f + 0.125f / k + 0.07f / (k * k));
    return float2(share.x * first / BRDF_HAIR_TWO_PI, share.y * second * round);
}

// How much of even light from the front the highlights send back: half the white one's (the other half leaves behind the card), the
// second's whole. What the colour under them is dimmed by, and what the denoisers divide by.
BRDF_HAIR_INLINE float2 BrdfHairReflectance(float sinOut)
{
    const float2 share = BrdfHairShares(sqrt(sinOut * sinOut < 1.0f ? 1.0f - sinOut * sinOut : 0.0f));
    return float2(0.5f * share.x, share.y);
}

// The second highlight's colour, for hair that looks `colour` in a mass of it: twice through a strand (HairScatter.h's
// HairAbsorption at the roughness round it cards have, 0.3).
BRDF_HAIR_INLINE float BrdfHairSecondColour(float colour)
{
    const float c = colour < 0.001f ? 0.001f : (colour > 0.995f ? 0.995f : colour);
    const float l = log(c) / 5.88f;
    return exp(-3.7f * l * l);
}

#undef BRDF_HAIR_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_BRDF_HAIR_H

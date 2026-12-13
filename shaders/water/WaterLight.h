// RayEngine - light inside water (water realism R2, docs/plans/water.md): the water as a medium
// that absorbs and scatters, as the fog does in air. Shared by the real-time camera ray
// (lighting/GBufferInitial.hlsl: the light scattered back along its path through the water, worked
// out in one go), the reference path tracer (pathtrace/PathTracePath.hlsli: random walks in the
// water) and the tests (tests/WaterLightTests.cpp: the one against a sum of the other's steps).
//
// A Transparent surface's medium: its `transmission` colour after `transmissionDistance` metres
// sets the extinction (how fast light leaves a beam, per metre, per colour: TransparentAbsorption),
// and its `scattering` colour (0 to 1 per channel, SurfaceOutput) the share of that which is
// scattered rather than absorbed (the single-scattering albedo). Glass has none; water's is what
// makes it turquoise in the shallows and lets a thin wave face glow with the sun behind it.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_WATER_LIGHT_H
#define RAY_WATER_LIGHT_H

#ifdef __cplusplus
#include <cmath>
namespace ray::shader
{
#define WATER_INLINE inline
inline float WaterExp(float x) { return std::exp(x); }
inline float WaterSqrt(float x) { return std::sqrt(x); }
inline float WaterMax(float a, float b) { return a > b ? a : b; }
inline float WaterMin(float a, float b) { return a < b ? a : b; }
#else
#define WATER_INLINE
#define WaterExp exp
#define WaterSqrt sqrt
#define WaterMax max
#define WaterMin min
#endif

// How water scatters light by angle: mostly a little off the way it was going (the particles in it,
// large next to light's wavelength), and some evenly every way (the water itself). `cosTheta`: the
// cosine between the direction towards the light and the path's direction (1: the light carries on
// straight towards the viewer, as through a wave lit from behind). Per steradian; integrates to 1.
#define WATER_EVEN_SHARE 0.3f
#define WATER_FORWARD_G 0.85f

WATER_INLINE float WaterForwardPhase(float cosTheta)
{
    const float g = WATER_FORWARD_G;
    const float c = WaterMax(WaterMin(cosTheta, 1.0f), -1.0f);
    const float denom = WaterMax(1.0f + g * g - 2.0f * g * c, 1e-4f);
    return (1.0f - g * g) / (4.0f * 3.14159265f * denom * WaterSqrt(denom));
}

WATER_INLINE float WaterPhase(float cosTheta)
{
    return WATER_EVEN_SHARE / (4.0f * 3.14159265f) + (1.0f - WATER_EVEN_SHARE) * WaterForwardPhase(cosTheta);
}

// A cosine drawn from the forward part (Henyey-Greenstein), for the reference's random walks.
WATER_INLINE float WaterSampleForwardCosine(float u)
{
    const float g = WATER_FORWARD_G;
    const float s = (1.0f - g * g) / (1.0f - g + 2.0f * g * u);
    return WaterMax(WaterMin((1.0f + g * g - s * s) / (2.0f * g), 1.0f), -1.0f);
}

// The light scattered back along a straight path through the water, per channel, from light coming
// down into it (single scattering): the path runs `length` metres from where it enters (1e30: it
// never leaves), the light reaching the entry point is `arriving` (already through the surface,
// and any water above it), and the light's own way through the water grows by `depthRate` metres
// for every metre along the path (the path going down, the light coming from above). `extinction`
// per metre, `albedo` the scattered share, `phase` the phase function towards the path.
// The sum over the path of extinction x albedo x phase x what reaches each point x what of it gets
// back to the entry point: exact for flat water lit evenly from one direction.
WATER_INLINE float WaterInscatter(float extinction, float albedo, float phase, float arriving, float depthRate, float length)
{
    if (!(extinction > 0.0f) || !(albedo > 0.0f) || !(arriving > 0.0f))
        return 0.0f;
    const float rate = 1.0f + WaterMax(depthRate, 0.0f);
    const float reached = length >= 1e29f ? 1.0f : 1.0f - WaterExp(-extinction * rate * WaterMax(length, 0.0f));
    return albedo * phase * arriving * reached / rate;
}

#undef WATER_INLINE
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef WaterExp
#undef WaterSqrt
#undef WaterMax
#undef WaterMin
#endif

#endif // RAY_WATER_LIGHT_H

// RayEngine - light inside skin (the Skin shading model, decision 0027): what the colour and the distances an
// artist sets mean to the light wandering about under the surface. In the Reference it takes a random walk
// there (pathtrace/ReferenceSkin.hlsli), step after step, until it finds its way out somewhere else. A walk needs
// how far light goes between meetings and how much is lost at each; what's known is the colour it should come out
// with. How much is lost: van de Hulst's formula for light entering evenly from every side and scattering
// evenly inside, turned round by Kulla and Conty ("Revisiting Physically Based Shading at Imageworks", 2017). How
// far: Chiang, Kutz and Burley's fit ("Practical and Controllable Subsurface Scattering for Production Path
// Tracing", 2016) to Christensen and Burley's distance ("Approximate Reflectance Profiles for Efficient Subsurface
// Scattering", 2015). Shared by the C++ side (its tests walk it) and the shaders.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SKIN_WALK_H
#define RAY_SKIN_WALK_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define SKIN_WALK_INLINE inline
using std::sqrt;
#else
#define SKIN_WALK_INLINE
#endif

// The shortest distance a colour can have, in metres: nearer than this it comes out where it went in anyway.
#define SKIN_MIN_DISTANCE 1.0e-5f

// Of the light that meets something inside, the share scattered on rather than soaked up, for skin that
// sends back `albedo` of what arrives.
SKIN_WALK_INLINE float SkinScatteredShare(float albedo)
{
    const float a = albedo < 0.f ? 0.f : (albedo > 0.999f ? 0.999f : albedo);
    const float lost = 4.09712f + 4.20863f * a - sqrt(9.59217f + a * (41.6808f + a * 17.7126f));
    return a > 0.f ? 1.f - lost * lost : 0.f;
}

// Meetings per metre, for skin of that albedo whose light spreads `distance` metres.
SKIN_WALK_INLINE float SkinMeetingsPerMetre(float albedo, float distance)
{
    const float d = distance > SKIN_MIN_DISTANCE ? distance : SKIN_MIN_DISTANCE;
    const float off = albedo - 0.8f;
    return 1.f / (d * (1.9f - albedo + 3.5f * off * off));
}

#undef SKIN_WALK_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_SKIN_WALK_H

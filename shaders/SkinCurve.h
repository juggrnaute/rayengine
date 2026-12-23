// RayEngine - light coming out of skin a little way from where it went in, as real time draws it (decision 0027,
// step 2): Christensen and Burley's curve ("Approximate Reflectance Profiles for Efficient Subsurface Scattering",
// 2015), how much of the light that lands somewhere comes out `r` metres off along the surface, for skin whose light
// spreads `distance` metres. Two exponentials added up, so a distance can be drawn from it exactly. The Reference walks
// under the surface instead (SkinWalk.h); this is its answer for a flat patch.
// And the three distances in the G-buffer: 31 bits, in the place of the Clear Coat a skin never has.
// Shared by the C++ side (its tests) and the shaders.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SKIN_CURVE_H
#define RAY_SKIN_CURVE_H

#include "SkinWalk.h"

#ifdef __cplusplus
namespace ray::shader
{
#define SKIN_CURVE_INLINE inline
using std::exp;
using std::log;
#define SKIN_CURVE_UINT uint32_t
#else
#define SKIN_CURVE_INLINE
#define SKIN_CURVE_UINT uint
#endif

// How far off light is looked for, in distances: all but 0.4% of it.
#define SKIN_CURVE_REACH 16.f

// The share of the light coming out `r` metres off, per square metre (over the whole plane it adds up to 1).
SKIN_CURVE_INLINE float SkinCurve(float r, float distance)
{
    const float d = distance > SKIN_MIN_DISTANCE ? distance : SKIN_MIN_DISTANCE;
    const float from = r > 1e-7f ? r : 1e-7f;
    return (exp(-from / d) + exp(-from / (3.f * d))) / (25.1327412f * d * from);
}

// A distance off drawn from it, from two random numbers (0 up to 1): one exponential a quarter of the time, the one
// three times as long the rest.
SKIN_CURVE_INLINE float SkinCurveDraw(float distance, float which, float u)
{
    const float d = distance > SKIN_MIN_DISTANCE ? distance : SKIN_MIN_DISTANCE;
    return (which < 0.25f ? -d : -3.f * d) * log(1.f - u);
}

// A distance in 10 bits: 0.01 mm to 10 m, each step 1.4% more than the last.
#define SKIN_PACK_STEPS_PER_E 74.f
SKIN_CURVE_INLINE SKIN_CURVE_UINT SkinPackDistance(float metres)
{
    const float d = metres > SKIN_MIN_DISTANCE ? metres : SKIN_MIN_DISTANCE;
    const float step = log(d / SKIN_MIN_DISTANCE) * SKIN_PACK_STEPS_PER_E + 0.5f;
    return SKIN_CURVE_UINT(step < 1023.f ? step : 1023.f);
}

SKIN_CURVE_INLINE float SkinUnpackDistance(SKIN_CURVE_UINT packed)
{
    return SKIN_MIN_DISTANCE * exp(float(packed & 1023u) / SKIN_PACK_STEPS_PER_E);
}

#undef SKIN_CURVE_INLINE
#undef SKIN_CURVE_UINT

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_SKIN_CURVE_H

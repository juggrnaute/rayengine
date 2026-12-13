// RayEngine - the sun (a Directional Light, docs/plans/lights-and-sky.md, L1): its constants,
// shared by the C++ side (and its tests) and the shaders. A disc in the sky, Angular Diameter
// across, in the direction `direction` points to; Intensity is what a surface facing it receives
// (relative units, decision 0005), spread evenly over the disc.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SUN_PARAMETERS_H
#define RAY_SUN_PARAMETERS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
#include <cstring>
namespace ray::shader
{
using namespace donut::math;
#endif

// 48 bytes (in constant buffers: the reference's scene constants, the lighting's and the fog's).
// Two sizes: the cone every light sample and shadow ray comes from (Shadow Angle: how soft the
// shadows are), and the disc drawn where the sun is seen, by the camera and in mirrors, glass and
// glints (Angular Diameter). Apart, they let shadows soften as sunlight scattered by haze does,
// without a bigger sun in the sky (2026-11-03). The same light either way.
struct SunConstants
{
    float3 direction;       // towards the sun, unit length
    float  cosRadius;       // cosine of the shadows' cone's angular radius (Shadow Angle)
    float3 irradiance;      // Colour x Intensity: what a surface facing the sun receives
    float  solidAngle;      // the shadows' cone's, steradians; 0: no sun
    float  drawnCosRadius;  // cosine of the drawn disc's angular radius (Angular Diameter)
    float  drawnSolidAngle; // the drawn disc's, steradians
    float  pad0;
    float  pad1;
};

// The light index the lighting uses for the sun (an "infinite light": its data comes from these
// constants, not the light list). Far past any light list.
#define SUN_LIGHT_INDEX 0x7FFFFFF0u
// How far away the sun's light samples are placed (shadow rays go this far).
#define SUN_DISTANCE 100000.0

#ifdef __cplusplus
// A cone of `diameterDegrees` (at least a tenth of a degree: a point sun has no disc, and a smaller
// one's edge is past single precision): its cosine of the radius and its solid angle.
inline void SunCone(float diameterDegrees, float& cosRadius, float& solidAngle)
{
    const float radius = 0.5f * (diameterDegrees < 0.1f ? 0.1f : diameterDegrees) * 3.14159265f / 180.f;
    cosRadius = std::cos(radius);
    const float halfSine = std::sin(0.5f * radius);
    solidAngle = 4.f * 3.14159265f * halfSine * halfSine;   // (2 pi (1 - cos r), without the cancellation)
}

// The sun from its light's settings: `towardsSun` (any length), colour (linear), Intensity, Angular
// Diameter (the disc drawn) and Shadow Angle (the shadows' cone; below 0: the disc's), in degrees.
inline SunConstants MakeSunConstants(float3 towardsSun, float3 colour, float intensity, float angularDiameterDegrees,
    float shadowAngleDegrees = -1.f)
{
    SunConstants sun;
    std::memset(&sun, 0, sizeof(sun));   // (not `= {}`: Donut's vectors would keep whatever was there)
    const float len = length(towardsSun);
    if (!(len > 0.f) || !(intensity > 0.f))
        return sun;
    sun.direction = towardsSun / len;
    SunCone(shadowAngleDegrees < 0.f ? angularDiameterDegrees : shadowAngleDegrees, sun.cosRadius, sun.solidAngle);
    SunCone(angularDiameterDegrees, sun.drawnCosRadius, sun.drawnSolidAngle);
    sun.irradiance = colour * intensity;
    return sun;
}

inline bool SunEnabled(const SunConstants& sun) { return sun.solidAngle > 0.f; }
// The disc's radiance: its irradiance spread evenly over its solid angle.
inline float3 SunRadiance(const SunConstants& sun) { return SunEnabled(sun) ? sun.irradiance / sun.solidAngle : float3(0.f); }
} // namespace ray::shader
#endif

#endif // RAY_SUN_PARAMETERS_H

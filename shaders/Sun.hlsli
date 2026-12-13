// RayEngine - the sun in the shaders (SunParameters.h): its disc as seen along a direction, and
// directions drawn evenly over it, for the passes that light with it.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SUN_HLSLI
#define RAY_SUN_HLSLI

#include "SunParameters.h"

bool SunEnabled(SunConstants sun)
{
    return sun.solidAngle > 0.0;
}

// The disc's radiance: its irradiance spread evenly over its solid angle.
float3 SunRadiance(SunConstants sun)
{
    return SunEnabled(sun) ? sun.irradiance / sun.solidAngle : 0.0;
}

// The sun's light met along `dir` by a path that has scattered (a bounce's ray: weighed against the
// sun's sampling, so over the same cone, Shadow Angle's).
float3 SunDiscRadiance(SunConstants sun, float3 dir)
{
    return SunEnabled(sun) && dot(dir, sun.direction) >= sun.cosRadius ? SunRadiance(sun) : 0.0;
}

// The sun's disc as it is seen, looking along `dir`: from the camera, and in mirrors, glass and
// glints (Angular Diameter's disc, its light the same, spread over its own size).
float3 SunDrawnRadiance(SunConstants sun, float3 dir)
{
    return SunEnabled(sun) && sun.drawnSolidAngle > 0.0 && dot(dir, sun.direction) >= sun.drawnCosRadius
        ? sun.irradiance / sun.drawnSolidAngle : 0.0;
}

// The drawn disc's angular radius (radians).
float SunDrawnRadius(SunConstants sun)
{
    return acos(clamp(sun.drawnCosRadius, -1.0, 1.0));
}

// The sun seen through frosted glass, towards `dir`: its light spread over a soft round glow, as
// the glass's roughness scatters it (`spread`: the glass's spread, radians, as the frosted blur's),
// its disc's own size added. All the sun's light, just spread out (a Gaussian over the angle to it).
float3 FrostedSunRadiance(SunConstants sun, float3 dir, float spread)
{
    if (!SunEnabled(sun))
        return 0.0;
    const float discRadius = SunDrawnRadius(sun);
    const float s2 = spread * spread + 0.25 * discRadius * discRadius;
    const float angle = acos(clamp(dot(dir, sun.direction), -1.0, 1.0));
    return sun.irradiance * (exp(-0.5 * angle * angle / s2) / (6.28318531 * s2));
}

// A direction towards a point of the sun's disc, evenly over its solid angle (pdf 1 / solidAngle).
float3 SampleSunDirection(SunConstants sun, float2 u)
{
    const float cosTheta = 1.0 - u.x * (1.0 - sun.cosRadius);
    const float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    const float phi = 6.28318531 * u.y;
    const float3 helper = abs(sun.direction.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 t = normalize(cross(helper, sun.direction));
    const float3 b = cross(sun.direction, t);
    return normalize(sun.direction * cosTheta + (t * cos(phi) + b * sin(phi)) * sinTheta);
}

#endif // RAY_SUN_HLSLI

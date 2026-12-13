// RayEngine - where rays meet the cloud layer (lights and sky K4a; sky/Clouds.hlsli): shared by the
// shaders and the C++ side, which tests it (tests/CloudTests.cpp). The layer is a shell at an
// altitude over a planet whose top is y = 0, so looking towards the horizon it curves away instead of
// running to infinity.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_CLOUD_GEOMETRY_H
#define RAY_CLOUD_GEOMETRY_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define CLOUD_INLINE inline
inline float CloudSqrt(float x) { return std::sqrt(x); }
#else
#define CLOUD_INLINE
float CloudSqrt(float x) { return sqrt(x); }
#endif

#define CLOUD_PLANET_RADIUS 6360000.0f   // metres

// How far a ray from `origin` along `dir` (unit length) goes to meet the layer `altitude` metres up;
// -1 if it doesn't (looking down from below it, or away from it from above). Written to keep its
// precision in single floats: the planet is millions of metres across, the layer a few thousand up.
CLOUD_INLINE float CloudLayerDistance(float altitude, float3 origin, float3 dir)
{
    const float r0 = CLOUD_PLANET_RADIUS + origin.y;
    const float b = r0 * dir.y;                                                                        // (start . direction)
    const float c = (origin.y - altitude) * (2.0f * CLOUD_PLANET_RADIUS + origin.y + altitude);      // r0^2 - r^2
    const float disc = b * b - c;
    if (disc < 0.0f)
        return -1.0f;
    const float root = CloudSqrt(disc);
    if (c < 0.0f)   // below the layer: the far side of the shell, always ahead
        return b > 0.0f ? -c / (b + root) : root - b;
    // Above it: only looking down, the near side.
    if (b >= 0.0f)
        return -1.0f;
    return c / (root - b);
}

#undef CLOUD_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_CLOUD_GEOMETRY_H

// RayEngine - a strand of hair in the G-buffer (decision 0029, step 2): which way it runs, its tube's radius, its roughness round
// it and its scales' lean, in 46 bits, in the place of the Clear Coat hair never has (Bridge.hlsli's PackSpecularHair).
// Shared by the C++ side (its tests) and the shaders.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_HAIR_PACK_H
#define RAY_HAIR_PACK_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define HAIR_PACK_INLINE inline
using std::exp; using std::log; using std::sqrt;
#else
#define HAIR_PACK_INLINE
#endif

HAIR_PACK_INLINE uint HairPackShare(float v, float most) { return uint((v < 0.f ? 0.f : (v > 1.f ? 1.f : v)) * most + 0.5f); }

// The way it runs, 12 bits each for two numbers (an octahedron's: about 0.05 degrees).
HAIR_PACK_INLINE uint HairPackWay(float3 way)
{
    const float sum = (way.x < 0.f ? -way.x : way.x) + (way.y < 0.f ? -way.y : way.y) + (way.z < 0.f ? -way.z : way.z);
    float x = way.x / sum, y = way.y / sum;
    if (way.z < 0.f)
    {
        const float fx = (1.f - (y < 0.f ? -y : y)) * (x < 0.f ? -1.f : 1.f);
        y = (1.f - (x < 0.f ? -x : x)) * (y < 0.f ? -1.f : 1.f);
        x = fx;
    }
    return HairPackShare(x * 0.5f + 0.5f, 4095.f) | (HairPackShare(y * 0.5f + 0.5f, 4095.f) << 12);
}

HAIR_PACK_INLINE float3 HairUnpackWay(uint bits)
{
    float x = float(bits & 4095u) / 4095.f * 2.f - 1.f, y = float((bits >> 12) & 4095u) / 4095.f * 2.f - 1.f;
    const float ax = x < 0.f ? -x : x, ay = y < 0.f ? -y : y, z = 1.f - ax - ay;
    if (z < 0.f)
    {
        const float fx = (1.f - ay) * (x < 0.f ? -1.f : 1.f);
        y = (1.f - ax) * (y < 0.f ? -1.f : 1.f);
        x = fx;
    }
    const float l = sqrt(x * x + y * y + z * z);
    return float3(x / l, y / l, z / l);
}

// The tube's radius in 10 bits: a thousandth of a millimetre to 3 cm, each step 1% more than the last.
#define HAIR_PACK_LEAST 1e-6f
#define HAIR_PACK_STEPS_PER_E 99.f
HAIR_PACK_INLINE uint HairPackRadius(float metres)
{
    const float step = log((metres > HAIR_PACK_LEAST ? metres : HAIR_PACK_LEAST) / HAIR_PACK_LEAST) * HAIR_PACK_STEPS_PER_E + 0.5f;
    return uint(step < 1023.f ? step : 1023.f);
}
HAIR_PACK_INLINE float HairUnpackRadius(uint bits) { return HAIR_PACK_LEAST * exp(float(bits & 1023u) / HAIR_PACK_STEPS_PER_E); }

// The lean, 0 to 0.2 radians (11 degrees), and the roughness round it, 6 bits each.
#define HAIR_PACK_MOST_TILT 0.2f

#undef HAIR_PACK_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_HAIR_PACK_H

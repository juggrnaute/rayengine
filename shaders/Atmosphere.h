// RayEngine - the procedural sky's atmosphere (lights and sky K2): Earth's air and haze, after
// Hillaire 2020 ("A Scalable and Production Ready Sky and Atmosphere Rendering Technique"), shared
// by the C++ side (its tests, and the sun's colour through the air) and the sky's passes. Our own
// implementation of the published method; no code taken from any sample.
//
// Distances in kilometres. The planet is a sphere (radius 6360 km) under a 100 km shell of air:
// Rayleigh scattering by the air itself (blue skies, red sunsets), Mie scattering by haze (the
// bright glow around the sun, a paler horizon), and ozone absorbing (the deep blue at dusk). The
// viewer stands on the ground; heights are above it.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_ATMOSPHERE_H
#define RAY_ATMOSPHERE_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define ATMOSPHERE_INLINE inline
#define ATMOSPHERE_OUT(type) type&
#else
#define ATMOSPHERE_INLINE
#define ATMOSPHERE_OUT(type) out type
#endif

struct AtmosphereConstants
{
    float  bottomRadius;          // km: the ground
    float  topRadius;             // km: the top of the air
    float  rayleighScaleHeight;   // km: the air thins by e every this much
    float  mieScaleHeight;        // km: the haze, much closer to the ground
    float3 rayleighScattering;    // per km, at the ground
    float  mieAnisotropy;         // the haze's forward scattering (Henyey-Greenstein g)
    float3 mieScattering;         // per km, at the ground
    float  viewHeight;            // km above the ground: where the sky is seen from
    float3 mieExtinction;         // per km: scattering and a little absorption
    float  pad0;
    float3 ozoneAbsorption;       // per km, at the ozone layer's peak (25 km up, 30 km thick)
    float  pad1;
    float3 groundAlbedo;          // the ground far below the horizon (what the lower sky shows)
    float  pad2;
};

#define ATMOSPHERE_TRANSMITTANCE_WIDTH 256
#define ATMOSPHERE_TRANSMITTANCE_HEIGHT 64
#define ATMOSPHERE_MULTISCATTER_SIZE 32
#define ATMOSPHERE_GROUP_SIZE 8

#ifdef __cplusplus
// Earth's air on a clear day, with `haze` times the usual haze (1: a clear day; more: hazier, a
// whiter sky and a bigger glow round the sun) and the ground's colour.
inline AtmosphereConstants MakeAtmosphere(float haze, float3 groundAlbedo)
{
    AtmosphereConstants a = {};
    a.bottomRadius = 6360.f;
    a.topRadius = 6460.f;
    a.rayleighScaleHeight = 8.f;
    a.mieScaleHeight = 1.2f;
    a.rayleighScattering = float3(5.802e-3f, 13.558e-3f, 33.1e-3f);
    const float h = haze < 0.f ? 0.f : haze;
    a.mieScattering = float3(3.996e-3f) * h;
    a.mieExtinction = float3(4.440e-3f) * h;
    a.mieAnisotropy = 0.8f;
    a.ozoneAbsorption = float3(0.650e-3f, 1.881e-3f, 0.085e-3f);
    a.groundAlbedo = groundAlbedo;
    a.viewHeight = 0.001f;   // (1 m up)
    return a;
}

inline float AtmosphereExp(float x) { return std::exp(x); }
inline float AtmosphereSqrt(float x) { return std::sqrt(x); }
inline float3 AtmosphereExpNegative(float3 v) { return float3(std::exp(-v.x), std::exp(-v.y), std::exp(-v.z)); }
#else
float AtmosphereExp(float x) { return exp(x); }
float AtmosphereSqrt(float x) { return sqrt(x); }
float3 AtmosphereExpNegative(float3 v) { return exp(-v); }
#endif

// What the air takes out of a ray per km at `height` km (scattered or absorbed).
ATMOSPHERE_INLINE float3 AtmosphereExtinction(AtmosphereConstants a, float height)
{
    const float rayleigh = AtmosphereExp(-height / a.rayleighScaleHeight);
    const float mie = AtmosphereExp(-height / a.mieScaleHeight);
    const float ozoneTent = 1.f - (height > 25.f ? height - 25.f : 25.f - height) / 15.f;
    const float ozone = ozoneTent > 0.f ? ozoneTent : 0.f;
    return a.rayleighScattering * rayleigh + a.mieExtinction * mie + a.ozoneAbsorption * ozone;
}

ATMOSPHERE_INLINE float AtmosphereRayleighDensity(AtmosphereConstants a, float height)
{
    return AtmosphereExp(-height / a.rayleighScaleHeight);
}

ATMOSPHERE_INLINE float AtmosphereMieDensity(AtmosphereConstants a, float height)
{
    return AtmosphereExp(-height / a.mieScaleHeight);
}

// From `r` km from the planet's centre, looking up at cosine `mu` from the vertical: how far to
// the top of the air, and to the ground (negative when the ray misses it).
ATMOSPHERE_INLINE float AtmosphereDistanceToTop(AtmosphereConstants a, float r, float mu)
{
    const float discriminant = r * r * (mu * mu - 1.f) + a.topRadius * a.topRadius;
    return -r * mu + AtmosphereSqrt(discriminant > 0.f ? discriminant : 0.f);
}

// (Worked out without taking two numbers of about 6360 km from each other: seen from 1 m up, the
// ground below is a metre or so away, and single precision's rounding of r^2 is about as much, so
// each direction came out a different, wrong distance: streaks round the point straight down,
// 2026-11-04. r^2 - R^2 as (r - R)(r + R), and the root as c / (-b + sqrt(b^2 - c)).)
ATMOSPHERE_INLINE float AtmosphereDistanceToGround(AtmosphereConstants a, float r, float mu)
{
    const float b = r * mu;
    const float c = (r - a.bottomRadius) * (r + a.bottomRadius);
    const float discriminant = b * b - c;
    if (mu >= 0.f || discriminant < 0.f)
        return -1.f;
    const float denominator = -b + AtmosphereSqrt(discriminant);
    return denominator > 0.f ? c / denominator : -1.f;
}

// How much light gets through the air from `r`, `mu` to the top (ignoring the ground: callers
// check it), by integrating the extinction in `steps` steps.
ATMOSPHERE_INLINE float3 AtmosphereTransmittanceToTop(AtmosphereConstants a, float r, float mu, int steps)
{
    const float distance = AtmosphereDistanceToTop(a, r, mu);
    const float dt = distance / float(steps);
    float3 opticalDepth = float3(0.f, 0.f, 0.f);
    for (int i = 0; i < steps; ++i)
    {
        const float t = (float(i) + 0.5f) * dt;
        const float ri = AtmosphereSqrt(t * t + 2.f * r * mu * t + r * r);
        opticalDepth = opticalDepth + AtmosphereExtinction(a, ri - a.bottomRadius) * dt;
    }
    return AtmosphereExpNegative(opticalDepth);
}

// The transmittance table's coordinates (Bruneton 2017's, which spend its resolution near the
// horizon): from (r, mu) to [0, 1] x [0, 1], and back.
ATMOSPHERE_INLINE float2 AtmosphereTransmittanceUv(AtmosphereConstants a, float r, float mu)
{
    const float H = AtmosphereSqrt(a.topRadius * a.topRadius - a.bottomRadius * a.bottomRadius);
    const float rho2 = r * r - a.bottomRadius * a.bottomRadius;
    const float rho = AtmosphereSqrt(rho2 > 0.f ? rho2 : 0.f);
    const float d = AtmosphereDistanceToTop(a, r, mu);
    const float dMin = a.topRadius - r;
    const float dMax = rho + H;
    return float2((d - dMin) / (dMax - dMin), rho / H);
}

ATMOSPHERE_INLINE void AtmosphereFromTransmittanceUv(AtmosphereConstants a, float2 uv, ATMOSPHERE_OUT(float) r, ATMOSPHERE_OUT(float) mu)
{
    const float H = AtmosphereSqrt(a.topRadius * a.topRadius - a.bottomRadius * a.bottomRadius);
    const float rho = H * uv.y;
    r = AtmosphereSqrt(rho * rho + a.bottomRadius * a.bottomRadius);
    const float dMin = a.topRadius - r;
    const float dMax = rho + H;
    const float d = dMin + uv.x * (dMax - dMin);
    mu = d <= 0.f ? 1.f : (H * H - rho * rho - d * d) / (2.f * r * d);
    mu = mu < -1.f ? -1.f : (mu > 1.f ? 1.f : mu);
}

// The sun's light reaching the ground through the air, from straight up (`towardsSunY` = 1) to
// below the horizon (0: the planet is in the way), relative to straight up: what turns a Directional
// Light orange at sunset and dims it, with the procedural sky on. 1 at noon with the sun overhead.
ATMOSPHERE_INLINE float3 AtmosphereSunTint(AtmosphereConstants a, float towardsSunY)
{
    const float r = a.bottomRadius + a.viewHeight;
    if (AtmosphereDistanceToGround(a, r, towardsSunY) >= 0.f)
        return float3(0.f, 0.f, 0.f);
    const float3 overhead = AtmosphereTransmittanceToTop(a, r, 1.f, 64);
    const float3 along = AtmosphereTransmittanceToTop(a, r, towardsSunY, 64);
    return float3(along.x / overhead.x, along.y / overhead.y, along.z / overhead.z);
}

#undef ATMOSPHERE_INLINE
#undef ATMOSPHERE_OUT

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_ATMOSPHERE_H

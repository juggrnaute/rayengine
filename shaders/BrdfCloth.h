// RayEngine - cloth's sheen (the Cloth shading model, decision 0026): the soft light its fibres catch at
// the surface's edges, in place of the sharp reflection every other model has. A microfacet layer whose
// facets stand up like fibres instead of lying flat: the "Charlie" distribution, an inverted Gaussian
// turned into a power of the sine (Estevez and Kulla, "Production Friendly Microfacet Sheen BRDF",
// 2017), with the visibility term of Neubelt and Pettineo ("Crafting a Next-Gen Material Pipeline for
// The Order: 1886", 2013). Shared by the C++ side (its tests) and the shaders (Brdf.hlsli).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_BRDF_CLOTH_H
#define RAY_BRDF_CLOTH_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define BRDF_CLOTH_INLINE inline
using std::exp;
using std::log;
using std::pow;
#else
#define BRDF_CLOTH_INLINE
#endif

// The smoothest sheen: under it, at a glancing look, the formulas send back more light than arrives.
#define BRDF_CLOTH_MIN_ROUGHNESS 0.2f
// What stands in a surface's clear coat to say it is cloth (a coat is 0 to 1): its specular F0 is then
// the sheen's colour, its roughness the sheen's. So cloth travels in the coat's place, and costs every
// other surface nothing.
#define BRDF_CLOTH_COAT -1.0f

BRDF_CLOTH_INLINE bool BrdfIsCloth(float coat)
{
    return coat < 0.0f && coat > -1.5f;   // (under that: hair cards, BrdfHair.h)
}

// The sheen's BRDF for a white sheen: `NoH` the half vector's cosine with the normal, `NoL` and `NoV` the
// light's and the view's (over 0). `roughness`: 0.2 a sharp rim (velvet) to 1 an even haze (wool).
BRDF_CLOTH_INLINE float BrdfClothSheen(float NoH, float NoL, float NoV, float roughness)
{
    const float inverse = 1.0f / max(roughness, BRDF_CLOTH_MIN_ROUGHNESS);
    const float sin2 = max(1.0f - NoH * NoH, 0.0f);
    const float distribution = (2.0f + inverse) * pow(max(sin2, 1e-7f), 0.5f * inverse) * 0.159154943f;   // (1 / 2 pi)
    return distribution / (4.0f * max(NoL + NoV - NoL * NoV, 1e-4f));
}

// How much of the light from all round a white sheen sends back towards `NoV`: what the cloth under it
// is dimmed by, and what the denoisers divide by. A fit of our own to the sum of the above over the
// hemisphere (within 0.01 of it from a cosine of 0.02 up: tests/BrdfClothTests.cpp).
BRDF_CLOTH_INLINE float BrdfClothReflectance(float NoV, float roughness)
{
    const float m = min(max(NoV, 0.0f), 1.0f);
    const float r = log(min(max(roughness, BRDF_CLOTH_MIN_ROUGHNESS), 1.0f));
    const float a = -0.50081f + r * (-0.19710f + r * 0.05761f);
    const float b = -2.15241f + r * (0.54595f + r * -0.32789f);
    const float c = 1.91448f + r * (-0.47123f + r * 0.29769f);
    const float d = -1.24147f + r * (0.59831f + r * -0.44031f);
    return exp(a + m * (b + m * (c + m * d)));
}

#undef BRDF_CLOTH_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_BRDF_CLOTH_H

// RayEngine - perfect mirrors (sharp reflections, step 1; 2026-10-15): below a roughness of
// 0.05 a surface's reflection is an exact mirror image, for every material (metal, paint, a clear
// coat), below 0.03.
// Before, roughness had a floor of 0.05: a very narrow, still random lobe, so a "roughness 0"
// surface speckled. A mirror bounce has nothing random in it: it goes exactly one way (a "delta"
// lobe), which light sampling can never aim at, so the light it shows is found only by that ray.
// From 0.05 up, GGX as before. Shared by the C++ side (its tests) and the shaders (Brdf.hlsli).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_BRDF_MIRROR_H
#define RAY_BRDF_MIRROR_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define BRDF_MIRROR_INLINE inline
#else
#define BRDF_MIRROR_INLINE
#endif

// The smoothest a GGX lobe gets; anything smoother is a mirror.
#define BRDF_MIN_ROUGHNESS 0.05f
// A lacquer's reflectance head-on (IOR 1.5): the clear coat's.
#define BRDF_COAT_F0 0.04f

// The roughness every pass shades with (and the denoisers see): a material's own from 0.05 up,
// 0 (a mirror) below. In the shaders, decided on the value rounded to half precision, as the
// G-buffer stores it: otherwise a roughness of exactly 0.05 would come back from it as 0.04999, a
// mirror for the passes that read the G-buffer and not for the ones that shade the hit directly.
BRDF_MIRROR_INLINE float BrdfRoughness(float roughness)
{
#ifndef __cplusplus
    roughness = f16tof32(f32tof16(roughness));
    return roughness < f16tof32(f32tof16(BRDF_MIN_ROUGHNESS)) ? 0.0f : roughness;
#else
    return roughness < BRDF_MIN_ROUGHNESS ? 0.0f : roughness;
#endif
}

// Whether a lobe of this (already BrdfRoughness'd) roughness is a mirror.
BRDF_MIRROR_INLINE bool BrdfIsMirror(float roughness)
{
    return !(roughness > 0.0f);
}

// Schlick's Fresnel, for a mirror the reflectance at the angle the view makes with the normal
// (what a GGX lobe's comes to as it narrows to nothing).
BRDF_MIRROR_INLINE float3 BrdfMirrorFresnel(float3 f0, float cosTheta)
{
    const float c = cosTheta < 0.0f ? 0.0f : (cosTheta > 1.0f ? 1.0f : cosTheta);
    const float x = 1.0f - c;
    const float x5 = x * x * x * x * x;
    return f0 + (float3(1.0f, 1.0f, 1.0f) - f0) * x5;
}

// How much of the light from the mirror direction the surface sends back: each lobe that is a
// mirror, the base's dimmed by the coat over it (as its GGX lobe is). `coat`: 0 none to 1 full.
BRDF_MIRROR_INLINE float3 BrdfMirrorReflectance(float3 specularF0, float roughness, float coat, float coatRoughness, float cosTheta)
{
    const float coatReflects = coat * BrdfMirrorFresnel(float3(BRDF_COAT_F0, BRDF_COAT_F0, BRDF_COAT_F0), cosTheta).x;
    float3 total = float3(0.0f, 0.0f, 0.0f);
    if (BrdfIsMirror(roughness))
        total = total + BrdfMirrorFresnel(specularF0, cosTheta) * (1.0f - coatReflects);
    if (coat > 0.0f && BrdfIsMirror(coatRoughness))
        total = total + float3(coatReflects, coatReflects, coatReflects);
    return total;
}

// How often sampling picks the mirror direction: the chances of the lobes that are mirrors.
BRDF_MIRROR_INLINE float BrdfMirrorChance(float specularChance, float roughness, float coatChance, float coatRoughness)
{
    float chance = 0.0f;
    if (BrdfIsMirror(roughness))
        chance += specularChance;
    if (coatChance > 0.0f && BrdfIsMirror(coatRoughness))
        chance += coatChance;
    return chance;
}

// ---- The camera's surface: more of its samples to its reflection (2026-10-15) ----------
// A surface picks a lobe for each bounce by how much each reflects: a white paint's 4% reflection
// got 1 sample in 10, so its sharp reflection (all of it found by those bounces, including the sky's
// share: Brdf.hlsli's BrdfSkyLightSplit) stayed noisy, and the denoiser blurred it soft (the
// reference showed it crisp). At the surface the camera sees, the reflection lobes together get at
// least this share instead, the diffuse and transmission the rest: up to half for smooth ones,
// fading to the usual chances at roughness 0.5. (The diffuse there mostly brings bounce light, as
// the direct light pass lights it directly, and that is soft and denoises well.) Any chances give the same
// average, so nothing brightens or darkens: only where the noise is changes.
#define BRDF_PRIMARY_REFLECT_SHARE 0.5f

BRDF_MIRROR_INLINE float BrdfPrimaryReflectFloor(float roughness)
{
    const float t = (0.5f - roughness) / 0.3f;
    return BRDF_PRIMARY_REFLECT_SHARE * (t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
}

// The floor for a surface's lobes: from its smoothest reflection lobe that isn't a mirror. A
// mirror's reflection is the reflection layer's (shaders/lighting/ReflectionLayer.hlsl: what it sees,
// lit by the direct light pass of its own, at the camera's surface), so it gets no more samples than usual
// (2026-10-15: smooth paint's reflection still soft with the spotlight's bounce light on, the
// wall's own bounce light short of samples). The reference does the same (any chances give the
// same average there).
BRDF_MIRROR_INLINE float BrdfPrimaryReflectFloorFor(float roughness, float coat, float coatRoughness)
{
    float smoothest = 1.0f;
    if (!BrdfIsMirror(roughness))
        smoothest = roughness;
    if (coat > 0.0f && !BrdfIsMirror(coatRoughness) && coatRoughness < smoothest)
        smoothest = coatRoughness;
    return BrdfPrimaryReflectFloor(smoothest);
}

// Scales that raise the smooth reflection lobes' chances (`raised`: their sum; a lobe rougher than
// 0.5 isn't one, so a rough paint under a smooth coat gives its share to the coat alone) to at least
// `atLeast`: those scaled up alike, every other lobe (a rough reflection, the transmission, the
// diffuse) down alike. Unchanged when they already have that much, or have no chance at all.
BRDF_MIRROR_INLINE float2 BrdfRaisedReflectScales(float raised, float atLeast)
{
    if (!(raised > 0.0f) || raised >= atLeast || !(raised < 1.0f))
        return float2(1.0f, 1.0f);
    return float2(atLeast / raised, (1.0f - atLeast) / (1.0f - raised));   // (the raised lobes' scale, the rest's)
}

#undef BRDF_MIRROR_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_BRDF_MIRROR_H

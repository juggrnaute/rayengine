// RayEngine - the noisy light as the denoisers take it: split into diffuse and specular, each divided by how strongly
// the surface reflects it ("demodulated": its textures and colours taken out before the light is cleaned, and
// multiplied back afterwards), with the factors it is divided by. The dividing and the multiplying back must use the
// same factors: GetMaterialFactors is the one place they are made.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_DENOISING_HLSLI
#define RAY_LIGHTING_DENOISING_HLSLI

// The largest finite half-precision number: light and hit distances handed to the denoisers stay at or below it (their
// images are 16-bit).
#define DENOISER_HALF_MAX 65504.0

// Linear depth written for pixels with no surface: far beyond anything a denoiser treats as a surface.
static const float c_SkyViewZ = 1.0e7;

static const float c_FactorFloor = 0.01;

// What the specular lobe reflects of light from all around, as two numbers so that a surface's reflectance is
// F0 * x + y: the split sum (Karis, in the SIGGRAPH 2013 course "Physically Based Shading in Theory and Practice";
// course notes), worked out for the engine's own lobe by
// tools/shading/make_reflectance_table.py into a 16 x 16 table (rows by roughness, across by N.V), read here between
// its entries. Within about 4% of the integral itself. (Until 2026-12-08 a fitted curve, Karis's of 2014 for mobile:
// a third of the true value on rough surfaces seen at a low angle, so the light handed to the denoisers was up to
// three times too bright there.)
#define REFLECTANCE_TABLE_SIZE 16
static const float c_ReflectanceTable[REFLECTANCE_TABLE_SIZE * REFLECTANCE_TABLE_SIZE * 2] = {
#include "lighting/ReflectanceTable.generated.inc"
};

float2 ReflectanceTableEntry(uint across, uint row)
{
    const uint at = (row * REFLECTANCE_TABLE_SIZE + across) * 2;
    return float2(c_ReflectanceTable[at], c_ReflectanceTable[at + 1]);
}

float2 ReflectanceSplit(float nDotV, float roughness)
{
    const float last = REFLECTANCE_TABLE_SIZE - 1;
    const float2 at = saturate(float2(nDotV, roughness)) * last;
    const float2 low = min(floor(at), last - 1);
    const float2 f = at - low;
    const uint x = uint(low.x), y = uint(low.y);
    return lerp(lerp(ReflectanceTableEntry(x, y), ReflectanceTableEntry(x + 1, y), f.x),
        lerp(ReflectanceTableEntry(x, y + 1), ReflectanceTableEntry(x + 1, y + 1), f.x), f.y);
}

// What a surface reflects of light from all around, for dividing it out of the light and multiplying it back.
// Diffuse: its albedo (and what it lets through). Specular: ReflectanceSplit, above, with its F0.
// Since 2026-12-08: the numbers differ from the ones captures before that
// date stored as diffuse_factor and specular_factor.
void MaterialFactors(float3 normal, float3 viewDir, float3 albedo, float3 f0, float roughness,
    out float3 diffFactor, out float3 specFactor)
{
    const float2 split = ReflectanceSplit(dot(normal, viewDir), roughness);
    // Neither factor below c_FactorFloor (our own guard). Dividing by a factor near zero makes the light handed to a
    // denoiser enormous in that colour: a leaf's albedo with next to no blue; a surface seen through water, whose F0
    // is scaled by what the water lets through, with the water's reflection added to its specular light. (the author,
    // 2026-12-08: with a floor of 1e-4, an orange band in the lake under RayDenoiser alone.) The picture doesn't
    // depend on the floor: the same factor divides and multiplies back.
    diffFactor = max(albedo, c_FactorFloor);
    specFactor = max(f0 * split.x + split.y, c_FactorFloor);
}

// The two parts of EvaluateBrdfTimesCos, kept apart for the denoiser.
void EvaluateBrdfTimesCosSplit(PathSurface surface, float3 L, out float3 diffuse, out float3 specular)
{
    BrdfEvaluateTimesCosSplit(ToBrdfSurface(surface), L, diffuse, specular);
}

void GetMaterialFactors(PathSurface surface, out float3 diffFactor, out float3 specFactor)
{
    // Light coming through a translucent surface is diffuse light too: demodulated (and
    // remodulated, and DLSS-RR's albedo guide) by what the surface reflects and lets through.
    MaterialFactors(surface.normal, surface.viewDir, surface.material.diffuseAlbedo + surface.material.diffuseTransmission,
        surface.material.specularF0, SurfaceRoughness(surface), diffFactor, specFactor);
    // Cloth and hair cards: their sheen's or highlights' own share, and what's under them dimmed by that.
    if (BrdfIsFibre(surface.material.coat))
    {
        const BrdfSurface fibre = ToBrdfSurface(surface);
        diffFactor = max(diffFactor * BrdfCoatAttenuation(fibre), c_FactorFloor);
        specFactor = max(BrdfFibreReflectance(fibre), c_FactorFloor);
    }
    // A clear coat (S6): what's under it dimmed by what it reflects; its own reflection is
    // specular light too, so it joins the specular factor.
    if (surface.material.coat > 0)
    {
        const float under = BrdfCoatAttenuation(ToBrdfSurface(surface));
        float3 unusedDiffuse, coatFactor;
        MaterialFactors(surface.normal, surface.viewDir, 0.0, c_CoatF0, BrdfRoughness(surface.material.coatRoughness),
            unusedDiffuse, coatFactor);
        diffFactor *= under;
        specFactor = specFactor * under + surface.material.coat * coatFactor;
    }
}

// Splits light reflected towards the camera (already multiplied by BRDF x cosine) into
// diffuse and specular shares, in proportion to the two lobes in direction L.
void SplitReflectedLight(PathSurface surface, float3 L, float3 reflected, out float3 diffuse, out float3 specular)
{
    float3 diffBrdf, specBrdf;
    EvaluateBrdfTimesCosSplit(surface, L, diffBrdf, specBrdf);
    float3 total = diffBrdf + specBrdf;
    float3 diffShare = select(total > 0, diffBrdf / max(total, 1e-12), 1.0);
    diffuse = reflected * diffShare;
    specular = reflected - diffuse;
}

float3 SanitizeRadiance(float3 c)
{
    return (any(isnan(c)) || any(isinf(c))) ? 0 : clamp(c, 0, DENOISER_HALF_MAX);
}

#endif // RAY_LIGHTING_DENOISING_HLSLI

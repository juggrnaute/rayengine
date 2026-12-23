// RayEngine - the surface reflection model, shared by the reference path tracer and the
// real-time renderer, so the two can be compared fairly: Lambert diffuse plus GGX
// specular (metal/rough), sampled by picking one lobe and then a direction from it. Thin
// translucent surfaces (the Translucent shading model: leaves, paper, cloth) add a third lobe,
// diffuse transmission: light arriving from behind comes through, spread as Lambert on the far
// side. It counts as diffuse light (for the denoisers too). Zero for every other surface, which
// then behaves exactly as before it existed. A clear coat (Standard's Clear Coat feature, S6: car
// paint, varnish) adds a fourth: a smooth-ish GGX reflection on top, 4% head-on like any lacquer,
// dimming everything under it by what it reflects. It counts as specular light. Coat 0 leaves the
// rest exactly as without it. Cloth (the Cloth shading model, decision 0026: BrdfCloth.h) has a sheen in
// place of the specular lobe, marked by its coat (BRDF_CLOTH_COAT). Hair cards (the Hair Simple shading model, decision 0029:
// BrdfHair.h) have a strand's two highlights there, marked the same way.
//
// Below a roughness of 0.05 a reflection lobe is a perfect mirror (BrdfMirror.h; sharp reflections,
// 2026-10-15): it reflects only the exact mirror direction, so evaluating it towards any light
// gives nothing and light sampling never finds it; only BrdfSampleFull's mirror direction does.
// (A GGX lobe that narrow has an infinitely sharp peak, which light sampling and the denoisers
// handle badly.) Every pass, and the denoisers' inputs, use BrdfRoughness's value: 0 for a mirror.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_BRDF_HLSLI
#define RAY_BRDF_HLSLI

#include <donut/shaders/brdf.hlsli>
#include "surface/Transparent.hlsli"   // DielectricFresnel
#include "BrdfMirror.h"
#include "BrdfCloth.h"
#include "BrdfHair.h"

static const float c_Pi = 3.14159265;
static const float c_MinRoughness = BRDF_MIN_ROUGHNESS;

float Luminance(float3 c)
{
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// Transparent surfaces keep a floor instead (no mirror lobe for glass yet: a GGX lobe this narrow
// already refracts as a clean image).
float TransparentRoughness(float roughness)
{
    return max(roughness, c_MinRoughness);
}

struct BrdfSurface
{
    float3 normal;          // shading normal, facing the viewer
    float3 geoNormal;       // triangle normal, facing the viewer
    float3 viewDir;         // towards the viewer
    float3 diffuseAlbedo;
    float3 specularF0;
    float  roughness;       // already BrdfRoughness'd (0: a mirror)
    float3 diffuseTransmission;   // Translucent: the light from behind that comes through (0: none)
    float  coat;            // Clear Coat: 0 none to 1 full; BRDF_CLOTH_COAT: cloth (specularF0 its sheen's colour, roughness the sheen's); under -1.5: hair cards (BrdfHair.h)
    float  coatRoughness;   // already BrdfRoughness'd (0: a mirror)
    float  reflectFloor;    // the least chance sampling gives the reflection lobes (BrdfPrimaryReflectFloor at the camera's surface; else 0)
};

static const float c_CoatF0 = BRDF_COAT_F0;   // a lacquer's reflectance head-on (IOR 1.5)

float SchlickFresnel(float f0, float cosTheta)
{
    return f0 + (1 - f0) * pow(1 - saturate(cosTheta), 5);
}

// A surface of fibres, cloth or hair cards: what they have in the reflection's place is spread wide, and the diffuse lobe's
// directions find it.
bool BrdfIsFibre(float coat)
{
    return coat < 0.0;
}

// How much of even light from the front cloth's sheen or a hair card's highlights send back.
float3 BrdfFibreReflectance(BrdfSurface s)
{
    if (BrdfIsHair(s.coat))
    {
        const float2 share = BrdfHairReflectance(dot(BrdfHairAlong(s.normal, s.coat), s.viewDir));
        return s.coatRoughness * share.x + s.specularF0 * share.y;
    }
    return s.specularF0 * BrdfClothReflectance(dot(s.normal, s.viewDir), s.roughness);
}

// How much of the light the coat, or cloth's sheen, leaves for the layers under it (all of it without
// either).
float BrdfCoatAttenuation(BrdfSurface s)
{
    if (BrdfIsCloth(s.coat))
        return 1 - saturate(max(s.specularF0.r, max(s.specularF0.g, s.specularF0.b))) * BrdfClothReflectance(dot(s.normal, s.viewDir), s.roughness);
    if (BrdfIsHair(s.coat))
    {
        const float3 highlights = BrdfFibreReflectance(s);
        return 1 - saturate(max(highlights.r, max(highlights.g, highlights.b)));
    }
    return 1 - s.coat * SchlickFresnel(c_CoatF0, dot(s.normal, s.viewDir));
}

// Reflected radiance factors (BRDF times cosine) for light arriving from L, per lobe. Mirror lobes
// add nothing: no light arrives from exactly their one direction.
// The same with the base's reflection and the coat's kept apart (BrdfSkyLightSplit).
void BrdfEvaluateTimesCosLobes(BrdfSurface s, float3 L, out float3 diffuse, out float3 base, out float3 coat)
{
    diffuse = 0;
    base = 0;
    coat = 0;
    float NdotL = dot(s.normal, L);
    const float under = BrdfCoatAttenuation(s);
    if (NdotL <= 0 || dot(s.geoNormal, L) <= 0)
    {
        // From behind: only what a translucent surface lets through.
        if (NdotL < 0 && dot(s.geoNormal, L) < 0)
            diffuse = s.diffuseTransmission / c_Pi * -NdotL * under;
        return;
    }
    diffuse = s.diffuseAlbedo / c_Pi * NdotL * under;
    if (BrdfIsCloth(s.coat))
    {
        base = s.specularF0 * (BrdfClothSheen(saturate(dot(s.normal, normalize(L + s.viewDir))), NdotL, saturate(dot(s.normal, s.viewDir)), s.roughness) * NdotL);
        return;
    }
    if (BrdfIsHair(s.coat))
    {
        const float3 along = BrdfHairAlong(s.normal, s.coat);
        const float sinIn = dot(along, L), sinOut = dot(along, s.viewDir);
        const float3 roundIn = L - along * sinIn, roundOut = s.viewDir - along * sinOut;
        const float cosRound = clamp(dot(roundIn, roundOut) / sqrt(max(dot(roundIn, roundIn) * dot(roundOut, roundOut), 1e-10)), -1.0, 1.0);
        const float2 both = BrdfHairHighlights(sinIn, sinOut, cosRound, s.roughness);
        // (A strand is round, so its highlights don't fade as the card turns from the light: only at the very edge, so that
        // there's no line where the light goes behind it.)
        base = (s.coatRoughness * both.x + s.specularF0 * both.y) * saturate(4 * NdotL);
        return;
    }
    if (!BrdfIsMirror(s.roughness))
        base = GGX_times_NdotL(s.viewDir, L, s.normal, s.roughness, s.specularF0) * under;
    if (s.coat > 0 && !BrdfIsMirror(s.coatRoughness))
        coat = s.coat * GGX_times_NdotL(s.viewDir, L, s.normal, s.coatRoughness, c_CoatF0);
}

void BrdfEvaluateTimesCosSplit(BrdfSurface s, float3 L, out float3 diffuse, out float3 specular)
{
    float3 base, coat;
    BrdfEvaluateTimesCosLobes(s, L, diffuse, base, coat);
    specular = base + coat;
}

// ---- The sky in sharp reflections (2026-10-15) ----------------------------------------
// Real time finds the sky's light on a surface two ways: the direct light pass aims at bright parts of the sky
// (drawn by brightness, then reused across pixels and frames), the path tracer follows the BRDF's own
// rays. For a narrow glossy lobe aiming is a poor fit: the sky's candidates land around the sun's
// glow, rarely where a sharp reflection looks, and the few that fit, reused, drift about as bright
// blotches (glossy metals from roughness 0.1 to about 0.37 under a sunset). The BRDF's own rays
// suit it: a narrow lobe's ray carries almost the same weight every time. So each reflection lobe's
// sky light is shared between the two by its roughness alone: this much by the path tracer's rays at
// the primary surface, the rest by the direct light pass. Any share adds up to the same total (both count it
// fully over their own part), so nothing is gained or lost; only the noise moves. A mirror's is all
// PT's already (DI can't see a mirror lobe).
float BrdfSkyBySampling(float roughness)
{
    return saturate((0.5 - roughness) / 0.3);   // all of it up to 0.2, none from 0.5
}

// The sky's light reflected from L, split: what the direct light pass counts (the diffuse, and each reflection
// lobe's remaining share) and what the path tracer's rays count.
void BrdfSkyLightSplit(BrdfSurface s, float3 L, out float3 byLights, out float3 bySampling)
{
    float3 diffuse, base, coat;
    BrdfEvaluateTimesCosLobes(s, L, diffuse, base, coat);
    const float kb = BrdfIsFibre(s.coat) ? 0.0 : BrdfSkyBySampling(s.roughness);   // (cloth's sheen, hair's highlights: wide, the lights' whole)
    const float kc = BrdfSkyBySampling(s.coatRoughness);
    bySampling = base * kb + coat * kc;
    byLights = diffuse + base * (1 - kb) + coat * (1 - kc);
}

float3 BrdfEvaluateTimesCos(BrdfSurface s, float3 L)
{
    float3 diffuse, specular;
    BrdfEvaluateTimesCosSplit(s, L, diffuse, specular);
    return diffuse + specular;
}

// How often sampling picks the specular lobe over the diffuse one. (Never for cloth or hair cards: a
// sheen is spread over the whole hemisphere, highlights widely, and the diffuse lobe's directions find them well.)
float BrdfSpecularProbability(BrdfSurface s)
{
    if (BrdfIsFibre(s.coat))
        return 0;
    float spec = Luminance(s.specularF0);
    float diff = Luminance(s.diffuseAlbedo) + Luminance(s.diffuseTransmission);
    return clamp(spec / max(spec + diff, 1e-6), 0.1, 0.9);
}

// How often it picks the transmission lobe: the non-specular share, split between diffuse and
// transmission by how much each lets out (0 for any surface without transmission).
float BrdfTransmissionProbability(BrdfSurface s)
{
    const float trans = Luminance(s.diffuseTransmission);
    if (!(trans > 0))
        return 0;
    // (Cloth's sheen and hair's highlights share the diffuse lobe's directions.)
    const float diff = Luminance(s.diffuseAlbedo) + (BrdfIsFibre(s.coat) ? Luminance(BrdfFibreReflectance(s)) : 0);
    return (1 - BrdfSpecularProbability(s)) * trans / max(trans + diff, 1e-6);
}

// Solid-angle pdf of the GGX lobe sampled through its half vector (density D(H) cos(theta_H)).
// 0 for a mirror: it has no density anywhere, only its one direction.
float BrdfGgxPdf(BrdfSurface s, float3 L)
{
    if (BrdfIsMirror(s.roughness))
        return 0;
    float3 H = normalize(L + s.viewDir);
    float NoH = saturate(dot(s.normal, H));
    float VoH = saturate(dot(s.viewDir, H));
    if (VoH <= 0)
        return 0;
    float a2 = square(square(s.roughness));
    float D = a2 / (c_Pi * square(NoH * NoH * (a2 - 1) + 1));
    return D * NoH / (4 * VoH);
}

// Solid-angle pdf of a GGX lobe of `roughness` sampled through its half vector (density D(H) cos(theta_H)).
float BrdfGgxPdfFor(BrdfSurface s, float3 L, float roughness)
{
    s.roughness = roughness;
    return BrdfGgxPdf(s, L);
}

// How often sampling picks each lobe: the coat (only with one), then the rest as without it.
struct BrdfLobeChances
{
    float coat;
    float specular;
    float transmission;   // the diffuse lobe gets what's left
};

BrdfLobeChances BrdfLobes(BrdfSurface s)
{
    BrdfLobeChances p;
    p.coat = 0;
    if (s.coat > 0)
    {
        const float coat = s.coat * SchlickFresnel(c_CoatF0, dot(s.normal, s.viewDir));
        const float rest = (1 - coat) * (Luminance(s.specularF0) + Luminance(s.diffuseAlbedo) + Luminance(s.diffuseTransmission));
        p.coat = clamp(coat / max(coat + rest, 1e-6), 0.1, 0.9);
    }
    p.specular = (1 - p.coat) * BrdfSpecularProbability(s);
    p.transmission = (1 - p.coat) * BrdfTransmissionProbability(s);
    if (s.reflectFloor > 0)
    {
        // (Spread lobes only: a mirror lobe's reflection is the reflection layer's: BrdfPrimaryReflectFloorFor.)
        const bool coatRaised = p.coat > 0 && !BrdfIsMirror(s.coatRoughness) && BrdfPrimaryReflectFloor(s.coatRoughness) > 0;
        const bool baseRaised = !BrdfIsMirror(s.roughness) && BrdfPrimaryReflectFloor(s.roughness) > 0;
        const float2 scale = BrdfRaisedReflectScales((coatRaised ? p.coat : 0) + (baseRaised ? p.specular : 0), s.reflectFloor);
        p.coat *= coatRaised ? scale.x : scale.y;
        p.specular *= baseRaised ? scale.x : scale.y;
        p.transmission *= scale.y;
    }
    return p;
}

// Pdf of BrdfSampleFull producing dir by a spread lobe (both spread reflection lobes can produce
// any direction above the surface; transmission any below). Mirror lobes have no density: 0 here.
float BrdfPdf(BrdfSurface s, float3 dir)
{
    float cosTheta = dot(s.normal, dir);
    const BrdfLobeChances p = BrdfLobes(s);
    if (cosTheta < 0)
        return p.transmission * -cosTheta / c_Pi;   // through (translucent surfaces only; 0 otherwise)
    if (cosTheta == 0)
        return 0;
    float pdf = (1 - p.coat - p.specular - p.transmission) * cosTheta / c_Pi + p.specular * BrdfGgxPdf(s, dir);
    if (p.coat > 0)
        pdf += p.coat * BrdfGgxPdfFor(s, dir, s.coatRoughness);
    return pdf;
}

// The surface's mirror direction, and how much of the light from it the surface sends back (its
// mirror lobes' reflectance: BrdfMirror.h). False when it has no mirror lobe, the direction would go
// into the surface, or nothing comes back: exactly when BrdfSampleFull's mirror sample fails, so the
// reflection layer (ReflectionLayer.hlsl) exists for exactly the paths that take that bounce.
bool BrdfMirrorDirection(BrdfSurface s, out float3 dir, out float3 reflectance)
{
    dir = reflect(-s.viewDir, s.normal);
    reflectance = 0;
    const BrdfLobeChances p = BrdfLobes(s);
    if (!(BrdfMirrorChance(p.specular, s.roughness, p.coat, s.coatRoughness) > 0))
        return false;
    if (dot(dir, s.normal) <= 0 || dot(dir, s.geoNormal) <= 0)
        return false;
    reflectance = BrdfMirrorReflectance(s.specularF0, s.roughness, s.coat, s.coatRoughness, dot(s.normal, s.viewDir));
    return any(reflectance > 0);
}

// A direction drawn from the surface's lobes, and what it carries.
struct BrdfSampleResult
{
    float3 dir;
    float3 weight;   // BRDF x cosine / chance: what the path's throughput is multiplied by
    float  pdf;      // a spread lobe's solid-angle pdf (BrdfPdf: for weighing against light sampling); 0 for the mirror
    bool   mirror;   // the mirror direction (a mirror lobe): light sampling can't find what it meets
};

// Picks a lobe with u.x, then a direction with u.yz. Always uses all three numbers, so paths
// replayed from stored random seeds stay in step. False if a reflected direction goes below the
// surface (or a transmitted one above it), or carries nothing. A mirror lobe's direction is the
// exact reflection about the normal; its weight is its reflectance over its chance of being picked
// (both mirror lobes together, when the coat and the base are both mirrors: they reflect the same
// way). A spread lobe's weight is the BRDF x cosine over BrdfPdf: the spread lobes only, whose
// density it is.
bool BrdfSampleFull(BrdfSurface s, float3 u, out BrdfSampleResult r)
{
    r.dir = 0;
    r.weight = 0;
    r.pdf = 0;
    r.mirror = false;
    float3 t, b;
    ConstructONB(s.normal, t, b);
    const BrdfLobeChances p = BrdfLobes(s);
    bool transmitted = false;
    if (u.x < p.coat)
    {
        r.mirror = BrdfIsMirror(s.coatRoughness);
        float3 Hlocal = ImportanceSampleGGX(u.yz, s.coatRoughness);
        float3 H = normalize(t * Hlocal.x + b * Hlocal.y + s.normal * Hlocal.z);
        r.dir = reflect(-s.viewDir, H);
    }
    else if (u.x < p.coat + p.specular)
    {
        r.mirror = BrdfIsMirror(s.roughness);
        float3 Hlocal = ImportanceSampleGGX(u.yz, s.roughness);
        float3 H = normalize(t * Hlocal.x + b * Hlocal.y + s.normal * Hlocal.z);
        r.dir = reflect(-s.viewDir, H);
    }
    else if (u.x < p.coat + p.specular + p.transmission)
    {
        // Through the surface, spread around the far side's normal.
        float pdf;
        float3 local = SampleCosHemisphere(u.yz, pdf);
        r.dir = normalize(t * local.x + b * local.y - s.normal * local.z);
        transmitted = true;
    }
    else
    {
        float pdf;
        float3 local = SampleCosHemisphere(u.yz, pdf);
        r.dir = normalize(t * local.x + b * local.y + s.normal * local.z);
    }

    if (r.mirror)
    {
        float3 reflectance;
        if (!BrdfMirrorDirection(s, r.dir, reflectance))
            return false;
        r.weight = reflectance / BrdfMirrorChance(p.specular, s.roughness, p.coat, s.coatRoughness);
        return true;
    }

    if (transmitted ? (dot(r.dir, s.normal) >= 0 || dot(r.dir, s.geoNormal) >= 0)
                    : (dot(r.dir, s.normal) <= 0 || dot(r.dir, s.geoNormal) <= 0))
        return false;
    r.pdf = BrdfPdf(s, r.dir);
    if (!(r.pdf > 0))
        return false;
    r.weight = BrdfEvaluateTimesCos(s, r.dir) / r.pdf;
    return any(r.weight > 0);
}

// ---- Transparent surfaces (the Transparent shading model, S5): glass, water, ice ----------
// Light at a clear surface either reflects or goes through, never diffuses. How much reflects is
// Fresnel's law from the index of refraction (4% head-on for glass, all of it past the critical
// angle from inside: total internal reflection); what goes through bends (Snell's law). Rough
// (frosted) glass is the same on tilted microfacets (GGX, as the reflections; Walter et al. 2007,
// "Microfacet Models for Refraction through Rough Surfaces"). A thin sheet (a window pane made of
// one quad) has two surfaces close together: light comes out the way it went in, and reflects
// from both (2R / (1 + R)).

struct TransparentBsdf
{
    float3 normal;      // shading normal, facing the viewer
    float3 geoNormal;   // triangle normal, facing the viewer
    float3 viewDir;     // towards the viewer
    float  roughness;   // already clamped (TransparentRoughness)
    float  eta;         // the far side's index of refraction over the viewer's side's (glass from air: 1.5; from inside: 1 / 1.5)
    bool   thin;
};

// Draws where the light came from: a microfacet from GGX, then reflection with Fresnel's
// probability, else through. `weight`: what the path's throughput is multiplied by (the colour
// and absorption apart, which the caller applies); with this sampling it is the same for both
// (Walter et al., eq. 41: |v.m| G(v, l) / (|v.n| |m.n|)), close to 1 for smooth glass. Radiance
// also scales by eta squared across a boundary; going in and coming out again cancel, and the
// reference never has a light inside glass, so it is left out. Always uses all three numbers.
// False if the direction ends up on the wrong side of the surface.
bool TransparentSample(TransparentBsdf s, float3 u, out float3 dir, out float weight, out bool transmitted)
{
    dir = 0;
    weight = 0;
    transmitted = false;
    float3 t, b;
    ConstructONB(s.normal, t, b);
    const float3 local = ImportanceSampleGGX(u.yz, s.roughness);
    const float3 m = normalize(t * local.x + b * local.y + s.normal * local.z);
    const float vm = dot(s.viewDir, m);
    const float vn = dot(s.viewDir, s.normal);
    if (vm <= 0 || vn <= 0)
        return false;
    float reflectance = DielectricFresnel(vm, s.eta);
    if (s.thin)
        reflectance = ThinSheetReflectance(reflectance);
    const float3 reflected = reflect(-s.viewDir, m);
    if (u.x < reflectance)
        dir = reflected;
    else
    {
        transmitted = true;
        dir = s.thin
            ? reflected - 2 * dot(reflected, s.normal) * s.normal   // straight on through (mirrored across the sheet)
            : refract(-s.viewDir, m, 1 / s.eta);
    }
    const float ln = dot(dir, s.normal);
    if (transmitted ? (ln >= 0 || dot(dir, s.geoNormal) >= 0) : (ln <= 0 || dot(dir, s.geoNormal) <= 0))
        return false;
    weight = vm * G1_Smith(s.roughness, vn) * G1_Smith(s.roughness, abs(ln)) / (vn * dot(m, s.normal));
    return true;
}

// Where a ray leaving a surface in `dir` starts: just off the side it leaves from (a transmitted ray
// leaves from behind).
float3 BrdfRayNormal(float3 geoNormal, float3 dir)
{
    return dot(dir, geoNormal) >= 0 ? geoNormal : -geoNormal;
}

#endif // RAY_BRDF_HLSLI

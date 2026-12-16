// RayEngine - direct light's candidates picked from the light list.
// Off by default: View > Debug >
// Measurements > Light Picking, `--light-picking power|tree`.
//
// For a surface: a few candidate points of light are drawn several ways, each is weighed by what it
// would give the surface, and one is kept in proportion to its weight. The ways:
//   - lights from the list: straight from the power table (LightPick.h), with no tiles of lights
//     drawn beforehand, or by a walk down the light tree (LightTree.h), which knows where lights are;
//   - the sun, one point of its disc;
//   - the sky, a cell of its brightness table (walked from its coarsest level down), a point in it;
//   - one ray along the surface's own reflection (none from rough surfaces: the caller's choice),
//     which finds the emissive triangle or the sky it meets.
// A point that two ways could have found (a triangle or the sky: by picking it, or by the ray) is
// weighed by the chance of both together, so neither way counts it twice.
//
// Sources (the plan's sourcing rule): keeping one of several candidates in proportion to weight is
// resampled importance sampling (Talbot, Cline, Egbert, "Importance Resampling for Global
// Illumination", 2005); weighing a sample by the combined chance of every way that could have made
// it is Veach and Guibas's combined sample density ("Optimally Combining Sampling Techniques for
// Monte Carlo Rendering", 1995); the table walked from coarse to fine is the usual hierarchical
// warping of an image's mip levels (e.g. Clarberg et al., "Wavelet Importance Sampling", 2005, for
// the idea of descending a hierarchy by its sums); the light tree's sources are in LightTree.h.
// No presampled tiles. The result is handed on in OwnLightsReservoir.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_OWN_LIGHTS_HLSLI
#define RAY_LIGHTING_OWN_LIGHTS_HLSLI

#include "LightTree.h"

StructuredBuffer<LightTreeNode> t_LightTreeNodes : register(t36);   // LightTree.h (one empty node while unused)
StructuredBuffer<uint> t_LightTreeSlots          : register(t37);   // each slot's light, then each light's slot

// The light chosen for each pixel's surface, and for the reflection layer's, on its way from the
// pass that chose it to the pass that shades it (DirectShade.hlsl), when no reuse stands between
// them (LIGHT_PICKING_PLAIN): x, the light's number plus one (0: none); y, the point of the light,
// 16 bits a coordinate; z, its weight's bits (OwnLightsChoice.inverseChance); w, written by
// DirectShade.hlsl for the surface's own choice: 1 where the chosen light's shadow ray was stopped by
// something that moved this frame (RayDenoiser's moving-caster rule reads it), else 0.
RWTexture2D<uint4> u_DirectChoice : register(u43);
RWTexture2D<uint4> u_LayerChoice  : register(u44);

uint OwnLightsMode()
{
    return g_Const.lightPicking & LIGHT_PICKING_MODE_MASK;
}

// A random state of its own for a pixel, a frame and a purpose (nested hashes: neighbouring pixels
// and frames share nothing).
uint OwnLightsHash(uint v)
{
    v = v * 747796405u + 2891336453u;
    const uint word = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (word >> 22u) ^ word;
}

uint OwnLightsSeed(uint2 pixel, uint frame, uint purpose)
{
    return OwnLightsHash(pixel.x + OwnLightsHash(pixel.y + OwnLightsHash(frame + OwnLightsHash(purpose))));
}

// ---- Lights from the list -------------------------------------------------------------------

struct OwnLightsList
{
    uint mode;        // LIGHT_PICKING_POWER or LIGHT_PICKING_TREE
    uint count;       // lights in the list
    uint leafCount;   // the tree's leaves
    bool lightFromBehind;   // the surface lets light through (leaves): lights behind it count
};

// The chance OwnLightsPickFromList picks light `index` for this surface.
float OwnLightsListChance(OwnLightsList list, PathSurface surface, uint index)
{
    const float byPower = LocalLightPickProbability(index);
    if (list.mode != LIGHT_PICKING_TREE)
        return byPower;
    const float byTree = index < list.count
        ? LightTreeWalkProbability(t_LightTreeNodes, list.leafCount, t_LightTreeSlots[list.count + index],
            surface.worldPos, surface.normal, surface.geoNormal, list.lightFromBehind)
        : 0.0;
    return LIGHT_TREE_POWER_SHARE * byPower + (1.0 - LIGHT_TREE_POWER_SHARE) * byTree;
}

// One light of the list and the chance of it; false when nothing could be picked.
bool OwnLightsPickFromList(OwnLightsList list, PathSurface surface, inout uint rng, out uint index, out float chance)
{
    index = 0;
    chance = 0.0;
    const float which = LightTreeRandom(rng);
    if (list.mode == LIGHT_PICKING_TREE && which >= LIGHT_TREE_POWER_SHARE)
    {
        const LightTreePick pick = LightTreeWalk(t_LightTreeNodes, list.leafCount, surface.worldPos, surface.normal,
            surface.geoNormal, list.lightFromBehind, rng);
        if (!(pick.probability > 0.0) || pick.slot >= list.count)
            return false;
        index = t_LightTreeSlots[pick.slot];
        chance = LIGHT_TREE_POWER_SHARE * LocalLightPickProbability(index) + (1.0 - LIGHT_TREE_POWER_SHARE) * pick.probability;
        return true;
    }
    const LightPick pick = PickLocalLight(LightTreeRandom(rng));
    index = pick.index;
    chance = list.mode == LIGHT_PICKING_TREE ? OwnLightsListChance(list, surface, index) : pick.probability;
    return chance > 0.0;
}

// ---- The sky --------------------------------------------------------------------------------

// A point of the sky's map, its cell drawn by brightness: from the table's coarsest level (2 x 2)
// down to its finest, each time one of the four cells under the last in proportion to their values;
// then evenly within the cell. The chance of the cell is PathEvaluateEnvironmentMapSamplingPdf's
// (its value over the sum of all), the same whichever way a direction was found.
bool OwnLightsPickSky(inout uint rng, out float2 uv)
{
    uv = 0;
    uint2 cell = 0;
    for (int level = SKY_PDF_MIPS - 2; level >= 0; --level)
    {
        cell *= 2;
        const float a = t_SkyPdf.Load(int3(cell, level)).x;
        const float b = t_SkyPdf.Load(int3(cell + uint2(1, 0), level)).x;
        const float c = t_SkyPdf.Load(int3(cell + uint2(0, 1), level)).x;
        const float d = t_SkyPdf.Load(int3(cell + uint2(1, 1), level)).x;
        const float total = a + b + c + d;
        const float t = LightTreeRandom(rng) * total;
        if (!(total > 0.0))
            return false;
        if (t < a)
            cell += uint2(0, 0);
        else if (t < a + b)
            cell += uint2(1, 0);
        else if (t < a + b + c)
            cell += uint2(0, 1);
        else
            cell += uint2(1, 1);
    }
    const float2 within = float2(LightTreeRandom(rng), LightTreeRandom(rng));
    uv = (float2(cell) + within) / float(SKY_PDF_SIZE);
    return true;
}

// ---- Choosing ------------------------------------------------------------------------------

struct OwnLightsChoice
{
    bool   valid;
    uint   lightIndex;      // as the light list numbers it (SUN_LIGHT_INDEX, ENVIRONMENT_LIGHT_INDEX)
    float2 uv;              // the point of the light (what PathSampleListedLight takes)
    float  target;          // PathGetLightSampleTargetPdfForSurface of it
    float  inverseChance;   // what its light is multiplied by, beside 1 / its own solid-angle chance
    float  weightSum;
    PathLightSample sample;
};

// One candidate offered: `density` is the chance per steradian, counting every way and every draw,
// of a candidate at this point. Kept in place of the earlier ones with the chance its weight has
// among all so far.
void OwnLightsOffer(inout OwnLightsChoice choice, PathSurface surface, uint lightIndex, float2 uv, PathLightSample sample,
    float density, float u)
{
    if (!(density > 0.0) || !(sample.solidAnglePdf > 0.0))
        return;
    // (The bridge's score is per point of the light's own measure; per steradian here.)
    const float target = PathGetLightSampleTargetPdfForSurface(sample, surface);
    const float weight = target * sample.solidAnglePdf / density;
    if (!(weight > 0.0) || !(weight < 1e30))
        return;
    choice.weightSum += weight;
    if (u * choice.weightSum < weight)
    {
        choice.valid = true;
        choice.lightIndex = lightIndex;
        choice.uv = uv;
        choice.target = target;
        choice.sample = sample;
    }
}

// How many candidates of each kind, and whether a shadow ray checks the choice before it is handed
// on: OwnLightSettings's (LightingParameters.h; the same numbers as the earlier settings, so a comparison
// with its picking is like for like), which a caller may lower for one surface (no ray along a
// rough surface's reflection).
struct OwnCandidates
{
    uint  local;
    uint  sun;
    uint  sky;
    uint  rays;
    float rayMinT;
    uint  check;
};

OwnCandidates OwnCandidatesFromSettings()
{
    OwnCandidates c;
    c.local = g_Const.own.localCandidates;
    c.sun = g_Const.own.sunCandidates;
    c.sky = g_Const.own.skyCandidates;
    c.rays = g_Const.own.rayCandidates;
    c.rayMinT = g_Const.own.rayMinT;
    c.check = g_Const.own.checkChoice;
    return c;
}

// The light chosen for `surface` from fresh candidates: lights from the list, the sun, the sky, the
// ray along the reflection. `purpose`: a number that differs between callers in the same pixel (the
// reflection layer's).
OwnLightsChoice OwnLightsChoose(uint2 pixel, PathSurface surface, OwnCandidates counts, uint purpose)
{
    OwnLightsChoice choice;
    choice.valid = false;
    choice.lightIndex = 0;
    choice.uv = 0;
    choice.target = 0;
    choice.inverseChance = 0;
    choice.weightSum = 0;
    choice.sample = PathEmptyLightSample();

    uint rng = OwnLightsSeed(pixel, g_Const.frameIndex, purpose);

    OwnLightsList list;
    list.mode = OwnLightsMode();
    list.count = g_Const.own.localLightCount;
    list.leafCount = LightTreeLeafCount(list.count);
    list.lightFromBehind = any(surface.material.diffuseTransmission > 0.0);
    const uint firstLight = g_Const.own.firstLocalLight;

    const uint asked = (g_Const.lightPicking >> LIGHT_PICKING_CANDIDATES_SHIFT) & 0xFFu;
    const uint listDraws = list.count == 0 || counts.local == 0 ? 0u : (asked != 0u ? asked : counts.local);
    const uint sunDraws = g_Const.own.sunPresent != 0 ? counts.sun : 0u;
    const bool sky = g_Const.own.skyPresent != 0;
    const uint skyDraws = sky ? counts.sky : 0u;
    const uint rayDraws = counts.rays;

    // Lights from the list. (A triangle could also be met by the ray; a Point or Spot light can't.)
    uint i;
    for (i = 0; i < listDraws; ++i)
    {
        uint index;
        float chance;
        const bool picked = OwnLightsPickFromList(list, surface, rng, index, chance);
        const float2 uv = float2(LightTreeRandom(rng), LightTreeRandom(rng));
        const float u = LightTreeRandom(rng);
        if (!picked)
            continue;
        const PathLightSample sample = SampleListedLight(t_Lights[firstLight + index], surface, uv);
        if (!(sample.solidAnglePdf > 0.0))
            continue;
        float density = float(listDraws) * chance * sample.solidAnglePdf;
        if (rayDraws > 0 && sample.analytic == 0)
            density += float(rayDraws) * PathSurfaceEvaluateBrdfPdf(surface, normalize(sample.position - surface.worldPos));
        OwnLightsOffer(choice, surface, firstLight + index, uv, sample, density, u);
    }

    // The sun: only ever found this way.
    for (i = 0; i < sunDraws; ++i)
    {
        const float2 uv = float2(LightTreeRandom(rng), LightTreeRandom(rng));
        const float u = LightTreeRandom(rng);
        const PathLightSample sample = SampleListedLight(PathLoadLightInfo(SUN_LIGHT_INDEX, false), surface, uv);
        OwnLightsOffer(choice, surface, SUN_LIGHT_INDEX, uv, sample, float(sunDraws) * sample.solidAnglePdf, u);
    }

    // The sky, by brightness. (The ray could also leave the scene this way.)
    for (i = 0; i < skyDraws; ++i)
    {
        float2 uv;
        const bool picked = OwnLightsPickSky(rng, uv);
        const float u = LightTreeRandom(rng);
        if (!picked)
            continue;
        const PathLightSample sample = SampleListedLight(PathLoadLightInfo(ENVIRONMENT_LIGHT_INDEX, false), surface, uv);
        if (!(sample.solidAnglePdf > 0.0))
            continue;
        const float3 L = normalize(sample.position - surface.worldPos);
        float density = float(skyDraws) * PathEvaluateEnvironmentMapSamplingPdf(L) * sample.solidAnglePdf;
        if (rayDraws > 0)
            density += float(rayDraws) * PathSurfaceEvaluateBrdfPdf(surface, L);
        OwnLightsOffer(choice, surface, ENVIRONMENT_LIGHT_INDEX, uv, sample, density, u);
    }

    // A ray along the surface's reflection: the emissive triangle it meets, or the sky. (A mirror's
    // exact direction has no chance per steradian to weigh by: left to bounce light, as before.)
    for (i = 0; i < rayDraws; ++i)
    {
        const float3 r3 = float3(LightTreeRandom(rng), LightTreeRandom(rng), LightTreeRandom(rng));
        const float u = LightTreeRandom(rng);
        BrdfSampleResult reflected;
        if (!BrdfSampleFull(ToBrdfSurface(surface), r3, reflected) || reflected.mirror || !(reflected.pdf > 0.0))
            continue;
        uint hitLight;
        float2 hitUv;
        const bool hitSomething = PathTraceRayForLocalLight(surface.worldPos, reflected.dir, counts.rayMinT, 1e30, hitLight, hitUv);
        if (hitSomething && hitLight != RAY_NO_LIGHT_INDEX && hitLight >= firstLight && hitLight - firstLight < list.count)
        {
            const uint index = hitLight - firstLight;
            const PathLightSample sample = SampleListedLight(t_Lights[hitLight], surface, hitUv);
            if (!(sample.solidAnglePdf > 0.0))
                continue;
            float density = float(rayDraws) * reflected.pdf;
            if (listDraws > 0)
                density += float(listDraws) * OwnLightsListChance(list, surface, index) * sample.solidAnglePdf;
            OwnLightsOffer(choice, surface, hitLight, hitUv, sample, density, u);
        }
        else if (!hitSomething && sky)
        {
            const float2 uv = SkyDirectionToUv(reflected.dir);
            const PathLightSample sample = SampleListedLight(PathLoadLightInfo(ENVIRONMENT_LIGHT_INDEX, false), surface, uv);
            if (!(sample.solidAnglePdf > 0.0))
                continue;
            float density = float(rayDraws) * reflected.pdf;
            if (skyDraws > 0)
                density += float(skyDraws) * PathEvaluateEnvironmentMapSamplingPdf(reflected.dir) * sample.solidAnglePdf;
            OwnLightsOffer(choice, surface, ENVIRONMENT_LIGHT_INDEX, uv, sample, density, u);
        }
    }

    if (!choice.valid || !(choice.target > 0.0))
    {
        choice.valid = false;
        return choice;
    }
    // The light's weight: the weights' sum over the chosen one's own score (Talbot's estimator).
    choice.inverseChance = choice.weightSum / choice.target;
    // Hidden: nothing this frame. (Only whether any light gets through, as the reuse passes ask.)
    if (counts.check != 0 && !PathGetConservativeVisibility(surface, choice.sample))
        choice.valid = false;
    return choice;
}

// The choice handed on in our own image (LIGHT_PICKING_PLAIN). `layer`: the reflection layer's.
// The point of the light is kept to 16 bits a coordinate, so the shading pass makes its sample from
// the rounded point: OwnLightsStoredUv gives what it will read.
uint OwnLightsPackUv(float2 uv)
{
    const uint2 q = uint2(saturate(uv) * 65535.0 + 0.5);
    return q.x | (q.y << 16);
}

float2 OwnLightsUnpackUv(uint packed)
{
    return float2(packed & 0xFFFFu, packed >> 16) / 65535.0;
}

void OwnLightsStore(uint2 pixel, bool layer, OwnLightsChoice choice)
{
    uint4 stored = 0;
    if (choice.valid && choice.inverseChance > 0.0)
        stored = uint4(choice.lightIndex + 1u, OwnLightsPackUv(choice.uv), asuint(choice.inverseChance), 0u);
    if (layer)
        u_LayerChoice[pixel] = stored;
    else
        u_DirectChoice[pixel] = stored;
}

// No light for this pixel (no surface, or none worth lighting).
void OwnLightsStoreNone(uint2 pixel, bool layer)
{
    if (layer)
        u_LayerChoice[pixel] = 0;
    else
        u_DirectChoice[pixel] = 0;
}

// What OwnLightsStore kept: false when no light was chosen.
bool OwnLightsLoad(uint2 pixel, bool layer, out uint lightIndex, out float2 uv, out float inverseChance)
{
    const uint4 stored = layer ? u_LayerChoice[pixel] : u_DirectChoice[pixel];
    lightIndex = stored.x - 1u;
    uv = OwnLightsUnpackUv(stored.y);
    inverseChance = asfloat(stored.z);
    return stored.x != 0u && inverseChance > 0.0 && inverseChance < 1e30;
}

#endif // RAY_LIGHTING_OWN_LIGHTS_HLSLI

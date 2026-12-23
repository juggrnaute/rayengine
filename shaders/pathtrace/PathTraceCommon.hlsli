// RayEngine - the reference path tracer's shared parts (PathTrace.hlsl: compute with inline ray
// queries; PathTraceDxr.hlsl: a ray tracing pipeline, decision 0004's option B, the spike in
// docs/plans/master-shaders.md). Everything but how a ray finds its surface: bindings, random
// numbers, sky, tone mapping, the fog, Russian roulette.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_PATH_TRACE_COMMON_HLSLI
#define RAY_PATH_TRACE_COMMON_HLSLI

#include "ShaderParameters.h"
#include "pathtrace/ReferenceSteps.h"   // (one pixel in step x step a frame when it is slow)
// The reference path tracer is the truth: every hit at full detail (SurfaceInput.cameraRay).
#define RAY_SURFACE_FULL_DETAIL 1
#include "SceneAccess.hlsli"
#include "Brdf.hlsli"
#include "LightingParameters.h"   // TriangleLight, FogParameters.h
#include "LightPick.h"
#include "Sun.hlsli"
#include "LocalLights.h"
#include "SkyParameters.h"
#include "water/WaterLight.h"

VK_PUSH_CONSTANT ConstantBuffer<PathTraceConstants> g_Const : register(b0);
ConstantBuffer<PathTraceSceneConstants> g_Scene : register(b1);   // the fog, the sun, the Point and Spot lights' count
StructuredBuffer<TriangleLight> t_Lights : register(t4);   // every emissive triangle (LightingPass's light list)
StructuredBuffer<float> t_LightCdf : register(t5);         // their running power totals (LightPick.h)
Texture2D<float4> t_SkyEnvironment : register(t6);         // the sky (lights and sky K2): every direction's light (SkyParameters.h)
SamplerState s_Sky : register(s1);                         // (wraps around, clamps at the poles)

RWTexture2D<float4> u_Accumulation : register(u0);  // linear HDR running mean
RWTexture2D<float4> u_Output       : register(u1);  // unused since the post pass (render/PostPass.h) reads the running mean

// ---- Random numbers (PCG hash) -------------------------------------------------
uint PcgHash(uint v)
{
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

struct Rng { uint state; };

Rng InitRng(uint2 pixel, uint frame)
{
    Rng rng;
    rng.state = PcgHash(pixel.x + PcgHash(pixel.y + PcgHash(frame)));
    return rng;
}

float NextFloat(inout Rng rng)
{
    rng.state = PcgHash(rng.state);
    return float(rng.state >> 8) * (1.0 / 16777216.0);
}

#include "pathtrace/ReferenceFog.hlsli"     // (the fog, with a Shader of its own or without: decision 0025)
#include "pathtrace/ReferenceSmoke.hlsli"   // (smoke, P5d: a medium the paths go through)

// ---- Sampling -------------------------------------------------------------------
// The sky's light from direction `dir` (its environment map; black without a Sky). The sun's disc
// isn't in it: the sun is a light of its own.
float3 SkyRadiance(float3 dir)
{
    return t_SkyEnvironment.SampleLevel(s_Sky, SkyDirectionToUv(dir), 0).rgb;
}

// ---- Fog ------------------------------------------------------------------------
// The light reaching a point in the fog straight from the lights and scattered along -`dir` (back
// the way the path came): a few lights drawn mostly by power (PickLightMixed; a triangle, then a point on it), one kept in
// proportion to what it would bring (resampling), then a shadow ray and the fog's transmittance
// along it. Unbiased: the kept light over its target, times the candidates' average weight.
// `g`: the phase function's Henyey-Greenstein g (the fog's anisotropy; a lit particle's Forward
// Scattering, P5d).
float3 DirectLightScattered(float3 position, float3 dir, float g, inout Rng rng)
{
    const uint lightCount = g_Const.lightCount;
    float weightSum = 0.0;
    float3 chosenPoint = 0.0;
    float3 chosenLight = 0.0;
    float chosenTarget = 0.0;
    for (uint i = 0; i < 4; ++i)
    {
        const LightPick pick = PickLightMixed(t_LightCdf, lightCount, NextFloat(rng), LIGHT_PICK_UNIFORM_SHARE);
        const TriangleLight light = t_Lights[pick.index];
        float2 b = float2(NextFloat(rng), NextFloat(rng));
        float3 p;
        float3 f;
        float weight;
        const bool sphere = light.pad0 == LIGHT_TYPE_SPHERE;
        if (sphere)
        {
            // A Point or Spot light (lights and sky L2): to the fog, a point at its centre whose light
            // stops growing inside its Radius (SphereLightFogIrradiance, as the real-time fog).
            p = light.base;
            const float3 toLight = p - position;
            const float3 wi = dot(toLight, toLight) > 1e-12 ? normalize(toLight) : -dir;
            f = SphereLightFogIrradiance(light, position) * FogPhase(dot(wi, dir), g);
            weight = pick.probability > 0.0 ? Luminance(f) / pick.probability : 0.0;
        }
        else
        {
            if (b.x + b.y > 1.0)
                b = 1.0 - b;
            p = light.base + b.x * light.edge1 + b.y * light.edge2;
            const float3 n = cross(light.edge1, light.edge2);
            const float doubleArea = length(n);
            const float3 toLight = p - position;
            const float distance2 = max(dot(toLight, toLight), 1e-8);
            const float3 wi = toLight * rsqrt(distance2);
            const float cosLight = doubleArea > 0.0 ? abs(dot(n, wi)) / doubleArea : 0.0;   // emitters shine from both sides
            // The light travels along -wi and leaves along -dir: their cosine is dot(wi, dir).
            f = light.radiance * FogPhase(dot(wi, dir), g) * cosLight / distance2;
            weight = pick.probability > 0.0 ? Luminance(f) * 0.5 * doubleArea / pick.probability : 0.0;   // over the chance of drawing it
        }
        const float target = Luminance(f);
        if (!(weight > 0.0))
            continue;
        weightSum += weight;
        if (NextFloat(rng) * weightSum < weight)
        {
            chosenPoint = p;
            chosenLight = f;
            chosenTarget = target;
        }
    }
    if (!(chosenTarget > 0.0))
        return 0.0;
    const float3 toLight = chosenPoint - position;
    const float distance = max(length(toLight), 1e-6);   // (right at a Point light's centre: no ray to speak of)
    RayDesc ray;
    ray.Origin = position;
    ray.Direction = length(toLight) > 1e-6 ? toLight / distance : float3(0, 1, 0);
    ray.TMin = 0.0;
    ray.TMax = distance * 0.999;   // stop short of the light's own surface
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
    RAY_QUERY_PROCEED(query, 0.0, RAY_CONE_BOUNCE_SPREAD)   // (Cutout: light through the holes)
    if (query.CommittedStatus() != COMMITTED_NOTHING)
        return 0.0;
    return chosenLight / chosenTarget * (weightSum / 4.0) * ReferenceFogTransmittance(position, ray.Direction, distance, rng)
        * MediumTransmittanceTraced(position, ray.Direction, distance, rng);   // (and the smoke's: P5d)
}

float3 FogDirectLight(float3 position, float3 dir, inout Rng rng)
{
    return DirectLightScattered(position, dir, g_Scene.fog.anisotropy, rng);
}

// ---- Volumetric clouds, traced (lights and sky K4b, decision 0016; sky/CloudVolume.h) ----------
// The clouds a volumetric Clouds shader fills are a medium the reference walks through for real: a
// ray crossing their slab stops in them by chance (delta tracking), scatters by the droplets' phase
// function (CloudPhaseMie), and goes on, hundreds of times inside a thick cloud; the sun's light to
// a point is dimmed by them as a fraction (ratio tracking). Both stride over clear sky by the
// shader's column query (CloudColumnBound), CLOUD_SEGMENT metres at a time, testing densely only
// where cloud can be. The truth the real-time clouds are measured against (docs/research/
// volumetric-clouds.md).
static const uint c_CloudSteps = 4096;   // tentative stops a ray's tracking takes at most (a guard)
static const uint c_CloudStops = 4096;   // scatterings a walk through the clouds takes at most (a thick cloud's light takes thousands)

// How many times one pixel's path may ask the clouds' shader for their density (the tracking's
// tentative stops, the sun's and the walk's together). A walk through a very thick cloud can take
// thousands of scatterings, each asking several times, and a frame can't end before its slowest
// path does (tracing fewer pixels doesn't help): unbounded, one frame of the reference ran past the
// 2 seconds after which Windows resets the graphics card ("Device Removed"); at 12288 the reference
// crawled. Out of budget, the path ends where it is: light lost in thick clouds (the walks from a
// cloud's base up to its sunlit top), so their bellies come out too dark in the reference.
static const uint c_CloudBudget = 4096;
static uint s_CloudBudget = c_CloudBudget;

// A cosine to scatter at, drawn from the droplets' phase function (CloudPhaseMie) exactly: one of its
// two lobes, Draine's by drawing from its Henyey-Greenstein lobe until CloudDraineKeeps one.
float CloudPhaseCosine(inout Rng rng)
{
    const CloudMie m = CloudMieFor(CLOUD_DROPLET);
    if (!CloudPhaseTakesDraine(NextFloat(rng)))
        return CloudHgCosine(m.gHg, NextFloat(rng));
    float cosTheta = 1.0;
    for (uint i = 0; i < 16; ++i)   // (about 6 in 10 kept: 16 misses almost never happen)
    {
        cosTheta = CloudHgCosine(m.gDraine, NextFloat(rng));
        if (CloudDraineKeeps(cosTheta, NextFloat(rng)))
            break;
    }
    return cosTheta;
}

// Where along `dir` from `origin`, within `reach` metres, the path stops in the clouds (a real
// collision), or -1 if it passes through; -2 when the pixel's budget (c_CloudBudget) ran out. `centre`: the camera's x, z (CloudHeightInSlab).
float CloudCollision(float3 origin, float3 dir, float reach, float2 centre, float coneWidth, float coneSpread, inout Rng rng)
{
    const CloudLayer layer = LoadCloudLayer();
    float enter, leave;
    if (!CloudSlabSpan(origin, dir, layer.altitude, layer.altitude + layer.thickness, enter, leave))
        return -1.0;
    leave = min(leave, reach);
    float t = enter;
    uint steps = 0;
    while (t < leave && steps < c_CloudSteps)
    {
        const float end = min(t + CLOUD_SEGMENT, leave);
        const float3 middle = origin + dir * (0.5 * (t + end));
        const float bound = CloudColumnBound(layer, middle.xz, 0.5 * (end - t) * length(dir.xz) + 1.0);
        if (bound > 0.0)
        {
            const float sigma = bound * CLOUD_EXTINCTION;
            float s = t;
            while (steps < c_CloudSteps)
            {
                ++steps;
                s += -log(1.0 - NextFloat(rng)) / sigma;
                if (s >= end)
                    break;
                if (s_CloudBudget == 0)
                    return -2.0;   // (out of budget: the caller ends the path)
                --s_CloudBudget;
                const float density = CloudDensityAt(layer, origin + dir * s, centre, coneWidth + s * coneSpread, false);
                if (NextFloat(rng) * bound < density)
                    return s;
            }
        }
        t = end;
        ++steps;
    }
    return -1.0;
}

// The share of light getting through the clouds from `origin` along `dir` (ratio tracking: each
// tentative stop keeps the share the cloud there doesn't stop), out of their slab; once little is
// left, Russian roulette ends it early (CloudKeptRoulette), right on average.
float CloudTransmittanceTraced(float3 origin, float3 dir, float2 centre, inout Rng rng)
{
    const CloudLayer layer = LoadCloudLayer();
    float enter, leave;
    if (!CloudSlabSpan(origin, dir, layer.altitude, layer.altitude + layer.thickness, enter, leave))
        return 1.0;
    float kept = 1.0;
    float t = enter;
    uint steps = 0;
    while (t < leave && steps < c_CloudSteps && kept > 0.0)
    {
        const float end = min(t + CLOUD_SEGMENT, leave);
        const float3 middle = origin + dir * (0.5 * (t + end));
        const float bound = CloudColumnBound(layer, middle.xz, 0.5 * (end - t) * length(dir.xz) + 1.0);
        if (bound > 0.0)
        {
            const float sigma = bound * CLOUD_EXTINCTION;
            float s = t;
            while (steps < c_CloudSteps && kept > 0.0)
            {
                ++steps;
                s += -log(1.0 - NextFloat(rng)) / sigma;
                if (s >= end)
                    break;
                if (s_CloudBudget == 0)
                    return 0.0;    // (out of budget: no light counted through)
                --s_CloudBudget;
                kept *= 1.0 - min(CloudDensityAt(layer, origin + dir * s, centre, 0.0, true) / bound, 1.0);
                kept = CloudKeptRoulette(kept, NextFloat(rng));   // (deep in a cloud: a few steps, not all)
            }
        }
        t = end;
        ++steps;
    }
    return kept;
}

// A direction `cosTheta` from `dir` (unit length), turned round it by `u` (0 to 1) of a turn.
float3 CloudDirectionAround(float3 dir, float cosTheta, float u)
{
    const float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    const float phi = 6.28318531 * u;
    const float3 helper = abs(dir.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 t = normalize(cross(helper, dir));
    const float3 b = cross(dir, t);
    return normalize(dir * cosTheta + (t * cos(phi) + b * sin(phi)) * sinTheta);
}

// The sun's light scattered towards -`dir` by the cloud at `position`: a direction to its disc, the
// clouds' own dimming on the way out (traced), the droplets' phase function. (Mountains above the
// clouds aren't asked: the slab is the sky above the scene.)
float3 CloudSunAt(float3 position, float3 dir, inout Rng rng)
{
    const float3 wi = SampleSunDirection(g_Scene.sun, float2(NextFloat(rng), NextFloat(rng)));
    const float kept = CloudTransmittanceTraced(position, wi, g_Const.cameraPosition.xz, rng);
    return g_Scene.sun.irradiance * kept * CloudPhaseMie(dot(wi, dir));
}

// The sun's light dimmed by the clouds from `origin` along `dir` (towards the sun): traced through
// a volumetric shader's clouds, else the layer's as the real-time passes take it.
float CloudSunReference(float3 origin, float3 dir, inout Rng rng)
{
    if (!CloudsVolumetric())
        return CloudSunTransmittance(origin, dir);
    if (!(LoadCloudLayer().shadows > 0.0))
        return 1.0;
    return lerp(1.0, CloudTransmittanceTraced(origin, dir, g_Const.cameraPosition.xz, rng), LoadCloudLayer().shadows);
}

// ---- The sun (lights and sky L1) ---------------------------------------------------------------
// Sampled directly wherever the path scatters (a 0.5 degree disc found only by chance would take
// forever to clear up): a direction to a point of its disc, a shadow ray (glass blocks it here:
// paths through glass find the sun by chance instead, and count it then, see TracePath), the fog
// on the way. Returns what arrives (its light over the direction's pdf: the irradiance), or 0.
float3 SunArriving(float3 origin, float3 dir, inout Rng rng)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = SUN_DISTANCE;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
    RAY_QUERY_PROCEED(query, 0.0, RAY_CONE_BOUNCE_SPREAD)   // (through Cutout holes)
    if (query.CommittedStatus() != COMMITTED_NOTHING)
        return 0.0;
    const float3 sun = g_Scene.sun.irradiance * CloudSunReference(origin, dir, rng)   // (the clouds' shadow: K4a, K4b)
        * MediumTransmittanceTraced(origin, dir, 1.0e30, rng);                          // (and the smoke's: P5d)
    return g_Scene.fog.enabled != 0 ? sun * ReferenceFogTransmittance(origin, dir, 1.0e4, rng) : sun;   // (10 km, as the sky)
}

// Multiple importance sampling (the balance heuristic): a light at a surface can be found two
// ways, by aiming at it (light sampling) or by the BRDF's own direction meeting it. Each counts in
// proportion to how likely it was to find that direction, so a mirror-smooth surface leaves the
// light to its BRDF's direction (aiming at a small light from a mirror almost never lines up, and
// when it does the value is huge: fireflies) and a rough one to aiming. `chosen`'s weight.
float MisWeight(float chosenPdf, float otherPdf)
{
    return chosenPdf > 0.0 ? chosenPdf / (chosenPdf + otherPdf) : 0.0;
}

// Where a ray leaving a surface at `position` in `dir` starts: off the side it leaves from; on the
// side the surface faces, from its smooth surface `lift` above the flat triangle (the shadow
// terminator; SurfaceHit.lift). The real-time passes do the same (SurfaceRayOrigin).
float3 LeaveSurface(float3 position, float3 normal, float lift, float3 dir)
{
    return dot(dir, normal) >= 0 ? position + normal * (lift + 1e-3) : position - normal * 1e-3;
}

// The sun's light reflected by a surface towards the path (BRDF x cosine x irradiance), weighed
// against the BRDF's directions that meet the disc (TracePath counts those).
float3 SunAtSurface(float3 position, float lift, BrdfSurface surface, inout Rng rng)
{
    const float3 dir = SampleSunDirection(g_Scene.sun, float2(NextFloat(rng), NextFloat(rng)));
    const float3 f = BrdfEvaluateTimesCos(surface, dir);
    if (all(f <= 0.0))
        return 0.0;
    const float weight = MisWeight(1.0 / g_Scene.sun.solidAngle, BrdfPdf(surface, dir));
    return f * weight * SunArriving(LeaveSurface(position, surface.geoNormal, lift, dir), dir, rng);
}

// The sun's light scattered by the fog at `position` along -`dir` (back the way the path came).
float3 SunInFog(float3 position, float3 dir, inout Rng rng)
{
    const float3 wi = SampleSunDirection(g_Scene.sun, float2(NextFloat(rng), NextFloat(rng)));
    // The light travels along -wi and leaves along -dir: their cosine is dot(wi, dir).
    return SunArriving(position, wi, rng) * FogSunPhase(g_Scene.fog, dot(wi, dir));   // (with Sun Glow)
}

// ---- Point and Spot lights (lights and sky L2) -------------------------------------------------
// They aren't geometry, but the reference meets them anyway: TracePath tests the BRDF's rays
// against their spheres (LocalLightsMet). And at every surface it samples one directly: picked
// evenly from the last localLightCount of the light list, a point of its visible cap, a shadow ray
// (glass blocks it, as for the sun: paths through glass meet the sphere instead), the fog on the
// way, weighed against the BRDF's rays meeting it (MisWeight).
bool LocalLightChosen(float3 position, inout Rng rng, out SphereLightSample s, out float3 dir, out float distance, out float neePdf)
{
    s = (SphereLightSample)0;
    dir = 0.0;
    distance = neePdf = 0.0;
    const uint count = g_Scene.localLightCount;
    const float pick = NextFloat(rng);
    const float2 u = float2(NextFloat(rng), NextFloat(rng));
    if (count == 0 || count > g_Const.lightCount)
        return false;
    const uint index = g_Const.lightCount - count + min(uint(pick * count), count - 1);
    s = SampleSphereLight(t_Lights[index], position, u);
    if (!(s.solidAnglePdf > 0.0))
        return false;
    const float3 toLight = s.position - position;
    distance = length(toLight);
    dir = toLight / distance;
    neePdf = s.solidAnglePdf / float(count);
    return true;
}

float3 LocalLightArriving(float3 origin, SphereLightSample s, float3 dir, float distance, inout Rng rng)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = max(dot(s.position - origin, dir), 0.0) * 0.999;   // (from the lifted start: stop short of the light)
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
    RAY_QUERY_PROCEED(query, 0.0, RAY_CONE_BOUNCE_SPREAD)   // (through Cutout holes)
    if (query.CommittedStatus() != COMMITTED_NOTHING)
        return 0.0;
    float3 arriving = s.radiance * MediumTransmittanceTraced(origin, dir, ray.TMax, rng);   // (the smoke's shadow: P5d)
    if (g_Scene.fog.enabled != 0)
        arriving *= ReferenceFogTransmittance(origin, dir, distance, rng);
    return arriving;
}

float3 LocalLightsAtSurface(float3 position, float lift, BrdfSurface surface, inout Rng rng)
{
    SphereLightSample s;
    float3 dir;
    float distance, neePdf;
    if (!LocalLightChosen(position, rng, s, dir, distance, neePdf))
        return 0.0;
    const float3 f = BrdfEvaluateTimesCos(surface, dir);
    if (all(f <= 0.0))
        return 0.0;
    return f * LocalLightArriving(LeaveSurface(position, surface.geoNormal, lift, dir), s, dir, distance, rng)
        * MisWeight(neePdf, BrdfPdf(surface, dir)) / neePdf;
}

// The light of every Point and Spot light a ray meets before `maxT` (they don't block each other,
// as they don't block shadow rays), each weighed against the light sampling at `vertex` (the
// surface the ray left, whose position light sampling used) when `fromSurface`, by the BRDF's
// chance of the direction, `bsdfPdf`; fully otherwise. `absorption`: inside solid glass, the fade
// per metre on the way.
float3 LocalLightsMet(float3 origin, float3 dir, float maxT, float3 vertex, bool fromSurface, float bsdfPdf, float3 absorption)
{
    const uint count = g_Scene.localLightCount;
    if (count == 0 || count > g_Const.lightCount)
        return 0.0;
    float3 total = 0.0;
    for (uint i = g_Const.lightCount - count; i < g_Const.lightCount; ++i)
    {
        float t;
        const TriangleLight light = t_Lights[i];
        if (!IntersectSphereLight(light, origin, dir, maxT, t))
            continue;
        const float neePdf = SphereLightSolidAnglePdf(light, vertex) / float(count);
        const float weight = fromSurface ? MisWeight(bsdfPdf, neePdf) : 1.0;
        total += SphereLightRadianceTowards(light, vertex) * weight * exp(-absorption * t);
    }
    return total;
}

// A direction drawn from the phase function (Henyey-Greenstein, `g`) about `dir` (the path's weight
// is unchanged).
float3 SamplePhaseOf(float3 dir, float g, inout Rng rng)
{
    const float cosTheta = FogSamplePhaseCosine(g, NextFloat(rng));
    const float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    const float phi = 6.28318531 * NextFloat(rng);
    const float3 helper = abs(dir.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 t = normalize(cross(helper, dir));
    const float3 b = cross(dir, t);
    return normalize(dir * cosTheta + (t * cos(phi) + b * sin(phi)) * sinTheta);
}

// The fog's.
float3 SamplePhase(float3 dir, inout Rng rng)
{
    return SamplePhaseOf(dir, g_Scene.fog.anisotropy, rng);
}

// ---- Water (R2, water/WaterLight.h) -------------------------------------------------------------
// A new direction for a path scattered in water: evenly every way in WATER_EVEN_SHARE of draws, else
// mostly onwards (its forward part): drawn as WaterPhase, so the phase over the chance is 1.
float3 SampleWaterDirection(float3 dir, inout Rng rng)
{
    const float pick = NextFloat(rng);
    const float cosTheta = pick < WATER_EVEN_SHARE ? 1.0 - 2.0 * NextFloat(rng) : WaterSampleForwardCosine(NextFloat(rng));
    const float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    const float phi = 6.28318531 * NextFloat(rng);
    const float3 helper = abs(dir.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 t = normalize(cross(helper, dir));
    const float3 b = cross(dir, t);
    return normalize(dir * cosTheta + (t * cos(phi) + b * sin(phi)) * sinTheta);
}

// The sun's light scattered by water at `position` along -`dir`: a direction to its disc, then
// straight through the water's surface and anything clear on the way (TraceTransmittance: the
// surface's Fresnel, the water above), as the real-time camera ray takes it. The sun isn't bent
// at the surface here (nor in real time): the light a wavy surface focuses (caustics) is R6.
float3 SunInWater(float3 position, float3 dir, inout Rng rng)
{
    const float3 wi = SampleSunDirection(g_Scene.sun, float2(NextFloat(rng), NextFloat(rng)));
    // (No fog on the way, as real time: height fog's density below the water's surface isn't the
    // water's, and over the water the fog's own light is its business.)
    const float3 sun = g_Scene.sun.irradiance * CloudSunReference(position, wi, rng) * TraceTransmittance(position, wi, SUN_DISTANCE);
    return sun * WaterPhase(dot(wi, dir));
}

// ---- Path tracing ---------------------------------------------------------------
// After a few bounces, paths carrying little are ended at random (and the rest weighted up).
bool RussianRoulette(uint bounce, inout float3 throughput, inout Rng rng)
{
    if (bounce < 3)
        return true;
    const float p = saturate(max(throughput.x, max(throughput.y, throughput.z)));
    if (NextFloat(rng) > p)
        return false;
    throughput /= max(p, 1e-3);
    return true;
}

// What a ray found: the surface (worked out by its material's shader), or nothing (`hit` false).
struct TracedSurface
{
    bool hit;
    float t;
    SurfaceHit surface;
};

#endif // RAY_PATH_TRACE_COMMON_HLSLI

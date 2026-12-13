// RayEngine - the path tracer behind bounce light (indirect light).
//
// PathTraceBounce walks a path from the primary surface and reports every bounce and every light it finds
// to a path context (lighting/BounceLight.hlsli's OwnPathContext, which adds them up). Bounce directions
// come from one stream of random numbers and everything else (lights picked, paths stopped) from another.
//
// Light model, matching the the direct light pass bridge:
//   - emissive triangles, two-sided; the sun and Point and Spot lights by light sampling only,
//     except in mirrors (below); the sky (K2) by rays that escape only
//   - Lambert diffuse plus GGX specular, each sampled from its own lobe; below roughness 0.05 the
//     specular lobe is a perfect mirror (BrdfMirror.h), which light sampling can't aim at: what a
//     mirror bounce meets is counted fully (weight 1). What the primary surface's mirror sees is the
//     reflection layer's (ReflectionLayer.hlsl: that surface lit by the direct light pass of its own, and what
//     the mirror shows directly); these paths then treat that surface as a primary surface and count
//     only the light beyond. A chain of mirrors also shows the sun's disc and the Point and Spot
//     lights' spheres (as the reference does: lights seen in a mirror); after anything rough those
//     would be caustics, left out as the reference leaves them out.
//   - light at each path vertex comes from next event estimation (one light, picked by power)
//     and from BRDF rays that hit emitters, combined with the balance heuristic
//   - light reaching the primary surface directly is the direct light pass's job and is skipped here (except by
//     its mirror lobe, above)
//
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_PATH_TRACER_HLSLI
#define RAY_LIGHTING_PATH_TRACER_HLSLI

#include "lighting/Bridge.hlsli"

// ---- The path tracer's types ------------------------------------------------------------------
//   PathBounce         a bounce's sampled direction: its BRDF times the cosine, its density, a mirror's or not
//   PathRandomContext  a path's two streams of random numbers: the bounces' directions and everything
//                      else (lights picked, paths stopped)
struct PathBounce
{
    float3 outDirection;
    float  outPdf;
    float3 brdfTimesNoL;
    bool   mirror;
};
void BounceClear(out PathBounce b)
{
    b.outDirection = 0;
    b.outPdf = 0;
    b.brdfTimesNoL = 0;
    b.mirror = false;
}
bool BounceIsMirror(PathBounce b) { return b.mirror; }
void BounceSetMirror(inout PathBounce b) { b.mirror = true; }

struct PathRandomContext
{
    RandomState initialRandomSamplerState;
    RandomState replayRandomSamplerState;
};
PathRandomContext PathRandomStart(uint2 pixel, uint frame)
{
    PathRandomContext r;
    r.initialRandomSamplerState = RandomStart(pixel, frame, 101u);
    r.replayRandomSamplerState = RandomStart(pixel, frame, 102u);
    return r;
}

// ---- Ray payload --------------------------------------------------------------------------
struct PathRayPayload
{
    float  hitT;            // 0: miss
    uint   instanceID;
    uint   geometryIndex;
    uint   primitiveIndex;
    float2 barycentrics;
    bool   frontFace;
    float3 transmittance;   // what glass and fog on the way let through (1: none; S5b, fog in reflections)
    float3 glass;           // ... glass alone
};

bool PathIsValidHit(PathRayPayload payload) { return payload.hitT > 0; }
float PathRayPayloadGetCommittedHitT(PathRayPayload payload) { return payload.hitT; }
bool PathRayPayloadIsFrontFace(PathRayPayload payload) { return payload.frontFace; }

// ---- User data ------------------------------------------------------------------------------
// What a caller tells the path tracer about the path it asks for.
#define PATH_TYPE_NEW 0u   // a new path (the only kind)
struct PathBounceState
{
    uint pathType;
    // The most bounces this pixel's new path may take (the Water's Underwater Bounces, for a surface
    // seen through water: PTInitialSampling.hlsl); 0: the frame's.
    uint bounceLimit;
};

PathBounceState EmptyPathBounceState()
{
    PathBounceState ud;
    ud.pathType = 0;
    ud.bounceLimit = 0;
    return ud;
}

// ---- Multiple importance sampling ---------------------------------------------------------------
// Next event estimation picks the sun (when there is one) half the time, or all the time with no
// other lights; otherwise one light from the list by power (LocalLightPickProbability, lights and
// sky L3), and a uniform point on it, so a triangle's solid-angle pdf is lightSolidAnglePdf x
// (1 - sun's chance) x its chance of being picked. BRDF rays use
// PathSurfaceEvaluateBrdfPdf. Both strategies use the balance heuristic, so their weights for the
// same path add up to one. The sun, Point and Spot lights are found by NEE alone, weight 1: BRDF rays
// find them only through perfect mirrors (light sampling can't aim along those), after anything
// rough not at all (the spheres aren't geometry).
float SunNeeChance()
{
    if (!SunEnabled(g_Const.sun))
        return 0.0;
    return g_Const.own.localLightCount > 0 ? 0.5 : 1.0;
}

float NeeSolidAnglePdf(uint lightIndex, float lightSolidAnglePdf)
{
    return lightSolidAnglePdf * (1.0 - SunNeeChance()) * LocalLightPickProbability(lightIndex);
}

float PathGetMISWeightForNEE(uint lightIndex, const PathLightSample lightSample, float3 lightDirection,
    float lightSolidAnglePdf, float scatterPdf)
{
    if (lightIndex == RAY_NO_LIGHT_INDEX || lightIndex == SUN_LIGHT_INDEX || PathIsAnalyticLightSample(lightSample))
        return 1.0;   // (the sun, Point and Spot lights: no ray finds them, so light sampling alone counts them)
    float neePdf = NeeSolidAnglePdf(lightIndex, lightSolidAnglePdf);
    return neePdf > 0 ? neePdf / (neePdf + scatterPdf) : 0;
}

// Light index of the emissive triangle a ray hit, or RAY_NO_LIGHT_INDEX.
uint LightIndexFromHit(PathRayPayload payload)
{
    GpuInstance instance = t_Instances[payload.instanceID];
    uint firstLight = t_GeometryInstanceToLight[instance.firstGeometryInstance + payload.geometryIndex];
    return firstLight == RAY_NO_LIGHT_INDEX ? RAY_NO_LIGHT_INDEX : firstLight + payload.primitiveIndex;
}

// Emission found by a BRDF ray. For triangles in the light buffer, use the light buffer's value
// so both strategies see the same emitter (a textured emitter is one colour per triangle there).
float3 EmissionAtHit(PathRayPayload payload, PathSurface hitSurface)
{
    uint lightIndex = LightIndexFromHit(payload);
    // (Both dimmed by what's on the way: SurfaceFromHit dimmed the surface's own already.)
    return lightIndex != RAY_NO_LIGHT_INDEX ? t_Lights[lightIndex].radiance * payload.transmittance : hitSurface.emissive;
}

// Weight for emission found by a BRDF ray, the counterpart of PathGetMISWeightForNEE.
template<typename Bounce>
float EmissiveHitMisWeight(PathRayPayload payload, PathSurface fromSurface, Bounce brs)
{
    if (BounceIsMirror(brs))
        return 1.0;     // a mirror's direction: light sampling can never pick it
    uint lightIndex = LightIndexFromHit(payload);
    if (lightIndex == RAY_NO_LIGHT_INDEX)
        return 1.0;     // an emitter NEE cannot pick (e.g. not in the light buffer): BRDF rays are the only way

    // The solid-angle pdf of NEE having picked this same point.
    float b1 = payload.barycentrics.x, b2 = payload.barycentrics.y;
    float r = 1.0 - b1;
    float2 uv = float2(r * r, r > 0 ? b2 / r : 0);
    PathLightSample ls = PathSampleListedLight(PathLoadLightInfo(lightIndex, false), fromSurface, uv);
    float neePdf = NeeSolidAnglePdf(lightIndex, ls.solidAnglePdf);
    return brs.outPdf / (neePdf + brs.outPdf);
}

// ---- Path tracing helpers ---------------------------------------------------------------------
// A mirror direction's "pdf": it has none (a delta); large, so anything that reads it treats the bounce as sharp.
static const float c_MirrorPdf = 1.0e6;

// The pixel whose new paths are being traced, set before its paths are traced, and which of its
// paths this is: for the evenly spread first bounce (PtEvenNumbers).
static uint2 s_PtPixel = 0;
static uint s_PtPathIndex = 0;

// The first bounce's three numbers with bounce reuse off (LIGHTING_PT_EVEN_FIRST; 2026-11-06:
// the swimming in dim, bounce-lit areas). Independent random numbers clump: some patches of pixels
// send most of their rays the same way one frame and another way the next, which the denoiser shows
// as slowly moving blotches. These are three numbers in [0, 1), spread evenly over neighbouring
// pixels and frames: each 8 x 8 tile of
// pixels takes 64 consecutive points of a scrambled Sobol sequence, in an order that keeps every
// 2 x 2 and 4 x 4 group of pixels evenly spread too (the pixels' Morton order; Ahmed and Wonka
// 2020). The direction's two numbers are one Sobol pair; the lobe's number comes from its own
// shuffle of the same points, so it doesn't move in step with the direction. Scrambling as Burley
// 2020 (hash-based Owen scrambling), its seeds per tile so tiles don't repeat.
uint PtLaineKarras(uint x, uint seed)
{
    x += seed;
    x ^= x * 0x6c50b47cu;
    x ^= x * 0xb82f1e52u;
    x ^= x * 0xc7afe638u;
    x ^= x * 0x8d22f6e6u;
    return x;
}
uint PtOwen(uint x, uint seed) { return reversebits(PtLaineKarras(reversebits(x), seed)); }
uint PtSobol1(uint i)
{
    uint r = 0u, v = 1u << 31;
    for (uint b = 0u; b < 32u; ++b, v ^= v >> 1)
        if ((i >> b) & 1u)
            r ^= v;
    return r;
}
uint PtHash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float PtUnit(uint x) { return float(x >> 8) * (1.0 / 16777216.0); }
float3 PtEvenNumbers(uint2 pixel, uint frame)
{
    const uint2 t = pixel & 7u;
    uint morton = 0u;
    for (uint b = 0u; b < 3u; ++b)
        morton |= (((t.x >> b) & 1u) << (2u * b)) | (((t.y >> b) & 1u) << (2u * b + 1u));
    const uint index = morton + 64u * frame;
    const uint seed = PtHash((pixel.x >> 3) * 0x9e3779b9u ^ PtHash(pixel.y >> 3));
    const uint di = PtOwen(index, PtHash(seed ^ 0x1u));   // (the direction's shuffle)
    const uint li = PtOwen(index, PtHash(seed ^ 0x2u));   // (the lobe's)
    return float3(PtUnit(PtOwen(reversebits(li), PtHash(seed ^ 0x3u))),
        PtUnit(PtOwen(reversebits(di), PtHash(seed ^ 0x4u))),
        PtUnit(PtOwen(PtSobol1(di), PtHash(seed ^ 0x5u))));
}

template<typename Bounce, typename Rng>
void SampleBrdfRay(PathSurface surface, inout Rng replayRng, bool even, out Bounce brs)
{
    BounceClear(brs);
    BrdfSampleResult r;
    // Always consumes the same random numbers, so a replayed path stays in step.
    bool ok = SampleBrdfFull(surface, replayRng, r);
    if (even)
    {
        // (The same three numbers are drawn above, so a path's later numbers stay in step; these
        // take their place.)
        ok = BrdfSampleFull(ToBrdfSurface(surface), PtEvenNumbers(s_PtPixel, g_Const.frameIndex * 8u + s_PtPathIndex), r);
        r.weight *= surface.arrivalTint;
    }
    if (!ok)
        return;
    brs.outDirection = r.dir;
    if (r.mirror)
    {
        BounceSetMirror(brs);
        brs.outPdf = c_MirrorPdf;
    }
    else
        brs.outPdf = r.pdf;
    brs.brdfTimesNoL = r.weight * brs.outPdf;   // (the context divides by outPdf again)
}


// The next surface along a bounce, going straight through glass (S5b: light through a
// window reaches the room by bounces too, as by shadow rays). The glass the ray met is reported in
// any order, some of it maybe beyond the surface: its crossings are kept with their distances and
// those in front of the surface counted (GlassKept, 2026-10-28: water's surface crossed by bounce
// light was most of the water's cost); with more than two, or with View > Debug > Measurements >
// Bounce Rays Trace Glass Twice, a second ray up to the surface works it out, as before.
//
// `fromMicromaps` (performance P4, 2026-10-19): a path's bounce settles the unsure edges of Cutout
// leaves from their opacity micromaps, each counting as solid or empty by the texture at its
// middle, without asking the material (two-state mode): exact to a few texels, which soft bounce
// light can't show, and the material's Opacity no longer runs for bounces. Surfaces without
// micromaps (Cutout shaders without `cutout from`) are still asked. View > Test > Bounce Rays Ask
// Cutout Materials turns it off, to compare.
// `mask`: the TLAS entries it can meet (RAY_MASK_NOT_WATER: through the water; SceneTypes.h).
PathRayPayload TraceBounceRay(RayDesc ray, bool fromMicromaps = false, uint mask = 0xFFu)
{
    PathRayPayload payload = (PathRayPayload)0;
    payload.transmittance = 1.0;

    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    const bool twoState = fromMicromaps && (g_Const.testFlags & LIGHTING_TEST_EXACT_CUTOUT_BOUNCES) == 0;
    query.TraceRayInline(t_SceneBVH, twoState ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE, mask, ray);
    GlassFilter glass = NoGlassStoppingAtLights();   // (glowing glass: found as the light it is)
    GlassKept kept = NoGlassKept();
    s_SurfaceCutoutSolid = (g_Const.testFlags & LIGHTING_TEST_SOLID_CUTOUT_BOUNCES) != 0;   // (a measurement only)
    RAY_QUERY_PROCEED_THROUGH_GLASS_KEEPING(query, 0.0, RAY_CONE_BOUNCE_SPREAD, glass, kept)
    s_SurfaceCutoutSolid = false;
    const bool traceTwice = kept.count > GLASS_KEPT || (g_Const.testFlags & LIGHTING_TEST_GLASS_TRACED_TWICE) != 0;

    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        payload.hitT = query.CommittedRayT();
        payload.instanceID = query.CommittedInstanceID();
        payload.geometryIndex = query.CommittedGeometryIndex();
        payload.primitiveIndex = query.CommittedPrimitiveIndex();
        payload.barycentrics = query.CommittedTriangleBarycentrics();
        payload.frontFace = query.CommittedTriangleFrontFace();
        if (MetGlass(glass))   // (up to just before the surface: glass right in front of it counts)
        {
            const float upTo = payload.hitT - min(1e-3, 0.5 * payload.hitT);
            payload.transmittance = traceTwice ? TraceTransmittance(ray.Origin, ray.Direction, upTo, twoState) : KeptGlassTransmittance(kept, upTo);
        }
    }
    else if (MetGlass(glass))   // (out to the sky through a window)
        payload.transmittance = traceTwice ? TraceTransmittance(ray.Origin, ray.Direction, ray.TMax, twoState) : KeptGlassTransmittance(kept, ray.TMax);
    // The fog on the way (fog in reflections, 2026-10-15): what a bounce brings back is dimmed by
    // the fog it crossed (to the sky: over 10 km, as the fog takes it).
    payload.glass = payload.transmittance;
    // (The distance in its own variable on purpose: written inline, as `hitT > 0 ? hitT : 1e4` in
    // the call, DXC 1.8 and 1.9 crash compiling the the path tracer shaders at Shader Model 6.6 and up,
    // "cast<X>() argument of incompatible type!", in its constant buffer lowering.)
    const float fogDistance = payload.hitT > 0 ? payload.hitT : 1.0e4;
    payload.transmittance *= FogTransmittance(g_Const.fog, ray.Origin, ray.Direction, fogDistance);
    return payload;
}

#ifdef RAY_PT_PIPELINE
// The bounce traced through a ray tracing pipeline (lighting/PathPipeline.hlsli): the payload as
// TraceBounceRay's, and the surface hit as SurfaceFromHit's, worked out by its material's hit shader.
PathRayPayload TraceBounceByPipeline(RayDesc ray, out PathSurface hitSurface);
#endif

PathSurface SurfaceFromHit(PathRayPayload payload, RayDesc ray)
{
    // A path vertex after a bounce: its footprint widens at the bounce spread (ray cones; the
    // textures it hits only show blurred in the light it brings).
    // (Not the camera's: shaders may skip fine detail, SurfaceInput.cameraRay.)
    s_SurfaceCameraRay = false;
    s_SurfacePlain = (g_Const.testFlags & LIGHTING_TEST_PLAIN_BOUNCES) != 0;   // (a test: what shading costs)
    SurfaceHit hit = GetSurfaceHit(payload.instanceID, payload.geometryIndex, payload.primitiveIndex,
        payload.barycentrics, ray.Direction, payload.hitT * RAY_CONE_BOUNCE_SPREAD);
    s_SurfaceCameraRay = true;
    s_SurfacePlain = false;

    PathSurface s = PathEmptySurface();
    s.worldPos = hit.position;
    s.viewDepth = payload.hitT;     // only needs to be positive (valid) for path vertices
    s.normal = hit.shadingNormal;
    s.geoNormal = hit.smoothNormal;   // (the surface light treats as real: SceneAccess.hlsli)
    s.lift = hit.lift;
    s.viewDir = -ray.Direction;
    s.emissive = hit.material.emissiveColor;
    s.material.diffuseAlbedo = hit.material.diffuseAlbedo;
    // (A measurement: leaves letting no light through for bounce light, LIGHTING_TEST_LEAVES_STOP_BOUNCES.)
    s.material.diffuseTransmission = (g_Const.testFlags & LIGHTING_TEST_LEAVES_STOP_BOUNCES) != 0 ? 0.0 : hit.diffuseTransmission;
    s.material.specularF0 = hit.material.specularF0;
    s.material.roughness = BrdfRoughness(hit.material.roughness);
    s.material.coat = hit.coat;
    s.material.coatRoughness = BrdfRoughness(hit.coatRoughness);
    s.arrivalTint = payload.transmittance;   // through glass on the way (S5b)
    s.emissive *= payload.transmittance;
    return s;
}

// Next event estimation at a path vertex: one light (the sun, or one from the list by power), one
// point, one shadow ray.
// (`Context`: lighting/BounceLight.hlsli's OwnPathContext.)
template<typename Context, typename Rng>
void SampleLightsAtVertex(inout Context ctx, PathSurface surface, inout Rng rng)
{
    uint count = g_Const.own.localLightCount;
    const float sunChance = SunNeeChance();
    if (count == 0 && sunChance == 0)
        return;

    const float pick = RandomNext(rng);
    uint lightIndex;
    float selectionPdf;
    if (pick < sunChance)
    {
        lightIndex = SUN_LIGHT_INDEX;
        selectionPdf = sunChance;
    }
    else
    {
        const LightPick local = PickLocalLight(min((pick - sunChance) / (1.0 - sunChance), 0.99999994));
        lightIndex = local.index;
        selectionPdf = (1.0 - sunChance) * local.probability;
        if (!(selectionPdf > 0))
            return;
    }
    float2 uv = float2(RandomNext(rng), RandomNext(rng));

    PathLightSample ls = PathSampleListedLight(PathLoadLightInfo(lightIndex, false), surface, uv);
    if (ls.solidAnglePdf <= 0)
        return;

    float3 L = normalize(ls.position - surface.worldPos);
    float3 reflected = PathGetReflectedBsdfRadianceForSurface(ls.position, ls.radiance, surface);
    if (all(reflected <= 0))
        return;
    reflected *= SurfaceTransmittance(surface, ls.position);   // (through glass: tinted)
    if (all(reflected <= 0))
        return;

    float scatterPdf = PathSurfaceEvaluateBrdfPdf(surface, L);
    float misWeight = PathGetMISWeightForNEE(lightIndex, ls, L, ls.solidAnglePdf, scatterPdf);

    // The contribution divides by both pdfs; neePdf is the discrete light
    // choice only (the solid-angle part is accounted for through the light sample).
    float3 contribution = reflected * misWeight / (selectionPdf * ls.solidAnglePdf);
    ctx.RecordNeeLightSample(lightIndex, contribution, selectionPdf, scatterPdf, ls, rng);
}

// ---- The path tracer ------------------------------------------------------------------------------
// One new path from the primary surface. `ctx` records what it finds (lighting/BounceLight.hlsli's OwnPathContext,
// which adds it all up).
template<typename Context, typename Rand = PathRandomContext, typename Bounce = PathBounce>
void PathTraceBounce(inout Context ctx, inout Rand rand, inout PathBounceState ud)
{
    // The context starts at bounce depth 2: the primary surface is vertex 1, the first hit is vertex 2.
    // Nothing but mirror bounces since the primary surface (the lights' spheres and the sun's disc
    // show in those; after anything rough they'd be caustics).
    bool mirrorChain = true;
    // The primary surface's bounce took its mirror: the reflection layer (ReflectionLayer.hlsl) has
    // the surface it met, and counts what that bounce meets directly and the direct light there (its
    // own the direct light pass), so here that surface's light is left out as the primary surface's is.
    bool layerPath = false;
    // (Depth counts vertices from the primary surface, 1, and the last vertex samples no light: a
    // limit of N bounces ends at depth N + 2, as LightingPass.cpp's maxBounceDepth.)
    const uint lastDepth = ud.bounceLimit != 0 ? min(ctx.GetMaxPathBounce(), ud.bounceLimit + 2) : ctx.GetMaxPathBounce();
    while (ctx.GetBounceDepth() <= lastDepth)
    {
        ctx.BeginPathState();
        PathSurface surface = ctx.GetIntersectionSurface();

        // Paths that can't carry much further stop early, at random, the more likely the less they
        // still carry (Russian roulette; performance P3, 2026-10-18: new paths were half the
        // bounce light). One that goes on carries more to make up for those that stopped, so the
        // light is the same on average, a little noisier. Only when a path is first made, never on
        // the first bounce: its chance is counted where the path is weighed
        // and doesn't roll it when reusing a path (ShouldRunRussianRoulette is false then).
        if (ctx.ShouldRunRussianRoulette() && (g_Const.testFlags & LIGHTING_TEST_NO_PATH_STOPPING) == 0)
        {
            const float3 carried = ctx.GetPathThroughput();
            const float keep = clamp(max(carried.r, max(carried.g, carried.b)), PT_ROULETTE_MIN_KEEP, 1.0);
            if (keep < 1.0)
            {
                if (RandomNext(rand.initialRandomSamplerState) >= keep)
                    break;
                ctx.MultiplyPathThroughput(1.0 / keep);
                ctx.RecordRussianRouletteProbability(keep);
            }
        }

        const bool even = (g_Const.testFlags & LIGHTING_PT_EVEN_FIRST) != 0u && ctx.GetBounceDepth() == 2
            && ud.pathType == PATH_TYPE_NEW;
        Bounce bounce;
        SampleBrdfRay(surface, rand.replayRandomSamplerState, even, bounce);
        ctx.SetBrdfRaySample(bounce);
        if (even)
            ++s_PtPathIndex;
        if (!ctx.ValidContinuationRayBrdfOverPdf())
            break;
        ctx.MultiplyPathThroughput(ctx.GetContinuationRayBrdfOverPdf());
        const bool mirror = BounceIsMirror(ctx.GetBrdfRaySample());
        mirrorChain = mirrorChain && mirror;
        const bool layerBounce = ctx.GetBounceDepth() == 2 && mirror;   // (the layer's, all of it)
        layerPath = layerPath || layerBounce;
        // A surface whose direct light the direct light pass counts: the primary surface, or the reflection
        // layer's. Light met by its bounce is DI's, unless by its mirror (DI can't aim at that).
        const bool diSurface = layerPath ? ctx.GetBounceDepth() == 3 : ctx.GetBounceDepth() == 2;
        const bool countLight = !layerBounce && (!diSurface || mirror);
        const bool shareSky = diSurface && !mirror;
        if (layerBounce && (g_Const.testFlags & LIGHTING_TEST_NO_MIRROR_PATHS) != 0)
            ctx.MultiplyPathThroughput(0.0);   // (a test: Options.h, --test-no-mirror-paths)

        RayDesc ray;
        ray.Origin = SurfaceRayOrigin(surface, ctx.GetBrdfRaySample().outDirection);
        ray.Direction = ctx.GetBrdfRaySample().outDirection;
        ray.TMin = 0.0;
        ray.TMax = 1.0e30;
        ctx.SetContinuationRay(ray);

        if (!ctx.AnalyzePathReconnectibilityBeforeTrace())
            break;

#ifdef RAY_PT_PIPELINE
        PathSurface hitSurface;
        PathRayPayload payload = TraceBounceByPipeline(ray, hitSurface);
#else
        PathRayPayload payload = TraceBounceRay(ray, true);
#endif
        ctx.SetTraceResult(payload);

        if (!PathIsValidHit(payload))
        {
            // The sky (K2), found by the BRDF's own direction (the only way the path tracer finds it, so
            // weight 1); in a mirror, the sun's disc and the lights' spheres too.
            // At the primary surface, by a spread lobe: the sky's share of its sharp reflections that
            // is left to these rays (BrdfSkyLightSplit), as a part of what the bounce carries.
            if (shareSky)
            {
                float3 byLights, bySampling;
                SkyLightSplit(surface, ray.Direction, byLights, bySampling);
                const float3 total = byLights + bySampling;
                const float3 share = float3(total.x > 0 ? bySampling.x / total.x : 0,
                                            total.y > 0 ? bySampling.y / total.y : 0,
                                            total.z > 0 ? bySampling.z / total.z : 0);
                const float3 sky = SkyEnvironmentRadiance(ray.Direction) * payload.transmittance * share;
                if (any(sky > 0))
                    ctx.RecordEmissiveLightSample(sky, surface, rand.initialRandomSamplerState);
            }
            if (countLight)
            {
                float3 sky = SkyEnvironmentRadiance(ray.Direction) * payload.transmittance;
                if (mirrorChain)
                {
                    const float3 disc = SunDrawnRadiance(g_Const.sun, ray.Direction);   // (a mirror chain: the disc as seen)
                    if (any(disc > 0))
                        sky += disc * CloudSunTransmittance(ray.Origin, ray.Direction) * payload.transmittance;   // (behind the clouds)
                    sky += LocalLightsInMirror(ray.Origin, ray.Direction, 1.0e30, true) * payload.glass;
                }
                // (Recorded as the light a bounce found, at the primary surface: the random
                // replay only re-finds the sky there that way. One record per bounce, so a replay
                // adds up the same light the first walk chose from. Since the reflection layer, a
                // primary surface's mirror bounce records nothing; kept for safety.)
                if (any(sky > 0))
                {
                    if (ctx.GetBounceDepth() == 2)
                        ctx.RecordEmissiveLightSample(sky, surface, rand.initialRandomSamplerState);
                    else
                        ctx.RecordEnvironmentMapLightSample(sky, surface, rand.initialRandomSamplerState);
                }
            }
            ctx.RecordPathRadianceMiss(rand.initialRandomSamplerState);
            break;
        }

#ifndef RAY_PT_PIPELINE
        PathSurface hitSurface = SurfaceFromHit(payload, ray);
#endif
        ctx.RecordPathIntersection(hitSurface);
        if (ctx.IsPathTerminated())
            break;

        // Emission seen by a BRDF ray (and, in a mirror, the lights' spheres in front of the surface).
        if (countLight && ctx.ShouldSampleEmissiveSurfaces())
        {
            float3 emitted = 0;
            if (any(hitSurface.emissive > 0))
                emitted = EmissionAtHit(payload, hitSurface)   // (through glass and fog: tinted, dimmed)
                    * EmissiveHitMisWeight(payload, surface, ctx.GetBrdfRaySample());
            if (mirrorChain)
                emitted += LocalLightsInMirror(ray.Origin, ray.Direction, payload.hitT, true) * payload.glass;
            if (any(emitted > 0))
                ctx.RecordEmissiveLightSample(emitted, surface, rand.initialRandomSamplerState);
        }

        // A light found from the last vertex would make the path too long, so it is discarded.
        // (Not at the reflection layer's surface: its own the direct light pass lights it.)
        if (!layerBounce && ctx.ShouldSampleNee() && ctx.GetBounceDepth() < lastDepth)
            SampleLightsAtVertex(ctx, ctx.GetIntersectionSurface(), rand.initialRandomSamplerState);

        ctx.IncreaseBounceDepth();
    }
}

#endif // RAY_LIGHTING_PATH_TRACER_HLSLI

// RayEngine - bounce light.
//
// Each pixel's new paths are traced by our path tracer (lighting/PathTracer.hlsli's PathTraceBounce),
// which reports what it finds to a context: the light a bounce ray meets (a glowing surface, the
// sky), and the light sampled at each vertex. With no reuse there is nothing to hand
// on, so they are all added up: less noise than keeping one of them by chance, and no ray
// more (the path tracer traces every shadow ray itself, whichever context listens). What the path
// brought back is then written for the denoiser here, in the same pass: no reservoir, and no shading
// pass after it, which also saves the ray that pass traced again along the first bounce to learn how
// far it went.
//
// Adding up a path's contributions is plain Monte Carlo path tracing (Kajiya,
// "The Rendering Equation", 1986; with next event estimation and multiple importance sampling as the
// path tracer already does them, Veach 1997).
// The random numbers, the bounce's sample and the path's seeds: lighting/Random.hlsli, PathTracer.hlsli's
// PathBounce and PathRandomContext; the counts: OwnLightSettings.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_BOUNCE_LIGHT_HLSLI
#define RAY_LIGHTING_BOUNCE_LIGHT_HLSLI

#include "lighting/Denoising.hlsli"

// What a path from the primary surface finds, added up. The calls are those the path tracer makes
// of its context. Path depths count vertices: the primary surface
// is 1, the first bounce's hit 2 (where the path starts: the primary surface's light is direct
// light's).
struct OwnPathContext
{
    uint   bounceDepth;
    uint   maxPathBounce;
    float3 throughput;          // what the path carries back to the camera, per unit of light at its end
    PathSurface surface;        // the vertex the path is at
    PathBounce brdfRay;
    float3 brdfOverPdf;
    bool   terminated;

    float3 light;               // all the light the path brought back, reflected towards the camera
    float3 firstHitLight;       // of it, what the first bounce's own ray met (the sky's share of a sharp reflection)
    float3 firstDirection;      // the first bounce's direction (to split the light into diffuse and specular)
    bool   firstMirror;         // the first bounce was a mirror's (all of its light is specular)
    float  firstHitDistance;    // how far the first bounce went (for the denoiser)

    // ---- Asked by the path tracer ----
    uint GetBounceDepth() { return bounceDepth; }
    uint GetMaxPathBounce() { return maxPathBounce; }
    void BeginPathState() { }
    PathSurface GetIntersectionSurface() { return surface; }
    // (Never on the first bounce, as the path tracer expects.)
    bool ShouldRunRussianRoulette() { return bounceDepth != 2; }
    float3 GetPathThroughput() { return throughput; }
    void MultiplyPathThroughput(float3 factor) { throughput *= factor; }
    // (The 1 / chance is already in the throughput.)
    void RecordRussianRouletteProbability(float chance) { }

    void SetBrdfRaySample(PathBounce sample)
    {
        brdfRay = sample;
        brdfOverPdf = sample.brdfTimesNoL / sample.outPdf;
        if (bounceDepth == 2)
        {
            firstDirection = sample.outDirection;
            firstMirror = BounceIsMirror(sample);
        }
    }
    PathBounce GetBrdfRaySample() { return brdfRay; }
    float3 GetContinuationRayBrdfOverPdf() { return brdfOverPdf; }
    bool ValidContinuationRayBrdfOverPdf()
    {
        const float l = Luminance(brdfOverPdf);
        return l > 0.0 && !isinf(l) && !isnan(l);
    }

    // (Reuse's questions: without reuse a path always goes on, and none was borrowed.)
    void SetContinuationRay(RayDesc ray) { }
    bool AnalyzePathReconnectibilityBeforeTrace() { return true; }
    uint GetSelectedPathLength() { return 0; }

    void SetTraceResult(PathRayPayload payload)
    {
        if (bounceDepth == 2)
            firstHitDistance = PathIsValidHit(payload) ? payload.hitT : DENOISER_HALF_MAX;
    }
    void RecordPathIntersection(PathSurface hit) { surface = hit; }
    void RecordPathRadianceMiss(inout RandomState rng) { terminated = true; }
    bool IsPathTerminated() { return terminated; }
    void IncreaseBounceDepth() { ++bounceDepth; }

    bool ShouldSampleEmissiveSurfaces() { return true; }
    bool ShouldSampleNee() { return true; }

    // Light arriving at the vertex the path is at (`radiance`, already weighed by the path tracer
    // against the other way of finding it), carried back along the path. `pathLength`: the vertex
    // count with the light's (2: met by the first bounce's own ray).
    void AddLight(float3 radiance, uint pathLength)
    {
        const float3 carried = radiance * throughput;
        const float l = Luminance(carried);
        if (!(l > 0.0) || isinf(l) || isnan(l))
            return;
        light += carried;
        if (pathLength == 2)
            firstHitLight += carried;
    }
    bool RecordEmissiveLightSample(float3 radiance, PathSurface from, inout RandomState rng)
    {
        AddLight(radiance, bounceDepth);
        return true;
    }
    bool RecordEnvironmentMapLightSample(float3 radiance, PathSurface from, inout RandomState rng)
    {
        AddLight(radiance, bounceDepth);
        return true;
    }
    bool RecordNeeLightSample(uint lightIndex, float3 radiance, float choicePdf, float scatterPdf,
        PathLightSample lightSample, inout RandomState rng)
    {
        if (bounceDepth + 1 > maxPathBounce)
            return false;   // (too long: the path tracer never asks, as it stops sampling at its last vertex)
        AddLight(radiance, bounceDepth + 1);
        return true;
    }
};

OwnPathContext OwnPathStart(PathSurface primary, uint maxPathBounce)
{
    OwnPathContext ctx;
    ctx.bounceDepth = 2;
    ctx.maxPathBounce = maxPathBounce;
    ctx.throughput = 1.0;
    ctx.surface = primary;
    BounceClear(ctx.brdfRay);
    ctx.brdfOverPdf = 0.0;
    ctx.terminated = false;
    ctx.light = 0.0;
    ctx.firstHitLight = 0.0;
    ctx.firstDirection = 0.0;
    ctx.firstMirror = false;
    ctx.firstHitDistance = DENOISER_HALF_MAX;
    return ctx;
}

// Bounce light added to the direct light already in the denoiser's images (`diffuse` and `specular`
// reflected towards the camera, not yet divided by the surface's reflectance). The denoiser takes one
// hit distance per pixel and lobe. Specular: the distance along the reflected path, which is what a denoiser
// uses to move reflections correctly with the camera. Diffuse: a blend leaning towards the path, since
// A denoiser mostly uses it to judge how far light travelled (contact shadows stay sharp, distant bounces
// blur).
void AddBounceLight(uint2 pixel, PathSurface surface, float3 diffuse, float3 specular, float hitDistance)
{
    float3 diffFactor, specFactor;
    GetMaterialFactors(surface, diffFactor, specFactor);
    diffuse = SanitizeRadiance(diffuse / diffFactor);
    specular = SanitizeRadiance(specular / specFactor);

    float4 diffPrev = u_DiffuseLighting[pixel];
    float4 specPrev = u_SpecularLighting[pixel];
    float directShare = min(Luminance(diffPrev.rgb) / (Luminance(diffPrev.rgb) + Luminance(diffuse) + 1e-6), 0.5);
    hitDistance = isfinite(hitDistance) ? min(hitDistance, DENOISER_HALF_MAX) : DENOISER_HALF_MAX;   // (a broken path mustn't reach the denoisers)
    float diffHit = diffPrev.w > 0 ? lerp(hitDistance, diffPrev.w, directShare) : hitDistance;
    float specHit = hitDistance;
    u_DiffuseLighting[pixel] = float4(SanitizeRadiance(diffPrev.rgb + diffuse), diffHit);
    u_SpecularLighting[pixel] = float4(SanitizeRadiance(specPrev.rgb + specular), specHit);
}

// This pixel's new paths, traced and their light written for the denoiser, nothing kept between
// frames or shared between pixels. The evenly spread first bounce and the Water's Underwater Bounces
// are as PTInitialSampling.hlsl's; the random numbers are our own.
void BounceLightPlain(uint2 pixel)
{
    PathSurface surface = PathGetGBufferSurface(pixel, false);
    if (!PathIsSurfaceValid(surface))
        return;

    PathRandomContext rand = PathRandomStart(pixel, g_Const.frameIndex);
    PathBounceState ud = EmptyPathBounceState();
    ud.pathType = PATH_TYPE_NEW;
    // Seen through water (the G-buffer pass marks it): the Water's Underwater Bounces (water R7).
    if (g_Const.underwaterBounces != 0 && u_GlassReflection[pixel].w > 1.5)
        ud.bounceLimit = g_Const.underwaterBounces;
    s_PtPixel = pixel;   // (for the evenly spread first bounce: PtEvenNumbers)
    s_PtPathIndex = 0;

#ifdef RAY_PT_PIPELINE
    // One path through the ray tracing pipeline: a loop of paths around the bounce loop, with ray
    // reordering inside it (lighting/Reorder.hlsli), crashes the driver's shader compiler on RTX 40 cards
    // (drivers of 2026-10-06 and 2026-12-01: docs/plans/performance.md, "Shader Execution Reordering"). More
    // paths for each pixel need the two loops made one first.
    const uint paths = 1u;
#else
    const uint paths = max(g_Const.own.pathCount, 1u);
#endif
    float3 diffuse = 0, specular = 0;
    float hitDistance = DENOISER_HALF_MAX;
    bool found = false;
    for (uint i = 0; i < paths; ++i)
    {
        // (The primary surface is read from the G-buffer again after the path, not kept: held across every trace it
        // was about 33 of the pass's 125 live registers, which kept the GPU's occupancy near a quarter (Nsight, Bistro
        // at Native, 2026-12-18). A second read of a few textures is cheaper than the threads it cost.)
        OwnPathContext ctx = OwnPathStart(PathGetGBufferSurface(pixel, false), g_Const.own.pathMaxDepth);
        PathTraceBounce<OwnPathContext, PathRandomContext, PathBounce>(ctx, rand, ud);
        const PathSurface primary = PathGetGBufferSurface(pixel, false);
        const float3 reflected = SanitizeRadiance(ctx.light);
        if (all(reflected <= 0))
            continue;
        float3 d = 0, s = reflected;
        if (!ctx.firstMirror)
        {
            // (What the first bounce's ray met itself is the sky's share of a sharp reflection:
            // specular light, as PTShade.hlsl treats a path that ends there.)
            const float3 firstHit = SanitizeRadiance(ctx.firstHitLight);
            SplitReflectedLight(primary, ctx.firstDirection, max(reflected - firstHit, 0.0), d, s);
            s += firstHit;
        }
        diffuse += d;
        specular += s;
        if (!found)
            hitDistance = ctx.firstHitDistance;   // (the first path's: one is kept)
        found = true;
    }
    if (!found)
        return;
    AddBounceLight(pixel, PathGetGBufferSurface(pixel, false), diffuse / float(paths), specular / float(paths), hitDistance);
}

#endif // RAY_LIGHTING_BOUNCE_LIGHT_HLSLI

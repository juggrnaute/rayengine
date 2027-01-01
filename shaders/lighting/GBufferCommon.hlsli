// RayEngine - the camera's pass (the direct light pass pass 1: primary rays, the G-buffer, initial light
// samples), shared by its compute shader (GBufferInitial.hlsl) and its ray tracing pipeline version
// (GBufferDxr.hlsl, where each surface is worked out by its own shader's hit group).
//
// Traces one ray per pixel, writes the G-buffer and motion vectors, records what the
// camera sees directly (emitters, sky), and picks initial light candidates for the
// surface with the light picking.
//
// Primary surface replacement (PSR): when the camera sees a mirror-like surface (smooth
// and metal-like), the ray follows the reflection, and the surface seen in the mirror
// goes into the G-buffer instead, tinted by the mirror's reflectance and placed at its
// apparent depth (behind the mirror, as a camera would see it). the lighting then lights that
// surface the normal way, sharing samples between pixels, and the denoiser follows the
// reflected image when the camera moves. Without it, every mirror pixel would rely on
// one random light path per frame, which no denoiser can clean up.
//
// Smooth glass the same way, through it (transmission replacement, master shaders S5b,
// docs/research/transparency.md): the ray bends into the glass and out again, and the surface
// behind goes into the G-buffer, tinted by what the glass lets through (Fresnel, its colour, the
// fade inside). The glass's own reflection is added on top: the lights and sky it mirrors (what
// glass shows most), not the lit surfaces (4% head-on). Where the glass reflects more than it lets
// through (grazing angles, and total internal reflection inside) the ray follows the reflection.
// Frosted glass is followed the same way, and what it shows blurred afterwards (S5c, FrostBlur.hlsl).
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_LIGHTING_GBUFFER_COMMON_HLSLI
#define RAY_LIGHTING_GBUFFER_COMMON_HLSLI

#include "lighting/GlassLimits.h"
#include "lighting/Bridge.hlsli"
#include "lighting/Denoising.hlsli"
#include "lighting/SpecularMotion.hlsli"   // (NoSurfaceMotion: the sky's, and water's over nothing)
#include "water/WaterLight.h"
#include "water/Glitter.h"
#include "particles/ParticleShapes.hlsli"
#include "sky/SkyDetail.hlsli"
#include "lighting/OwnLights.hlsli"

// The Sky shader's detail (its stars) along `dir`, as the camera's rays see it: behind the clouds, over
// the sky's own light `clearSky`.
float3 SkyDetailSeen(float3 dir, float3 clearSky)
{
    return SkyDetailRadiance(dir, clearSky, RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y),
        g_Const.sun.direction, g_Const.sun.irradiance);
}

// What a ray that leaves the scene sees: the sky (K2), and the sun's disc (lights and sky L1). With
// clouds (K4a), they are drawn here per pixel, sharp, in front of the sky without them and the sun
// (the environment map's clouds are too coarse to look at).
float3 SkyRadiance(float3 dir)
{
    const float3 disc = SunDrawnRadiance(g_Const.sun, dir);
    if (!CloudsOn())
    {
        const float3 sky = SkyEnvironmentRadiance(dir);
        return sky + disc + SkyDetailSeen(dir, sky);
    }
    const float3 clearSky = ClearSkyRadiance(dir);
    return SkyWithClouds(g_Const.camera.position, dir, RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y),
        clearSky + disc + SkyDetailSeen(dir, clearSky), g_Const.sun.direction, g_Const.sun.irradiance);
}

// The sky without the sun's disc (as SkyRadiance otherwise): for the simulated water, whose reflection
// of the sun is its glitter (WaterSunGlitter).
float3 SkyRadianceWithoutDisc(float3 dir)
{
    if (!CloudsOn())
    {
        const float3 sky = SkyEnvironmentRadiance(dir);
        return sky + SkyDetailSeen(dir, sky);
    }
    const float3 clearSky = ClearSkyRadiance(dir);
    return SkyWithClouds(g_Const.camera.position, dir, RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y),
        clearSky + SkyDetailSeen(dir, clearSky), g_Const.sun.direction, g_Const.sun.irradiance);
}

// The sun's glitter on the simulated sea (water R7; 2026-10-22: far off, the sun was a dot in
// water gone flat, not the long path on the sea): the light of the sun reflected towards `toEye` by
// the facets of the waves too small to draw (their slopes' covariance `unseen`, OceanUnseenSlopes,
// about the resolved surface's `normal`), the sun's disc's own size added. Cox and Munk's sun glitter:
// the share of facets tilted just so (the half way between the eye and the sun), their Fresnel
// reflectance, over the foreshortening. The average of all the facets a pixel covers, so smooth (a
// random facet each frame was noise: the author, "white noise off in the distance"). `reach`: how far out
// in the facets' spread this is (0 at its middle), to skip the sun's shadow ray where it's nothing.
float3 SunGlitter(SunConstants sun, float3 toEye, float3 normal, float3 unseen, float ior, out float reach, out float share)
{
    reach = 1.0e30;
    share = 0.0;
    if (!SunEnabled(sun))
        return 0.0;
    // (The sun's disc, a uniform disc of angular radius R: R^2 / 4 an axis; its half way moves half as far.)
    const float disc = SunDrawnRadius(sun);
    const float3 spread = unseen + float3(disc * disc / 16.0, disc * disc / 16.0, 0.0);
    share = GlitterShare(toEye, sun.direction, normal, spread, reach);
    if (!(share > 0.0))
        return 0.0;
    return sun.irradiance * (DielectricFresnel(saturate(dot(toEye, normalize(toEye + sun.direction))), ior) * share);
}

// The sky reflected by a simulated sea's `hit`, seen along `rayDir`, through the facets of its waves
// too small to draw (`unseen`): their Fresnel reflectance times the sky each mirrors, averaged over
// nine fixed facets (GlitterSkyTap: no noise), each counted as much as the eye sees of it. Real far
// water is darker than the horizon's sky: its facets tilt towards the eye, reflecting less, and sky
// from higher up (2026-10-22: Water Simple's far water "just look[s] better"; ours had gone a
// pale mirror of the horizon). The sky's low-resolution map (clouds in it), without the sun's disc
// (the glitter is the sun's). Near the camera (almost nothing unseen): the mirror, sharp.
float3 WaterSkyReflection(SurfaceHit hit, float3 rayDir, float3 unseen, float3 reflected, float reflectance)
{
    if (!(unseen.x + unseen.y > 1e-4) || hit.shadingNormal.y < 0.05)
        return reflectance * SkyRadianceWithoutDisc(reflected);
    const float3 toEye = -rayDir;
    const float2 base = -hit.shadingNormal.xz / hit.shadingNormal.y;
    float3 light = 0.0;
    float seen = 0.0;
    [unroll]
    for (uint i = 0u; i < 9u; ++i)
    {
        float weight;
        const float2 slope = base + GlitterSkyTap(i, unseen, weight);
        const float3 facet = normalize(float3(-slope.x, 1.0, -slope.y));
        const float facing = dot(toEye, facet);
        if (!(facing > 0.0))
            continue;   // (turned away from the eye: hidden behind its wave)
        // (Its share of what the eye sees: the facet's area, foreshortened towards the eye.)
        const float visible = weight * facing / facet.y;
        float3 mirror = reflect(rayDir, facet);
        mirror.y = max(mirror.y, 0.02);   // (down into the next wave: it meets that wave's back, and the sky low down again)
        light += visible * DielectricFresnel(facing, hit.ior) * SkyEnvironmentRadiance(normalize(mirror));
        seen += visible;
    }
    return seen > 0.0 ? light / seen : reflectance * SkyRadianceWithoutDisc(reflected);
}

// The sun's glitter at a simulated water's `hit` seen along `rayDir` (from outside), `footprint` metres
// a pixel (the waves' footprint, OceanFootprint's), `across` metres a side of a square as big as the
// pixel's patch of water there (its width times its length along the view), where
// the sun reaches it (a shadow ray, only where there's glitter to show). With the Water's Glints on,
// as separate sparks near the camera (water R8e: GlintRatio, the average over the pixels it covers).
// 0 on any other surface. `sunU`: two random numbers, for where in the sun's cone (Shadow Angle) the
// shadow ray goes (soft shadows, as everywhere else).
float3 WaterSunGlitter(SurfaceHit hit, float3 rayDir, float footprint, float across, float2 sunU)
{
    if (!hit.simulated || !hit.frontFace || !hit.transparent)
        return 0.0;
    float reach, share;
    float3 glitter = SunGlitter(g_Const.sun, -rayDir, hit.shadingNormal, OceanUnseenSlopes(hit.position.xz, footprint), hit.ior, reach, share);
    if (!(reach < 20.0))
        return 0.0;   // (past four and a half spreads out: under a 10,000th of its brightest)
    if (OceanGlints())
    {
        const float disc = SunDrawnRadius(g_Const.sun);
        const float catching = GlintCatching(share, -rayDir, g_Const.sun.direction, hit.shadingNormal, disc);
        // (No brighter than the sun mirrored in a facet filling the pixel.)
        const float most = 1.0 / max(3.14159265 * disc * disc * share, 1e-6);
        glitter *= GlintRatio(hit.position.xz, across, catching, SurfaceTime(), most);
    }
    if ((g_Const.testFlags & LIGHTING_TEST_GLITTER_NO_SHADOW) != 0)
        return glitter;
    const float3 origin = OffsetRayOrigin(hit.position, hit.geometryNormal);
    const float3 towards = SampleSunDirection(g_Const.sun, sunU);
    return glitter * TraceTransmittance(origin, towards, 1.0e4) * CloudSunTransmittance(origin, towards);
}

// What counts as a mirror: smooth enough to reflect a sharp image, and reflecting rather
// than scattering (metal-like: almost no diffuse colour). Smooth dielectrics such as glossy
// paint keep their diffuse colour, so they stay ordinary surfaces.
static const float c_PsrMaxRoughness = 0.1;     // material roughness, as authored (below 0.05 a mirror for every pass: BrdfMirror.h)
static const float c_PsrMaxDiffuse = 0.05;      // luminance of the diffuse albedo
// A lamp mirrored in glass past the first, no brighter in one frame than the limit (GlassLimits.h).
float3 LampInLaterGlass(float3 light)
{
    return light * LampInGlassScale(dot(light, float3(0.2126, 0.7152, 0.0722)), g_Const.laterGlassLimit);
}

static const uint c_PsrMaxReplacements = 3;     // a mirror seen in a mirror seen in a mirror
static const uint c_PsrMaxGlass = 6;            // glass surfaces followed: through two glass balls and a pane
// Glass and water past the first bend (seen in a mirror, or behind other glass): reflecting between
// 0.35 and 0.65 of the light, the camera's ray goes through or reflects at random, in proportion (no
// line where it changes over). The first glass the camera meets is always looked through (below).
static const float c_GlassPickBand = 0.3;
static const float c_TooDeepToSee = 0.01;       // inside water or glass, a floor letting less than this through is too deep to see
static const float c_FrostReflectSpread = 4.0;  // a frosted pane's reflection against one of its surfaces' spread of what's seen through
static const float c_MaxFrost = 64.0;           // the widest frosted glass blur, in pixels (each way)

bool IsMirrorLike(SurfaceHit hit)
{
    return hit.material.roughness <= c_PsrMaxRoughness
        && Luminance(hit.material.diffuseAlbedo) <= c_PsrMaxDiffuse
        && Luminance(hit.material.specularF0) > 0.1;
}

struct TracedSurface
{
    bool found;
    float t;
    SurfaceHit hit;
    float3 prevPosition;    // where this point of the surface was last frame (it moves with its instance)
};

#ifdef RAY_GBUFFER_PIPELINE
// (Through the ray tracing pipeline: lighting/GBufferDxr.hlsl defines it.)
TracedSurface TraceSurface(RayDesc ray, float travelled);
#else
// `travelled`: how far the camera's ray had come before this one (through mirrors), for its
// footprint (ray cones: mirrors keep the camera's pixel spread, so reflections stay sharp).
TracedSurface TraceSurface(RayDesc ray, float travelled)
{
    RayQuery<RAY_FLAG_NONE, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, ((g_Const.testFlags2 & LIGHTING_TEST2_CAMERA_OMM_2_STATE) != 0 ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE)
        | ((g_Const.testFlags2 & LIGHTING_TEST2_CAMERA_ALL_SOLID) != 0 ? RAY_FLAG_FORCE_OPAQUE : RAY_FLAG_NONE), 0xFF, ray);   // (the switch: a measurement, leaf edges from the micromaps)
    // (Cutout: the camera's footprint, through any mirrors before.)
    const float coneSpread = RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y);
    RAY_QUERY_PROCEED(query, travelled * coneSpread, coneSpread)
    TracedSurface result = (TracedSurface)0;
    result.found = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (result.found)
    {
        result.t = query.CommittedRayT();
        const float spread = RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y);
        result.hit = GetSurfaceHit(query.CommittedInstanceID(), query.CommittedGeometryIndex(),
            query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), ray.Direction, (travelled + result.t) * spread);
        // The same point on the object, placed with the instance's previous transform. For a
        // still instance the two transforms are equal and this is the hit itself.
        float3 objectPos = mul(query.CommittedWorldToObject3x4(), float4(ray.Origin + ray.Direction * result.t, 1.0));
        objectPos = PreviousObjectPosition(query.CommittedInstanceID(), query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(),
            query.CommittedTriangleBarycentrics(), objectPos);   // (a deforming mesh's vertices moved too: Deform D2)
        result.prevPosition = mul(t_Instances[query.CommittedInstanceID()].prevTransform, float4(objectPos, 1.0));
    }
    return result;
}
#endif

// Water's reflection when its fine waves tip it below the surface the mesh holds (the shading normal
// carries waves too short for the mesh's vertices, so at a low angle the mirror direction can dip
// under the mesh's triangle). Dropping it left black specks across the sky's reflection, a
// different set each frame as the waves moved (2026-10-21, Water Realistic: "the
// lighting/reflections are jittery"). In the real sea that ray meets the next wave's back and
// mostly reflects the sky low down again, so it is lifted to just above the mesh's surface instead.
float3 KeptAboveSurface(float3 dir, float3 geometryNormal)
{
    const float lowest = 0.02;   // (about a degree above the mesh's surface)
    const float d = dot(dir, geometryNormal);
    return d >= lowest ? dir : normalize(dir + geometryNormal * (lowest - d));
}

// Light inside water (R2, water/WaterLight.h): what the water scatters back along the camera's ray
// on its way through it, from the sun and the sky above: the turquoise of shallow water, the deep
// colour of deep water instead of black, a thin wave face glowing with the sun behind it. The ray
// goes in at `entry` (just inside) along `dir`, for `length` metres (1e30: it never comes out).
// The sun's light at the entry: one ray towards it, through the surface and any water above (a
// crest's), with the shadows on the way; deeper along the ray, as for flat water (the sun's way
// through the water growing as the ray goes down). The sky's: through a flat surface, unshadowed.
// No fog on either (nor in the reference's). The reference path tracer walks the water at random
// with the same scattering, and is the truth to check this against. `sunU`: two random numbers, for
// where in the sun's cone (Shadow Angle) its shadow ray goes (2026-11-04: the shadows on the
// water stayed sharp while the seabed's softened).
float3 WaterLightAlong(float3 entry, float3 dir, float length, float3 extinction, float3 albedo, float2 sunU)
{
    float3 light = 0.0;
    const float3 sunDir = g_Const.sun.direction;
    if (SunEnabled(g_Const.sun) && sunDir.y > 0.0)
    {
        const float3 towards = SampleSunDirection(g_Const.sun, sunU);
        const float3 arriving = g_Const.sun.irradiance * CloudSunTransmittance(entry, towards) * TraceTransmittance(entry, towards, 1.0e4);
        if (any(arriving > 0.0))
        {
            const float rate = max(-dir.y, 0.0) / max(sunDir.y, 0.05);
            const float phase = WaterPhase(dot(sunDir, dir));
            light += float3(WaterInscatter(extinction.r, albedo.r, phase, arriving.r, rate, length),
                            WaterInscatter(extinction.g, albedo.g, phase, arriving.g, rate, length),
                            WaterInscatter(extinction.b, albedo.b, phase, arriving.b, rate, length));
        }
    }
    // The sky: under flat water, all of the sky above comes down within about 49 degrees of straight
    // down (bent at the surface; its radiance kept, less about 6% reflected), so towards the ray it
    // scatters at about the angle between straight down and the ray. Its radiance: the sky's
    // average over five directions above (the environment map's; the clouds' are in it).
    const float3 skyAbove = (SkyEnvironmentRadiance(float3(0.0, 1.0, 0.0)) + SkyEnvironmentRadiance(float3(0.7071, 0.7071, 0.0))
        + SkyEnvironmentRadiance(float3(-0.7071, 0.7071, 0.0)) + SkyEnvironmentRadiance(float3(0.0, 0.7071, 0.7071))
        + SkyEnvironmentRadiance(float3(0.0, 0.7071, -0.7071))) * 0.2;
    const float coneSolidAngle = 2.0 * 3.14159265 * 0.339;   // (1 - cos 48.6 degrees, water's critical angle)
    const float3 sky = skyAbove * 0.94 * coneSolidAngle;
    const float skyRate = 1.2 * max(-dir.y, 0.0);
    const float skyPhase = WaterPhase(dir.y);   // (the light coming down, the ray going along dir)
    light += float3(WaterInscatter(extinction.r, albedo.r, skyPhase, sky.r, skyRate, length),
                    WaterInscatter(extinction.g, albedo.g, skyPhase, sky.g, skyRate, length),
                    WaterInscatter(extinction.b, albedo.b, skyPhase, sky.b, skyRate, length));
    return light;
}

// Frosted glass's blur width at this rendered pixel, steadied over the frames a still camera holds. Each frame's width
// and whether the pixel is glass at all come from one jittered ray, and at a pane's edge, or where what's behind the
// glass changes distance, they change with the jitter: the blur after the denoiser, its only per-frame inputs these,
// widened and narrowed there frame by frame, a bright smear in and out at the panes' edges under either denoiser, its
// input steady (2026-12-13, Bistro: "Frosted Glass Not Blurred" was noise free). Still: the share of frames the
// pixel was glass (a running average, a tenth a frame) decides whether it is, the width averaged over the frames it
// was. Moving, this frame's alone. LIGHTING_TEST2_FROST_EACH_FRAME: this frame's alone always, as before.
float FrostSteadied(uint2 pixel, float now)
{
    const float glassNow = now > 0.0 ? 1.0 : 0.0;
    const CameraConstants cam = g_Const.camera;
    const CameraConstants was = g_Const.prevCamera;
    const bool still = (g_Const.testFlags2 & LIGHTING_TEST2_FROST_EACH_FRAME) == 0
        && all(abs(cam.position - was.position) < 1e-5) && dot(cam.forward, was.forward) > 0.9999999
        && dot(cam.up, was.up) > 0.9999999 && abs(cam.tanHalfFovY - was.tanHalfFovY) < 1e-7;
    float4 h = u_FrostHistory[pixel];
    if (!still || h.z < 0.5)
        h = float4(now, glassNow, 1.0, 0.0);
    else
    {
        const float rate = 0.1;
        h.y = lerp(h.y, glassNow, rate);
        if (now > 0.0)
            h.x = h.x > 0.0 ? lerp(h.x, now, rate) : now;
    }
    u_FrostHistory[pixel] = h;
    return h.y >= 0.5 ? h.x : 0.0;
}

#ifdef RAY_GBUFFER_PIPELINE
TracedSurface OpaqueInContact(float3 position, float3 rayDir, float travelled);
#else
// An opaque surface touching the glass where a ray leaves it (a glass block standing on the floor:
// its bottom face and the floor are the same plane). Which of the two a ray finds there is down to
// rounding, pixel by pixel (2026-10-15: a speckle of floor and of total internal reflection
// the denoisers couldn't smooth). Glass in contact with something shows that thing, so the opaque
// surface wins: the ray goes on a hair past the glass face, glass and Cutout surfaces ignored.
TracedSurface OpaqueInContact(float3 position, float3 rayDir, float travelled)
{
    const float scale = 1e-3 * max(1.0, max(abs(position.x), max(abs(position.y), abs(position.z))));
    RayDesc probe;
    probe.Origin = position - rayDir * scale;
    probe.Direction = rayDir;
    probe.TMin = 0.0;
    probe.TMax = 2.0 * scale;
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, probe);
    query.Proceed();
    TracedSurface result = (TracedSurface)0;
    result.found = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (result.found)
    {
        result.t = max(query.CommittedRayT() - scale, 0.0);
        const float spread = RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y);
        result.hit = GetSurfaceHit(query.CommittedInstanceID(), query.CommittedGeometryIndex(),
            query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), probe.Direction, (travelled + result.t) * spread);
        float3 objectPos = mul(query.CommittedWorldToObject3x4(), float4(probe.Origin + probe.Direction * query.CommittedRayT(), 1.0));
        objectPos = PreviousObjectPosition(query.CommittedInstanceID(), query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(),
            query.CommittedTriangleBarycentrics(), objectPos);
        result.prevPosition = mul(t_Instances[query.CommittedInstanceID()].prevTransform, float4(objectPos, 1.0));
    }
    return result;
}
#endif

// One pixel of the pass (the compute shader's main, the ray tracing pipeline's ray generation shader).
// `lean`: a measurement (2026-12-16, the author; the editor's Camera Ray and Material Only): only the camera's ray and
// the surface's material, the G-buffer written, no mirrors or glass followed and no light picked. Always a literal
// at the call (RayGenLean), so the compiler leaves the rest out of that entry point: its registers and what it keeps
// across each ray are a lean pass's, which is what's measured (Nsight, 2026-12-16: the full pass kept up to 3.4 KB a
// pixel across a ray and half its warp slots went unused). The picture is wrong on purpose: no direct light, nothing
// in mirrors or through glass.
// `pickLight`: false where the light is picked by a pass of its own after this one (GBufferPickLight below; the
// ray tracing pipeline's RayGenSplit and RayGenLights, 2026-12-16). Literal at every call, as `lean`.
void PickPixelLight(uint2 pixel, PathSurface surface);
void GBufferPixel(uint2 pixel, bool lean = false, bool pickLight = true)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;

    // Shifted within the pixel by this frame's jitter, from
    // which it rebuilds edges and fine detail over frames (the denoisers follow the motion vectors).
    CameraConstants cam = g_Const.camera;
    float2 uv = (float2(pixel) + 0.5 + g_Const.pixelJitter) / g_Const.viewportSize;
    float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float3 dir = normalize(cam.forward
        + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right
        + ndc.y * cam.tanHalfFovY * cam.up);

    RayDesc ray;
    ray.Origin = cam.position;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = 1.0e30;

    s_SurfaceCameraRay = (g_Const.testFlags & LIGHTING_TEST_CAMERA_AS_LIGHT) == 0;   // (a measurement: R7)
    s_OceanSkip = ((g_Const.testFlags & LIGHTING_TEST_WATER_NO_SHORE) != 0 ? OCEAN_SKIP_SHORE : 0u)
        | ((g_Const.testFlags & LIGHTING_TEST_WATER_NO_FOAM) != 0 ? OCEAN_SKIP_FOAM : 0u)
        | ((g_Const.testFlags & LIGHTING_TEST_WATER_FLAT) != 0 ? OCEAN_SKIP_WAVES : 0u)
        | ((g_Const.testFlags & LIGHTING_TEST_WATER_SHOW_FOAM) != 0 ? OCEAN_SHOW_FOAM : 0u)
        | ((g_Const.testFlags2 & LIGHTING_TEST2_WATER_EVEN) != 0 ? OCEAN_SKIP_ANISO : 0u)
        | ((g_Const.testFlags2 & LIGHTING_TEST2_WATER_SMOOTH_2) != 0 ? OCEAN_SMOOTH_2 : 0u)
        | ((g_Const.testFlags2 & LIGHTING_TEST2_WATER_SMOOTH_4) != 0 ? OCEAN_SMOOTH_4 : 0u)
        | ((g_Const.testFlags2 & LIGHTING_TEST2_WATER_HARD_EDGE) != 0 ? OCEAN_HARD_EDGE : 0u)
        // (The output's pixels a rendered pixel covers, for the sea's ripples: OceanRenderScale.)
        | (uint(clamp(round(32.0 * g_Const.outputSize.y / max(g_Const.viewportSize.y, 1.0)), 32.0, 255.0)) << 8);
    TracedSurface traced = TraceSurface(ray, 0.0);

    // Follow mirrors and glass (PSR, see the top of this file). `throughput` is their
    // combined effect (reflectance, what glass lets through); `seen` collects emission and sky seen
    // directly, in mirrors, through glass and reflected in it, which isn't denoised.
    float3 throughput = 1;
    float3 seen = traced.found ? traced.hit.material.emissiveColor : SkyRadiance(dir);
    float travelled = traced.t;
    float3 rayDir = dir;
    // How a direction at the surface finally found looks from the camera: each mirror flips it
    // back, each bend through glass turns it back (for the denoiser's normal, below).
    float3x3 toCamera = float3x3(1, 0, 0, 0, 1, 0, 0, 0, 1);
    uint mirrorCount = 0;
    uint glassCount = 0;
    float firstBend = 0;            // how far along the pixel's ray the first mirror or glass is
    float firstGlass = 0;           // the same where that first bend is glass or water, else 0 (RayDenoiser's glass test, below)
    // The fog along the way the light leaves to the sky (u_SkyRay): through water or solid glass to
    // nothing, the reflection's (the way through is in the water), its share the reflectance; else the
    // ray's own way, its share what the bends let through. (Fog over the sea: 2026-10-22, a
    // line where the ray switched from through the water to reflecting, the reflection's fog all or
    // nothing.)
    float3 mirrorAway = 0;
    float3 skyLight = 0;            // the sky's light where the ray ends in it (its share of the pixel: u_SkyRay)
    float mirrorShare = 0;
    bool insideGlass = false;       // inside solid glass: light fades with distance (Beer-Lambert)
    bool glitterTaken = false;      // the last bend reflected off the simulated sea: its sun was its glitter (no disc in the sky after)
    float3 waterSky = -1.0;         // and the sky it shows, through its facets (WaterSkyReflection, per unit of its reflectance); x < 0: none
    float3 absorption = 0;
    float3 scattering = 0;          // and inside water, scatters too (R2: WaterLightAlong)
    // Frosted glass (S5c): the blur's spread so far (radians), and each spread times how far the
    // ray had come where it began, so the blur's width at the surface found is
    // frostSpread * travelled - frostSpreadAt.
    float4 mirrorWater = 0;         // (seen in a mirror: u_MirrorWater)
    float4 glassMirror = 0;         // the glass or water the reflection layer lights (u_GlassMirror: PackGlassMirror)
    // Water seen through a window (2026-11-11): what the window that took the reflection layer needs
    // to give it up: where it is, which way its reflection goes, and its share of the pixel.
    bool windowHeld = false;
    float3 windowAt = 0, windowNormal = 0, windowDir = 0, windowShare = 0;
    float windowTravelled = 0;
    float frostSpread = 0;
    float frostSpreadAt = 0;
    // (LIGHTING_TEST2_NO_LAMPS_...: which reflections in glass show no lamps, to find where the specks in it come from.)
    const float lampsInLaterGlass = (g_Const.testFlags2 & LIGHTING_TEST2_NO_LAMPS_LATER_GLASS) != 0 ? 0.0 : 1.0;
    // Lamps there are noisy (smaller than a pixel in a curved wall), so they stay in the light the denoiser cleans: glassReflection
    // is a DLSS-RR layer of its own that isn't denoised, and it passed their noise on (2026-12-31, Bistro's bar shelves).
    const bool lampsInLayer = (g_Const.testFlags2 & LIGHTING_TEST2_LATER_LAMPS_IN_LAYER) != 0;
    float lampsAhead = 1.0;         // 0: glass has turned the ray back, and lamps past there are left out
    float3 glassReflection = 0;     // the part of `seen` that glass and water in front reflect (u_GlassReflection)
                                    // !!! Smooth light only: DLSS-RR doesn't denoise it (the warning at the top of DlssInputs.hlsl)
    float3 frostSun = 0;            // the sun through frosted glass, as its glow (u_FrostSun: added after the blur)
    float frostReflect = 0;         // how far frosted glass seen first spreads what it reflects, an angle (u_FrostSun's w)
    RandomState coverRng = RandomStart(pixel, g_Const.frameIndex, 53);   // (foam's partial cover, W2)
    while (traced.found && g_Const.enablePsr != 0 && !lean)
    {
        SurfaceHit hit = traced.hit;
        // Foam on water (W2, surface/Cover.h): where the surface is covered, the camera sees the cover
        // there, an opaque rough surface, and goes no further. A partial cover is covered in that
        // share of frames (the denoiser blends them).
        if (SurfaceHasCover(hit) && glassCount < c_PsrMaxGlass)
        {
            const float cover = SurfaceCoverAt(hit);
            if (cover > 0.0 && (cover >= 1.0 || RandomNext(coverRng) < cover))
            {
                MakeCoverSurface(hit);
                traced.hit = hit;
                break;
            }
        }
        const bool glass = hit.transparent && glassCount < c_PsrMaxGlass;   // (frosted too: blurred afterwards, S5c)
        if (glass && (g_Const.testFlags2 & LIGHTING_TEST2_FIRST_GLASS_ENDS) != 0)
        {
            traced.found = false;   // (a measurement: the pixel ends here, as sky)
            break;
        }
        if (mirrorCount + glassCount == 0)
        {
            firstBend = travelled;
            firstGlass = glass ? travelled : 0.0;
        }
        if (glass && !hit.thin && !hit.frontFace)
        {
            // Leaving solid glass where an opaque surface touches it: that surface instead.
            const TracedSurface contact = OpaqueInContact(hit.position, rayDir, travelled);
            if (contact.found && !contact.hit.transparent)
            {
                traced = contact;
                seen += throughput * traced.hit.material.emissiveColor * lampsAhead;
                continue;
            }
        }
        const bool mirror = !hit.transparent && IsMirrorLike(hit) && mirrorCount < c_PsrMaxReplacements;
        if (!glass && !mirror)
            break;

        const float cosTheta = saturate(dot(hit.shadingNormal, -rayDir));
        // (Water and glass seen from outside: their reflection kept above the mesh's surface.)
        const float3 mirrorDir = reflect(rayDir, hit.shadingNormal);
        const float3 reflected = !mirror && hit.transparent && hit.frontFace ? KeptAboveSurface(mirrorDir, hit.geometryNormal) : mirrorDir;
        float3 next = reflected;
        float3 weight;
        if (mirror)
        {
            glitterTaken = false;
            waterSky = -1.0;
            if (dot(reflected, hit.geometryNormal) <= 0)
                break;   // the reflection would go into the surface (bent shading normal): keep the mirror
            weight = hit.material.specularF0 + (1 - hit.material.specularF0) * pow(1 - cosTheta, 5);
            mirrorCount++;
        }
        else
        {
            // Glass: reflect or go through (Fresnel). The first bend, from outside: always through, its
            // reflection lit in full by the reflection layer (u_GlassMirror; 2026-11-01: "enable
            // it by default always ... it just looks proper": it ended the line across calm water and
            // the white speckle on far water, about 0.2 ms). Past it (in a mirror, behind other glass):
            // whichever carries more, picked at random in proportion near an even split (no line).
            const float eta = hit.thin || hit.frontFace ? hit.ior : 1.0 / hit.ior;
            float reflectance = DielectricFresnel(cosTheta, eta);
            if (hit.thin)
                reflectance = ThinSheetReflectance(reflectance);
            const float3 through = hit.thin ? rayDir : refract(rayDir, hit.shadingNormal, 1.0 / eta);
            const bool reflectionsAllowed = (g_Const.testFlags & LIGHTING_TEST_NO_GLASS_REFLECTION) == 0;
            // (The first glass or water, or the first seen in a mirror (2026-11-11): its real place and way in
            // u_MirrorWater, the reflection layer tracing from there. Picked at random before, speckled:
            // 2026-11-11, "noisy water in mirrors". LIGHTING_TEST_MIRROR_WATER_AT_RANDOM: as before.)
            const bool firstMirror = hit.frontFace && glassCount == 0 && reflectance < 1.0 && reflectionsAllowed
                && (mirrorCount == 0 || (mirrorCount == 1 && (g_Const.testFlags & LIGHTING_TEST_MIRROR_WATER_AT_RANDOM) == 0));
            // Water (or glass) seen through a window: the window's reflection is faint (a few percent
            // straight on), the water's at a low angle most of the pixel, and a reflection past the
            // first fell to the random pick, speckled (2026-11-11: "water seen through glass is
            // noisy"). So the water takes the reflection layer over when what it reflects, through
            // the window, is more than the window reflects: the window keeps the glow and sky of its
            // own (as glass behind glass). Only while the ray goes on as it came from the camera, as
            // the layer finds the water along the camera's ray: through a thin sheet, or out of a
            // flat pane parallel to how it went in (the library glass is solid by default: the author,
            // 2026-11-11, at first "seems to do nothing"), shifted by a fraction of its thickness.
            // LIGHTING_TEST_WINDOW_KEEPS_MIRROR: never.
            const bool straight = !insideGlass && dot(rayDir, dir) > 0.99999;
            const float throughLuminance = dot(throughput, float3(0.2126, 0.7152, 0.0722));
            // (Bent on the way too, since 2026-11-11: water seen through a glass block's sides, its
            // real place and way in u_MirrorWater as for water in a mirror; speckled before, the author.)
            const bool takeOver = windowHeld && !insideGlass && hit.frontFace && mirrorCount == 0 && reflectance < 1.0 && reflectionsAllowed
                && (g_Const.testFlags & LIGHTING_TEST_WINDOW_KEEPS_MIRROR) == 0
                && reflectance * throughLuminance > dot(windowShare, float3(0.2126, 0.7152, 0.0722));
            const bool fullMirror = firstMirror || takeOver;
            const float throughChance = saturate((0.5 - reflectance) / c_GlassPickBand + 0.5);
            const bool goThrough = fullMirror || (throughChance >= 1.0 || (throughChance > 0.0 && RandomNext(coverRng) < throughChance));
            if (goThrough && dot(through, hit.geometryNormal) >= 0)
                break;   // bent the wrong way by a smooth normal at a coarse mesh's edge: the glass stays (frosted look)
            // The simulated sea's reflection of the sun: its glitter (water R7), not the disc in the
            // sky the mirror direction meets (the sky without it, below and when the ray reflects on).
            const bool reflectionsOn = (g_Const.testFlags & LIGHTING_TEST_NO_GLASS_REFLECTION) == 0;
            // (The footprint the water's waves are read at: OceanFootprint's, from the cone's width.)
            const float waterFootprint = travelled * RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y)
                / sqrt(max(abs(dot(hit.geometryNormal, rayDir)), 1e-3)) * (hit.simulated ? OceanDetailScale() : 1.0);
            // (The glints' cells as big as the pixel's patch of water: across times along, the along
            // stretched by the grazing angle; as squares, so their counts are the pixel's.)
            const float glintAcross = travelled * RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y)
                / sqrt(max(abs(dot(hit.geometryNormal, rayDir)), 1e-3));
            const float3 glitter = reflectionsOn ? throughput * WaterSunGlitter(hit, rayDir, waterFootprint, glintAcross,
                float2(RandomNext(coverRng), RandomNext(coverRng))) : 0.0;
            const float3 unseen = hit.simulated && hit.frontFace && hit.transparent ? OceanUnseenSlopes(hit.position.xz, waterFootprint) : 0.0;
            glitterTaken = hit.simulated && hit.frontFace && hit.transparent;
            if (goThrough)
            {
                seen += glitter;
                glassReflection += glitter;
                glitterTaken = false;   // (the ray goes on into the water)
                waterSky = -1.0;
                // The glass's own reflection: the lights and sky it mirrors. (The first glass: all of
                // it, lit, from the reflection layer instead; the simulated sea's sky without the
                // sun's disc, its glitter above standing for it: w negative.)
                // (The normal that mirrors the camera's ray onto `reflected`, the reflection kept above
                // the mesh's surface, not the shading normal: the layer rebuilt the raw mirror direction
                // from that, and where the fine waves tip it under the surface (the backs of waves) it
                // went into the water or was dropped: black dashes, a different set each frame,
                // averaged away standing still but not walking (2026-11-11). The same normal
                // where the reflection wasn't lifted.)
                if (takeOver)
                {
                    // The window gives it up: its own reflection's glow and sky, as glass behind glass.
                    windowHeld = false;
                    frostReflect = 0.0;
                    RayDesc mirrored;
                    mirrored.Origin = OffsetRayOrigin(windowAt, windowNormal);
                    mirrored.Direction = windowDir;
                    mirrored.TMin = 0.0;
                    mirrored.TMax = 1.0e30;
                    const bool cameraRay = s_SurfaceCameraRay;
                    s_SurfaceCameraRay = false;
                    const TracedSurface inWindow = TraceSurface(mirrored, windowTravelled);
                    s_SurfaceCameraRay = cameraRay;
                    const float3 windowLight = inWindow.found ? LampInLaterGlass(windowShare * inWindow.hit.material.emissiveColor) * lampsInLaterGlass
                        : windowShare * SkyRadiance(windowDir);
                    seen += windowLight;
                    if (!inWindow.found || lampsInLayer)
                        glassReflection += windowLight;
                }
                if (fullMirror)
                {
                    const float share = reflectance * (firstMirror ? 1.0 : throughLuminance);
                    glassMirror = PackGlassMirror((g_Const.testFlags & LIGHTING_TEST_WATER_RAW_MIRROR) != 0 ? hit.shadingNormal : normalize(reflected - rayDir),
                        hit.simulated ? -share : share, travelled, mirrorCount > 0 || !straight);
                    if (mirrorCount > 0 || !straight)
                        mirrorWater = float4(hit.position, PackMirrorWaterDirection(rayDir));
                    // (A window: the water behind it may take this over, above.)
                    windowHeld = firstMirror && !hit.simulated;
                    // (Frosted: its reflection blurred apart from what's seen through it, FrostBlur.hlsl's
                    // ReflectAcross. A mirror turns a ray by twice what its surface is tilted, a pane seen
                    // through by about half per surface: four times one surface's spread.)
                    if (firstMirror && !hit.simulated && mirrorCount == 0 && straight)
                        frostReflect = c_FrostReflectSpread * c_FrostSpread * hit.material.roughness * hit.material.roughness;
                    windowAt = hit.position;
                    windowNormal = hit.geometryNormal;
                    windowDir = reflected;
                    windowShare = throughput * reflectance;
                    windowTravelled = travelled;
                }
                else if (dot(reflected, hit.geometryNormal) > 0 && reflectionsOn)
                {
                    RayDesc mirrored;
                    mirrored.Origin = OffsetRayOrigin(hit.position, hit.geometryNormal);
                    mirrored.Direction = reflected;
                    mirrored.TMin = 0.0;
                    mirrored.TMax = 1.0e30;
                    // (Only the glow at what it mirrors is used here, the light on it is the reflection
                    // layer's: worked out as a light ray's hit, without the camera's detail. Water R7:
                    // shading those hits in full was about 2 ms of a 6.9 ms view over shallow water.)
                    const bool cameraRay = s_SurfaceCameraRay;
                    s_SurfaceCameraRay = false;
                    const TracedSurface inGlass = TraceSurface(mirrored, travelled);
                    s_SurfaceCameraRay = cameraRay;
                    const float3 mirroredLight = inGlass.found ? LampInLaterGlass(throughput * reflectance * inGlass.hit.material.emissiveColor) * lampsInLaterGlass
                        : throughput * (hit.simulated ? WaterSkyReflection(hit, rayDir, unseen, reflected, reflectance) : reflectance * SkyRadiance(reflected));
                    seen += mirroredLight;
                    if (!inGlass.found || lampsInLayer)
                        glassReflection += mirroredLight;
                }
                if (!hit.thin && hit.frontFace)
                {
                    mirrorAway = reflected;
                    mirrorShare = reflectance * max(throughput.r, max(throughput.g, throughput.b));
                }
                next = through;
                weight = (1 - reflectance) * (hit.thin ? hit.transmission : 1.0);
                const float spread = c_FrostSpread * hit.material.roughness * hit.material.roughness;
                frostSpread += spread;
                frostSpreadAt += spread * travelled;
                if (!hit.thin)
                {
                    insideGlass = hit.frontFace;   // going in, or coming out
                    absorption = insideGlass ? TransparentAbsorption(hit.transmission, hit.transmissionDistance) : 0.0;
                    scattering = insideGlass ? hit.scattering : 0.0;
                }
            }
            else
            {
                if (dot(reflected, hit.geometryNormal) <= 0)
                    break;
                weight = reflectance;   // (what goes through here is lost: little, at grazing angles)
                if ((g_Const.testFlags2 & LIGHTING_TEST2_NO_LAMPS_TURNED_BACK) != 0)
                    lampsAhead = 0.0;
                // Rough glass blurs what it reflects as it does what's seen through it (FrostBlur.hlsl);
                // without this its reflection stayed sharp where the pick reflects (2026-11-01:
                // "only before the line changes, beyond stays mirror").
                const float spread = c_FrostSpread * hit.material.roughness * hit.material.roughness;
                frostSpread += spread;
                frostSpreadAt += spread * travelled;
                seen += glitter;        // (the sea's sun, far off at a grazing angle: its glitter, and no disc where the ray leaves)
                // (And the sky it shows where the ray leaves to it: through its facets, as above.)
                if (hit.simulated && hit.frontFace)
                    waterSky = WaterSkyReflection(hit, rayDir, unseen, reflected, reflectance) / max(reflectance, 1e-3);
            }
            glassCount++;
        }

        // Turn the camera's view of directions by this bend: a mirror (reflection) flips them
        // about the normal; a bend through glass rotates `next` back onto `rayDir`.
        float3x3 bend;
        if (all(next == reflected))
        {
            const float3 n = hit.shadingNormal;
            bend = float3x3(1, 0, 0, 0, 1, 0, 0, 0, 1) - 2.0 * float3x3(n.x * n, n.y * n, n.z * n);
        }
        else
        {
            const float3 v = cross(next, rayDir);
            const float c = dot(next, rayDir);
            const float3x3 vx = float3x3(0, -v.z, v.y, v.z, 0, -v.x, -v.y, v.x, 0);
            bend = float3x3(1, 0, 0, 0, 1, 0, 0, 0, 1) + vx + mul(vx, vx) / max(1.0 + c, 1e-4);
        }
        toCamera = mul(toCamera, bend);

        RayDesc bounce;
        bounce.Origin = OffsetRayOriginToward(hit.position, hit.geometryNormal, next);
        bounce.Direction = next;
        bounce.TMin = 0.0;
        bounce.TMax = 1.0e30;
        // Going into water (or solid glass) where the ground meets it, as at a shore: the ray starts
        // lifted off the surface (OffsetRayOrigin, more the further from the world's origin), so
        // ground closer below the surface than that is missed, and the endless water beyond shows
        // black: a dark line along the shore (2026-10-18). Ground touching the surface there
        // wins, as where a ray leaves glass (OpaqueInContact).
        const bool entering = glass && !hit.thin && hit.frontFace && any(next != reflected);
        if (glass && any(next != reflected) && (g_Const.testFlags & LIGHTING_TEST_PLAIN_UNDER_GLASS) != 0)
            s_SurfacePlain = true;   // (a measurement, R7: what's seen through it isn't shaded)
        // (LIGHTING_TEST2_NOTHING_PAST_GLASS, a measurement: the way on through glass or water not followed.)
        const bool nothingPast = glass && any(next != reflected) && (g_Const.testFlags2 & LIGHTING_TEST2_NOTHING_PAST_GLASS) != 0;
        TracedSurface contact = (TracedSurface)0;
        if (entering && !nothingPast && (g_Const.testFlags2 & LIGHTING_TEST2_NO_CONTACT_LOOK) == 0)
            contact = OpaqueInContact(hit.position, next, travelled);
        if (contact.found)
            traced = contact;
        else if (nothingPast)
            traced = (TracedSurface)0;
        else
            traced = TraceSurface(bounce, travelled);
        throughput *= weight;
        // Inside water: the light it scatters back along this stretch of the ray (R2).
        if (insideGlass && any(scattering > 0.0) && (g_Const.testFlags & LIGHTING_TEST_NO_WATER_LIGHT) == 0)
            seen += throughput * WaterLightAlong(bounce.Origin, next, traced.found ? traced.t : 1.0e30, absorption, scattering,
                float2(RandomNext(coverRng), RandomNext(coverRng)));
        // Point and Spot lights' spheres in a mirror (sharp reflections: the reference and the path tracer
        // show them in every mirror; not through glass alone, as the camera doesn't see them).
        if (mirrorCount > 0)
            seen += throughput * LocalLightsInMirror(bounce.Origin, next, traced.found ? traced.t : 1.0e30, false) * lampsAhead;
        // Sharp particles in the mirror, or through the glass or water (P6): their light, and what's
        // beyond dimmed by what they cover. (Drawn on screen only up to the first bend: Draw.hlsl.)
        // (Off the first mirror, and out of glass seen through (no mirror), with the fog's grid: the
        // composite's, in front of the fog beyond, FogOverPixel. Here they were dimmed by all of it,
        // gone where the mirror shows the sky through a Fog: 2026-11-02, "sharp particles are
        // not reflected at all while fog is present"; through glass against the sky too, 2026-11-03.)
        const bool composited = (mirrorCount == 1 && glassCount == 0) || (mirrorCount == 0 && glassCount > 0 && !insideGlass);
        if (!(g_Const.fogGrid != 0 && composited))
        {
            const ParticlesOnRay particles = ParticlesAlong(bounce.Origin, next, traced.found ? traced.t : 1.0e30);
            seen += throughput * particles.light;
            throughput *= particles.through;
        }
        if (insideGlass && traced.found)
        {
            const float3 kept = exp(-absorption * traced.t);
            throughput *= kept;
            // Too deep to see (2026-10-17): under more water than lets 1% through, the floor
            // can't show (its own light comes down through as much water again, so it is darker
            // still): ended there as water that never ends, so it isn't lit at all (the costliest
            // part of a view over water was lighting a seabed nobody can see).
            if (max(kept.r, max(kept.g, kept.b)) < c_TooDeepToSee)
                traced.found = false;
        }
        rayDir = next;
        if (!traced.found)
        {
            // Into solid glass or water that never ends (an Ocean with no floor): light that far in
            // is all absorbed, whatever the colour lets through (Beer-Lambert over infinity), so
            // deep water is dark, not the sky below seen through it (2026-10-17). (Water too
            // deep to see the floor of ends here too, above.)
            const float3 kept = insideGlass ? step(absorption, 0.0) : 1.0;
            if (frostSpread > 0.0)
            {
                // Through frosted glass: the sky as usual, but the sun as the soft round glow rough
                // glass spreads it into, added after the blur (FrostBlur.hlsl). Blurred with the
                // rest, the sun is so much brighter than anything near it that the blur's square
                // reach showed (2026-10-18: "the sun ... square looking").
                skyLight = throughput * kept * SkyEnvironmentRadiance(next);
                seen += skyLight;
                // (Dimmed by the fog on the way, up to the glass and beyond it, as the composite and
                // DLSS-RR's fog layer dim the rest: it's added after both.)
                frostSun = throughput * kept * FrostedSunRadiance(g_Const.sun, next, frostSpread)
                    * CloudSunTransmittance(bounce.Origin, g_Const.sun.direction)   // (behind the clouds: K4a)
                    * FogTransmittance(g_Const.fog, cam.position, dir, firstBend)
                    * FogTransmittance(g_Const.fog, bounce.Origin, next, 1.0e4);
            }
            else
            {
                skyLight = throughput * kept * (glitterTaken ? (waterSky.x >= 0.0 ? waterSky : SkyRadianceWithoutDisc(next)) : SkyRadiance(next));
                seen += skyLight;
            }
            break;
        }
        travelled += traced.t;
        seen += throughput * traced.hit.material.emissiveColor * lampsAhead;
    }
    const uint bendCount = mirrorCount + glassCount;
    // RayDenoiser's glass test (the motion's w; Frame.hlsl, check 131072): glass or water seen first leaves the depth and
    // the motion of the surface behind it in the G-buffer (the denoisers follow what shows through), so a glass ball
    // crossing the sea changed neither, and its picture stayed in the history where it had been (2026-12-14: "my
    // glass ball ghosted a bit over water ... standard material does not"). So where the first bend is glass or water:
    // that surface's depth as last frame's camera saw the point (the glass taken as still; a pixel fetched from where
    // glass was no nearer or farther than this keeps its history), 0 where none. Nobody else reads the w.
    float glassWas = 0.0;
    if (firstGlass > 0.0)
    {
        float was;
        ProjectToPreviousFrame(cam.position + dir * firstGlass, was);
        glassWas = was > 0.0 ? min(was, 60000.0) : 60000.0;   // (behind last frame's camera: a depth nothing had)
    }
    s_SurfacePlain = false;
    s_SurfaceCameraRay = true;
    s_OceanSkip = 0u;

    // How wide to blur what's seen through frosted glass, in pixels (FrostBlur.hlsl): the spread
    // over the distance behind the glass, as wide as it looks from the camera; the sky behind
    // frosted glass, what that comes to far away: the spread itself, as an angle. (As wide as the
    // blur goes, before 2026-11-12: through slightly rough glass the far trees blurred a pixel or
    // two and the sky beside them 64, the blur across then down turning the difference into
    // vertical streaks, worst under the sun; 2026-11-11: "horrific bug in frost blur".
    // LIGHTING_TEST_FROSTED_SKY_WIDEST: as before.)
    const float pixelAngle = 2.0 * cam.tanHalfFovY / g_Const.viewportSize.y;
    const float frostSky = (g_Const.testFlags & LIGHTING_TEST_FROSTED_SKY_WIDEST) != 0 ? c_MaxFrost : frostSpread / pixelAngle;
    float frost = traced.found ? (frostSpread * travelled - frostSpreadAt) / max(travelled * pixelAngle, 1e-6)
                               : (frostSpread > 0 ? frostSky : 0.0);
    u_Frost[pixel] = FrostSteadied(pixel, frost >= 0.5 ? min(frost, c_MaxFrost) : 0.0);

    // The sky seen in a mirror or through glass: the way the ray left and how far along the pixel's
    // ray the first bend was; negative when the ray went through glass or water (DlssInputs gives
    // DLSS-RR that surface instead of the sky: the glint on an Ocean is on the water, not far away).
    // (xyz: the way scaled by its share, FogOverPixel's weight for that fog.)
    // (None for the first glass or water's mirror: the reflection layer adds the fog along it, so that
    // it's built up over frames with the rest of the reflection; FogOverPixel's, added after, showed
    // the far waves' facets catching the fog's glow a frame at a time: blocks shimmering towards the
    // sun, 2026-11-01. The way through glass out to the sky is still FogOverPixel's: none there
    // left the smoke and fog behind a window out of the sky seen through it, 2026-11-03.)
    // Through glass, all of it: as where a surface shows through the glass, whose fog and smoke
    // dim the whole pixel, its reflection too, so the two match (2026-11-03: the floor's
    // outline showed through smoke behind glass). What the glass lets through was the share before,
    // but the sky's light in the pixel is already dimmed by the glass, so smoke behind tinted glass
    // was half see-through against the sky; the sky's share of the pixel's light still left it a
    // little see-through, and a step where the floor began.
    const float throughShare = !insideGlass && !traced.found && any(skyLight > 0.0) ? 1.0 : 0.0;
    const float3 skyAway = insideGlass ? (glassMirror.w != 0.0 ? 0.0 : mirrorAway * mirrorShare) : rayDir * throughShare;
    // (w also where a surface was found, xyz 0 there: particles drawn on screen stop at the first bend,
    // beyond which the rays show them, P6. The sky's readers look at it only where there's no surface.)
    // (A surface seen through glass alone, out of it: xyz the way the ray last went, unit, so the fog,
    // smoke and particles behind the glass are taken along the same way as where the sky shows
    // there; FogMirrorDistance, which finds a mirror's bend, put the bend anywhere along a ray only
    // slightly bent by glass: the smoke over the floor seen through glass came out thinner and offset
    // from the smoke over the sky beside it, 2026-11-03.)
    const float3 surfaceAway = glassCount > 0 && mirrorCount == 0 && !insideGlass ? rayDir : 0.0;
    u_SkyRay[pixel] = bendCount > 0 ? float4(traced.found ? surfaceAway : skyAway, glassCount > 0 ? -firstBend : firstBend) : 0;
    // (w: 2 where the surface found is inside water or solid glass, seen through its surface: the path
    // tracer's paths from it take the Water's Underwater Bounces, PTInitialSampling.hlsl; 1 elsewhere.)
    u_GlassReflection[pixel] = float4(min(glassReflection, 65504.0), insideGlass && traced.found ? 2 : 1);
    // (w: the reflection's spread, negative: not a width yet. The reflection layer's Combine makes it one, in pixels and
    // positive, where it hands the reflection to the blur.)
    u_FrostSun[pixel] = float4(min(frostSun, 65504.0), -frostReflect);
    u_GlassMirror[pixel] = glassMirror;
    if (glassMirror.w < 0.0)
        u_MirrorWater[pixel] = mirrorWater;
    if (!traced.found)
    {
        u_GBufferPosition[pixel] = 0;
        u_GBufferNormal[pixel] = 0;
        u_GBufferDiffuse[pixel] = 0;
        u_GBufferSpecular[pixel] = 0;
        // The sky's motion as a direction, and through water to nothing the water surface's (NoSurfaceMotion, as DLSS-RR
        // has been told since 2026-10-17). Zero before 2026-12-13: RayDenoiser and FSR, which take these, held the sea's
        // waves and the sun's glint in place on screen while the camera moved, and smeared them across their histories
        // (2026-12-13: the starting project's sea "a lot of motion blur when moving around"). The depth stays the
        // sky's (z: no change). LIGHTING_TEST2_SKY_STILL: zero, as before.
        {
            float onSurface;
            const float2 skyMotion = NoSurfaceMotion(pixel, float2(pixel) + 0.5 + g_Const.pixelJitter, onSurface);
            u_MotionVectors[pixel] = float4((g_Const.testFlags2 & LIGHTING_TEST2_SKY_STILL) != 0 ? float2(0.0, 0.0) : skyMotion, 0.0, glassWas);
        }
        u_Lighting[pixel] = float4(min(seen, 65504.0), 1);
        u_ViewZ[pixel] = c_SkyViewZ;
        u_DlssNormalRoughness[pixel] = 0;
        u_DiffuseLighting[pixel] = 0;
        u_SpecularLighting[pixel] = 0;
        OwnLightsStoreNone(pixel, false);   // (no light here)
        return;
    }

    SurfaceHit hit = traced.hit;
    // Where the surface appears to the camera: straight along the primary ray, as far as the
    // light travelled (behind the mirror, after a replacement). Depth and motion use this, so
    // the denoisers follow the reflected image; lighting uses the real position.
    float3 apparentPos = cam.position + dir * travelled;

    PathSurface surface = PathEmptySurface();
    surface.worldPos = hit.position;
    surface.viewDepth = dot(apparentPos - cam.position, cam.forward);
    surface.normal = hit.shadingNormal;
    surface.geoNormal = hit.smoothNormal;   // (the surface light treats as real: SceneAccess.hlsli)
    surface.lift = hit.lift;
    surface.viewDir = -rayDir;
    surface.emissive = 0;
    surface.material.diffuseAlbedo = hit.material.diffuseAlbedo * throughput;   // tinted by the mirrors
    surface.material.diffuseTransmission = hit.diffuseTransmission * throughput;
    surface.material.specularF0 = hit.material.specularF0 * throughput;
    surface.material.roughness = BrdfRoughness(hit.material.roughness);   // stored as shaded (0: a mirror): the denoisers see what we shade
    // (The coat dims with what mirrors or glass in front let through, as the rest does, but keeps
    // its colour: an approximation.)
    surface.material.coat = BrdfIsFibre(hit.coat) ? hit.coat : hit.coat * saturate(Luminance(throughput));   // (cloth's and hair cards' mark, kept whole)
    surface.material.coatRoughness = BrdfRoughness(hit.coatRoughness) * (BrdfIsHair(hit.coat) ? saturate(Luminance(throughput)) : 1.0);   // (hair cards: how strong a highlight)
    surface.primary = 1;   // (as the G-buffer's surfaces read back: LoadSurfaceFromGBuffer)

    // (A strand of hair, decision 0029: the point on its axis, facing the camera across the way it runs, which is steadier
    // from pixel to pixel than its tube's sides; rays of the plain passes leave from outside it, `lift`.)
    const bool hair = hit.hair;
    if (hair)
    {
        surface.worldPos = hit.position - hit.geometryNormal * (hit.frontFace ? 0.5 : -0.5) * hit.transmissionDistance;
        const float3 facing = surface.viewDir - hit.transmission * dot(surface.viewDir, hit.transmission);
        surface.normal = surface.geoNormal = dot(facing, facing) > 1e-8 ? normalize(facing) : surface.viewDir;
        surface.lift = hit.transmissionDistance * 1.05;
        surface.material.diffuseTransmission = 0.0;
    }

    u_GBufferPosition[pixel] = float4(surface.worldPos, surface.viewDepth);
    u_GBufferNormal[pixel] = PackGBufferNormal(surface.normal, surface.lift, surface.material.roughness);
    u_GBufferDiffuse[pixel] = uint4(PackDiffuse(surface.material.diffuseAlbedo, surface.material.diffuseTransmission), PackNormal(surface.viewDir));
    // (Skin, decision 0027: marked for its own pass, SkinLight.hlsl, with how far its light spreads. Not where all of
    // that is within a pixel: too far away to see, a plain surface looks the same.)
    const float skinReach = max(hit.transmission.r, max(hit.transmission.g, hit.transmission.b));
    const bool skin = hit.skin && hit.frontFace && skinReach > SKIN_MIN_DISTANCE
        && 8.0 * skinReach > 2.0 * travelled * cam.tanHalfFovY / g_Const.viewportSize.y;
    u_GBufferSpecular[pixel] = uint4(hair ? PackSpecularHair(surface.material.specularF0, hit.transmission, hit.transmissionDistance, hit.scattering.x, hit.scattering.y)
        : skin ? PackSpecularSkin(surface.material.specularF0, hit.transmission)
        : PackSpecular(surface.material.specularF0, surface.material.coat, surface.material.coatRoughness), PackNormal(surface.geoNormal));
    u_Lighting[pixel] = float4(min(seen, 65504.0), 1);   // stay finite in 16-bit float
    u_ViewZ[pixel] = surface.viewDepth;
    // The denoiser rebuilds positions from depth, so it sees the reflected surface where it
    // appears, behind the mirrors and glass; give it the normal that surface has there (turned back
    // through each mirror and bend), or it would mistake the reflection for motion.
    const float3 apparentNormal = normalize(mul(toCamera, surface.normal));
    // (With a clear coat, the denoisers are told a roughness between the base's and the coat's, by
    // how much coat: a full lacquer's sharp reflections aren't blurred as the paint under it.)
    // (Cloth's sheen and hair's highlights have nothing sharp in them, whatever their roughness: fully rough to them.)
    const float denoiserRoughness = BrdfIsFibre(surface.material.coat) ? 1.0
        : lerp(surface.material.roughness, surface.material.coatRoughness, surface.material.coat);
    // The normal and the roughness as they are (world-space normal, w linear roughness): DLSS Ray Reconstruction's
    // guide, and RayDenoiser's.
    u_DlssNormalRoughness[pixel] = float4(apparentNormal, denoiserRoughness);
    u_DiffuseLighting[pixel] = 0;    // filled by the lighting passes
    u_SpecularLighting[pixel] = 0;

    // Motion such that previous position = integer pixel + motion.xy,
    // and previous linear depth = current depth + motion.z. Both the camera and the surface may
    // have moved (an instance being dragged): project where the surface was last frame. Seen
    // through mirrors or glass, the surface's own motion isn't followed (only the camera's).
    float3 prevApparentPos = bendCount == 0 ? apparentPos + (traced.prevPosition - hit.position) : apparentPos;
    float prevDepth;
    float3 prevScreen = ProjectToPreviousFrame(prevApparentPos, prevDepth);
    // Measured from where the ray actually went (the jittered point), so the motion is the surface's
    // and the camera's alone, without the jitter (as DLSS-RR expects).
    float3 motion = float3(prevScreen.xy - 0.5 - float2(pixel) - g_Const.pixelJitter, prevDepth - surface.viewDepth);
    if (prevDepth <= 0)
        motion = float3(-1e4, -1e4, 0);   // behind the previous camera: no history (fits in 16-bit float)
    u_MotionVectors[pixel] = float4(motion, glassWas);

    if (lean)
    {
        OwnLightsStoreNone(pixel, false);
        return;
    }
    if (pickLight)
        PickPixelLight(pixel, surface);
}

// Each pixel's direct light picked (OwnLights.hlsli) for the surface the camera's pass found. In that pass (the
// compute version, and RayGen) or in one of its own after it, from the G-buffer (RayGenLights): split off on
// 2026-12-16 because, inside the camera's pass, everything it holds was kept across every ray the pass traced
// (Nsight: up to 3.4 KB a pixel, half the GPU's warp slots unused; Camera Ray and Material Only cost 1.09 ms of
// 2.82 on Zero-Day at Native on an RTX 4070 Super).
void PickPixelLight(uint2 pixel, PathSurface surface)
{
    s_RayLiftNormal = surface.geoNormal;   // (its BRDF rays from the smooth surface: Bridge.hlsli)
    s_RayLift = surface.lift;
    // No BRDF ray from a rough surface (2026-11-13, LightingParameters.h: about 0.9 ms of the pass on
    // the RTX 5050; LIGHTING_TEST2_DI_BRDF_EVERYWHERE: from every surface). The count goes into the
    // samples' weights, so the light stays right on average either way.
    const bool noBrdfRay = (g_Const.testFlags2 & LIGHTING_TEST2_DI_BRDF_EVERYWHERE) == 0 && (surface.material.roughness > DI_BRDF_RAY_MAX_ROUGHNESS || BrdfIsFibre(surface.material.coat))
        && !(surface.material.coat > 0.01);
    OwnCandidates candidates = OwnCandidatesFromSettings();
    if (noBrdfRay)
        candidates.rays = 0;
    // (Its shadow ray, and its BRDF ray in PathTraceRayForLocalLight, settle leaf edges from the
    // micromaps; LIGHTING_TEST2_DI_FIRST_RAYS_EXACT: from the leaves' materials.)
    s_VisibilityFromMicromaps = (g_Const.testFlags2 & LIGHTING_TEST2_DI_FIRST_RAYS_EXACT) == 0;
    // (The choice goes straight to DirectShade.hlsl, in our own image.)
    OwnLightsStore(pixel, false, OwnLightsChoose(pixel, surface, candidates, 1u));
    s_VisibilityFromMicromaps = false;
    s_RayLift = 0;
}

// The light picking's own pass: the surface read back from the G-buffer the camera's pass wrote (sky and nothing
// found: that pass already stored no light).
void GBufferPickLight(uint2 pixel)
{
    if (any(pixel >= uint2(g_Const.viewportSize)) || u_GBufferPosition[pixel].w <= 0)
        return;
    PickPixelLight(pixel, LoadSurfaceFromGBuffer(int2(pixel), false));
}

#endif // RAY_LIGHTING_GBUFFER_COMMON_HLSLI

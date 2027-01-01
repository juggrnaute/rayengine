// RayEngine - the reflection layer (sharp reflections step 2; 2026-10-15: smooth white
// paint's reflection came out soft next to the reference's crisp one).
//
// A surface with a mirror lobe (roughness below 0.05: paint, a clear coat; BrdfMirror.h) shows two
// things in each pixel: its own colour, lit as any surface, and what its mirror sees. Before, the
// second came only from the path tracer's random paths through the mirror (half of them at best:
// BrdfPrimaryReflectFloor), whose light at the surface they reached was one noisy sample, so the
// denoiser blurred the reflected scene. Smooth metals didn't have the problem: the camera's ray
// follows their mirror (primary surface replacement, GBufferInitial.hlsl) and the surface it finds
// is lit by the direct light pass like any surface on screen. This layer does the same for what any
// mirror lobe sees, keeping the surface itself where it is:
//   Build: the mirror's ray from each such pixel, to the surface it meets (the same ray and the same
//     surface the path tracer's mirror bounce meets: TraceBounceRay), written as a second G-buffer, with
//     motion vectors (it moves on screen as its reflection, behind the mirror); what the mirror shows
//     directly (its emission, or the sky, the sun's disc and the Point and Spot lights' spheres) kept
//     aside.
//   Then the direct light pass on it (DirectShade.hlsl's ReflectionLayer entry, its G-buffer bound in
//     place of the main one): each pixel's lights picked and shaded for that frame alone, nothing
//     reused from other frames or other pixels.
//   Combine: both, times the mirror's reflectance and what glass and fog on the way let through,
//     added to the pixel: what it shows directly to the light seen directly (no denoising needed),
//     its lighting to the specular light, at the reflection's distance (the denoisers move it with
//     the camera as a reflection).
// The path tracer then leaves out what the layer counts: everything its mirror bounce meets directly, and
// the direct light at the surface it reaches (PathTracer.hlsli). The light past that (bounce light on
// the reflected surface) still comes from its paths.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces sky

#include "lighting/PathTracer.hlsli"
#include "lighting/FogOverPixel.hlsli"   // (the far fog's light, for the fog in water's mirror)
#include "lighting/Denoising.hlsli"
#include "particles/ParticleShapes.hlsli"
#include "sky/SkyDetail.hlsli"
#include "lighting/OwnLights.hlsli"

// Glass and water seen first (2026-11-01; GBufferCommon, u_GlassMirror): where the camera's
// ray went through such a surface first, the layer traces that surface's mirror instead of the
// G-buffer surface's (which is what's seen through it): its normal, from the camera's ray at its
// distance, and its reflectance. False: none here.
bool GlassMirror(uint2 pixel, float3 primaryDir, out float3 position, out float3 normal, out float3 reflectance, out bool sunDisc,
    out float3 incoming, out float apparent)
{
    const GlassMirrorInfo glass = ReadGlassMirror(pixel);
    position = 0.0;
    normal = 0.0;
    reflectance = 0.0;
    sunDisc = true;
    incoming = primaryDir;
    apparent = 0.0;
    if (!glass.found)
        return false;
    // (Seen in a mirror: where it really is and the way the turned ray met it, u_MirrorWater.)
    if (glass.inMirror)
    {
        const float4 real = u_MirrorWater[pixel];
        position = real.xyz;
        incoming = UnpackMirrorWaterDirection(real.w);
    }
    else
        position = g_Const.camera.position + primaryDir * glass.distance;
    apparent = glass.distance;
    normal = glass.normal;
    reflectance = glass.reflectance;
    sunDisc = !glass.simulated;   // (the simulated sea: its glitter standing for the disc)
    return true;
}

// The fog's light along the mirror of the first glass or water the camera looks through, from
// `origin` out to `distance` (`toSky`: the ray leaves the scene, the glow round the sun too): the far
// fog's way (FogDistantLight, FogSunGlow), without shadows or Point and Spot lights, and smooth from
// one pixel to the next. Here rather than in the composite (FogOverPixel, where a mirror shows the
// sky) so DLSS-RR builds it up over frames with the rest of the reflection: added after, a frame at a
// time, the far waves catching the sunset's glow shimmered in blocks (2026-11-01). It was
// also the costlier way: six shadow rays a pixel.
float3 FogInGlassMirror(float3 origin, float3 dir, float distance, bool toSky)
{
    if (g_Const.fog.enabled == 0)
        return 0.0;
    float3 light = FogDistantLight(origin, dir, 0.0, distance);
    if (toSky)
        light += FogSunGlow(origin, dir, distance);
    return light;
}

// Smoke seen in the mirror (2026-11-02: "smoke in mirrors, that one is important"): the smoke's
// volume along the mirror ray, from `origin` out to `distance`, lit by the fog's grid as the camera's
// smoke is (FogOverPixel's SmokeAlongRay), each pixel's march starting at its own place this frame.
// Nothing (and no cost past a box test) where the ray misses the smoke's box.
SmokeOverRay SmokeInMirror(uint2 pixel, float3 origin, float3 dir, float distance)
{
    if ((g_Const.testFlags & LIGHTING_TEST_NO_SMOKE_IN_MIRRORS) != 0)
    {
        SmokeOverRay none;
        none.light = 0.0;
        none.through = 1.0;
        none.middle = 0.0;
        return none;
    }
    const float2 noiseAt = float2(pixel) + 5.588238 * float(g_Const.frameIndex % 64u);
    const float jitter = frac(52.9829189 * frac(dot(noiseAt, float2(0.06711056, 0.00583715))) + 0.25);
    return SmokeAlongRay(origin, dir, distance, jitter);
}

// Where the primary ray went for this pixel this frame (with DLSS-RR's jitter).
float3 PrimaryRayDirection(uint2 pixel)
{
    const CameraConstants cam = g_Const.camera;
    const float2 uv = (float2(pixel) + 0.5 + g_Const.pixelJitter) / g_Const.viewportSize;
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
}

// No light on the layer here.
void StoreNoLayerLight(uint2 pixel)
{
    OwnLightsStoreNone(pixel, true);
}

void ClearLayer(uint2 pixel)
{
    u_LayerGBufferPosition[pixel] = 0;
    u_LayerGBufferNormal[pixel] = 0;
    u_LayerGBufferDiffuse[pixel] = 0;
    u_LayerGBufferSpecular[pixel] = 0;
    u_LayerMotionVectors[pixel] = 0;
    u_LayerThrough[pixel] = 0;
    StoreNoLayerLight(pixel);
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void Build(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    u_LayerSeen[pixel] = 0;

    // The surface as every pass reads it (the G-buffer's), so the mirror direction is the path tracer's own.
    // (Within the bounce limit, as the path tracer and the reference: what the mirror shows takes one
    // bounce, the light on what it shows a second.)
    const uint maxDepth = g_Const.own.pathMaxDepth;   // 
    const PathSurface surface = PathGetGBufferSurface(pixel, false);
    const float3 primaryDir = PrimaryRayDirection(pixel);
    float3 dir, reflectance;
    float3 glassPosition, glassNormal;
    bool sunDisc;
    float3 glassIncoming;
    float glassApparent;
    const bool glass = GlassMirror(pixel, primaryDir, glassPosition, glassNormal, reflectance, sunDisc, glassIncoming, glassApparent);
    if (glass)
        dir = reflect(glassIncoming, glassNormal);
    if (maxDepth < 2 || (glass ? dot(dir, glassNormal) <= 0.0
                               : !PathIsSurfaceValid(surface) || !BrdfMirrorDirection(ToBrdfSurface(surface), dir, reflectance)))
    {
        ClearLayer(pixel);
        return;
    }

    // (LIGHTING_TEST2_NO_LAMPS_FIRST_GLASS, a measurement: glass and water here show no lamps.)
    const bool lamps = !glass || (g_Const.testFlags2 & LIGHTING_TEST2_NO_LAMPS_FIRST_GLASS) == 0;

    RayDesc ray;
    ray.Origin = glass ? OffsetRayOrigin(glassPosition, glassNormal) : SurfaceRayOrigin(surface, dir);
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = 1.0e30;
    // Through the water (2026-11-10, about 1.5 ms of 7 over the sea, the look hardly changed):
    // water never reflects other water, its own next waves included.
    PathRayPayload payload = (PathRayPayload)0;
    payload.glass = 1.0;
    payload.transmittance = 1.0;
    if ((g_Const.testFlags & LIGHTING_TEST_LAYER_NO_TRACE) == 0)   // (a measurement: every ray to the sky)
        payload = TraceBounceRay(ray, false, (g_Const.testFlags & LIGHTING_TEST_REFLECTION_SEES_WATER) != 0 ? 0xFFu : RAY_MASK_NOT_WATER);
    if (!PathIsValidHit(payload) && (g_Const.testFlags & LIGHTING_TEST_LAYER_PLAIN_SKY) != 0)
    {
        // (A measurement: the sky's colour alone.)
        ClearLayer(pixel);
        u_LayerSeen[pixel] = float4(SanitizeRadiance(reflectance * (SkyEnvironmentRadiance(dir) + (sunDisc ? SunDrawnRadiance(g_Const.sun, dir) : 0.0))), 1.0);
        return;
    }
    if (!PathIsValidHit(payload))
    {
        // The sky, the sun's disc and the lights' spheres (as the path tracer's mirror bounce counted them).
        // (Sharp clouds, as the camera sees them: a reflection in still water shows them clearly.)
        const float3 disc = sunDisc ? SunDrawnRadiance(g_Const.sun, dir) : 0.0;
        // (And the Sky shader's detail, its stars, behind the clouds: a mirror shows them as the camera sees them.)
        const float pixelAngle = RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y);
        const float3 clearSky = CloudsOn() ? ClearSkyRadiance(dir) : SkyEnvironmentRadiance(dir);
        const float3 behind = clearSky + disc + SkyDetailRadiance(dir, clearSky, pixelAngle, g_Const.sun.direction, g_Const.sun.irradiance);
        const float3 sky = CloudsOn()
            ? SkyWithClouds(ray.Origin, dir, pixelAngle, behind, g_Const.sun.direction, g_Const.sun.irradiance)
            : behind;
        // (Sharp particles in front of what it mirrors: P6.)
        const ParticlesOnRay particles = ParticlesAlong(ray.Origin, dir, 1.0e30);
        float3 seen = sky * payload.transmittance * particles.through + particles.light * payload.glass;
        if (lamps)
            seen += LocalLightsInMirror(ray.Origin, dir, 1.0e30, true) * payload.glass;
        if (glass)
            seen += FogInGlassMirror(ray.Origin, dir, 1.0e4, true) * payload.glass * particles.through;
        const SmokeOverRay smoke = SmokeInMirror(pixel, ray.Origin, dir, 1.0e4);
        seen = seen * smoke.through + smoke.light * payload.glass;
        ClearLayer(pixel);
        u_LayerSeen[pixel] = float4(SanitizeRadiance(reflectance * seen), 1.0);   // (reflected already: a sun glint stays in half precision)
        return;
    }

    PathSurface layer = SurfaceFromHit(payload, ray);
    // Its emission (through glass and fog; as the path tracer counted it), and the lights' spheres in front of it.
    const ParticlesOnRay particles = ParticlesAlong(ray.Origin, dir, payload.hitT);   // (sharp particles in front of it: P6)
    float3 seen = particles.light * payload.glass;
    if (lamps)
        seen += LocalLightsInMirror(ray.Origin, dir, payload.hitT, true) * payload.glass;
    if (lamps && any(layer.emissive > 0))
        seen += EmissionAtHit(payload, layer) * particles.through;
    if (glass)
        seen += FogInGlassMirror(ray.Origin, dir, payload.hitT, false) * payload.glass;
    const SmokeOverRay smoke = SmokeInMirror(pixel, ray.Origin, dir, payload.hitT);
    seen = seen * smoke.through + smoke.light * payload.glass;
    u_LayerSeen[pixel] = float4(SanitizeRadiance(reflectance * seen), 1.0);
    if (maxDepth < 3)
    {
        // (No light on it within the bounce limit: what it shows directly only.)
        u_LayerGBufferPosition[pixel] = 0;
        u_LayerGBufferNormal[pixel] = 0;
        u_LayerGBufferDiffuse[pixel] = 0;
        u_LayerGBufferSpecular[pixel] = 0;
        u_LayerMotionVectors[pixel] = 0;
        u_LayerThrough[pixel] = 0;
        StoreNoLayerLight(pixel);
        return;
    }
    u_LayerThrough[pixel] = float4(payload.transmittance * particles.through * smoke.through, min(payload.hitT, 65504.0));

    // Where it appears to the camera: along the primary ray, as far as the light travelled (behind
    // the mirror). Depth and motion use this, as primary surface replacement does.
    const CameraConstants cam = g_Const.camera;
    // (The glass's or water's own distance: water behind a window, #365, or in a mirror is past the first bend.)
    const float travelled = glass ? glassApparent : surface.viewDepth / max(dot(primaryDir, cam.forward), 1e-4);
    const float3 apparentPos = cam.position + primaryDir * (travelled + payload.hitT);
    layer.viewDepth = dot(apparentPos - cam.position, cam.forward);
    layer.emissive = 0;
    layer.arrivalTint = 1;   // (the glass on the way is applied by Combine)
    layer.primary = 1;       // (as it reads back from its G-buffer)

    u_LayerGBufferPosition[pixel] = float4(layer.worldPos, layer.viewDepth);
    u_LayerGBufferNormal[pixel] = PackGBufferNormal(layer.normal, layer.lift, layer.material.roughness);
    u_LayerGBufferDiffuse[pixel] = uint4(PackDiffuse(layer.material.diffuseAlbedo, layer.material.diffuseTransmission), PackNormal(layer.viewDir));
    u_LayerGBufferSpecular[pixel] = uint4(PackSpecular(layer.material.specularF0, layer.material.coat, layer.material.coatRoughness),
        PackNormal(layer.geoNormal));

    // Motion (previous pixel = this pixel + motion.xy; previous depth = depth +
    // motion.z): where the apparent point was last frame, the mirror and what it reflects taken as
    // still (only the camera's motion followed), as for replaced mirrors.
    float prevDepth;
    const float3 prevScreen = ProjectToPreviousFrame(apparentPos, prevDepth);
    float3 motion = float3(prevScreen.xy - 0.5 - float2(pixel) - g_Const.pixelJitter, prevDepth - layer.viewDepth);
    if (prevDepth <= 0)
        motion = float3(-1e4, -1e4, 0);
    u_LayerMotionVectors[pixel] = float4(motion, 0);

    // Direct light's first candidates for it.
    s_RayLiftNormal = layer.geoNormal;   // (its BRDF rays from the smooth surface: Bridge.hlsli)
    s_RayLift = layer.lift;
    // No BRDF ray, no visibility ray: 2.5 ms of 7.3 by a wooded shore, not seen (the shade pass checks).
    const bool noRays = (g_Const.testFlags & LIGHTING_TEST_LAYER_CANDIDATE_RAYS) == 0;
    OwnCandidates candidates = OwnCandidatesFromSettings();
    if (noRays)
    {
        candidates.rays = 0;
        candidates.check = 0;
    }
    // (Straight to DirectShade.hlsl, in our own image.)
    OwnLightsStore(pixel, true, OwnLightsChoose(pixel, layer, candidates, 2u));
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void Combine(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    const float4 seen = u_LayerSeen[pixel];
    if (seen.a <= 0.0)
        return;   // (no mirror lobe here)
    const PathSurface surface = PathGetGBufferSurface(pixel, false);
    float3 dir, reflectance;
    float3 glassPosition, glassNormal;
    bool sunDisc;
    float3 glassIncoming;
    float glassApparent;
    const bool glass = GlassMirror(pixel, PrimaryRayDirection(pixel), glassPosition, glassNormal, reflectance, sunDisc, glassIncoming, glassApparent);
    if (!glass && (!PathIsSurfaceValid(surface) || !BrdfMirrorDirection(ToBrdfSurface(surface), dir, reflectance)))
        return;

    // Frosted glass seen first: what it shows directly (a lamp, the sky) is blurred on its own after the denoiser, as
    // wide as the glass spreads a reflection of something that far from it (FrostBlur.hlsl, ReflectAcross), not added
    // here. Added here it was blurred with what's seen through the glass, as wide as that is far behind it: a lamp's
    // reflection a soft disc over a far room, cut out where a post stood just behind the pane (2026-12-20).
    // Its width in rendered pixels, in u_FrostSun's w (positive: handed over). Under a pixel wide, it stays here:
    // sharp, it wants the denoiser's anti-aliasing. LIGHTING_TEST2_FROST_REFLECTION_WITH_GLASS: always here, as before.
    bool handed = false;
    if (glass && g_Const.debugView == 0 && (g_Const.testFlags2 & LIGHTING_TEST2_FROST_REFLECTION_WITH_GLASS) == 0)
    {
        const float4 frostSun = u_FrostSun[pixel];
        if (frostSun.a < 0.0 && !ReadGlassMirror(pixel).inMirror)
        {
            const float pixelAngle = 2.0 * g_Const.camera.tanHalfFovY / g_Const.viewportSize.y;
            const float away = u_LayerThrough[pixel].a;   // (to what it mirrors; 0: the sky)
            const float width = min(away > 0.0 ? -frostSun.a * away / max((glassApparent + away) * pixelAngle, 1e-6)
                                               : -frostSun.a / pixelAngle, 64.0);   // (GBufferCommon's c_MaxFrost)
            if (width >= 1.0)
            {
                u_FrostSun[pixel] = float4(frostSun.rgb, width);
                handed = true;
            }
        }
    }

    // What it shows directly (reflected already): with the light seen directly, crisp as it is.
    const float4 lighting = u_Lighting[pixel];
    const float3 shown = handed ? 0.0 : seen.rgb;
    u_Lighting[pixel] = float4(min(lighting.rgb + shown, 65504.0), lighting.a);

    // Its lighting: specular light, for the denoisers, at the reflection's distance.
    const float4 through = u_LayerThrough[pixel];
    if (through.a <= 0.0)
        return;   // (the sky: nothing lit)
    const float3 light = SanitizeRadiance(u_LayerLight[pixel].rgb) * through.rgb * reflectance;
    if (!PathIsSurfaceValid(surface))
    {
        // (Glass or water over nothing, as deep water: no surface to carry it to the denoisers, so with
        // the light seen directly. DLSS-RR denoises it there too.)
        u_Lighting[pixel] = float4(min(lighting.rgb + shown + light, 65504.0), lighting.a);
        return;
    }
    float3 diffFactor, specFactor;
    GetMaterialFactors(surface, diffFactor, specFactor);
    const float4 specular = u_SpecularLighting[pixel];
    const float3 added = SanitizeRadiance(light / max(specFactor, 1e-4));
    // One hit distance per pixel for the denoisers: the reflection's, by the share of the specular
    // light it brings (a glossy base under a mirror coat, highlights from lights keep theirs).
    const float share = Luminance(added) / max(Luminance(added) + Luminance(specular.rgb), 1e-6);
    const float distance = specular.w > 0.0 ? lerp(specular.w, through.a, share) : through.a;
    u_SpecularLighting[pixel] = float4(SanitizeRadiance(specular.rgb + added), distance);
}

// RayEngine - the images DLSS Ray Reconstruction denoises from (docs/plans/dlss-rr.md, step R2),
// made from what the direct light pass and the path tracer wrote: diffuse and specular light apart,
// divided by the surface's reflectance. DLSS-RR takes all the light together plus guides: the
// diffuse and specular reflectance (the factors the light was divided by, MaterialFactors), world-space normals with roughness, hardware depth, the specular hit
// distance, and motion vectors. Sky pixels get the guide's defaults.
//
// And the fog in front of each pixel, as DLSS-RR's transparency layer (premultiplied colour, alpha
// the blend): it isn't denoised, only smoothed and anti-aliased with the image, which composites it
// exactly as fog composites (behind x (1 - alpha) + colour). Taken along the same jittered ray as
// the surface, so its edges resolve with the surfaces' (added after DLSS-RR it flickered there).
// What glass and water in front of the surface reflect (the sky, the sun's glint on the waves) goes
// in the same layer, added to its colour: it lies on the water, in front of the surface the guides
// describe, so as part of the noisy light DLSS-RR took the glints for noise and blurred them into a
// bright smear that never settled (2026-10-18).
//
// !!! NOTHING NOISY GOES IN THAT LAYER. DLSS-RR doesn't denoise it: noise in it reaches the screen untouched, while RayDenoiser,
// which has no such layer, cleans the same light and looks better than it should. It happened (found 2026-12-31): lamps mirrored in
// the far side of bottles (Bistro's bar) were in it from 2026-10-18, and DLSS took the blame. GRAIN WITH DLSS IN GLASS, WATER OR
// FOG THAT RAYDENOISER CLEANS UP: LOOK HERE FIRST. Still in it: the fog, water's glitter, the sky mirrored in glass past the first.
// The story: docs/plans/denoiser-plugins.md, "Nothing noisy in the transparency layer".
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#pragma pack_matrix(row_major)

#include "Bridge.hlsli"
#define FOG_OVER_PIXEL_OVER_FRAMES 1   // (DLSS-RR smooths the fog's layer over frames: the mirror's fog lit at shifting points)
#include "lighting/FogOverPixel.hlsli"
#include "DenoiserParameters.h"
#include "Denoising.hlsli"

#include "lighting/SpecularMotion.hlsli"   // (PreviousPixelOfDirection, NoSurfaceMotion)

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;

    // Emission and what's seen through mirrors and the sky: not reflected light, the same for both;
    // less what glass and water in front reflect, which goes in the transparency layer.
    const float3 glassReflection = SanitizeRadiance(u_GlassReflection[pixel].rgb);
    const float3 seen = max(SanitizeRadiance(u_Lighting[pixel].rgb) - glassReflection, 0.0);

    PathSurface surface = PathGetGBufferSurface(pixel, false);
    const float2 at = float2(pixel) + 0.5 + g_Const.pixelJitter;   // where the primary ray went
    const FogOverPixelResult fogged = FogOverPixel(at, surface);
    // (The water's reflection dimmed by the fog in front, as the fog dims what's behind it: the fog up
    // to the water is nearly all the fog up to what's under it.)
    u_DlssFogLayer[pixel] = float4(SanitizeRadiance(fogged.light + glassReflection * fogged.transmittance),
        saturate(1.0 - fogged.transmittance));   // (nothing broken into its history)
    if (!PathIsSurfaceValid(surface))
    {
        // (Through glass or water to nothing, the surface's depth and motion, not the sky's: SpecularMotion.hlsli's
        // NoSurfaceMotion, shared with the motion vectors the G-buffer writes for RayDenoiser and FSR.)
        const CameraConstants cam = g_Const.camera;
        float onSurface;
        const float2 motion = NoSurfaceMotion(pixel, at, onSurface);
        float depth = 1.0;                                          // the far plane
        if (onSurface > 0.0)
        {
            const float2 uv = at / g_Const.viewportSize;
            const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
            const float3 dir = normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
            depth = DenoiserHardwareDepth(onSurface * max(dot(dir, cam.forward), 1e-4));
        }
        u_DlssColor[pixel] = float4(seen, 1.0);
        u_DlssDiffuseAlbedo[pixel] = float4(0.5, 0.5, 0.5, 1.0);   // the guide's default for the sky
        u_DlssSpecularAlbedo[pixel] = 0.0;
        u_DlssNormalRoughness[pixel] = 0.0;
        u_DlssDepth[pixel] = depth;
        u_DlssSpecularHitDistance[pixel] = 65504.0;                 // "FP16_MAX for sky pixels"
        u_DlssMotionVectors[pixel] = motion;
        u_DlssSpecularMotionVectors[pixel] = motion;
        return;
    }

    float3 diffFactor, specFactor;
    GetMaterialFactors(surface, diffFactor, specFactor);
    const float4 diffuse = u_DiffuseLighting[pixel];
    const float4 specular = u_SpecularLighting[pixel];
    const float3 color = seen + SanitizeRadiance(diffuse.rgb) * diffFactor + SanitizeRadiance(specular.rgb) * specFactor;

    u_DlssColor[pixel] = float4(color, 1.0);
    u_DlssDiffuseAlbedo[pixel] = float4(diffFactor, 1.0);
    u_DlssSpecularAlbedo[pixel] = float4(specFactor, 1.0);
    // (Its normal and roughness, the reflected surface's seen through mirrors: written by the G-buffer
    // pass, GBufferCommon.hlsli, as they are. Not unpacked from a packed image:
    // read back through its UAV that image came back zeros.)
    u_DlssDepth[pixel] = DenoiserHardwareDepth(u_ViewZ[pixel]);
    u_DlssSpecularHitDistance[pixel] = specular.w > 0.0 ? min(specular.w, 65504.0) : 65504.0;
    u_DlssMotionVectors[pixel] = u_MotionVectors[pixel].xy;
    // Glass or water seen first, over a floor (the shallow sea; u_GlassMirror): the G-buffer, and so
    // every guide above, is the floor seen through it, but where the water mostly reflects, what the
    // pixel shows (the sky and the shore in its waves) lies on the water, mirror-sharp. Told it was a
    // rough sandy floor, DLSS-RR followed the floor's motion and smoothed it as rough light: right
    // still, the history thrown away in motion and the waves' raw shimmer let through (the author,
    // 2026-11-11: "maybe it's not the end of the world that we get aliasing on water if AA can clean
    // it up... but DLSS is getting confused"; as the fog in the water's mirror was, 2026-11-01). So by
    // the water's share of the light (its Fresnel reflectance, doubled: half or more, all of it): its
    // own motion (the camera's, from where the ray met it) and reflectance, and from half, its depth,
    // normal (the one its reflection mirrors by) and smoothness. The colour itself is unchanged.
    // LIGHTING_TEST_WATER_DLSS_AS_FLOOR: the floor throughout, as before, to compare.
    const GlassMirrorInfo glassMirror = ReadGlassMirror(pixel);
    if (glassMirror.found && (g_Const.testFlags & LIGHTING_TEST_WATER_DLSS_AS_FLOOR) == 0)
    {
        const CameraConstants now = g_Const.camera;
        const float2 nowUv = at / g_Const.viewportSize;
        const float2 nowNdc = float2(nowUv.x * 2.0 - 1.0, 1.0 - nowUv.y * 2.0);
        const float3 ray = normalize(now.forward + nowNdc.x * now.tanHalfFovY * now.aspect * now.right + nowNdc.y * now.tanHalfFovY * now.up);
        const float toWater = glassMirror.distance;
        const float reflectance = glassMirror.reflectance;
        // (The sea by its share; other glass, a window above all, all or nothing: blended, a pane
        // reflecting 5 to 10% moved the trees seen through it a tenth or more as if they were on the
        // pane: strafing past a window, the DLSS motion view showed them moving far more than the
        // same trees beside it, and their edges broke up (2026-11-11; #364 had only been tried
        // on the open sea). A window keeps what's behind it unless it mostly reflects.)
        const float waterShare = glassMirror.simulated ? saturate(2.0 * reflectance) : (2.0 * reflectance >= 0.5 ? 1.0 : 0.0);
        float prevDepth;
        const float3 prevScreen = ProjectToPreviousFrame(now.position + ray * toWater, prevDepth);
        if (prevDepth > 0.0 && toWater > 0.0)
            u_DlssMotionVectors[pixel] = lerp(u_MotionVectors[pixel].xy, prevScreen.xy - at, waterShare);
        u_DlssSpecularAlbedo[pixel] = float4(lerp(specFactor, reflectance.xxx, waterShare), 1.0);
        if (waterShare >= 0.5 && toWater > 0.0)
        {
            u_DlssDepth[pixel] = DenoiserHardwareDepth(toWater * max(dot(ray, now.forward), 1e-4));
            u_DlssNormalRoughness[pixel] = float4(glassMirror.normal, 0.0);
        }
    }

    // The reflection's own motion (sharp reflections; 2026-10-15), DLSS-RR's specular motion
    // vectors: what a pixel reflects appears behind its surface, along the primary ray, as far again
    // as the reflection's distance (as replaced mirrors and the reflection layer place it), so it
    // moves as a point there would; one reflecting the sky, as a direction. The surface and what it
    // reflects taken as still (the camera's motion only). No reflection: the surface's own motion.
    const CameraConstants cam = g_Const.camera;
    const float2 uv = at / g_Const.viewportSize;
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 dir = normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
    float2 specularMotion = u_MotionVectors[pixel].xy;
    const float hit = specular.w;
    if (hit >= 65504.0 || !isfinite(hit))
    {
        bool valid;
        const float2 previous = PreviousPixelOfDirection(dir, valid);
        specularMotion = valid ? previous - at : float2(-1e4, -1e4);
    }
    else if (hit > 0.0)
    {
        // Glass or water seen first (u_GlassMirror) reflects from the glass, not from
        // what lies behind it: its distance is u_SkyRay.w's.
        const float travelled = glassMirror.found ? glassMirror.distance
                                                               : surface.viewDepth / max(dot(dir, cam.forward), 1e-4);
        float prevDepth;
        const float3 prevScreen = ProjectToPreviousFrame(cam.position + dir * (travelled + hit), prevDepth);
        specularMotion = prevDepth > 0.0 ? prevScreen.xy - at : float2(-1e4, -1e4);
    }
    u_DlssSpecularMotionVectors[pixel] = specularMotion;
}

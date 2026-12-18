// RayEngine - direct light, shaded from the light each pixel chose this frame, in one pass
// (LIGHT_PICKING_PLAIN).
//
// The pass before (the camera's, or the reflection layer's) chose one light for each surface from
// fresh candidates and left it in our own image (OwnLights.hlsli). Here a ray finds how much of
// that light gets through (nothing in shadow, coloured behind glass) and the result is written for
// the denoiser, split into diffuse and specular and divided by the surface's reflectance. Used on
// frames when direct light has no reuse over time or from neighbours, where two passes
// between choosing and shading would do nothing but carry the choice across.
//
// The shading itself is what SpatialShade.hlsl does after its reuse: the same picture.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "lighting/Bridge.hlsli"
#include "lighting/OwnLights.hlsli"
#include "lighting/Denoising.hlsli"

// `layer`: the reflection layer's (ReflectionLayer.hlsl): its G-buffer and its choice, and its
// light written whole (not split or divided: ReflectionLayer's Combine adds it, reflected).
void DirectShade(uint2 pixel, bool layer)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    s_ReflectionLayer = layer;

    PathSurface surface = PathGetGBufferSurface(pixel, false);
    float3 diffuse = 0, specular = 0;
    float hitDistance = 0;

    uint lightIndex;
    float2 uv;
    float inverseChance;
    if (PathIsSurfaceValid(surface) && OwnLightsLoad(pixel, layer, lightIndex, uv, inverseChance))
    {
        PathLightInfo light = PathLoadLightInfo(lightIndex, false);
        PathLightSample lightSample = PathSampleListedLight(light, surface, uv);

#ifndef RAY_TRANSMITTANCE_BY_PIPELINE
        s_ShadowBlocker = SHADOW_BLOCKER_NONE;   // (thick fog stops the light before any ray is traced)
#endif
        // What gets through: 0 in shadow, coloured behind glass.
        const float3 transmittance = lightSample.solidAnglePdf > 0 ? SurfaceTransmittance(surface, lightSample.position) : 0.0;
#ifndef RAY_TRANSMITTANCE_BY_PIPELINE
        // (Whether what stopped the light moved this frame: its instance's place now against last frame's, the
        // motion vectors' own record. For RayDenoiser, which can't tell a shadow that moved from noise by looking
        // (Frame.hlsl, "The moving-caster rule"). Only the surface's own choice; an object that bends without
        // moving (grass in wind, a skinned character standing) doesn't count: its instance stays put.)
        if (!layer && lightSample.solidAnglePdf > 0 && s_ShadowBlocker != SHADOW_BLOCKER_NONE)
        {
            // (Not a swaying plant (GPU_INSTANCE_LEANS): the Lean moves its whole instance a little every frame in
            // wind, so every pixel in a leaning tree's shade was marked and its history cut every frame: grain under
            // the trees and in their canopy below Native, none in open sun (2026-12-18). The rule was meant to
            // leave out what bends without going anywhere (above); the Lean came later.)
            const GpuInstance blocker = t_Instances[s_ShadowBlocker];
            const float3x4 moved = blocker.transform - blocker.prevTransform;
            const float3 by = abs(moved[0].xyz) + abs(moved[1].xyz) + abs(moved[2].xyz);
            const float3 to = abs(float3(moved[0].w, moved[1].w, moved[2].w));
            if ((blocker.flags & GPU_INSTANCE_LEANS) == 0u &&
                (max(by.x, max(by.y, by.z)) > 1e-5 || max(to.x, max(to.y, to.z)) > 1e-4))
            {
                uint4 choice = u_DirectChoice[pixel];
                choice.w = 1u;
                u_DirectChoice[pixel] = choice;
            }
        }
#endif

        float3 toLight = lightSample.position - surface.worldPos;
        // (The denoisers' hit distance is capped at half precision's largest; the direction uses the
        // real distance: the sun's and the sky's samples are 100 km away.)
        const float lightDistance = length(toLight);
        hitDistance = min(lightDistance, DENOISER_HALF_MAX);
        if (any(transmittance > 0))
        {
            float3 L = toLight / max(lightDistance, 1e-6);
            float3 diffBrdf, specBrdf;
            EvaluateBrdfTimesCosSplit(surface, L, diffBrdf, specBrdf);
            if (lightSample.sky != 0)
            {
                // (The sky: only direct light's share of the reflection lobes; bounce light's rays
                // bring the rest. The same split as the score the light was chosen by.)
                float3 byLights, bySampling;
                SkyLightSplit(surface, L, byLights, bySampling);
                specBrdf = max(byLights - diffBrdf, 0.0);
            }
            float3 incoming = lightSample.radiance * transmittance / lightSample.solidAnglePdf * inverseChance;
            diffuse = diffBrdf * incoming;
            specular = specBrdf * incoming;
        }
    }

    if (layer)
    {
        u_LayerLight[pixel] = float4(SanitizeRadiance(diffuse + specular), 1.0);
        return;
    }
    if (PathIsSurfaceValid(surface))
    {
        float3 diffFactor, specFactor;
        GetMaterialFactors(surface, diffFactor, specFactor);
        u_DiffuseLighting[pixel] = float4(SanitizeRadiance(diffuse / diffFactor), hitDistance);
        u_SpecularLighting[pixel] = float4(SanitizeRadiance(specular / specFactor), hitDistance);
    }
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID) { DirectShade(pixel, false); }

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void ReflectionLayer(uint2 pixel : SV_DispatchThreadID) { DirectShade(pixel, true); }

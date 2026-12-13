// RayEngine - the shading models (decision 0004): the engine's half of the surface contract. A
// shader's SurfaceOutput goes in; what the lighting reads comes out (Donut's MaterialSample: the
// diffuse albedo, specular F0, roughness and emission that the BRDF, the lighting, the denoisers and the
// reference all use). The same for every shader, which keeps the lighting consistent.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SURFACE_SHADING_HLSLI
#define RAY_SURFACE_SHADING_HLSLI

#include <donut/shaders/scene_material.hlsli>
#include "surface/Surface.hlsli"
#include "surface/Transparent.hlsli"

// Standard: metal/rough PBR, as glTF defines it (and as Donut's EvaluateSceneMaterial did before
// the shaders, exactly: non-metals reflect F0 = 0.08 x specular, 4% at the default 0.5, and their
// diffuse colour is what's left; metals reflect their base colour and have none).
MaterialSample ShadeStandard(SurfaceOutput o)
{
    MaterialSample result = DefaultMaterialSample();
    const float3 dielectricF0 = 0.08 * o.specular;
    result.baseColor = o.baseColor;
    result.metalness = o.metallic;
    result.roughness = o.roughness;
    result.hasMetalRoughParams = true;
    result.diffuseAlbedo = lerp(o.baseColor * (1.0 - dielectricF0), 0.0, o.metallic);
    result.specularF0 = lerp(dielectricF0, o.baseColor, o.metallic);
    result.emissiveColor = o.emission;
    result.geometryNormal = o.normal;
    result.shadingNormal = o.normal;
    result.opacity = saturate(o.opacity);
    result.occlusion = 1.0;
    return result;
}

// Translucent: a thin surface (leaves, paper, cloth, a lampshade): Standard's reflection without
// metals, plus light from behind coming through, coloured by `transmission`. What comes through is
// taken from the diffuse reflection, so the two never add up to more than the light that arrives:
// the base colour is scaled down by the transmission's strongest channel.
MaterialSample ShadeTranslucent(SurfaceOutput o)
{
    SurfaceOutput opaque = o;
    opaque.metallic = 0.0;
    MaterialSample result = ShadeStandard(opaque);
    const float3 through = saturate(o.transmission);
    const float3 dielectricF0 = 0.08 * o.specular;
    result.diffuseAlbedo = o.baseColor * (1.0 - dielectricF0) * (1.0 - max(through.r, max(through.g, through.b)));
    return result;
}

// The reflectance of a clear surface head-on, from its index of refraction (4% for glass at 1.5).
float TransparentF0(float ior)
{
    const float r = (ior - 1.0) / (ior + 1.0);
    return r * r;
}

// Transparent: glass, water, ice. No diffuse colour at all: the light either reflects (Fresnel,
// from the index of refraction) or goes through, bent and tinted (SurfaceHit's transparent part:
// the reference path tracer follows it exactly; real time follows smooth glass as a filter, S5b).
// What's here is the reflection, which real time uses where it treats the glass as a surface
// (past the last glass it follows, or with primary surface replacement off), with SurfaceDiffuseTransmission's glow from
// behind.
MaterialSample ShadeTransparent(SurfaceOutput o)
{
    MaterialSample result = DefaultMaterialSample();
    result.baseColor = 0.0;
    result.metalness = 0.0;
    result.roughness = o.roughness;
    result.hasMetalRoughParams = true;
    result.diffuseAlbedo = 0.0;
    result.specularF0 = TransparentF0(max(o.ior, 1.0));
    result.emissiveColor = o.emission;
    result.geometryNormal = o.normal;
    result.shadingNormal = o.normal;
    result.opacity = 1.0;
    result.occlusion = 1.0;
    return result;
}

MaterialSample ShadeSurface(uint shadingModel, SurfaceOutput o)
{
    switch (shadingModel)
    {
    case SHADING_MODEL_TRANSPARENT:
        return ShadeTransparent(o);
    case SHADING_MODEL_TRANSLUCENT:
        return ShadeTranslucent(o);
    case SHADING_MODEL_STANDARD:
    default:
        return ShadeStandard(o);
    }
}

// The light from behind a surface comes through (BrdfSurface.diffuseTransmission): Translucent's
// transmission, less what the surface reflects head-on; none for every other model but
// Transparent, where real time uses it as glass treated as a surface (light from behind glows
// through, spread out; the reference path tracer bends it properly instead).
float3 SurfaceDiffuseTransmission(uint shadingModel, SurfaceOutput o)
{
    if (shadingModel == SHADING_MODEL_TRANSPARENT)
        return saturate(o.transmission) * (1.0 - TransparentF0(max(o.ior, 1.0)));
    if (shadingModel != SHADING_MODEL_TRANSLUCENT)
        return 0.0;
    return saturate(o.transmission) * (1.0 - 0.08 * o.specular);
}

#endif // RAY_SURFACE_SHADING_HLSLI

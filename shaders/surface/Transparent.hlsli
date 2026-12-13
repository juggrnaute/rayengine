// RayEngine - the Transparent shading model's shared parts (glass, water, ice; master shaders S5):
// Fresnel's law, and which glass the real-time renderer treats as a see-through filter.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SURFACE_TRANSPARENT_HLSLI
#define RAY_SURFACE_TRANSPARENT_HLSLI

// How much unpolarised light reflects at a smooth boundary. cosI: the cosine between the incoming
// light and the normal on its side (0 to 1); eta: the far side's index over this side's.
float DielectricFresnel(float cosI, float eta)
{
    const float sin2T = (1 - cosI * cosI) / (eta * eta);
    if (sin2T >= 1)
        return 1;   // total internal reflection
    const float cosT = sqrt(1 - sin2T);
    const float rs = (cosI - eta * cosT) / (cosI + eta * cosT);
    const float rp = (eta * cosI - cosT) / (eta * cosI + cosT);
    return 0.5 * (rs * rs + rp * rp);
}

// A thin sheet reflects from both its surfaces (light bouncing between them included).
float ThinSheetReflectance(float reflectance)
{
    return 2 * reflectance / (1 + reflectance);
}

// Real time (S5b, docs/research/transparency.md): glass is a see-through filter. The camera
// follows its bent ray to what's behind (transmission primary surface replacement), and shadow
// rays and the path tracer's bounce rays go straight through it, tinted. Frosted (rough) glass the same,
// with what the camera sees through it blurred afterwards (S5c, FrostBlur.hlsl): by this much
// spread (radians) per glass surface the ray passes, times roughness squared (GGX's alpha), over
// the distance behind it. Tuned by eye against the reference path tracer.
static const float c_FrostSpread = 1.0;

// The fade per metre inside a solid Transparent object: `transmission` is the colour light has
// after `distance` metres (Beer-Lambert).
float3 TransparentAbsorption(float3 transmission, float distance)
{
    return -log(max(transmission, 1e-4)) / max(distance, 1e-4);
}

#endif // RAY_SURFACE_TRANSPARENT_HLSLI

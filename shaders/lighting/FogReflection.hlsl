// RayEngine - the fog seen in reflections (fog follow-ups, item 5; 2026-10-15): the light a
// glossy surface reflects from the fog between it and what it reflects, added to its specular light
// before the denoiser. Once per pixel:
//   a direction drawn from the surface's GGX lobe (or its mirror direction: BrdfMirror.h), and one
//     ray along it to what it reflects;
//   the fog on that segment (FogAlongRay): the sun's light in six steps spaced closer near the
//     surface, each with its own shadow ray, and each Point and Spot light's (no shadows);
//   past Max Distance, for a ray that leaves the scene, the far fog's light (FogDistantLight);
//   weighed as the sample it is (BRDF x cosine / its chance), then demodulated as the
//     specular light is.
// The dimming of what the surface reflects by the same fog is done where that light is found
// (TraceLightTransmittance, the path tracer's bounces). Mirrors seen through the camera's own fog grid
// get their fog in the composite (FogOverPixel.hlsli). Single scattering, as the grid.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "lighting/PathTracer.hlsli"
#include "lighting/Denoising.hlsli"
#include "lighting/FogOverPixel.hlsli"

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.viewportSize)) || g_Const.fog.enabled == 0 || g_Const.fogGrid == 0)
        return;
    // Half the pixels each frame, in a checkerboard that swaps every frame, each counting double:
    // half the cost; the denoisers' blending over frames and neighbours fills the rest in.
    if (((pixel.x + pixel.y + g_Const.frameIndex) & 1u) != 0)
        return;
    const PathSurface surface = PathGetGBufferSurface(pixel, false);
    if (!PathIsSurfaceValid(surface))
        return;
    const BrdfSurface s = ToBrdfSurface(surface);
    // Rough surfaces reflect the fog as a blur that the fog's own glow on them already looks like:
    // skipped (most of the cost goes there). From roughness 0.4 (2026-10-19, was 0.6: a forest's
    // leaves and grass at 0.55 ran it on nearly every pixel, 1.4 ms at 1080p); a clear coat
    // smoother than that still reflects it.
    if (BrdfIsFibre(s.coat))   // (a sheen or hair's highlights, not a reflection)
        return;
    if (s.roughness > 0.4 && (s.coat <= 0.0 || s.coatRoughness > 0.4))
        return;
    RandomState rng = RandomStart(pixel, g_Const.frameIndex, 31);

    // A direction from the surface's specular lobes alone (the base's and the coat's, each by its
    // share): drawn from all of them, a glossy non-metal's sharp reflection got a direction near it
    // only now and then, with a huge weight, which the denoisers threw away (2026-10-15:
    // "I have to crank roughness past 0.1 to see it").
    const BrdfLobeChances lobes = BrdfLobes(s);
    const float lobeTotal = lobes.coat + lobes.specular;
    if (!(lobeTotal > 0.0))
        return;
    float3 t, b;
    ConstructONB(s.normal, t, b);
    const bool fromCoat = RandomNext(rng) * lobeTotal < lobes.coat;
    const float3 hLocal = ImportanceSampleGGX(float2(RandomNext(rng), RandomNext(rng)), fromCoat ? s.coatRoughness : s.roughness);
    // The lobe's weight (BRDF x cosine / chance): a mirror's reflectance over the mirror lobes'
    // share (BrdfMirror.h), or a spread lobe's GGX over its pdf.
    float3 weight;
    float3 dir;
    if (BrdfIsMirror(fromCoat ? s.coatRoughness : s.roughness))
    {
        dir = reflect(-s.viewDir, s.normal);
        const float share = BrdfMirrorChance(lobes.specular, s.roughness, lobes.coat, s.coatRoughness) / lobeTotal;
        weight = BrdfMirrorReflectance(s.specularF0, s.roughness, s.coat, s.coatRoughness, dot(s.normal, s.viewDir)) / max(share, 1e-6);
    }
    else
    {
        dir = reflect(-s.viewDir, normalize(t * hLocal.x + b * hLocal.y + s.normal * hLocal.z));
        const float pdf = (lobes.coat * (lobes.coat > 0.0 ? BrdfGgxPdfFor(s, dir, s.coatRoughness) : 0.0) + lobes.specular * BrdfGgxPdf(s, dir)) / lobeTotal;
        if (!(pdf > 0.0))
            return;
        float3 diffuseBrdf, specularBrdf;
        BrdfEvaluateTimesCosSplit(s, dir, diffuseBrdf, specularBrdf);
        weight = specularBrdf / pdf;
    }
    if (dot(dir, s.normal) <= 0.0 || dot(dir, s.geoNormal) <= 0.0 || all(weight <= 0.0))
        return;

    // What it reflects, and the fog in between.
    RayDesc ray;
    ray.Origin = SurfaceRayOrigin(surface, dir);
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = 1.0e30;
    const PathRayPayload hit = TraceBounceRay(ray, true);   // (what it reflects only stops the fog: leaf edges from the micromaps)
    const bool escaped = !PathIsValidHit(hit);
    const float distance = escaped ? 1.0e4 : hit.hitT;
    const FogConstants fog = g_Const.fog;
    const float nearEnd = min(distance, fog.maxDistance);
    float3 light = FogAlongRay(ray.Origin, dir, nearEnd, RandomNext(rng));
    if (distance > nearEnd)
        light += FogDistantLight(ray.Origin, dir, nearEnd, distance);   // (past Max Distance: to the sky, or to what's far away)
    if (escaped)
        light += FogSunGlow(ray.Origin, dir, distance);   // (a low sun's glow, reflected in a wet road)
    light *= hit.glass;   // (glass on the way; the fog's own dimming is in the steps)

    // As the GGX sample it is, demodulated as the specular light is (Composite multiplies back).
    float3 diffFactor, specFactor;
    GetMaterialFactors(surface, diffFactor, specFactor);
    const float3 reflected = 2.0 * weight * light;   // (x2: half the pixels)
    const float4 specular = u_SpecularLighting[pixel];
    u_SpecularLighting[pixel] = float4(specular.rgb + SanitizeRadiance(reflected / max(specFactor, 1e-4)), specular.w);
}

// RayEngine - RayDenoiser's inputs from the renderer's images, one pixel's: Renderer.hlsl's Gather stores them for
// Frame.hlsl's Pack, and Frame.hlsl's fused Pack makes them itself (docs/plans/raydenoiser-engine.md, "Speed: the
// list"). The file that includes this declares the images: t_Noisy, t_GBufferDiffuse, t_GBufferNormal, t_ViewZ,
// t_Motion, t_GBufferSpecular, t_DiffuseLighting, t_SpecularLighting, t_DiffuseFactor, t_SpecularFactor,
// t_SpecularMotion. Read as the training captures stored them (src/ViewerCapture.cpp on the research branch).
// Copyright (c) 2026 RayEngine contributors.

// p: the rendered pixel; outputPixel: an output pixel that shows it (the composite is at the output's size);
// pixelAngle: a rendered pixel's height as an angle, radians. glassInFactor: the reflectance of glass or water seen
// first added to the factors (false: the check, as before 2026-12-13). parts: the eight float4s a pixel of
// RayDenoiserTemporal::Inputs.
void GatherParts(uint2 p, uint2 outputPixel, float pixelAngle, bool glassInFactor, out float4 parts[8])
{
    const uint4 diffuse = t_GBufferDiffuse[p];
    const float3 albedo = float3(f16tof32(diffuse.x), f16tof32(diffuse.x >> 16), f16tof32(diffuse.y));
    const float3 n = t_GBufferNormal[p].xyz;
    const float length = abs(n.x) + abs(n.y) + abs(n.z);
    const float3 normal = length > 0.0 ? normalize(n) : float3(0.0, 0.0, 0.0);
    // (Eight float4s a pixel (RayDenoiserTemporal::Inputs), the first five: the noisy light and depth; the albedo and the roughness; the
    // normal and the diffuse hit distance; the motion and the specular hit distance; the F0. The roughness, the two hit
    // distances and the F0 for option surface_inputs, as features.py makes them: the hit distance log(1 + metres) / 7,
    // held to 1 km.)
    const uint4 specular = t_GBufferSpecular[p];
    const float3 f0 = float3(f16tof32(specular.x), f16tof32(specular.x >> 16), f16tof32(specular.y));
    const float hitDiffuse = log(1.0 + clamp(t_DiffuseLighting[p].w, 0.0, 1000.0)) / 7.0;
    const float hitSpecular = log(1.0 + clamp(t_SpecularLighting[p].w, 0.0, 1000.0)) / 7.0;
    // (Parts 5 to 7, option demod (features.py's demodulated, the research branch): the reflected light over its
    // reflectance R = the two factors' sum, a mean of the two noisy lights weighted by their factors; R times the fog's
    // transmittance; and the rest of the picture, what's left once L x R x T is taken off (the camera light and the
    // fog's own), so the picture comes back exactly.)
    const float3 picture = t_Noisy[outputPixel].rgb;
    const float3 noisyDiffuse = max(t_DiffuseLighting[p].rgb, 0.0);
    const float3 noisySpecular = max(t_SpecularLighting[p].rgb, 0.0);
    const float4 diffuseFactor = t_DiffuseFactor[p];
    const float3 df = saturate(diffuseFactor.rgb);
    const float through = saturate(diffuseFactor.w);
    const float4 specularFactor = t_SpecularFactor[p];
    const float3 sf = saturate(specularFactor.rgb);
    const float3 reflected = min(noisyDiffuse * df + noisySpecular * sf, 65504.0);
    // (Water or glass seen first: its reflection is part of the specular light, but the factors are the surface's behind
    // it, the seabed's: next to nothing (0.01 each, their floor) in deep water. The bright reflection divided by them
    // came to tens of times the light beside it, and the network spread some of it onto the leaves in front, multiplied
    // back by their albedo: trees glowing lime over the lake (2026-12-13). So what the water reflects (w,
    // Composite.hlsl) joins R: the light over all the pixel reflects. Multiplied back by the same R: the picture is
    // unchanged.)
    const float glass = glassInFactor ? saturate(specularFactor.w) : 0.0;
    const float3 r = df + sf + glass;
    const float eps = 1e-3;
    const float3 light = (reflected + eps * 0.5 * (noisyDiffuse + noisySpecular)) / (r + eps);
    const float3 rest = max(min(picture, 65504.0) - light * r * through, 0.0);
    // (Option footprint_inputs (features.py's footprint, the research branch), in parts 5 and 6's w: a reflection off a
    // surface of roughness r spreads over a cone of half-angle about r^2, so what it shows, hit metres beyond, is blurred
    // over hit x tan(r^2) metres seen from depth + hit away, in rendered pixels; and the diffuse light's hit distance over
    // the view depth. Both log(1 + x) / 7, held to 1000 for the first layer's 8-bit range.)
    const float z = max(t_ViewZ[p], 1e-3);
    const float roughness = saturate(t_GBufferNormal[p].w);
    const float specularHit = clamp(t_SpecularLighting[p].w, 0.0, 1000.0);
    const float diffuseHit = clamp(t_DiffuseLighting[p].w, 0.0, 1000.0);
    const float blur = specularHit * tan(min(roughness * roughness, 1.4)) / (z + specularHit) / max(pixelAngle, 1e-6);
    float footprintBlur = log(1.0 + min(blur, 1000.0)) / 7.0;
    float footprintDiffuse = log(1.0 + min(diffuseHit / z, 1000.0)) / 7.0;
    footprintBlur = isfinite(footprintBlur) ? footprintBlur : 0.0;
    footprintDiffuse = isfinite(footprintDiffuse) ? footprintDiffuse : 0.0;
    // (Option specular_history (features.py's "specular", the research branch), in part 4's w: the specular share of the
    // reflected light, luminance(specular factor) over the two factors' sum; in part 7's w: the reflection's motion as
    // two halves (pixels: half precision holds them to well under a pixel at any motion that stays on screen).)
    const float lumD = dot(df, float3(0.2126, 0.7152, 0.0722));
    const float lumS = dot(sf, float3(0.2126, 0.7152, 0.0722));
    const float specularShare = saturate(lumS / (lumD + lumS + 1e-3));
    const float2 specularMotion = t_SpecularMotion[p];
    const uint packedMotion = f32tof16(clamp(specularMotion.x, -60000.0, 60000.0)) |
                              (f32tof16(clamp(specularMotion.y, -60000.0, 60000.0)) << 16);
    parts[0] = float4(picture, t_ViewZ[p]);
    parts[1] = float4(albedo, t_GBufferNormal[p].w);
    parts[2] = float4(normal, isfinite(hitDiffuse) ? hitDiffuse : 0.0);
    parts[3] = float4(t_Motion[p].xyz, isfinite(hitSpecular) ? hitSpecular : 0.0);
    parts[4] = float4(f0, specularShare);
    parts[5] = float4(min(light, 65504.0), footprintBlur);
    parts[6] = float4(min(r * through, 2.0), footprintDiffuse);
    parts[7] = float4(rest, asfloat(packedMotion));
}

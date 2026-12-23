// RayEngine - the lighting passes' bridge to the scene: the G-buffer, lights, materials and visibility, as
// the light picking (OwnLights.hlsli) and the path tracer (PathTracer.hlsli) ask for them.
//
// Lights: every emissive triangle is a TriangleLight, emitting on both sides.
// Materials: Lambert diffuse plus GGX specular (shaders/Brdf.hlsli, shared with the reference).
// Lights are static for now, so light indices are identical across frames.
// the path tracer's extra bridge functions (the path tracer) live in PathTracer.hlsli.
//
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_BRIDGE_HLSLI
#define RAY_LIGHTING_BRIDGE_HLSLI

#pragma pack_matrix(row_major)

#include "LightingParameters.h"
#include "SceneAccess.hlsli"
#include "Brdf.hlsli"
#include "Sun.hlsli"
#include "LocalLights.h"
#include "LightPick.h"
#include "SkyParameters.h"
#include "SkinCurve.h"
#include "HairPack.h"
#include "lighting/Random.hlsli"

// ---- Resources (shared by all the lighting passes) -------------------------------------
// t0-t2, t17, s0 and the bindless tables come from SceneAccess.hlsli.
ConstantBuffer<LightingConstants> g_Const          : register(b0);
StructuredBuffer<TriangleLight> t_Lights         : register(t4);
StructuredBuffer<uint> t_GeometryInstanceToLight : register(t6);
StructuredBuffer<uint> t_LightRemap              : register(t13);  // new -> old numbers, then old -> new (LightRemap.h)
Texture2D<float4> t_PrevGBufferPosition          : register(t7);   // xyz world position, w linear depth (<= 0: empty)
Texture2D<float4> t_PrevGBufferNormal            : register(t8);   // xyz shading normal, w roughness
Texture2D<uint4> t_PrevGBufferDiffuse            : register(t9);   // diffuse albedo and transmission (six halves, PackDiffuse), w view direction (octahedral, packed)
Texture2D<uint4> t_PrevGBufferSpecular           : register(t10);  // rgb specular F0 and Clear Coat (PackSpecular), w geometry normal (octahedral, packed)

RWTexture2D<float4> u_GBufferPosition            : register(u1);
RWTexture2D<float4> u_GBufferNormal              : register(u2);
RWTexture2D<uint4> u_GBufferDiffuse              : register(u3);
RWTexture2D<uint4> u_GBufferSpecular             : register(u4);
RWTexture2D<float4> u_MotionVectors              : register(u5);   // xy: pixel offset to previous frame, z: depth change
RWTexture2D<float4> u_Lighting                   : register(u6);   // HDR: emission and sky seen directly (not denoised)
RWTexture2D<float4> u_Output                     : register(u7);   // linear light (alpha 0: a debug view's own values), for the post pass

// The denoisers' guides and signals. Lighting is stored "demodulated": divided by the surface's
// diffuse or specular reflectance, so a denoiser blurs light, not texture detail.
RWTexture2D<float>  u_ViewZ                      : register(u9);   // linear depth; sky is far beyond the denoising range
RWTexture2D<float4> u_DiffuseLighting            : register(u11);  // noisy demodulated diffuse radiance, w = hit distance
RWTexture2D<float4> u_SpecularLighting           : register(u12);  // noisy demodulated specular radiance, w = hit distance

// The froxel fog (fog spike F2, src/render/FogPass.h): light gathered (rgb) and transmittance (a)
// from the camera to each slice of a camera-aligned grid; read by the composite.
Texture3D<float4>   t_FogIntegrated              : register(t14);
// DLSS Ray Reconstruction (docs/plans/dlss-rr.md): its inputs, written by DlssInputs.hlsl, and its output.
RWTexture2D<float4> u_DlssColor                  : register(u13);  // the noisy light, all of it (emission, diffuse, specular)
RWTexture2D<float4> u_DlssDiffuseAlbedo          : register(u14);
RWTexture2D<float4> u_DlssSpecularAlbedo         : register(u15);  // the GGX lobe's average reflectance for this view
RWTexture2D<float4> u_DlssNormalRoughness        : register(u16);  // world-space shading normal, w linear roughness
RWTexture2D<float>  u_DlssDepth                  : register(u17);  // hardware depth (DenoiserParameters.h)
RWTexture2D<float>  u_DlssSpecularHitDistance    : register(u18);
RWTexture2D<float2> u_DlssMotionVectors          : register(u19);  // pixels to last frame's position, the sky's too
Texture2D<float4>   t_DlssOutput                 : register(t15);
RWTexture2D<float4> u_DlssFogLayer               : register(u23);
RWTexture2D<float2> u_DlssSpecularMotionVectors  : register(u37);  // where what each pixel reflects was last frame (its reflection's motion)
// Frosted glass (S5c): how wide to blur what a pixel shows through it (pixels; 0: none), the
// composite's linear colour, and the blur's halfway image (FrostBlur.hlsl).
RWTexture2D<float>  u_Frost                      : register(u24);
RWTexture2D<float4> u_CompositeLinear            : register(u25);
RWTexture2D<float4> u_FrostTemp                  : register(u26);  // frosted glass's blur between its passes (FrostBlur.hlsl): rgb the first pass's, a the mask //  // the fog: rgb the light it adds, a how much it hides (1 - transmittance)
SamplerState        s_FogLinear                  : register(s1);
// Picking lights by power (lights and sky L3): the light list's running power totals (LightPower.hlsl,
// LightPick.h).
StructuredBuffer<float> t_LightCdf               : register(t18);
// The sky seen in a mirror or through glass (fog in reflections): the direction the camera's ray
// finally leaves in (xyz), and how far along the pixel's own ray its first mirror or glass is (w;
// 0: the sky seen directly, or a surface found). The composite's fog follows it (FogOverPixel).
RWTexture2D<float4> u_SkyRay                     : register(u28);
// What the glass and water the camera's ray went through reflect straight back (the sky, the sun's
// glint, lights), already in u_Lighting: DLSS-RR gets it as part of its transparency layer instead
// of its noisy light, as it lies on the water in front of what the guides describe (DlssInputs).
RWTexture2D<float4> u_GlassReflection            : register(u38);
// The sun through frosted glass, as the glow the glass spreads it into: added after the frosted
// blur (FrostBlur.hlsl), not blurred with the rest (GBufferInitial).
RWTexture2D<float4> u_FrostSun                   : register(u39);
// Frosted glass's blur width and how often the pixel was glass, over the frames a still camera has held (GBufferCommon's
// FrostSteadied): x the width, y the share of frames frosted, z 1 once written (0 after a clear: no history).
RWTexture2D<float4> u_FrostHistory               : register(u45);
// Glass and water seen first (2026-11-01): where the camera's ray went through a glass or water
// surface whose reflection the reflection layer lights, its lit surfaces included, instead of the
// G-buffer surface's (ReflectionLayer.hlsl): the first one, or water seen through a window whose
// faint reflection matters less (2026-11-11, GBufferCommon). Float32: x, y its normal (octahedral),
// z how much of the pixel it reflects (negative: the simulated sea), w how far along the camera's
// straight ray it is (0: none here; negative: seen in a mirror, as far as the light travelled, its real
// place in u_MirrorWater). PackGlassMirror and ReadGlassMirror.
RWTexture2D<float4> u_GlassMirror                : register(u40);
// Water or glass seen in a mirror (2026-11-11), where u_GlassMirror's distance is negative: where it
// really is (xyz) and the way the camera's ray, turned by the mirror, met it (w: octahedral, two
// halves). Written and read only there. The reflection layer traces its reflection from there, as
// for the water seen directly (2026-11-11: noisy water in mirrors; "buffer it is").
RWTexture2D<float4> u_MirrorWater                : register(u41);
// The far fog's sun weights for the plain sky, at every FOG_FAR_WEIGHT_STEPth pixel each way
// (lighting/FogFarWeights.hlsl writes it each frame; FogOverPixel reads between its points). x: from
// the grid's end to 10 km; y: from the camera (the Sun Glow's).
RWTexture2D<float2> u_FogFarWeights              : register(u42);
// The light factors (Composite.hlsl, for RayDenoiser's option demod; the research branch's capture writes the same
// images): what the noisy diffuse and specular light are multiplied by to make the picture (each surface's
// reflectance less what it reflects at that angle: GetMaterialFactors), and in the diffuse one's w the fog's
// transmittance. The picture is (camera light + diffuse x its factor + specular x its factor) x transmittance + the
// fog's light.
RWTexture2D<float4> u_CaptureDiffuseFactor       : register(u47);
RWTexture2D<float4> u_CaptureSpecularFactor      : register(u48);
// Where what each pixel reflects was on screen last frame (SpecularMotion.hlsli, written by Composite.hlsl), for
// RayDenoiser's option specular_history: its history fetched a second time along it. (-1e4, -1e4): not on screen.
RWTexture2D<float2> u_SpecularMotion             : register(u49);

float2 GlassMirrorOct(float3 n)
{
    const float2 p = n.xy / (abs(n.x) + abs(n.y) + abs(n.z));
    return n.z >= 0.0 ? p : (1.0 - abs(p.yx)) * float2(p.x >= 0.0 ? 1.0 : -1.0, p.y >= 0.0 ? 1.0 : -1.0);
}

float3 GlassMirrorDirection(float2 p)
{
    float3 n = float3(p.x, p.y, 1.0 - abs(p.x) - abs(p.y));
    const float t = max(-n.z, 0.0);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}

float4 PackGlassMirror(float3 normal, float signedReflectance, float distance, bool inMirror = false)
{
    return float4(GlassMirrorOct(normalize(normal)), signedReflectance, max(distance, 1e-4) * (inMirror ? -1.0 : 1.0));
}

float PackMirrorWaterDirection(float3 dir)
{
    const float2 p = GlassMirrorOct(normalize(dir)) * 0.5 + 0.5;
    return asfloat(f32tof16(p.x) | (f32tof16(p.y) << 16));
}

float3 UnpackMirrorWaterDirection(float packed)
{
    const uint bits = asuint(packed);
    return GlassMirrorDirection(float2(f16tof32(bits & 0xFFFFu), f16tof32(bits >> 16)) * 2.0 - 1.0);
}

struct GlassMirrorInfo
{
    bool found;
    bool inMirror;       // seen in a mirror: its real place and way in u_MirrorWater
    float3 normal;       // the normal its reflection mirrors the camera's ray by
    float reflectance;   // how much of the pixel it reflects (what lies in front of it taken off)
    bool simulated;      // the simulated sea (its glitter standing for the sun's disc)
    float distance;      // metres along the camera's ray
};

GlassMirrorInfo ReadGlassMirror(uint2 pixel)
{
    const float4 g = u_GlassMirror[pixel];
    GlassMirrorInfo info;
    info.found = g.w != 0.0 && g.z != 0.0;
    info.inMirror = g.w < 0.0;
    info.normal = info.found ? GlassMirrorDirection(g.xy) : float3(0.0, 1.0, 0.0);
    info.reflectance = abs(g.z);
    info.simulated = g.z < 0.0;
    info.distance = abs(g.w);
    return info;
}
// The reflection layer (sharp reflections step 2, ReflectionLayer.hlsl): for a surface with a
// mirror lobe, the surface its mirror sees, lit by the direct light pass of its own. Its G-buffer is written by
// ReflectionLayer's Build; the layer's own the direct light pass passes read it in place of the main one
// (s_ReflectionLayer, below); what it adds is put in by its Combine.
RWTexture2D<float4> u_LayerSeen                  : register(u29);  // rgb: emission and sky the mirror shows; a: 1 where a layer ray was traced
RWTexture2D<float4> u_LayerThrough               : register(u30);  // rgb: what glass and fog on the way let through; a: how far (0: no surface)
RWTexture2D<float4> u_LayerGBufferPosition       : register(u31);  // as u_GBufferPosition ... (w the apparent depth)
RWTexture2D<float4> u_LayerGBufferNormal         : register(u32);
RWTexture2D<uint4>  u_LayerGBufferDiffuse        : register(u33);
RWTexture2D<uint4>  u_LayerGBufferSpecular       : register(u34);
RWTexture2D<float4> u_LayerMotionVectors         : register(u35);
RWTexture2D<float4> u_LayerLight                 : register(u36);  // its direct light (the direct light pass), towards the mirror, not yet dimmed or reflected
Texture2D<float4> t_PrevLayerGBufferPosition     : register(t22);  // last frame's layer G-buffer (for its temporal reuse)
Texture2D<float4> t_PrevLayerGBufferNormal       : register(t23);
Texture2D<uint4>  t_PrevLayerGBufferDiffuse      : register(t24);
Texture2D<uint4>  t_PrevLayerGBufferSpecular     : register(t25);
// Set by the layer's own the direct light pass passes (their ReflectionLayer entries) before anything else: every
// G-buffer read (PathGetGBufferSurface) then reads the layer's.
static bool s_ReflectionLayer = false;
// The sky (lights and sky K2): every direction's light, an equirectangular map (SkyParameters.h);
// black without a Sky. The sun's disc isn't in it (the sun is a light of its own).
Texture2D<float4> t_SkyEnvironment               : register(t19);
Texture2D t_SkyPdf                               : register(t20);   // where it is bright (SKY_PDF_*): the sky as a light
SamplerState        s_Sky                        : register(s2);    // wraps around, clamps at the poles
Texture2D<float4>   t_SkyAverage                 : register(t21);   // the sky's light averaged over every direction (texel 0) and its lean (1 to 3: Sky.hlsl Average)
// Smoke (particles P3): its volume (r: extinction per metre; gba: colour times it), and the fog's two
// copies of the light arriving per cell (S0 and S1, FogInScattered; LightingConstants.smokeLight says
// which is this frame's), for marching each pixel's ray through it (FogOverPixel.hlsli).
Texture3D<float4>   t_SmokeVolume                : register(t26);
Texture3D<float4>   t_FogArriving0               : register(t27);
Texture3D<float4>   t_FogArriving1               : register(t28);
Texture3D<float4>   t_FogArrivingDirection0      : register(t29);
Texture3D<float4>   t_FogArrivingDirection1      : register(t30);

float3 SkyEnvironmentRadiance(float3 dir)
{
    return t_SkyEnvironment.SampleLevel(s_Sky, SkyDirectionToUv(dir), 0).rgb;
}

// The Point and Spot lights' spheres a ray meets before `maxT`, seen in a mirror, when asked for (BrdfMirror.h:
// they aren't geometry, so only rays leaving a mirror test them, as the reference's do; they don't
// block each other). `fogged`: dimmed by the fog on the way (the path tracer's bounces; the camera's mirror
// pixels get their fog in the composite). Glass on the way is the caller's.
float3 LocalLightsInMirror(float3 origin, float3 dir, float maxT, bool fogged)
{
    // (Not shown unless asked for, LIGHTING_TEST_LIGHTS_IN_MIRRORS: a light's sphere is how the renderer
    // models it, not something an artist wants to see; a fire's particle lights showed as circles.)
    if ((g_Const.testFlags & LIGHTING_TEST_LIGHTS_IN_MIRRORS) == 0u)
        return 0.0;
    const uint lightCount = g_Const.own.localLightCount;
    const uint count = min(g_Const.localLightCount, lightCount);
    float3 total = 0;
    for (uint i = lightCount - count; i < lightCount; ++i)
    {
        const TriangleLight light = t_Lights[i];
        float t;
        if (IntersectSphereLight(light, origin, dir, maxT, t))
            total += SphereLightRadianceTowards(light, origin) * (fogged ? FogTransmittance(g_Const.fog, origin, dir, t) : 1.0);
    }
    return total;
}

// ---- Small helpers ------------------------------------------------------------------
// The rendered pixel under a pixel of the output (R4: DLSS-RR enlarges the image to the output
// size, so the passes after it read what was rendered through this). The same pixel at Native.
uint2 RenderPixelOf(uint2 outputPixel)
{
    const float2 scale = g_Const.viewportSize / max(g_Const.outputSize, 1.0);
    return min(uint2((float2(outputPixel) + 0.5) * scale), uint2(g_Const.viewportSize) - 1);
}
// Output pixels per rendered pixel (1 at Native; 1.5 at Quality).
float OutputPerRenderPixel()
{
    return g_Const.outputSize.y / max(g_Const.viewportSize.y, 1.0);
}

float3 OffsetRayOrigin(float3 position, float3 geometryNormal)
{
    // Scale the offset with distance from the origin to stay clear of float precision at large coordinates.
    float scale = 1e-4 * max(1.0, max(abs(position.x), max(abs(position.y), abs(position.z))));
    return position + geometryNormal * scale;
}

// The same for a ray leaving in `dir`: off the side it leaves from (through a translucent surface,
// from behind).
float3 OffsetRayOriginToward(float3 position, float3 geometryNormal, float3 dir)
{
    return OffsetRayOrigin(position, BrdfRayNormal(geometryNormal, dir));
}

// A surface's diffuse albedo and transmission in a G-buffer's three words, as six 16-bit floats
// (their precision is plenty for colours of at most 1).
uint3 PackDiffuse(float3 albedo, float3 transmission)
{
    return uint3(f32tof16(albedo.r) | (f32tof16(albedo.g) << 16),
                 f32tof16(albedo.b) | (f32tof16(transmission.r) << 16),
                 f32tof16(transmission.g) | (f32tof16(transmission.b) << 16));
}

void UnpackDiffuse(uint3 packed, out float3 albedo, out float3 transmission)
{
    albedo = float3(f16tof32(packed.x), f16tof32(packed.x >> 16), f16tof32(packed.y));
    transmission = float3(f16tof32(packed.y >> 16), f16tof32(packed.z), f16tof32(packed.z >> 16));
}

// A surface's specular F0 and its Clear Coat (amount, roughness) in a G-buffer's three words, as
// five 16-bit floats (S6; F0 stays well inside half precision, through mirrors too).
uint3 PackSpecular(float3 f0, float coat, float coatRoughness)
{
    return uint3(f32tof16(f0.r) | (f32tof16(f0.g) << 16),
                 f32tof16(f0.b) | (f32tof16(coat) << 16),
                 f32tof16(coatRoughness));
}

// The same for skin (decision 0027), which has no coat: how far its light spreads for each colour, in the
// coat's place and in the 16 bits above the coat's roughness, whose highest says skin or hair (0 for every other surface)
// and whose next says which.
uint3 PackSpecularSkin(float3 f0, float3 distances)
{
    const uint bits = SkinPackDistance(distances.r) | (SkinPackDistance(distances.g) << 10) | (SkinPackDistance(distances.b) << 20);
    return uint3(f32tof16(f0.r) | (f32tof16(f0.g) << 16), f32tof16(f0.b) | (bits << 16), (bits & 0x3FFF0000u) | 0x80000000u);
}

bool UnpackSkin(uint3 packed, out float3 distances)
{
    const uint bits = (packed.y >> 16) | (packed.z & 0x3FFF0000u);
    distances = float3(SkinUnpackDistance(bits), SkinUnpackDistance(bits >> 10), SkinUnpackDistance(bits >> 20));
    return (packed.z & 0xC0000000u) == 0x80000000u;
}

// The same for hair (decision 0029), and in the coat roughness' 16 bits: HairPack.h.
uint3 PackSpecularHair(float3 f0, float3 along, float radius, float around, float tilt)
{
    const uint bits = HairPackWay(along) | (HairPackShare(around, 63.0) << 24);   // 30 bits
    const uint more = HairPackRadius(radius) | (HairPackShare(tilt / HAIR_PACK_MOST_TILT, 63.0) << 10);
    return uint3(f32tof16(f0.r) | (f32tof16(f0.g) << 16), f32tof16(f0.b) | (bits << 16), (bits & 0x3FFF0000u) | 0xC0000000u | more);
}

bool UnpackHair(uint3 packed, out float3 along, out float radius, out float around, out float tilt)
{
    const uint bits = (packed.y >> 16) | (packed.z & 0x3FFF0000u);
    along = HairUnpackWay(bits);
    around = float((bits >> 24) & 63u) / 63.0;
    radius = HairUnpackRadius(packed.z);
    tilt = float((packed.z >> 10) & 63u) / 63.0 * HAIR_PACK_MOST_TILT;
    return (packed.z & 0xC0000000u) == 0xC0000000u;
}

void UnpackSpecular(uint3 packed, out float3 f0, out float coat, out float coatRoughness)
{
    f0 = float3(f16tof32(packed.x), f16tof32(packed.x >> 16), f16tof32(packed.y));
    const bool marked = (packed.z & 0x80000000u) != 0u;   // (skin or hair: PackSpecularSkin, PackSpecularHair)
    coat = marked ? 0.0 : f16tof32(packed.y >> 16);
    coatRoughness = marked ? 0.0 : f16tof32(packed.z);
}

// Packs a unit vector into 32 bits (two 16-bit halves of an octahedral encoding).
// Stored in an integer texture: as float bits it could be flushed as a denormal.
uint PackNormal(float3 n)
{
    n /= (abs(n.x) + abs(n.y) + abs(n.z));
    float2 o = n.z >= 0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0, 1.0, -1.0);
    uint2 q = uint2(round(saturate(o * 0.5 + 0.5) * 65535.0));
    return q.x | (q.y << 16);
}

float3 UnpackNormal(uint bits)
{
    float2 o = float2(bits & 0xffff, bits >> 16) / 65535.0 * 2.0 - 1.0;
    float3 n = float3(o, 1.0 - abs(o.x) - abs(o.y));
    if (n.z < 0)
        n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0, 1.0, -1.0);
    return normalize(n);
}

// ---- Material and surface ----------------------------------------------------------
struct PathMaterial
{
    float3 diffuseAlbedo;
    float3 specularF0;
    float  roughness;
    float3 diffuseTransmission;   // Translucent: light from behind that comes through (0 otherwise)
    float  coat;                  // Standard's Clear Coat (S6): 0 none; BRDF_CLOTH_COAT: cloth; under -1.5: hair cards (BrdfHair.h)
    float  coatRoughness;         // BrdfRoughness'd (0: a mirror)
};

PathMaterial PathEmptyMaterial()
{
    PathMaterial m;
    m.diffuseAlbedo = 0;
    m.specularF0 = 0;
    m.roughness = 1;
    m.diffuseTransmission = 0;
    m.coat = 0;
    m.coatRoughness = 1;
    return m;
}

bool PathAreMaterialsSimilar(PathMaterial a, PathMaterial b)
{
    const float roughnessThreshold = 0.5;
    const float reflectivityThreshold = 0.5;
    const float albedoThreshold = 0.5;
    return abs(a.roughness - b.roughness) <= roughnessThreshold
        && abs(Luminance(a.specularF0) - Luminance(b.specularF0)) <= reflectivityThreshold
        && abs(Luminance(a.diffuseAlbedo) - Luminance(b.diffuseAlbedo)) <= albedoThreshold
        && abs(a.coat - b.coat) <= 0.5;   // (Clear Coat: a lacquered surface and a bare one differ)
}

struct PathSurface
{
    float3 worldPos;
    float  viewDepth;       // distance along the camera axis; <= 0 means no surface
    float3 normal;          // shading normal
    // The surface light and rays treat as real: the smooth one the mesh's vertex normals describe
    // (SurfaceHit.smoothNormal; the flat triangle's without them), and how far it lies above the
    // flat triangle here (SurfaceHit.lift: the shadow terminator). Rays leave from it (SurfaceRayOrigin).
    float3 geoNormal;
    float  lift;
    float3 viewDir;         // from the surface towards the camera (or the previous path vertex)
    float3 emissive;        // emitted radiance; only path vertices carry it, the G-buffer does not
    PathMaterial material;
    // the path tracer's path vertices: what glass between the previous vertex and this one let
    // through (S5b). Everything the vertex passes on (its BRDF, its emission) is multiplied by it,
    // so it is in every light found from here. 1 everywhere else.
    float3 arrivalTint;
    uint   primary;         // 1: the surface the camera sees (the G-buffer's): more samples to its reflection (BrdfPrimaryReflectFloor)
};

PathSurface PathEmptySurface()
{
    PathSurface s;
    s.worldPos = 0;
    s.viewDepth = 0;
    s.normal = float3(0, 1, 0);
    s.geoNormal = float3(0, 1, 0);
    s.lift = 0;
    s.viewDir = float3(0, 1, 0);
    s.emissive = 0;
    s.material = PathEmptyMaterial();
    s.arrivalTint = 1;
    s.primary = 0;
    return s;
}

// Where a ray leaving `surface` in `dir` starts: on the side it leaves from; on the side the
// surface faces, from the smooth surface its vertex normals describe, lifted off the flat
// triangle (the shadow terminator: Hanika 2021), so light grazing a low-poly mesh with smooth
// normals isn't cut off a triangle at a time by the triangle itself or its neighbour.
float3 SurfaceRayOrigin(PathSurface surface, float3 dir)
{
    if (dot(dir, surface.geoNormal) >= 0)
        return OffsetRayOrigin(surface.worldPos + surface.geoNormal * surface.lift, surface.geoNormal);
    return OffsetRayOrigin(surface.worldPos, -surface.geoNormal);
}

// The G-buffer's normal word: the shading normal, its length 1 + the lift (at most 4 m: fp16 keeps
// about a millimetre of it), and the roughness.
float4 PackGBufferNormal(float3 normal, float lift, float roughness)
{
    return float4(normal * (1.0 + clamp(lift, 0.0, 4.0)), roughness);
}

bool PathIsSurfaceValid(PathSurface surface)  { return surface.viewDepth > 0; }
float3 PathGetSurfaceWorldPos(PathSurface surface) { return surface.worldPos; }
PathMaterial PathGetMaterial(PathSurface surface) { return surface.material; }
float3 PathGetSurfaceNormal(PathSurface surface) { return surface.normal; }
float PathGetSurfaceLinearDepth(PathSurface surface) { return surface.viewDepth; }
float3 PathGetSurfaceViewDir(PathSurface surface) { return surface.viewDir; }
float PathGetSurfaceRoughness(PathSurface surface) { return BrdfIsFibre(surface.material.coat) ? 1.0 : surface.material.roughness; }   // (cloth and hair cards scatter every way)
void PathSetSurfaceNormal(inout PathSurface surface, float3 normal) { surface.normal = normal; }
void PathSetSurfaceWorldPos(inout PathSurface surface, float3 worldPos) { surface.worldPos = worldPos; }

PathSurface LoadSurfaceFromGBuffer(int2 pixel, bool prevFrame)
{
    PathSurface s = PathEmptySurface();
    if (any(pixel < 0) || any(pixel >= int2(g_Const.viewportSize)))
        return s;

    float4 position;
    float4 normal;
    uint4 diffuse;
    uint4 specular;
    if (s_ReflectionLayer)
    {
        position = prevFrame ? t_PrevLayerGBufferPosition[pixel] : u_LayerGBufferPosition[pixel];
        normal = prevFrame ? t_PrevLayerGBufferNormal[pixel] : u_LayerGBufferNormal[pixel];
        diffuse = prevFrame ? t_PrevLayerGBufferDiffuse[pixel] : u_LayerGBufferDiffuse[pixel];
        specular = prevFrame ? t_PrevLayerGBufferSpecular[pixel] : u_LayerGBufferSpecular[pixel];
    }
    else
    {
        position = prevFrame ? t_PrevGBufferPosition[pixel] : u_GBufferPosition[pixel];
        normal = prevFrame ? t_PrevGBufferNormal[pixel] : u_GBufferNormal[pixel];
        diffuse = prevFrame ? t_PrevGBufferDiffuse[pixel] : u_GBufferDiffuse[pixel];
        specular = prevFrame ? t_PrevGBufferSpecular[pixel] : u_GBufferSpecular[pixel];
    }
    if (position.w <= 0)
        return s;

    // The view direction is stored, not derived from the camera: after primary surface
    // replacement the surface is seen in a mirror, from the mirror's reflected ray.
    s.worldPos = position.xyz;
    s.viewDepth = position.w;
    // (The shading normal's length carries the lift: 1 + lift, PackGBufferNormal.)
    const float normalLength = length(normal.xyz);
    s.normal = normalLength > 0 ? normal.xyz / normalLength : float3(0, 1, 0);
    s.lift = max(normalLength - 1.0, 0.0);
    s.geoNormal = UnpackNormal(specular.w);
    s.viewDir = UnpackNormal(diffuse.w);
    UnpackDiffuse(diffuse.rgb, s.material.diffuseAlbedo, s.material.diffuseTransmission);
    UnpackSpecular(specular.rgb, s.material.specularF0, s.material.coat, s.material.coatRoughness);
    s.material.roughness = normal.w;
    s.primary = 1;
    return s;
}

PathSurface PathGetGBufferSurface(int2 pixelPosition, bool prevFrame)
{
    return LoadSurfaceFromGBuffer(pixelPosition, prevFrame);
}

PathMaterial PathGetGBufferMaterial(int2 pixelPosition, bool prevFrame)
{
    return LoadSurfaceFromGBuffer(pixelPosition, prevFrame).material;
}

int2 PathClampSamplePositionIntoView(int2 pixelPosition, bool prevFrame)
{
    // Reflect positions that fall off the screen back into it.
    int2 size = int2(g_Const.viewportSize);
    if (pixelPosition.x < 0) pixelPosition.x = -pixelPosition.x;
    if (pixelPosition.y < 0) pixelPosition.y = -pixelPosition.y;
    if (pixelPosition.x >= size.x) pixelPosition.x = 2 * size.x - pixelPosition.x - 1;
    if (pixelPosition.y >= size.y) pixelPosition.y = 2 * size.y - pixelPosition.y - 1;
    return clamp(pixelPosition, 0, size - 1);
}

// Screen position (in pixels, pixel centres at +0.5) of a world point in the previous frame's camera.
float3 ProjectToPreviousFrame(float3 worldPos, out float prevDepth)
{
    CameraConstants cam = g_Const.prevCamera;
    float3 d = worldPos - cam.position;
    prevDepth = dot(d, cam.forward);
    float x = dot(d, cam.right) / (prevDepth * cam.tanHalfFovY * cam.aspect);
    float y = dot(d, cam.up) / (prevDepth * cam.tanHalfFovY);
    float2 uv = float2(x * 0.5 + 0.5, 0.5 - y * 0.5);
    return float3(uv * g_Const.viewportSize, prevDepth);
}

// ---- BRDF -------------------------------------------------------------------------------
// The shared model in Brdf.hlsli. Surfaces are made with their roughness already BrdfRoughness'd
// (0 below 0.05: a mirror), so the G-buffer, the denoiser and every pass agree on it.
BrdfSurface ToBrdfSurface(PathSurface surface)
{
    BrdfSurface s;
    s.normal = surface.normal;
    s.geoNormal = surface.geoNormal;
    s.viewDir = surface.viewDir;
    s.diffuseAlbedo = surface.material.diffuseAlbedo;
    s.diffuseTransmission = surface.material.diffuseTransmission;
    s.specularF0 = surface.material.specularF0;
    s.roughness = BrdfRoughness(surface.material.roughness);
    s.coat = surface.material.coat;
    s.coatRoughness = BrdfRoughness(surface.material.coatRoughness);
    s.reflectFloor = surface.primary != 0
        ? BrdfPrimaryReflectFloorFor(s.roughness, s.coat, s.coatRoughness)
        : 0.0;
    return s;
}

float SurfaceRoughness(PathSurface surface)
{
    return BrdfRoughness(surface.material.roughness);
}

// Reflected radiance factor (BRDF times cosine) for light arriving from direction L.
float3 EvaluateBrdfTimesCos(PathSurface surface, float3 L)
{
    return BrdfEvaluateTimesCos(ToBrdfSurface(surface), L) * surface.arrivalTint;
}

// Picks a lobe, then a direction from it (BrdfSampleFull: mirror lobes included). Always draws
// three random numbers, in this order, so a path replayed from its stored random seeds stays in
// step. The weight includes what the glass on the way to the surface let through, as
// EvaluateBrdfTimesCos does. For the path tracer's bounces and PTShade's split.
template<typename Rng>
bool SampleBrdfFull(PathSurface surface, inout Rng rng, out BrdfSampleResult r)
{
    float3 u;
    u.x = RandomNext(rng);
    u.y = RandomNext(rng);
    u.z = RandomNext(rng);
    const bool ok = BrdfSampleFull(ToBrdfSurface(surface), u, r);
    r.weight *= surface.arrivalTint;
    return ok;
}

// The same, for the direct light pass's BRDF candidates: spread lobes only. A mirror
// direction is reported as a failed sample, so the directions it does return have exactly the
// density PathSurfaceEvaluateBrdfPdf gives (DI's target function can't see a mirror's light anyway).
template<typename Rng>
bool PathSurfaceImportanceSampleBrdf(PathSurface surface, inout Rng rng, out float3 dir)
{
    BrdfSampleResult r;
    const bool ok = SampleBrdfFull(surface, rng, r);
    dir = r.dir;
    return ok && !r.mirror;
}

// Pdf of PathSurfaceImportanceSampleBrdf producing dir.
float PathSurfaceEvaluateBrdfPdf(PathSurface surface, float3 dir)
{
    return BrdfPdf(ToBrdfSurface(surface), dir);
}

// ---- Lights -------------------------------------------------------------------------------
typedef TriangleLight PathLightInfo;

PathLightInfo PathEmptyLightInfo()
{
    PathLightInfo l = (PathLightInfo)0;
    return l;
}

// The sun (lights and sky L1) is light SUN_LIGHT_INDEX, the one light from far away: no entry in
// the light list, its data in the constants (g_Const.sun); marked by pad0 = LIGHT_TYPE_SUN. Point
// and Spot lights (L2) are spheres in the list after the triangles, pad0 = LIGHT_TYPE_SPHERE
// (LocalLights.h).

PathLightInfo PathLoadLightInfo(uint index, bool prevFrame)
{
    if (index == SUN_LIGHT_INDEX)
    {
        PathLightInfo sun = PathEmptyLightInfo();
        sun.pad0 = LIGHT_TYPE_SUN;
        return sun;
    }
    if (index == ENVIRONMENT_LIGHT_INDEX)
    {
        PathLightInfo sky = PathEmptyLightInfo();
        sky.pad0 = LIGHT_TYPE_ENVIRONMENT;
        return sky;
    }
    return t_Lights[index];
}

// Compact light storage in the RIS buffer isn't used (PresampleLights.hlsl stores indices only);
// these exist to satisfy the interface.
PathLightInfo PathLoadCompactLightInfo(uint linearIndex) { return PathEmptyLightInfo(); }
bool PathStoreCompactLightInfo(uint linearIndex, PathLightInfo lightInfo) { return false; }

int PathTranslateLightIndex(uint lightIndex, bool currentToPrevious)
{
    // Lights keep their numbers from frame to frame, except in the frame the light list is rebuilt
    // (instances added, removed or switched off): then the table says where each one went, and a
    // light that is gone (or new) has no counterpart.
    if (g_Const.lightsRemapped == 0 || lightIndex == SUN_LIGHT_INDEX || lightIndex == ENVIRONMENT_LIGHT_INDEX)
        return int(lightIndex);   // (the sun and the sky keep their numbers)
    const uint currentCount = g_Const.own.localLightCount;
    uint mapped = 0xFFFFFFFF;
    if (currentToPrevious)
    {
        if (lightIndex < currentCount)
            mapped = t_LightRemap[lightIndex];
    }
    else if (lightIndex < g_Const.previousLightCount)
        mapped = t_LightRemap[currentCount + lightIndex];
    return mapped == 0xFFFFFFFF ? -1 : int(mapped);
}

struct PathLightSample
{
    float3 position;
    float3 normal;
    float3 radiance;
    float  solidAnglePdf;
    uint   analytic;        // 1: a Point or Spot light, which no ray can hit (weighed alone)
    uint   sky;             // 1: a point of the sky (DI counts only its share of sharp reflections: BrdfSkyLightSplit)
};

PathLightSample PathEmptyLightSample()
{
    PathLightSample s = (PathLightSample)0;
    return s;
}

bool PathIsAnalyticLightSample(PathLightSample lightSample) { return lightSample.analytic != 0; }
float3 PathLightSamplePosition(PathLightSample lightSample) { return lightSample.position; }
float3 PathLightSampleRadiance(PathLightSample lightSample) { return lightSample.radiance; }
float PathLightSampleSolidAnglePdf(PathLightSample lightSample) { return lightSample.solidAnglePdf; }

void PathGetLightDirDistance(PathSurface surface, PathLightSample lightSample, out float3 o_lightDir, out float o_lightDistance)
{
    float3 toLight = lightSample.position - surface.worldPos;
    o_lightDistance = length(toLight);
    o_lightDir = toLight / max(o_lightDistance, 1e-6);
}

PathLightSample SampleListedLight(PathLightInfo lightInfo, PathSurface surface, float2 uv)
{
    PathLightSample s = PathEmptyLightSample();

    if (lightInfo.pad0 == LIGHT_TYPE_SPHERE)
    {
        // A point of the sphere's visible cap, evenly over its solid angle.
        const SphereLightSample sphere = SampleSphereLight(lightInfo, surface.worldPos, uv);
        s.position = sphere.position;
        s.normal = sphere.normal;
        s.radiance = sphere.radiance;
        s.solidAnglePdf = sphere.solidAnglePdf;
        s.analytic = 1;
        return s;
    }

    if (lightInfo.pad0 == LIGHT_TYPE_SUN)
    {
        // A direction to a point of the sun's disc, evenly; the point placed far away along it.
        if (!SunEnabled(g_Const.sun))
            return s;
        const float3 dir = SampleSunDirection(g_Const.sun, uv);
        s.position = surface.worldPos + dir * SUN_DISTANCE;
        s.normal = -dir;
        s.radiance = SunRadiance(g_Const.sun) * CloudSunTransmittance(surface.worldPos, dir);   // (the clouds' shadow: K4a)
        s.solidAnglePdf = 1.0 / g_Const.sun.solidAngle;
        return s;
    }

    if (lightInfo.pad0 == LIGHT_TYPE_ENVIRONMENT)
    {
        // The sky (K2): `uv` a point of the environment map, its direction's light; drawn evenly
        // within a cell of the brightness table (the cell itself chosen by brightness).
        const float3 dir = SkyUvToDirection(uv);
        s.position = surface.worldPos + dir * SUN_DISTANCE;
        s.normal = -dir;
        s.radiance = SkyEnvironmentRadiance(dir);
        s.solidAnglePdf = SkyCellSolidAnglePdf(uv);
        s.sky = 1;
        return s;
    }

    // Uniform point on the triangle.
    float r = sqrt(uv.x);
    float b1 = 1.0 - r;
    float b2 = uv.y * r;
    s.position = lightInfo.base + lightInfo.edge1 * b1 + lightInfo.edge2 * b2;

    float3 crossEdges = cross(lightInfo.edge1, lightInfo.edge2);
    float doubleArea = length(crossEdges);
    if (doubleArea <= 0)
        return s;
    s.normal = crossEdges / doubleArea;

    float3 toLight = s.position - surface.worldPos;
    float distSq = max(dot(toLight, toLight), 1e-8);
    float cosLight = abs(dot(s.normal, toLight)) * rsqrt(distSq);   // two-sided emission
    if (cosLight <= 1e-6)
        return s;

    s.radiance = lightInfo.radiance;
    s.solidAnglePdf = distSq / (cosLight * 0.5 * doubleArea);
    return s;
}

// the light picking's call. A light that gives nothing here (the sun switched off, outside a spot's cone, a
// triangle seen edge-on) comes back as no light from a harmless point, never with a zero chance:
// the path tracer's reuse divides by it, and 0 / 0 left NaN in
// the paths, which DLSS-RR kept (2026-10-15: blotches and black holes after switching the
// sun off, until DLSS-RR was toggled).
PathLightSample PathSampleListedLight(PathLightInfo lightInfo, PathSurface surface, float2 uv)
{
    PathLightSample s = SampleListedLight(lightInfo, surface, uv);
    if (!(s.solidAnglePdf > 0) || !all(isfinite(s.position)))
    {
        s = PathEmptyLightSample();
        s.position = surface.worldPos + float3(0.0, 1.0, 0.0);
        s.normal = float3(0.0, -1.0, 0.0);
        s.solidAnglePdf = 1.0;
    }
    return s;
}

// Whether the path tracer's rays take their share of the sky in sharp reflections: only when PT runs (not
// in the the direct light pass mode, nor with no bounces) and the sky is DI's environment light. Otherwise DI
// counts all of it, as before. (Constants only: every DI evaluation in a frame agrees.)
bool SkySharedWithPT()
{
    return g_Const.enableIndirect != 0
        && g_Const.own.pathMaxDepth >= 2
        && g_Const.own.skyPresent != 0;
}

// The sky's light reflected from L, split between the direct light pass and the path tracer (BrdfSkyLightSplit), with
// the glass on the way to the surface, as EvaluateBrdfTimesCos.
void SkyLightSplit(PathSurface surface, float3 L, out float3 byLights, out float3 bySampling)
{
    BrdfSkyLightSplit(ToBrdfSurface(surface), L, byLights, bySampling);
    if (!SkySharedWithPT())
    {
        byLights += bySampling;
        bySampling = 0;
    }
    byLights *= surface.arrivalTint;
    bySampling *= surface.arrivalTint;
}

// What the direct light pass reflects of a light sample: all of it, except the sky's share left to the path tracer.
float3 DIBrdfTimesCos(PathLightSample lightSample, PathSurface surface, float3 L)
{
    if (lightSample.sky == 0)
        return EvaluateBrdfTimesCos(surface, L);
    float3 byLights, bySampling;
    SkyLightSplit(surface, L, byLights, bySampling);
    return byLights;
}

float PathGetLightSampleTargetPdfForSurface(PathLightSample lightSample, PathSurface surface)
{
    if (lightSample.solidAnglePdf <= 0)
        return 0;
    float3 L = normalize(lightSample.position - surface.worldPos);
    float3 reflected = DIBrdfTimesCos(lightSample, surface, L) * lightSample.radiance;
    const float target = Luminance(reflected) / lightSample.solidAnglePdf;
    // A score that isn't a finite number (the BRDF's edge cases: a light side-on to the surface)
    // counts as none. The light picking adds every candidate's score into one sum: a NaN there spoiled the
    // pixel's whole choice, its light came out NaN and was shaded black. With many lights around
    // objects that was 12% of the direct light (2026-11-07, docs/research on the research branch:
    // 100 point lights, 0.879 of the reference without this, 1.000 with it).
    return target >= 0.0 && target < 1e30 ? target : 0.0;
}

// Light arriving from a point, reflected towards the viewer (BRDF x cosine x radiance).
// the path tracer uses this to judge a reused path at its reconnection vertex.
float3 PathGetReflectedBsdfRadianceForSurface(float3 incomingRadianceLocation, float3 incomingRadiance, PathSurface surface)
{
    float3 L = normalize(incomingRadianceLocation - surface.worldPos);
    return EvaluateBrdfTimesCos(surface, L) * incomingRadiance;
}

float3 PathGetPTSampleTargetPdfForSurface(float3 samplePosition, float3 sampleRadiance, PathSurface surface)
{
    return PathGetReflectedBsdfRadianceForSurface(samplePosition, sampleRadiance, surface);
}

float PathGetLightTargetPdfForVolume(PathLightInfo light, float3 volumeCenter, float volumeRadius)
{
    // Only used by ReGIR, which is disabled. A rough power-over-distance estimate.
    float area = 0.5 * length(cross(light.edge1, light.edge2));
    float3 center = light.base + (light.edge1 + light.edge2) / 3.0;
    float d = max(length(center - volumeCenter) - volumeRadius, volumeRadius);
    return Luminance(light.radiance) * area / (d * d);
}

// The sky as a light (K2): where a direction is in the map, and the chance its
// cell of the brightness table is picked (its value over the sum of all: the one-cell level holds
// the average).
float2 PathGetEnvironmentMapRandXYFromDir(float3 worldDir) { return SkyDirectionToUv(worldDir); }
float PathEvaluateEnvironmentMapSamplingPdf(float3 L)
{
    const int2 cell = min(int2(SkyDirectionToUv(L) * float(SKY_PDF_SIZE)), int2(SKY_PDF_SIZE - 1, SKY_PDF_SIZE - 1));
    const float average = t_SkyPdf.Load(int3(0, 0, SKY_PDF_MIPS - 1)).x;
    return average > 0 ? t_SkyPdf.Load(int3(cell, 0)).x / (average * float(SKY_PDF_SIZE * SKY_PDF_SIZE)) : 0;
}

// The chance of picking light `index` from the list: by power, with a uniform share so no light
// gets too rare (LightPick.h, the fog's mix). the direct light pass and
// the path tracer's light samples both pick this way, so a ray that hits a light is weighed against the same.
float LocalLightPickProbability(uint lightIndex)
{
    return LightPickProbabilityMixed(t_LightCdf, g_Const.own.localLightCount,
        lightIndex, LIGHT_PICK_UNIFORM_SHARE);
}

LightPick PickLocalLight(float u)
{
    return PickLightMixed(t_LightCdf, g_Const.own.localLightCount, u, LIGHT_PICK_UNIFORM_SHARE);
}

float PathEvaluateLocalLightSourcePdf(uint lightIndex)
{
    return LocalLightPickProbability(lightIndex);
}

// ---- Volumes (decision 0025, step 2) ------------------------------------------------------
#define VOLUME_BOXES_REGISTER t38
#define VOLUME_SHAPE_REGISTER t39
#define VOLUME_GLOW_REGISTER t40
#define VOLUME_SAMPLER s_FogLinear
#include "fog/VolumeBoxes.hlsli"

// ---- Smoke's shadows (particles P3b) ------------------------------------------------------
// How much of the light along the ray from `origin` (unit `dir`) over (0, `tMax`) gets through the
// smoke's volume (soft particles' smoke, filled this frame before the surfaces' light: LightingPass):
// the ray's stretch inside the volume's box, looked at every two cells or so (4 to 16 looks), from
// a start that moves with the ray's origin and the frame (the denoisers smooth the grain). 1 where
// the ray misses the box: a light ray costs a box test while there's smoke, the looks only through it.
// And the Volumes' shadows, the same way: a box test each, the looks only through those it meets.
static bool s_SmokeShadows = true;   // (false: visibility checks that ask only whether any light gets through)

float SmokeShadow(float3 origin, float3 dir, float tMax)
{
    if ((g_Const.smokeShadows | g_Const.volumeShadows) == 0u || !s_SmokeShadows)
        return 1.0;
    uint hash = asuint(origin.x) * 73856093u ^ asuint(origin.y) * 19349663u ^ asuint(origin.z) * 83492791u ^ g_Const.frameIndex * 2654435761u;
    hash = (hash ^ (hash >> 16)) * 2246822519u;
    const float jitter = float(hash >> 8) * (1.0 / 16777216.0);
    const float volumes = g_Const.volumeShadows == 0u ? 1.0 : VolumesThrough(g_Const.volumeShadows, origin, dir, tMax, 16u, jitter);
    if (g_Const.smokeShadows == 0u)
        return volumes;
    const float3 size = g_Const.smokeCell * float(g_Const.smokeCells);
    const float3 inv = 1.0 / select(abs(dir) > 1e-8, dir, 1e-8);
    const float3 tA = (g_Const.smokeOrigin - origin) * inv;
    const float3 tB = (g_Const.smokeOrigin + size - origin) * inv;
    const float3 low = min(tA, tB);
    const float3 high = max(tA, tB);
    const float enter = max(max(low.x, max(low.y, low.z)), 0.0);
    const float leave = min(min(high.x, min(high.y, high.z)), tMax);
    if (!(leave > enter))
        return volumes;
    const float cell = min(g_Const.smokeCell.x, min(g_Const.smokeCell.y, g_Const.smokeCell.z));
    const uint steps = clamp(uint(ceil((leave - enter) / (2.0 * cell))), 4u, 16u);
    const float step = (leave - enter) / float(steps);
    float depth = 0.0;
    for (uint i = 0; i < steps; ++i)
    {
        const float3 uvw = (origin + dir * (enter + step * (float(i) + jitter)) - g_Const.smokeOrigin) / size;
        depth += t_SmokeVolume.SampleLevel(s_FogLinear, uvw, 0).x;
    }
    return exp(-depth * step) * volumes;
}

// ---- Ray tracing ------------------------------------------------------------------------
// How much light gets from `origin` to `target`: 0 behind anything solid, else what glass
// on the way lets through (S5b: coloured shadows, light through windows), and the smoke (P3b).
float3 TraceLightTransmittance(float3 origin, float3 target, bool fromMicromaps = false)
{
    float3 delta = target - origin;
    float dist = length(delta);
    if (dist <= 0)
        return 1.0;
    const float tMax = dist - max(1e-3, 1e-4 * dist);   // stop just short of the light's own surface
    if (tMax <= 0)
        return 1.0;    // the light point is practically touching the surface
    // And the fog on the way (fog in reflections, 2026-10-15): light reaching a surface through
    // fog is dimmed by it, as in the reference (the sun's and the sky's over 10 km, as the fog takes them).
    const float fog = FogTransmittance(g_Const.fog, origin, delta / dist, min(tMax, 1.0e4)) * SmokeShadow(origin, delta / dist, tMax);
    return fog > 0 ? TraceTransmittance(origin, delta / dist, tMax, fromMicromaps) * fog : 0.0;
}

// The light's way from a surface to a point: what gets through (TraceLightTransmittance).
float3 SurfaceTransmittance(PathSurface surface, float3 samplePosition, bool fromMicromaps = false)
{
    return TraceLightTransmittance(SurfaceRayOrigin(surface, samplePosition - surface.worldPos), samplePosition, fromMicromaps);
}

// Set by the path tracer's reuse passes (performance P4, 2026-10-20): their visibility checks settle the
// unsure edges of Cutout leaves from the opacity micromaps (two-state, exact to a few texels), as
// bounces do: the reuse passes' rays are bounce light's, soft. the direct light pass's (the sun's shadows) stay
// exact: false there.
static bool s_VisibilityFromMicromaps = false;

// The light picking only asks whether any light gets through; the final shading multiplies by
// how much (SurfaceTransmittance).
// (Smoke never stops all of it: left out of these, which would pay its looks for nothing.)
bool PathGetConservativeVisibility(PathSurface surface, PathLightSample lightSample)
{
    s_SmokeShadows = false;
    const bool seen = any(SurfaceTransmittance(surface, lightSample.position, s_VisibilityFromMicromaps) > 0);
    s_SmokeShadows = true;
    return seen;
}

bool PathGetConservativeVisibility(PathSurface surface, float3 samplePosition)
{
    s_SmokeShadows = false;
    const bool seen = any(SurfaceTransmittance(surface, samplePosition, s_VisibilityFromMicromaps) > 0);
    s_SmokeShadows = true;
    return seen;
}

// The scene is static for now, so the current BVH stands in for the previous frame's.
bool PathGetTemporalConservativeVisibility(PathSurface currentSurface, PathSurface previousSurface, PathLightSample lightSample)
{
    return PathGetConservativeVisibility(currentSurface, lightSample);
}

bool PathGetTemporalConservativeVisibility(PathSurface currentSurface, PathSurface previousSurface, float3 samplePosition)
{
    return PathGetConservativeVisibility(currentSurface, samplePosition);
}

// The surface the direct light pass is finding lights for (its smooth normal and lift: the shadow terminator),
// so its BRDF rays leave from the smooth surface as its shadow rays do (SurfaceRayOrigin). Set
// around the direct light's candidates; 0 elsewhere.
static float3 s_RayLiftNormal = 0;
static float s_RayLift = 0;

#ifdef RAY_LOCAL_LIGHT_RAY_BY_PIPELINE
// (A ray tracing pipeline's ray generation shader defines it with TraceRay, so no surface shader is
// compiled into it: lighting/GBufferDxr.hlsl.)
bool PathTraceRayForLocalLight(float3 origin, float3 direction, float tMin, float tMax,
    out uint o_lightIndex, out float2 o_randXY);
#else
bool PathTraceRayForLocalLight(float3 origin, float3 direction, float tMin, float tMax,
    out uint o_lightIndex, out float2 o_randXY)
{
    o_lightIndex = RAY_NO_LIGHT_INDEX;
    o_randXY = 0;

    RayDesc ray;
    ray.Origin = dot(direction, s_RayLiftNormal) >= 0 ? origin + s_RayLiftNormal * s_RayLift : origin;
    ray.Direction = direction;
    ray.TMin = tMin;
    ray.TMax = tMax;

    // Through glass, as shadow rays go (S5b): a light behind a window can be found this way
    // too, as weighting the two ways of finding lights against each other assumes. The glass's tint is
    // applied where the light is used (SurfaceTransmittance).
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, s_VisibilityFromMicromaps ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE, 0xFF, ray);
    GlassFilter glass = NoGlassStoppingAtLights();   // (glowing glass: found as the light it is)
    RAY_QUERY_PROCEED_THROUGH_GLASS(query, 0.0, RAY_CONE_BOUNCE_SPREAD, glass)

    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return false;

    GpuInstance instance = t_Instances[query.CommittedInstanceID()];
    uint geometryInstance = instance.firstGeometryInstance + query.CommittedGeometryIndex();
    uint firstLight = t_GeometryInstanceToLight[geometryInstance];
    if (firstLight != RAY_NO_LIGHT_INDEX)
    {
        o_lightIndex = firstLight + query.CommittedPrimitiveIndex();
        // Convert the hit's barycentrics into the uv that PathSampleListedLight maps back to this point.
        float2 bary = query.CommittedTriangleBarycentrics();
        float b1 = bary.x, b2 = bary.y;
        float r = 1.0 - b1;
        o_randXY = float2(r * r, r > 0 ? b2 / r : 0);
    }
    return true;
}
#endif

#endif // RAY_LIGHTING_BRIDGE_HLSLI

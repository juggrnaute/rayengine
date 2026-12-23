// RayEngine - the camera's pass (Primary rays, G-buffer) in a ray tracing pipeline (decision 0004's
// option B, after bounce light's paths: 28% less on the author's laptop, 2026-10-30). The same pass as
// GBufferInitial.hlsl (lighting/GBufferCommon.hlsli), but each surface a camera ray meets (through
// mirrors, glass and water) is worked out by a hit shader made for its material's surface shader,
// so the ray generation shader holds no surface shader. Its shadow rays through glass and the direct
// light's rays looking for lights go through the same hit groups. View > Debug > Measurements > Camera's
// Pass Through a Ray Tracing Pipeline switches to it.
// Copyright (c) 2026 RayEngine contributors.
// [Runs apart] sky

#define RAY_GBUFFER_PIPELINE
#define RAY_TRANSMITTANCE_BY_PIPELINE
#define RAY_LOCAL_LIGHT_RAY_BY_PIPELINE
#include "lighting/GBufferCommon.hlsli"
#include "lighting/UnitVector.hlsli"
#include "lighting/Reorder.hlsli"

// What a ray carries: a camera ray's whole surface (SurfaceHit, as this pass reads it), a light
// ray's hit (which triangle), or what a shadow ray's glass lets through. Each part says which stages
// read and write it (a stage listed as writing a part it doesn't write would lose it).
#define PAYLOAD_IN : read(caller, closesthit, anyhit) : write(caller)
#define PAYLOAD_MODE : read(caller, closesthit, anyhit) : write(caller, closesthit, anyhit)
#define PAYLOAD_T : read(caller) : write(closesthit, miss)
#define PAYLOAD_MISSED : read(caller) : write(caller, miss)
#define PAYLOAD_HIT : read(caller) : write(closesthit, miss)   // (only read after a hit)
#define PAYLOAD_GLASS : read(caller, anyhit) : write(caller, anyhit)
static const uint MODE_SHADOW = 1u;          // a shadow ray: what glass lets through, stopped by anything solid
static const uint MODE_LIGHT = 2u;           // a light ray: through glass to the first solid thing, its triangle only
static const uint MODE_CAMERA = 4u;          // the camera's detail (s_SurfaceCameraRay)
static const uint MODE_PLAIN = 8u;           // the Plain Surfaces Under Water and Glass test (s_SurfacePlain)
static const uint MODE_CAUSTICS_TAKEN = 16u;
static const uint OUT_FRONT_FACE = 1u;       // (in `flags`, out)
static const uint OUT_TRANSPARENT = 2u;
static const uint OUT_THIN = 4u;
static const uint OUT_SIMULATED = 8u;
static const uint OUT_SKIN = 16u;
static const uint OUT_HAIR = 32u;
struct [raypayload] CameraPayload
{
    uint mode PAYLOAD_MODE;              // MODE_*, and the water's skipped parts (s_OceanSkip) from bit 16
    float travelled PAYLOAD_IN;          // how far the camera's ray came before this one (its footprint)
    float t PAYLOAD_T;                   // the hit's distance, 0 none
    uint missed PAYLOAD_MISSED;          // 1: nothing solid met
    uint flags PAYLOAD_HIT;
    uint instanceID PAYLOAD_HIT;
    uint geometryIndex PAYLOAD_HIT;
    uint primitiveIndex PAYLOAD_HIT;
    float2 barycentrics PAYLOAD_HIT;
    float3 position PAYLOAD_HIT;
    float3 prevPosition PAYLOAD_HIT;     // where this point was last frame (its instance's and vertices' last place)
    uint geometryNormal PAYLOAD_HIT;     // packed unit vectors (PackUnitVector)
    uint shadingNormal PAYLOAD_HIT;
    uint smoothNormal PAYLOAD_HIT;
    // The material, at half precision (PackHalf4: 2026-10-30, 58 numbers to 40).
    uint2 albedoRoughness PAYLOAD_HIT;       // diffuse albedo, roughness
    uint2 specularCoat PAYLOAD_HIT;          // specular F0, clear coat
    uint2 emissiveLift PAYLOAD_HIT;          // emission, the smooth surface's lift
    uint2 transmissionCoat PAYLOAD_HIT;      // diffuse transmission, the coat's roughness
    uint2 throughIor PAYLOAD_HIT;            // transmission (Transparent's colour), index of refraction
    uint2 scatteringDistance PAYLOAD_HIT;    // scattering, transmission distance
    uint2 coverColorShore PAYLOAD_HIT;       // the cover's colour, its shore reach
    uint coverBreakup PAYLOAD_HIT;           // the cover and its breakup, two halves
    uint2 glassTransmittance PAYLOAD_GLASS;  // a shadow ray's glass (GlassFilter), at half precision
    uint2 glassOpenAbsorption PAYLOAD_GLASS;
    uint2 glassOpticalDepth PAYLOAD_GLASS;
};

// The footprint's spread per metre for the camera's rays (ray cones).
float CameraConeSpread()
{
    return RayConePixelSpread(g_Const.camera.tanHalfFovY, g_Const.outputSize.y);
}

// ---- What the pass calls ----------------------------------------------------------------------------

TracedSurface TracedFromPayload(CameraPayload p)
{
    TracedSurface result = (TracedSurface)0;
    result.found = p.missed == 0;
    if (!result.found)
        return result;
    result.t = p.t;
    result.prevPosition = p.prevPosition;
    SurfaceHit hit = (SurfaceHit)0;
    hit.position = p.position;
    hit.geometryNormal = UnpackUnitVector(p.geometryNormal);
    hit.shadingNormal = UnpackUnitVector(p.shadingNormal);
    hit.smoothNormal = UnpackUnitVector(p.smoothNormal);
    const float4 albedoRoughness = UnpackHalf4(p.albedoRoughness);
    const float4 specularCoat = UnpackHalf4(p.specularCoat);
    const float4 emissiveLift = UnpackHalf4(p.emissiveLift);
    const float4 transmissionCoat = UnpackHalf4(p.transmissionCoat);
    const float4 throughIor = UnpackHalf4(p.throughIor);
    const float4 scatteringDistance = UnpackHalf4(p.scatteringDistance);
    const float4 coverColorShore = UnpackHalf4(p.coverColorShore);
    const float2 coverBreakup = float2(f16tof32(p.coverBreakup & 0xFFFFu), f16tof32(p.coverBreakup >> 16));
    hit.lift = emissiveLift.w;
    hit.material.shadingNormal = hit.shadingNormal;
    hit.material.geometryNormal = hit.geometryNormal;
    hit.material.diffuseAlbedo = albedoRoughness.xyz;
    hit.material.specularF0 = specularCoat.xyz;
    hit.material.emissiveColor = emissiveLift.xyz;
    hit.material.roughness = albedoRoughness.w;
    hit.material.baseColor = albedoRoughness.xyz;
    hit.material.opacity = 1.0;
    hit.diffuseTransmission = transmissionCoat.xyz;
    hit.frontFace = (p.flags & OUT_FRONT_FACE) != 0;
    hit.transparent = (p.flags & OUT_TRANSPARENT) != 0;
    hit.thin = (p.flags & OUT_THIN) != 0;
    hit.simulated = (p.flags & OUT_SIMULATED) != 0;
    hit.skin = (p.flags & OUT_SKIN) != 0;
    hit.hair = (p.flags & OUT_HAIR) != 0;
    hit.ior = throughIor.w;
    hit.transmission = throughIor.xyz;
    hit.transmissionDistance = scatteringDistance.w;
    hit.scattering = scatteringDistance.xyz;
    hit.coat = specularCoat.w;
    hit.coatRoughness = transmissionCoat.w;
    hit.cover = coverBreakup.x;
    hit.coverColor = coverColorShore.xyz;
    hit.coverShore = coverColorShore.w;
    hit.coverBreakup = coverBreakup.y;
    result.hit = hit;
    return result;
}

// The statics a surface shader reads, carried to the hit shaders.
uint SurfaceMode()
{
    return (s_SurfaceCameraRay ? MODE_CAMERA : 0u) | (s_SurfacePlain ? MODE_PLAIN : 0u) | (s_OceanSkip << 16);
}

TracedSurface TraceSurface(RayDesc ray, float travelled)
{
    CameraPayload p = (CameraPayload)0;
    p.mode = SurfaceMode();
    p.travelled = travelled;
    // (LIGHTING_TEST2_CAMERA_OMM_2_STATE, a measurement: leaf edges from the micromaps, as bounce light's.)
    // (LIGHTING_TEST2_CAMERA_ALL_SOLID, a measurement: no any-hit shader for the camera's rays.)
    TRACE_RAY_REORDERED(t_SceneBVH, ((g_Const.testFlags2 & LIGHTING_TEST2_CAMERA_OMM_2_STATE) != 0 ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE)
        | ((g_Const.testFlags2 & LIGHTING_TEST2_CAMERA_ALL_SOLID) != 0 ? RAY_FLAG_FORCE_OPAQUE : RAY_FLAG_NONE),
        ray, p, (g_Const.testFlags & LIGHTING_TEST_REORDER) != 0 && (g_Const.testFlags2 & LIGHTING_TEST2_CAMERA_NO_REORDER) == 0);
    return TracedFromPayload(p);
}

// As the compute version's: the opaque surface a hair past a glass face, glass and Cutout surfaces
// ignored (RAY_FLAG_CULL_NON_OPAQUE: no any-hit shader runs).
TracedSurface OpaqueInContact(float3 position, float3 rayDir, float travelled)
{
    const float scale = 1e-3 * max(1.0, max(abs(position.x), max(abs(position.y), abs(position.z))));
    RayDesc probe;
    probe.Origin = position - rayDir * scale;
    probe.Direction = rayDir;
    probe.TMin = 0.0;
    probe.TMax = 2.0 * scale;
    CameraPayload p = (CameraPayload)0;
    p.mode = SurfaceMode();
    p.travelled = travelled;
    TraceRay(t_SceneBVH, RAY_FLAG_CULL_NON_OPAQUE, 0xFF, 0, 1, 0, probe, p);
    TracedSurface result = TracedFromPayload(p);
    if (result.found)
        result.t = max(result.t - scale, 0.0);
    return result;
}

// As TraceTransmittance in SceneAccess.hlsli.
float3 TraceTransmittance(float3 origin, float3 dir, float tMax, bool fromMicromaps)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = tMax;
    CameraPayload p = (CameraPayload)0;
    p.mode = MODE_SHADOW;
    p.glassTransmittance = PackHalf4(1.0, 0.0);
    p.glassOpenAbsorption = PackHalf4(0.0, 0.0);
    p.glassOpticalDepth = PackHalf4(0.0, 0.0);
    TraceRay(t_SceneBVH, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER
        | (fromMicromaps ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE), 0xFF, 0, 1, 0, ray, p);
    if (p.missed == 0)
        return 0.0;   // (something solid in the way)
    GlassFilter f = NoGlass();
    f.transmittance = UnpackHalf4(p.glassTransmittance).xyz;
    f.openAbsorption = UnpackHalf4(p.glassOpenAbsorption).xyz;
    f.opticalDepth = UnpackHalf4(p.glassOpticalDepth).xyz;
    return GlassTransmittance(f, tMax);
}

// As PathTraceRayForLocalLight in Bridge.hlsli: through glass to the first solid thing, and the
// light its triangle is, if any.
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
    CameraPayload p = (CameraPayload)0;
    p.mode = MODE_LIGHT;
    TraceRay(t_SceneBVH, s_VisibilityFromMicromaps ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE, 0xFF, 0, 1, 0, ray, p);
    if (p.missed != 0)
        return false;
    GpuInstance instance = t_Instances[p.instanceID];
    uint firstLight = t_GeometryInstanceToLight[instance.firstGeometryInstance + p.geometryIndex];
    if (firstLight != RAY_NO_LIGHT_INDEX)
    {
        o_lightIndex = firstLight + p.primitiveIndex;
        float b1 = p.barycentrics.x, b2 = p.barycentrics.y;
        float r = 1.0 - b1;
        o_randXY = float2(r * r, r > 0 ? b2 / r : 0);
    }
    return true;
}

// ---- The pass ------------------------------------------------------------------------------------

#ifndef RAY_SURFACE_HIT   // (a surface shader's hit group alone: below)
[shader("raygeneration")]
void RayGen()
{
    GBufferPixel(DispatchRaysIndex().xy);
}

// The camera's pass by default (2026-12-16): the G-buffer without the light picking, then RayGenLights picks each
// pixel's light in a dispatch of its own. RayGen, both in one, is the editor's Camera's Pass Picks Lights Itself.
[shader("raygeneration")]
void RayGenSplit()
{
    GBufferPixel(DispatchRaysIndex().xy, false, false);
}

[shader("raygeneration")]
void RayGenLights()
{
    GBufferPickLight(DispatchRaysIndex().xy);
}

// The measurement's entry point: the camera's ray and the material only (GBufferPixel's `lean`).
[shader("raygeneration")]
void RayGenLean()
{
    GBufferPixel(DispatchRaysIndex().xy, true);
}

[shader("miss")]
void Miss(inout CameraPayload p)
{
    p.t = 0.0;
    p.missed = 1;
}
#endif

// ---- The hit groups, one per surface shader ---------------------------------------------------------

// A surface not marked opaque. Camera rays: a Cutout hole lets them through, glass is a hit (the pass
// follows it itself), as RAY_QUERY_PROCEED. Shadow and light rays: glass lets them through (its share
// added up for a shadow ray), as RAY_QUERY_PROCEED_THROUGH_GLASS.
void AnyHitWithShader(inout CameraPayload p, float2 barycentrics, uint shader)
{
    const float t = RayTCurrent();
    if ((p.mode & (MODE_SHADOW | MODE_LIGHT)) == 0)
    {
        const float spread = CameraConeSpread();
        if (!SurfaceCandidateSolid(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics, WorldRayDirection(),
                p.travelled * spread + t * spread, shader))
            IgnoreHit();
        return;
    }
    const float cone = t * RAY_CONE_BOUNCE_SPREAD;
    GlassFilter one = NoGlass();
    one.stopAtLights = (p.mode & MODE_LIGHT) != 0;
    one.causticsTaken = (p.mode & MODE_CAUSTICS_TAKEN) != 0;
    if (SurfaceCandidateFilters(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics, WorldRayDirection(), t, cone, one, shader))
    {
        if (one.causticsTaken)
            p.mode |= MODE_CAUSTICS_TAKEN;
        if ((p.mode & MODE_SHADOW) != 0)
        {
            p.glassTransmittance = PackHalf4(UnpackHalf4(p.glassTransmittance).xyz * one.transmittance, 0.0);
            p.glassOpenAbsorption = PackHalf4(UnpackHalf4(p.glassOpenAbsorption).xyz + one.openAbsorption, 0.0);
            p.glassOpticalDepth = PackHalf4(UnpackHalf4(p.glassOpticalDepth).xyz + one.opticalDepth, 0.0);
        }
        IgnoreHit();
    }
    else if (!SurfaceCandidateSolid(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics, WorldRayDirection(), cone, shader))
        IgnoreHit();
}

// A camera ray's surface, by its shader (a constant: only it is compiled in), as TraceSurface's; a
// light ray's triangle only. (Returned whole and assigned in the entry point: DXC's payload check
// counts only writes it sees there as certain.)
CameraPayload ClosestHitWithShader(CameraPayload p, float2 barycentrics, uint shader)
{
    const float t = RayTCurrent();
    p.t = t;
    p.instanceID = InstanceID();
    p.geometryIndex = GeometryIndex();
    p.primitiveIndex = PrimitiveIndex();
    p.barycentrics = barycentrics;
    if ((p.mode & MODE_LIGHT) != 0)
        return p;
    s_SurfaceCameraRay = (p.mode & MODE_CAMERA) != 0;
    s_SurfacePlain = (p.mode & MODE_PLAIN) != 0;
    s_OceanSkip = p.mode >> 16;
    const SurfaceHit hit = GetSurfaceHitWithShader(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics,
        WorldRayDirection(), (p.travelled + t) * CameraConeSpread(), shader);
    // The same point on the object, placed with the instance's previous transform (as the compute version).
    float3 objectPos = mul(WorldToObject3x4(), float4(WorldRayOrigin() + WorldRayDirection() * t, 1.0));
    objectPos = PreviousObjectPosition(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics, objectPos);
    p.prevPosition = mul(t_Instances[InstanceID()].prevTransform, float4(objectPos, 1.0));
    p.flags = (hit.frontFace ? OUT_FRONT_FACE : 0u) | (hit.transparent ? OUT_TRANSPARENT : 0u)
        | (hit.thin ? OUT_THIN : 0u) | (hit.simulated ? OUT_SIMULATED : 0u) | (hit.skin ? OUT_SKIN : 0u)
        | (hit.hair ? OUT_HAIR : 0u);
    p.position = hit.position;
    p.geometryNormal = PackUnitVector(hit.geometryNormal);
    p.shadingNormal = PackUnitVector(hit.shadingNormal);
    p.smoothNormal = PackUnitVector(hit.smoothNormal);
    p.albedoRoughness = PackHalf4(hit.material.diffuseAlbedo, hit.material.roughness);
    p.specularCoat = PackHalf4(hit.material.specularF0, hit.coat);
    p.emissiveLift = PackHalf4(hit.material.emissiveColor, hit.lift);
    p.transmissionCoat = PackHalf4(hit.diffuseTransmission, hit.coatRoughness);
    p.throughIor = PackHalf4(hit.transmission, hit.ior);
    p.scatteringDistance = PackHalf4(hit.scattering, hit.transmissionDistance);
    p.coverColorShore = PackHalf4(hit.coverColor, hit.coverShore);
    p.coverBreakup = f32tof16(clamp(hit.cover, -65504.0, 65504.0)) | (f32tof16(clamp(hit.coverBreakup, -65504.0, 65504.0)) << 16);
    return p;
}

#define GBUFFER_HIT_GROUP(i) \
    [shader("closesthit")] \
    void ClosestHit##i(inout CameraPayload p, in BuiltInTriangleIntersectionAttributes attributes) \
    { \
        p = ClosestHitWithShader(p, attributes.barycentrics, i); \
    } \
    [shader("anyhit")] \
    void AnyHit##i(inout CameraPayload p, in BuiltInTriangleIntersectionAttributes attributes) \
    { \
        AnyHitWithShader(p, attributes.barycentrics, i); \
    }
// (Compiled whole, or apart (decision 0004, per-shader compiling: ShaderBuild): with RAY_SURFACE_HITS_APART
// the pipeline's own shaders only, with RAY_SURFACE_HIT=i surface shader i's hit group only.)
#if defined(RAY_SURFACE_HIT)
SURFACE_HIT_GROUP_OF(GBUFFER_HIT_GROUP, RAY_SURFACE_HIT)   // (through a second macro: the number, not its name, pasted on)
#elif !defined(RAY_SURFACE_HITS_APART)
SURFACE_SHADER_LIST(GBUFFER_HIT_GROUP)
#endif

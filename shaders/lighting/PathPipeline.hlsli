// RayEngine - the path tracer's bounce light through a ray tracing pipeline (decision 0004's option B in
// real time; docs/plans/master-shaders.md, B0): what its ray generation shaders share (lighting/PTPathsDxr.hlsl).
// Every surface a path meets is worked out by a hit shader made for its material's surface shader, so
// a ray generation shader holds no surface shader at all (in the compute versions every one is
// compiled in, and the GPU reserves registers for the heaviest everywhere). Shadow rays through glass
// go through the same hit groups (TraceTransmittance below). Include after lighting/PathTracer.hlsli,
// with RAY_PT_PIPELINE and RAY_TRANSMITTANCE_BY_PIPELINE defined before it.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_LIGHTING_PATH_PIPELINE_HLSLI
#define RAY_LIGHTING_PATH_PIPELINE_HLSLI

// What a ray carries. One payload for both kinds of ray (a bounce, and a shadow ray asking what gets
// through), since both use the same hit groups. Each part says which stages read and write it (a
// stage listed as writing a part it doesn't write would lose it).
#define PAYLOAD_MODE : read(caller, closesthit, anyhit) : write(caller, closesthit, anyhit)
#define PAYLOAD_T : read(caller) : write(closesthit, miss)
#define PAYLOAD_MISSED : read(caller) : write(caller, miss)
#define PAYLOAD_HIT : read(caller) : write(closesthit, miss)   // (only read after a hit)
#define PAYLOAD_GLASS : read(caller, anyhit) : write(caller, anyhit)
static const uint MODE_SHADOW = 1u;          // a shadow ray: what glass lets through, stopped by anything solid
static const uint MODE_STOP_AT_LIGHTS = 2u;  // glowing glass is a light the ray must hit (NoGlassStoppingAtLights)
static const uint MODE_PLAIN = 4u;           // the Plain Bounce Materials test
static const uint MODE_SOLID_CUTOUT = 8u;    // the Bounce Rays See Cutouts as Solid test
static const uint MODE_CAUSTICS_TAKEN = 16u; // the waves' caustics counted once (GlassFilter.causticsTaken)
static const uint MODE_FRONT_FACE = 32u;     // out: the hit's front face
struct [raypayload] PathPayload
{
    uint mode PAYLOAD_MODE;
    float t PAYLOAD_T;                 // a bounce: the hit's distance, 0 none
    uint missed PAYLOAD_MISSED;        // 1: nothing solid met (a shadow ray: not blocked)
    uint instanceID PAYLOAD_HIT;
    uint geometryIndex PAYLOAD_HIT;
    uint primitiveIndex PAYLOAD_HIT;
    float2 barycentrics PAYLOAD_HIT;
    float3 position PAYLOAD_HIT;
    uint normal PAYLOAD_HIT;             // packed unit vectors (PackUnitVector)
    uint smoothNormal PAYLOAD_HIT;
    // The material, at half precision (PackHalf4: 2026-10-30, 44 numbers to 32).
    uint2 albedoRoughness PAYLOAD_HIT;   // diffuse albedo, roughness
    uint2 specularCoat PAYLOAD_HIT;      // specular F0, clear coat
    uint2 transmissionCoat PAYLOAD_HIT;  // diffuse transmission, the coat's roughness
    uint2 emissiveLift PAYLOAD_HIT;      // emission, the smooth surface's lift
    // Glass crossed: a bounce keeps its first two (GlassKept: the ones in front of the hit count); a
    // shadow ray adds every one up in the first slots (transmittance0, openAbsorption0, and its
    // optical depth in transmittance1). Colours at half precision, distances whole.
    uint keptCount PAYLOAD_GLASS;
    float t0 PAYLOAD_GLASS;
    float t1 PAYLOAD_GLASS;
    uint2 transmittance0 PAYLOAD_GLASS;
    uint2 openAbsorption0 PAYLOAD_GLASS;
    uint2 transmittance1 PAYLOAD_GLASS;
    uint2 openAbsorption1 PAYLOAD_GLASS;
};

#include "lighting/UnitVector.hlsli"
#include "lighting/Reorder.hlsli"
RAY_REORDER_PAYLOAD(PathPayload)

// ---- What the ray generation shader calls ---------------------------------------------------------

// As TraceTransmittance in SceneAccess.hlsli: 0 behind anything solid, else what the glass on the
// way lets through; its glass asked by the hit groups' any-hit shaders.
float3 TraceTransmittance(float3 origin, float3 dir, float tMax, bool fromMicromaps)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = tMax;
    PathPayload p = (PathPayload)0;
    p.mode = MODE_SHADOW;
    p.transmittance0 = PackHalf4(1.0, 0.0);
    p.openAbsorption0 = PackHalf4(0.0, 0.0);
    p.transmittance1 = PackHalf4(0.0, 0.0);
    TraceRay(t_SceneBVH, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER
        | (fromMicromaps ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE), 0xFF, 0, 1, 0, ray, p);
    if (p.missed == 0)
        return 0.0;   // (something solid in the way)
    GlassFilter f = NoGlass();
    f.transmittance = UnpackHalf4(p.transmittance0).xyz;
    f.openAbsorption = UnpackHalf4(p.openAbsorption0).xyz;
    f.opticalDepth = UnpackHalf4(p.transmittance1).xyz;
    return GlassTransmittance(f, tMax);
}

PathRayPayload TraceBounceByPipeline(RayDesc ray, out PathSurface hitSurface)
{
    PathPayload p = (PathPayload)0;
    const bool twoState = (g_Const.testFlags & LIGHTING_TEST_EXACT_CUTOUT_BOUNCES) == 0;
    p.mode = MODE_STOP_AT_LIGHTS
        | ((g_Const.testFlags & LIGHTING_TEST_PLAIN_BOUNCES) != 0 ? MODE_PLAIN : 0u)
        | ((g_Const.testFlags & LIGHTING_TEST_SOLID_CUTOUT_BOUNCES) != 0 ? MODE_SOLID_CUTOUT : 0u);
    TRACE_RAY_REORDERED(t_SceneBVH, twoState ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE, ray, p,
        (g_Const.testFlags & LIGHTING_TEST_REORDER) != 0);

    PathRayPayload payload = (PathRayPayload)0;
    payload.transmittance = 1.0;
    const bool hit = p.t > 0.0;
    if (hit)
    {
        payload.hitT = p.t;
        payload.instanceID = p.instanceID;
        payload.geometryIndex = p.geometryIndex;
        payload.primitiveIndex = p.primitiveIndex;
        payload.barycentrics = p.barycentrics;
        payload.frontFace = (p.mode & MODE_FRONT_FACE) != 0;
    }
    // The glass in front of the surface (or all of it, out to the sky), as TraceBounceRay; more than
    // two crossings: a shadow ray up to there, as its fallback.
    if (p.keptCount > 0)
    {
        const float upTo = hit ? p.t - min(1e-3, 0.5 * p.t) : ray.TMax;
        if (p.keptCount > GLASS_KEPT)
            payload.transmittance = TraceTransmittance(ray.Origin, ray.Direction, upTo, twoState);
        else
        {
            GlassKept kept = NoGlassKept();
            kept.count = p.keptCount;
            kept.t0 = p.t0;
            kept.transmittance0 = UnpackHalf4(p.transmittance0).xyz;
            kept.openAbsorption0 = UnpackHalf4(p.openAbsorption0).xyz;
            kept.t1 = p.t1;
            kept.transmittance1 = UnpackHalf4(p.transmittance1).xyz;
            kept.openAbsorption1 = UnpackHalf4(p.openAbsorption1).xyz;
            payload.transmittance = KeptGlassTransmittance(kept, upTo);
        }
    }
    payload.glass = payload.transmittance;
    const float fogDistance = payload.hitT > 0 ? payload.hitT : 1.0e4;   // (TraceBounceRay: DXC's crash)
    payload.transmittance *= FogTransmittance(g_Const.fog, ray.Origin, ray.Direction, fogDistance);

    // The surface, as SurfaceFromHit makes it.
    hitSurface = PathEmptySurface();
    if (hit)
    {
        hitSurface.worldPos = p.position;
        hitSurface.viewDepth = p.t;
        hitSurface.normal = UnpackUnitVector(p.normal);
        hitSurface.geoNormal = UnpackUnitVector(p.smoothNormal);
        const float4 albedoRoughness = UnpackHalf4(p.albedoRoughness);
        const float4 specularCoat = UnpackHalf4(p.specularCoat);
        const float4 transmissionCoat = UnpackHalf4(p.transmissionCoat);
        const float4 emissiveLift = UnpackHalf4(p.emissiveLift);
        hitSurface.lift = emissiveLift.w;
        hitSurface.viewDir = -ray.Direction;
        hitSurface.emissive = emissiveLift.xyz * payload.transmittance;
        hitSurface.material.diffuseAlbedo = albedoRoughness.xyz;
        hitSurface.material.diffuseTransmission = (g_Const.testFlags & LIGHTING_TEST_LEAVES_STOP_BOUNCES) != 0 ? 0.0 : transmissionCoat.xyz;
        hitSurface.material.specularF0 = specularCoat.xyz;
        hitSurface.material.roughness = BrdfRoughness(albedoRoughness.w);
        hitSurface.material.coat = specularCoat.w;
        hitSurface.material.coatRoughness = BrdfRoughness(transmissionCoat.w);
        hitSurface.arrivalTint = payload.transmittance;
    }
    return payload;
}

#ifndef RAY_SURFACE_HIT   // (a surface shader's hit group alone: below)
[shader("miss")]
void Miss(inout PathPayload p)
{
    p.t = 0.0;
    p.missed = 1;
}
#endif
// ---- The hit groups, one per surface shader ---------------------------------------------------------

// A surface not marked opaque (Cutout, or glass and water): glass lets the ray through, its share
// kept (a bounce) or added up (a shadow ray); a Cutout hole lets it through untouched; anything else
// is the hit. As RAY_QUERY_PROCEED_THROUGH_GLASS_KEEPING in the compute version.
void AnyHitWithShader(inout PathPayload p, float2 barycentrics, uint shader)
{
    const float t = RayTCurrent();
    const float cone = t * RAY_CONE_BOUNCE_SPREAD;
    s_SurfaceCutoutSolid = (p.mode & MODE_SOLID_CUTOUT) != 0;
    GlassFilter one = NoGlass();
    one.stopAtLights = (p.mode & MODE_STOP_AT_LIGHTS) != 0;
    one.causticsTaken = (p.mode & MODE_CAUSTICS_TAKEN) != 0;
    if (SurfaceCandidateFilters(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics, WorldRayDirection(), t, cone, one, shader))
    {
        if (one.causticsTaken)
            p.mode |= MODE_CAUSTICS_TAKEN;
        if ((p.mode & MODE_SHADOW) != 0)
        {
            p.transmittance0 = PackHalf4(UnpackHalf4(p.transmittance0).xyz * one.transmittance, 0.0);
            p.openAbsorption0 = PackHalf4(UnpackHalf4(p.openAbsorption0).xyz + one.openAbsorption, 0.0);
            p.transmittance1 = PackHalf4(UnpackHalf4(p.transmittance1).xyz + one.opticalDepth, 0.0);
        }
        else
        {
            if (p.keptCount == 0)
            {
                p.t0 = t;
                p.transmittance0 = PackHalf4(one.transmittance, 0.0);
                p.openAbsorption0 = PackHalf4(one.openAbsorption, 0.0);
            }
            else if (p.keptCount == 1)
            {
                p.t1 = t;
                p.transmittance1 = PackHalf4(one.transmittance, 0.0);
                p.openAbsorption1 = PackHalf4(one.openAbsorption, 0.0);
            }
            p.keptCount = min(p.keptCount + 1, GLASS_KEPT + 1);
        }
        IgnoreHit();
    }
    else if (!SurfaceCandidateSolid(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics, WorldRayDirection(), cone, shader))
        IgnoreHit();
}

// A bounce's surface, by its shader (a constant: only it is compiled in), as SurfaceFromHit.
// (Returned whole and assigned in the entry point: DXC's payload check counts only writes it sees
// there as certain.)
PathPayload ClosestHitWithShader(PathPayload p, float2 barycentrics, uint shader)
{
    const float t = RayTCurrent();
    s_SurfaceCameraRay = false;
    s_SurfacePlain = (p.mode & MODE_PLAIN) != 0;
    const SurfaceHit hit = GetSurfaceHitWithShader(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics,
        WorldRayDirection(), t * RAY_CONE_BOUNCE_SPREAD, shader);
    p.t = t;
    p.instanceID = InstanceID();
    p.geometryIndex = GeometryIndex();
    p.primitiveIndex = PrimitiveIndex();
    p.barycentrics = barycentrics;
    if (HitKind() == HIT_KIND_TRIANGLE_FRONT_FACE)
        p.mode |= MODE_FRONT_FACE;
    p.position = hit.position;
    p.normal = PackUnitVector(hit.shadingNormal);
    p.smoothNormal = PackUnitVector(hit.smoothNormal);
    p.albedoRoughness = PackHalf4(hit.material.diffuseAlbedo, hit.material.roughness);
    p.specularCoat = PackHalf4(hit.material.specularF0, hit.coat);
    p.transmissionCoat = PackHalf4(hit.diffuseTransmission, hit.coatRoughness);
    p.emissiveLift = PackHalf4(hit.material.emissiveColor, hit.lift);
    return p;
}

#define PT_HIT_GROUP(i) \
    [shader("closesthit")] \
    void ClosestHit##i(inout PathPayload p, in BuiltInTriangleIntersectionAttributes attributes) \
    { \
        p = ClosestHitWithShader(p, attributes.barycentrics, i); \
    } \
    [shader("anyhit")] \
    void AnyHit##i(inout PathPayload p, in BuiltInTriangleIntersectionAttributes attributes) \
    { \
        AnyHitWithShader(p, attributes.barycentrics, i); \
    }
// (Compiled whole, or apart (decision 0004, per-shader compiling: ShaderBuild): with RAY_SURFACE_HITS_APART
// the pipeline's own shaders only, with RAY_SURFACE_HIT=i surface shader i's hit group only.)
#if defined(RAY_SURFACE_HIT)
SURFACE_HIT_GROUP_OF(PT_HIT_GROUP, RAY_SURFACE_HIT)   // (through a second macro: the number, not its name, pasted on)
#elif !defined(RAY_SURFACE_HITS_APART)
SURFACE_SHADER_LIST(PT_HIT_GROUP)
#endif

#endif // RAY_LIGHTING_PATH_PIPELINE_HLSLI

// RayEngine - the reference path tracer in a ray tracing pipeline (decision 0004's option B; the
// spike in docs/plans/master-shaders.md). The same paths as PathTrace.hlsl (pathtrace/*.hlsli),
// but a ray's surface is worked out by a closest-hit shader made for its material's surface shader:
// one hit group per surface shader, picked per geometry by the shader table (the TLAS instance's
// hit group offset is its mesh's first geometry). The hit shaders hold only our code, so in the end
// a surface shader can be compiled on its own, without the passes it runs in.
// Copyright (c) 2026 RayEngine contributors.
// [Runs apart] surfaces clouds sky volumes

#ifndef RAY_RUNS_VOLUMES   // (the Fog's Shader)
#define RAY_RUNS_VOLUMES
#endif

#pragma pack_matrix(row_major)

#define CLOUDS_FULL_SHADER   // (it walks through the volumetric clouds: sky/Clouds.hlsli)
#include "pathtrace/PathTraceCommon.hlsli"

// What a closest-hit shader hands back. Kept small: the GPU moves it with every ray.
// Shader Model 6.7 and later ask what each stage reads and writes of a payload (6.9 since the
// micromaps of performance P4): the two inputs from the caller, everything else back from the hit.
#define PAYLOAD_IN : write(caller) : read(closesthit, anyhit)
#define PAYLOAD_OUT : write(closesthit, miss) : read(caller)
struct [raypayload] SurfacePayload
{
    float coneWidth PAYLOAD_IN;        // in: the ray's footprint at its origin
    float coneSpread PAYLOAD_IN;       // in: how fast it widens
    float t PAYLOAD_OUT;                // out: the hit's distance (negative: nothing hit)
    uint geometryNormal PAYLOAD_OUT;    // out: unit vectors, packed (PackUnitVector)
    uint shadingNormal PAYLOAD_OUT;
    float roughness PAYLOAD_OUT;
    float3 diffuseAlbedo PAYLOAD_OUT;
    float3 specularF0 PAYLOAD_OUT;
    float3 emission PAYLOAD_OUT;
    float3 diffuseTransmission PAYLOAD_OUT;
    uint transparentFlags PAYLOAD_OUT;  // out: Transparent (S5): PAYLOAD_TRANSPARENT, _FRONT_FACE, _THIN
    float ior PAYLOAD_OUT;
    float3 transmission PAYLOAD_OUT;
    float transmissionDistance PAYLOAD_OUT;
    float3 scattering PAYLOAD_OUT;      // out: water's scattering (R2)
    float coat PAYLOAD_OUT;             // out: Clear Coat (S6)
    float coatRoughness PAYLOAD_OUT;
    uint smoothNormal PAYLOAD_OUT;      // out: the shadow terminator (SurfaceHit.smoothNormal, .lift)
    float lift PAYLOAD_OUT;
};

static const uint PAYLOAD_TRANSPARENT = 1u;
static const uint PAYLOAD_FRONT_FACE = 2u;
static const uint PAYLOAD_THIN = 4u;
static const uint PAYLOAD_SKIN = 8u;
static const uint PAYLOAD_HAIR = 16u;

// A unit vector in 32 bits (octahedral, 16 bits a side: about 0.005 degrees).
uint PackUnitVector(float3 n)
{
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    float2 e = n.xy;
    if (n.z < 0.0)
        e = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    const uint2 q = uint2(round(saturate(e * 0.5 + 0.5) * 65535.0));
    return q.x | (q.y << 16);
}

float3 UnpackUnitVector(uint packed)
{
    const float2 e = float2(packed & 0xFFFFu, packed >> 16) / 65535.0 * 2.0 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    const float fold = saturate(-n.z);
    n.xy += select(n.xy >= 0.0, -fold, fold);
    return normalize(n);
}

TracedSurface TraceSurface(float3 origin, float3 dir, float coneWidth, float coneSpread)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = 1.0e30;

    SurfacePayload payload = (SurfacePayload)0;
    payload.coneWidth = coneWidth;
    payload.coneSpread = coneSpread;
    // Cutout surfaces (leaf cards) as the compute version takes them: their opacity micromaps settle
    // what's surely solid or empty, AnyHit asks the material at the unsure edges (2026-10-30: before,
    // every surface was forced opaque, leaf cards solid, so the comparison wasn't fair).
    TraceRay(t_SceneBVH, RAY_FLAG_NONE, 0xFF, 0, 1, 0, ray, payload);

    TracedSurface traced = (TracedSurface)0;
    traced.hit = payload.t >= 0.0;
    if (traced.hit)
    {
        traced.t = payload.t;
        traced.surface.position = origin + dir * payload.t;
        traced.surface.geometryNormal = UnpackUnitVector(payload.geometryNormal);
        traced.surface.shadingNormal = UnpackUnitVector(payload.shadingNormal);
        traced.surface.material.roughness = payload.roughness;
        traced.surface.material.diffuseAlbedo = payload.diffuseAlbedo;
        traced.surface.material.specularF0 = payload.specularF0;
        traced.surface.material.emissiveColor = payload.emission;
        traced.surface.diffuseTransmission = payload.diffuseTransmission;
        traced.surface.transparent = (payload.transparentFlags & PAYLOAD_TRANSPARENT) != 0;
        traced.surface.frontFace = (payload.transparentFlags & PAYLOAD_FRONT_FACE) != 0;
        traced.surface.thin = (payload.transparentFlags & PAYLOAD_THIN) != 0;
        traced.surface.skin = (payload.transparentFlags & PAYLOAD_SKIN) != 0;
        traced.surface.hair = (payload.transparentFlags & PAYLOAD_HAIR) != 0;
        traced.surface.ior = payload.ior;
        traced.surface.transmission = payload.transmission;
        traced.surface.transmissionDistance = payload.transmissionDistance;
        traced.surface.scattering = payload.scattering;
        traced.surface.coat = payload.coat;
        traced.surface.coatRoughness = payload.coatRoughness;
        traced.surface.smoothNormal = UnpackUnitVector(payload.smoothNormal);
        traced.surface.lift = payload.lift;
    }
    return traced;
}

#include "pathtrace/PathTracePath.hlsli"

#ifndef RAY_SURFACE_HIT   // (a surface shader's hit group alone: below)
[shader("raygeneration")]
void RayGen()
{
    ShadePixel(DispatchRaysIndex().xy);
}

[shader("miss")]
void Miss(inout SurfacePayload payload)
{
    payload.t = -1.0;
}

// A Cutout surface's candidate hit (geometry not marked opaque, at a micromap's unsure part or with
// no micromap): kept where the material's Opacity says solid, passed through where it's a hole, as
// RAY_QUERY_PROCEED does for the compute version. One shader for every hit group.
[shader("anyhit")]
void AnyHit(inout SurfacePayload payload, in BuiltInTriangleIntersectionAttributes attributes)
{
    if (!SurfaceCandidateSolid(InstanceID(), GeometryIndex(), PrimitiveIndex(), attributes.barycentrics, WorldRayDirection(),
            payload.coneWidth + RayTCurrent() * payload.coneSpread))
        IgnoreHit();
}
#endif

// The surface at a hit, by surface shader `shader` (a constant: only that shader is compiled in).
void WriteSurfacePayload(inout SurfacePayload payload, float2 barycentrics, uint shader)
{
    const float t = RayTCurrent();
    const SurfaceHit hit = GetSurfaceHitWithShader(InstanceID(), GeometryIndex(), PrimitiveIndex(), barycentrics,
        WorldRayDirection(), payload.coneWidth + t * payload.coneSpread, shader);
    payload.t = t;
    payload.geometryNormal = PackUnitVector(hit.geometryNormal);
    payload.shadingNormal = PackUnitVector(hit.shadingNormal);
    payload.smoothNormal = PackUnitVector(hit.smoothNormal);
    payload.lift = hit.lift;
    payload.roughness = hit.material.roughness;
    payload.diffuseAlbedo = hit.material.diffuseAlbedo;
    payload.specularF0 = hit.material.specularF0;
    payload.emission = hit.material.emissiveColor;
    payload.diffuseTransmission = hit.diffuseTransmission;
    payload.transparentFlags = (hit.transparent ? PAYLOAD_TRANSPARENT : 0u) | (hit.frontFace ? PAYLOAD_FRONT_FACE : 0u)
        | (hit.thin ? PAYLOAD_THIN : 0u) | (hit.skin ? PAYLOAD_SKIN : 0u) | (hit.hair ? PAYLOAD_HAIR : 0u);
    payload.ior = hit.ior;
    payload.transmission = hit.transmission;
    payload.transmissionDistance = hit.transmissionDistance;
    payload.scattering = hit.scattering;
    payload.coat = hit.coat;
    payload.coatRoughness = hit.coatRoughness;
}

// One closest-hit shader per surface shader: ClosestHit0, ClosestHit1, ... (hit groups Hit0, ...).
#define PATH_TRACE_CLOSEST_HIT(i) \
    [shader("closesthit")] \
    void ClosestHit##i(inout SurfacePayload payload, in BuiltInTriangleIntersectionAttributes attributes) \
    { \
        WriteSurfacePayload(payload, attributes.barycentrics, i); \
    }
// (Compiled whole, or apart (decision 0004, per-shader compiling: ShaderBuild): with RAY_SURFACE_HITS_APART
// the pipeline's own shaders only, with RAY_SURFACE_HIT=i surface shader i's hit group only.)
#if defined(RAY_SURFACE_HIT)
SURFACE_HIT_GROUP_OF(PATH_TRACE_CLOSEST_HIT, RAY_SURFACE_HIT)   // (through a second macro: the number, not its name, pasted on)
#elif !defined(RAY_SURFACE_HITS_APART)
SURFACE_SHADER_LIST(PATH_TRACE_CLOSEST_HIT)
#endif

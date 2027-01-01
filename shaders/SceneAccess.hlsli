// RayEngine - scene data access for ray-traced shaders.
// Reads the GPU scene's instances (SceneTypes.h), Donut's geometry buffer, the materials' property
// blocks (surface/SurfaceProperties.hlsli) and the bindless vertex/index buffers and textures, and
// turns a ray hit into a shading surface.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SCENE_ACCESS_HLSLI
#define RAY_SCENE_ACCESS_HLSLI

#include <donut/shaders/bindless.h>
#include <donut/shaders/binding_helpers.hlsli>
#include <donut/shaders/packing.hlsli>
#include <donut/shaders/scene_material.hlsli>
#include "SceneTypes.h"

// A pass whose own bindings use these registers (the fog's) declares the BVH itself and moves the
// rest (SCENE_ACCESS_OWN_BVH, SCENE_INSTANCES_REGISTER, ...) before including this.
#ifndef SCENE_INSTANCES_REGISTER
#define SCENE_INSTANCES_REGISTER t1
#define SCENE_GEOMETRY_REGISTER t2
#define SCENE_SAMPLER_REGISTER s0
#endif
#ifndef SCENE_ACCESS_OWN_BVH
RaytracingAccelerationStructure t_SceneBVH : register(t0);
#endif
StructuredBuffer<GpuInstance> t_Instances  : register(SCENE_INSTANCES_REGISTER);
ByteAddressBuffer t_GeometryData           : register(SCENE_GEOMETRY_REGISTER);
SamplerState s_MaterialSampler             : register(SCENE_SAMPLER_REGISTER);

VK_BINDING(0, 1) ByteAddressBuffer t_BindlessBuffers[] : register(t0, space1);
VK_BINDING(1, 1) Texture2D t_BindlessTextures[]        : register(t0, space2);
VK_BINDING(2, 1) Texture3D t_BindlessVolumes[]         : register(t0, space3);   // (the same table, 3D textures: the clouds' baked noise)

static const uint c_InvalidOffset = ~0u;

struct SurfaceHit
{
    float3 position;        // world space
    float3 geometryNormal;  // world space, facing the incoming ray: the flat triangle's
    float3 shadingNormal;   // world space, facing the incoming ray
    // The smooth surface the mesh's vertex normals describe (the shadow terminator, Hanika 2021):
    // its normal here (before normal maps; the triangle's own without vertex normals), facing the
    // incoming ray, and how far it lies above the flat triangle along that normal. Light and the
    // rays leaving the surface treat it as the real one, so a low-poly mesh with smooth normals
    // isn't lit or shadowed in triangle-shaped steps where light grazes it.
    float3 smoothNormal;
    float  lift;
    float2 texCoord;
    MaterialSample material;
    float3 diffuseTransmission;   // Translucent: light from behind that comes through (0 otherwise)
    // Transparent (S5): what the reference path tracer needs to send light through.
    bool   transparent;     // the Transparent shading model
    bool   frontFace;       // the ray hit the side the triangle faces: going into a closed mesh
    bool   thin;            // a thin sheet: no bending, no depth
    float  ior;             // index of refraction
    float3 transmission;    // the colour light takes going through (thin: one pass; solid: after transmissionDistance);
                            // skin's: how far its light spreads, metres, per colour
    bool   hair;            // the Hair shading model (decision 0029), a strand: `transmission` is then the way it runs, to its tip,
                            // `transmissionDistance` its tube's corners' distance from its axis, and `scattering` its
                            // roughness round it (x) and its scales' lean (y)
    bool   skin;            // the Skin shading model (decision 0027): its diffuse light comes out somewhere else
    float  transmissionDistance;
    float3 scattering;      // solid only: the scattered share of what the inside takes out (water/WaterLight.h)
    // Standard's Clear Coat (S6): a lacquer layer on top (0 none), and its roughness.
    float  coat;
    float  coatRoughness;
    // A `simulated` water shader's surface (water R7): the camera's pass adds the sun's glitter on it.
    bool   simulated;
    // Transparent's cover (water W2: foam; surface/Cover.h): as the shader gave it.
    float  cover;
    float3 coverColor;
    float  coverShore;
    float  coverBreakup;
};

// ---- The surface shaders (decision 0004, docs/shaders.md) ----
#include "HairStrands.hlsli"
#include "surface/Surface.hlsli"
#include "surface/RayCone.h"

// Whether the hits being worked out are the camera's (SurfaceInput.cameraRay): true unless a pass
// says otherwise, as the path tracers do for bounces off rough surfaces (terrain T1).
static bool s_SurfaceCameraRay = true;
// A test (LIGHTING_TEST_PLAIN_BOUNCES): the hits being worked out skip their surface shader and get
// a plain grey surface, to measure what shading costs.
static bool s_SurfacePlain = false;
// Set while a Cutout surface's Opacity is asked (SurfaceCandidateSolid): textures read then keep
// their alpha's coverage as they shrink with distance (below).
static bool s_SurfaceCoverage = false;
// A test (LIGHTING_TEST_SOLID_CUTOUT_BOUNCES): while set, every Cutout candidate counts as solid.
static bool s_SurfaceCutoutSolid = false;

// A texture at a hit, for surface shaders: its fallback when there's none. The detail level comes
// from the ray's footprint (ray cones, RayCone.h: the base from the hit, plus the texture's size).
float4 SampleTexture(SurfaceTexture map, SurfaceInput input)
{
    if (map.index < 0)
        return map.fallback;
    Texture2D image = t_BindlessTextures[NonUniformResourceIndex(uint(map.index))];
    uint width, height, levels;
    image.GetDimensions(0, width, height, levels);
    const float lod = RayConeTextureLod(input.textureLod, float(width), float(height));
    float4 value = image.SampleLevel(s_MaterialSampler, input.uv, lod);
    // A cutout's alpha at a smaller mip is the average of leaves and the gaps between them, so it
    // falls below the Alpha Clip and far leaves and grass thin away to nothing. Raised by a quarter
    // for each level smaller, it keeps about the coverage the full texture has (the usual fix for
    // alpha-tested foliage in real-time renderers).
    if (s_SurfaceCoverage)
        value.a = saturate(value.a * (1.0 + 0.25 * max(lod, 0.0)));
    return value;
}

// A single-value map at a hit (a `channel` property: roughness, metallic, height): the channel the
// material picked from its texture, inverted if it asked; 1 without one.
float SampleChannel(SurfaceTexture map, SurfaceInput input)
{
    return TextureChannel(map, SampleTexture(map, input));
}

// How solid a Cutout surface is at a hit: its Opacity Map's channel where it has one, else its colour's alpha; kept at about the
// same coverage at smaller mips, as SampleTexture keeps an alpha.
float SampleOpacity(SurfaceTexture color, SurfaceTexture map, SurfaceInput input)
{
    if (map.index < 0)
        return SampleTexture(color, input).a;
    Texture2D image = t_BindlessTextures[NonUniformResourceIndex(uint(map.index))];
    uint width, height, levels;
    image.GetDimensions(0, width, height, levels);
    const float lod = RayConeTextureLod(input.textureLod, float(width), float(height));
    const float value = TextureChannel(map, image.SampleLevel(s_MaterialSampler, input.uv, lod));
    return s_SurfaceCoverage ? saturate(value * (1.0 + 0.25 * max(lod, 0.0))) : value;
}

// Two single-value maps at a hit, read once when they share a texture (the engine packs a material's
// into one; an ORM picked for both is one too).
float2 SampleChannels(SurfaceTexture a, SurfaceTexture b, SurfaceInput input)
{
    SurfaceTexture read = a;
    if (a.index < 0)
        read = b;
    const float4 first = SampleTexture(read, input);
    const float4 second = SameTexture(a, b) || a.index < 0 ? first : SampleTexture(b, input);
    return float2(TextureChannel(a, first), TextureChannel(b, second));
}

// A texture at texture coordinates the shader worked out itself, at a detail level it picks (0 the
// full texture, each 1 half as detailed; a Sky shader reading a star map, say).
float4 SampleTextureLevel(SurfaceTexture map, float2 uv, float level)
{
    if (map.index < 0)
        return map.fallback;
    Texture2D image = t_BindlessTextures[NonUniformResourceIndex(uint(map.index))];
    return image.SampleLevel(s_MaterialSampler, uv, level);
}

// A texture at texture coordinates the shader worked out itself, at the detail a footprint of
// `uvFootprint` (in those coordinates: how much of the texture a pixel covers) holds: as
// SampleTextureLevel, the level from the texture's own size (a water shader laying a foam texture
// on the water by position, say).
float4 SampleTextureFootprint(SurfaceTexture map, float2 uv, float uvFootprint)
{
    if (map.index < 0)
        return map.fallback;
    Texture2D image = t_BindlessTextures[NonUniformResourceIndex(uint(map.index))];
    uint width, height, levels;
    image.GetDimensions(0, width, height, levels);
    return image.SampleLevel(s_MaterialSampler, uv, max(log2(max(uvFootprint * float(max(width, height)), 1e-6)), 0.0));
}

#include "surface/NormalMap.h"

// A normal map's normal, in world space: the texture's
// tangent-space normal (OpenGL-style: green towards the image's top) turned by the mesh's
// MikkTSpace frame as MikkTSpace asks (the interpolated tangent, the bitangent sign x cross(normal,
// tangent), no re-orthogonalising), so baked maps match their bakers. `strength` scales the bumps.
float3 SampleNormalStrength(SurfaceTexture map, SurfaceInput input, float strength)
{
    if (map.index < 0 || input.tangent.w == 0.0 || strength == 0.0)
        return input.normal;
    float3 t = NormalMapDirection(SampleTexture(map, input).xyz);
    t.xy *= strength;
    const float3 bitangent = input.tangent.w * cross(input.normal, input.tangent.xyz);
    float3 n = input.tangent.xyz * t.x + bitangent * t.y + input.normal * t.z;
    if (!(dot(n, n) > 1e-12))
        return input.normal;
    n = normalize(n);
    // Never past the triangle's own side (a strong map at a grazing angle): rays would leave
    // through the surface.
    const float below = dot(n, input.geometryNormal);
    if (below < 0.05)
        n = normalize(n + input.geometryNormal * (0.05 - below));
    return n;
}

// A normal map's normal, in world space, at its full strength (SampleNormalStrength at 1).
float3 SampleNormal(SurfaceTexture map, SurfaceInput input)
{
    return SampleNormalStrength(map, input, 1.0);
}

// ---- A Transparent surface's cover (water W2: foam): surface/Cover.h ----
#include "surface/Cover.h"
#include "surface/Wet.h"

// Whether a hit on a Transparent surface, from outside, may be covered (foam asked for).
bool SurfaceHasCover(SurfaceHit hit)
{
    return hit.transparent && hit.frontFace && (hit.cover > 0.0 || hit.coverShore > 0.0);
}

// How deep the water is under a hit on its surface, metres along the vertical: a ray straight
// down to the first solid thing (glass and Cutout surfaces skipped). Far beyond anything when
// nothing is there (an Ocean with no floor). Only asked where a shader wants shore foam.
float SurfaceDepthBelow(SurfaceHit hit, float shoreDepth)
{
    RayDesc ray;
    ray.Origin = hit.position + float3(0.0, 1e-3, 0.0);   // (from just above: ground touching the surface counts)
    ray.Direction = float3(0.0, -1.0, 0.0);
    ray.TMin = 0.0;
    ray.TMax = shoreDepth + 2e-3;   // (deeper than the shore's reach makes no difference)
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH,
        RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
    query.Proceed();
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? max(query.CommittedRayT() - 1e-3, 0.0) : 1.0e30;
}

// The cover at a hit (its own, or along a shore by the water's depth there).
float SurfaceCoverAt(SurfaceHit hit)
{
    const float depth = hit.coverShore > 0.0 ? SurfaceDepthBelow(hit, hit.coverShore) : 1.0e30;
    return SurfaceCover(hit.cover, depth, hit.coverShore, hit.coverBreakup);
}

// The hit where the cover is: an opaque, rough surface of the cover's colour (foam), facing the
// way the surface does (its waves' normal).
void MakeCoverSurface(inout SurfaceHit hit)
{
    hit.transparent = false;
    hit.thin = false;
    hit.material.baseColor = hit.coverColor;
    hit.material.diffuseAlbedo = hit.coverColor;
    hit.material.specularF0 = 0.02;
    hit.material.metalness = 0.0;
    hit.material.roughness = 0.8;
    hit.diffuseTransmission = 0.0;
    hit.coat = 0.0;
    hit.smoothNormal = hit.geometryNormal;
    hit.lift = 0.0;
}

// ---- Parallax (demo scene, step 2): surface/Parallax.h ----
#include "surface/Parallax.h"

struct ParallaxHeights
{
    SurfaceTexture map;
    SurfaceInput input;
    float Height(float2 uv)
    {
        SurfaceInput at = input;
        at.uv = uv;
        return SampleChannel(map, at);
    }
};

// `input` with its texture coordinates moved to where the ray meets the surface `heightMap`
// describes (white the surface, black `height` metres deep): every texture read with the result
// shows the bumps. Nothing happens without a map, without tangents (a mesh without UVs), or where
// the bumps would be smaller than a texel of the map at the detail the ray reads it (far away,
// and for most bounce rays: they cost nothing there).
SurfaceInput Parallax(SurfaceTexture heightMap, SurfaceInput input, float height)
{
    if (heightMap.index < 0 || input.tangent.w == 0.0 || !(height > 0.0) || !(input.uvPerMetre > 0.0))
        return input;
    const float3 toViewer = -input.rayDirection;
    const float3 bitangent = input.tangent.w * cross(input.normal, input.tangent.xyz);
    const float3 view = float3(dot(toViewer, input.tangent.xyz), dot(toViewer, bitangent), dot(toViewer, input.normal));
    if (!(view.z > 0.0))
        return input;
    const float depthUv = height * input.uvPerMetre;
    Texture2D image = t_BindlessTextures[NonUniformResourceIndex(uint(heightMap.index))];
    uint width, heightTexels, levels;
    image.GetDimensions(0, width, heightTexels, levels);
    const float texel = exp2(max(RayConeTextureLod(input.textureLod, float(width), float(heightTexels)), 0.0)) / float(max(width, heightTexels));
    const float reach = depthUv * min(length(view.xy) / view.z, 8.0);   // (the longest shift, capped as the steps are)
    if (reach < 0.5 * texel)
        return input;
    ParallaxHeights heights;
    heights.map = heightMap;
    heights.input = input;
    input.uv = ParallaxMarch(heights, input.uv, normalize(view), depthUv);
    return input;
}

// Where a hit point was last frame, in its object's own space: where it is now, unless its mesh
// deforms (Deform D2): then the geometry table points at the vertices' previous positions, and the
// point is found there at the same barycentrics. (Motion vectors: the G-buffer.)
float3 PreviousObjectPosition(uint instanceIndex, uint geometryInBlas, uint primitiveIndex, float2 bary2, float3 objectPos)
{
    const GpuInstance instance = t_Instances[instanceIndex];
    const GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + geometryInBlas) * c_SizeOfGeometryData);
    if (geometry.prevPositionOffset == c_InvalidOffset)
        return objectPos;
    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];
    const uint3 indices = indexBuffer.Load3(geometry.indexOffset + primitiveIndex * c_SizeOfTriangleIndices);
    const float3 bary = float3(1.0 - bary2.x - bary2.y, bary2.x, bary2.y);
    const float3 p0 = asfloat(vertexBuffer.Load3(geometry.prevPositionOffset + indices.x * c_SizeOfPosition));
    const float3 p1 = asfloat(vertexBuffer.Load3(geometry.prevPositionOffset + indices.y * c_SizeOfPosition));
    const float3 p2 = asfloat(vertexBuffer.Load3(geometry.prevPositionOffset + indices.z * c_SizeOfPosition));
    return p0 * bary.x + p1 * bary.y + p2 * bary.z;
}

#include "surface/SurfaceShaders.hlsli"

// The material's own shader (from its property block), for GetSurfaceHitWithShader.
#define SURFACE_SHADER_OF_MATERIAL 0xFFFFFFFFu

// `n` turned towards `towards` (both unit length) until it is within acos(minCos) of it.
float3 EaseTowards(float3 n, float3 towards, float minCos)
{
    const float c = dot(n, towards);
    if (c >= minCos)
        return n;
    const float3 across = normalize(n - towards * c + towards * 1e-6);
    return towards * minCos + across * sqrt(1.0 - minCos * minCos);
}

// Builds the surface at a committed triangle hit. `coneWidth`: the ray's footprint there, in metres
// (RayCone.h; 0 reads textures at full detail). `shader`: the surface shader to run, known in a
// ray tracing pipeline's closest-hit shader (one per surface shader; a constant, so only that
// shader is compiled in), or SURFACE_SHADER_OF_MATERIAL to look it up.
// ---- Decals (D1, decision 0019, docs/plans/decals.md) ----
// A decal is a box in the world with a material on a Decal shader, projected along the box's +Z onto
// the surfaces inside it. The scene's decals sit in the surface properties' buffer after the
// materials' blocks (scene/DecalGrid's PackDecalGrid; the engine's block says where): a record each,
// and a grid of 2 m cells found by a hash, each with a short list of the decals touching it, so a hit
// with no decal near reads the engine's word, a header and one slot of the table. For the camera's
// rays only (what it sees in mirrors and through glass too); not on water or glass.
#include "DecalParameters.h"

uint DecalCellHash(int3 cell)
{
    return (uint(cell.x) * 73856093u) ^ (uint(cell.y) * 19349663u) ^ (uint(cell.z) * 83492791u);
}

#ifdef RAY_RUNS_SURFACE_FUNCTIONS
// Where `point` is in decal `index`'s box (-0.5 to 0.5 each way inside it), and whether it is inside.
bool DecalHolds(uint base, uint recordsAt, uint index, float3 position)
{
    const uint at = base + recordsAt + index * (DECAL_RECORD_FLOATS * 4);
    const float4 r0 = asfloat(t_SurfaceProperties.Load4(at));
    const float4 r1 = asfloat(t_SurfaceProperties.Load4(at + 16));
    const float4 r2 = asfloat(t_SurfaceProperties.Load4(at + 32));
    const float3 local = float3(dot(r0.xyz, position) + r0.w, dot(r1.xyz, position) + r1.w, dot(r2.xyz, position) + r2.w);
    return all(abs(local) <= 0.5);
}

// Decal `index` over `surface` at `input`'s point (its box holds the point: DecalHolds).
void ApplyDecal(uint base, uint recordsAt, uint index, SurfaceInput input, float coneWidth, inout SurfaceOutput surface)
{
    const uint at = base + recordsAt + index * (DECAL_RECORD_FLOATS * 4);
    const float4 r0 = asfloat(t_SurfaceProperties.Load4(at));
    const float4 r1 = asfloat(t_SurfaceProperties.Load4(at + 16));
    const float4 r2 = asfloat(t_SurfaceProperties.Load4(at + 32));
    const float3 local = float3(dot(r0.xyz, input.position) + r0.w, dot(r1.xyz, input.position) + r1.w, dot(r2.xyz, input.position) + r2.w);
    const float4 more = asfloat(t_SurfaceProperties.Load4(at + 48));   // its material, its opacity, the cosine of its Angle Fade
    // Angle Fade: how squarely the surface faces the decal (1: head on), none of it past the angle,
    // so a decal on a wall's face doesn't smear down the side of the wall's edge.
    const float3 into = normalize(r2.xyz);   // (the way it projects, in the world)
    const float angle = saturate((abs(dot(input.geometryNormal, into)) - more.z) / DECAL_ANGLE_SOFT);
    if (!(angle > 0.0) && more.z > 0.0)
        return;
    SurfaceInput decal = input;
    decal.uv = float2(local.x + 0.5, 0.5 - local.y);   // (u along the box's width, v down its height)
    // Its textures' detail: the box's width and height are one UV each, so a square metre of the
    // surface is 1 / (width x height) of the texture (the rows' lengths are 1 / width and 1 / height).
    const float uvPerSquareMetre = length(r0.xyz) * length(r1.xyz);
    decal.textureLod = RayConeLodBase(uvPerSquareMetre, 1.0, coneWidth, dot(input.geometryNormal, input.rayDirection));
    decal.uvPerMetre = sqrt(uvPerSquareMetre);
    // Its normal map's directions: +U along the box's width, laid on the surface; up in the map the
    // box's height. Over the surface's normal as it is so far (its own normal map's bumps stay
    // under a decal that has none).
    decal.normal = surface.normal;
    const float3 along = normalize(r0.xyz) - surface.normal * dot(normalize(r0.xyz), surface.normal);
    if (dot(along, along) > 1e-6)
    {
        const float3 tangent = normalize(along);
        decal.tangent = float4(tangent, dot(cross(surface.normal, tangent), r1.xyz) < 0.0 ? -1.0 : 1.0);
    }
    else
        decal.tangent = 0.0;
    const uint surfaceBlock = s_SurfaceBlock;
    s_SurfaceBlock = SurfaceBlockOf(uint(more.x));
    const SurfaceOutput look = RunDecalShader(t_SurfaceProperties.Load(s_SurfaceBlock), decal, surface);
    s_SurfaceBlock = surfaceBlock;
    const float amount = saturate(look.opacity * more.y) * (more.z > 0.0 ? angle : 1.0);
    if (!(amount > 0.0))
        return;
    // What the decal's shader set, over the surface by that amount (what it left alone is the
    // surface's own, so blending it changes nothing).
    surface.baseColor = lerp(surface.baseColor, look.baseColor, amount);
    surface.metallic = lerp(surface.metallic, look.metallic, amount);
    surface.roughness = lerp(surface.roughness, look.roughness, amount);
    surface.specular = lerp(surface.specular, look.specular, amount);
    surface.emission = lerp(surface.emission, look.emission, amount);
    const float3 blended = lerp(surface.normal, look.normal, amount);
    if (dot(blended, blended) > 1e-8)
        surface.normal = normalize(blended);
}

// Every decal over `input`'s point, blended into `surface`: the large ones under its cell's, each
// by Priority (the lists hold what's on top first: the first DECAL_MAX_AT_POINT that hold the point
// are kept, and drawn last to first).
void ApplyDecals(SurfaceInput input, float coneWidth, inout SurfaceOutput surface)
{
    const uint base = t_SurfaceProperties.Load(DECALS_AT_OFFSET);
    if (base == 0u)
        return;
    const uint4 head = t_SurfaceProperties.Load4(base);          // where the records, the table (its mask) and the indices are
    const uint2 more = t_SurfaceProperties.Load2(base + 16);     // how many large decals; whether there's a table
    uint kept[DECAL_MAX_AT_POINT];
    uint count = 0u;
    for (uint large = 0u; large < min(more.x, uint(DECAL_MAX_LARGE)) && count < uint(DECAL_MAX_AT_POINT); ++large)
    {
        const uint index = t_SurfaceProperties.Load(base + head.w + large * 4);
        if (DecalHolds(base, head.x, index, input.position))
            kept[count++] = index;
    }
    const uint largeKept = count;
    const int3 cell = int3(floor(input.position / DECAL_CELL_SIZE));
    if (more.y != 0u && all(cell >= -32768) && all(cell < 32768))
    {
        const uint keyXZ = uint(cell.x + 32768) | (uint(cell.z + 32768) << 16);
        const uint keyY = uint(cell.y + 32768);
        const uint home = DecalCellHash(cell) & head.z;
        for (uint probe = 0u; probe < uint(DECAL_MAX_PROBES); ++probe)
        {
            const uint3 slot = t_SurfaceProperties.Load3(base + head.y + ((home + probe) & head.z) * (DECAL_SLOT_UINTS * 4));
            const uint listed = slot.y >> 16;
            if (listed == 0u)
                break;   // (an empty slot: no decals in this cell)
            if (slot.x != keyXZ || (slot.y & 0xFFFFu) != keyY)
                continue;
            for (uint i = 0u; i < min(listed, uint(DECAL_MAX_LIST)) && count < uint(DECAL_MAX_AT_POINT); ++i)
            {
                const uint index = t_SurfaceProperties.Load(base + head.w + (slot.z + i) * 4);
                if (DecalHolds(base, head.x, index, input.position))
                    kept[count++] = index;
            }
            break;
        }
    }
    // Drawn from the bottom up: the large ones (last kept first), then the cell's. One loop, so the
    // decal's shader is compiled into each material's hit shader once, not twice (2026-12-17: the
    // decal code was about 40% of every opaque material's camera hit shader, and cost 0.2 to 1 ms
    // of the camera's pass with no decals in the scene).
    for (uint d = 0u; d < count; ++d)
    {
        const uint at = d < largeKept ? largeKept - 1u - d : count - 1u - (d - largeKept);
        ApplyDecal(base, head.x, kept[at], input, coneWidth, surface);
    }
}
#else   // (surfaces aren't run by this pass: declared only, as RunSurfaceShader)
void ApplyDecals(SurfaceInput input, float coneWidth, inout SurfaceOutput surface);
#endif

SurfaceHit GetSurfaceHitWithShader(uint instanceIndex, uint geometryInBlas, uint primitiveIndex, float2 bary2, float3 rayDir,
    float coneWidth, uint shader)
{
    GpuInstance instance = t_Instances[instanceIndex];
    GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + geometryInBlas) * c_SizeOfGeometryData);

    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];

    uint3 indices = indexBuffer.Load3(geometry.indexOffset + primitiveIndex * c_SizeOfTriangleIndices);
    float3 bary = float3(1.0 - bary2.x - bary2.y, bary2.x, bary2.y);

    float3 p0 = asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition));
    float3 p1 = asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition));
    float3 p2 = asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition));

    p0 = mul(instance.transform, float4(p0, 1.0));
    p1 = mul(instance.transform, float4(p1, 1.0));
    p2 = mul(instance.transform, float4(p2, 1.0));

    SurfaceHit hit = (SurfaceHit)0;
    hit.position = p0 * bary.x + p1 * bary.y + p2 * bary.z;
    hit.geometryNormal = normalize(cross(p1 - p0, p2 - p0));

    float3 shadingNormal = hit.geometryNormal;
    float3 vn0 = 0, vn1 = 0, vn2 = 0;   // the vertex normals in world space (none: zero)
    if (geometry.normalOffset != c_InvalidOffset)
    {
        float3 n0 = Unpack_RGB8_SNORM(vertexBuffer.Load(geometry.normalOffset + indices.x * c_SizeOfNormal));
        float3 n1 = Unpack_RGB8_SNORM(vertexBuffer.Load(geometry.normalOffset + indices.y * c_SizeOfNormal));
        float3 n2 = Unpack_RGB8_SNORM(vertexBuffer.Load(geometry.normalOffset + indices.z * c_SizeOfNormal));
        // Normals turn with the inverse-transpose of the transform, not the transform itself, or a
        // non-uniform scale (or a lean's tilt, Deform D1) bends them off the surface: the cofactor
        // matrix (columns' cross products; the same up to scale, and normalized below), flipped
        // with a mirroring transform so it still points out.
        const float3 c0 = float3(instance.transform[0][0], instance.transform[1][0], instance.transform[2][0]);
        const float3 c1 = float3(instance.transform[0][1], instance.transform[1][1], instance.transform[2][1]);
        const float3 c2 = float3(instance.transform[0][2], instance.transform[1][2], instance.transform[2][2]);
        const float3 x = cross(c1, c2);
        const float3x3 cofactor = float3x3(x, cross(c2, c0), cross(c0, c1));
        const float mirror = dot(x, c0) < 0.0 ? -1.0 : 1.0;
        vn0 = mul(n0, cofactor) * mirror;
        vn1 = mul(n1, cofactor) * mirror;
        vn2 = mul(n2, cofactor) * mirror;
        vn0 = dot(vn0, vn0) > 0 ? normalize(vn0) : 0;
        vn1 = dot(vn1, vn1) > 0 ? normalize(vn1) : 0;
        vn2 = dot(vn2, vn2) > 0 ? normalize(vn2) : 0;
        const float3 n = vn0 * bary.x + vn1 * bary.y + vn2 * bary.z;
        if (dot(n, n) > 0)
            shadingNormal = normalize(n);
    }

    // The mesh's tangents (normal maps): along +U, and which way +V's bitangent goes (MeshTangents.h);
    // a mirroring transform (negative scale) turns the bitangent over.
    float4 tangent = 0;
    if (geometry.tangentOffset != c_InvalidOffset)
    {
        const float4 t0 = Unpack_RGBA8_SNORM(vertexBuffer.Load(geometry.tangentOffset + indices.x * c_SizeOfNormal));
        const float4 t1 = Unpack_RGBA8_SNORM(vertexBuffer.Load(geometry.tangentOffset + indices.y * c_SizeOfNormal));
        const float4 t2 = Unpack_RGBA8_SNORM(vertexBuffer.Load(geometry.tangentOffset + indices.z * c_SizeOfNormal));
        const float3 t = mul(instance.transform, float4(t0.xyz * bary.x + t1.xyz * bary.y + t2.xyz * bary.z, 0.0));
        const float3x3 basis = (float3x3)instance.transform;
        const float mirrored = dot(cross(basis[0], basis[1]), basis[2]) < 0 ? -1.0 : 1.0;
        if (dot(t, t) > 1e-12)
            tangent = float4(normalize(t), (t0.w < 0.0 ? -1.0 : 1.0) * mirrored);
    }

    hit.texCoord = 0;
    float uvArea = 0;   // (doubled, as the world area below)
    if (geometry.texCoord1Offset != c_InvalidOffset)
    {
        float2 t0 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.x * c_SizeOfTexcoord));
        float2 t1 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.y * c_SizeOfTexcoord));
        float2 t2 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.z * c_SizeOfTexcoord));
        hit.texCoord = t0 * bary.x + t1 * bary.y + t2 * bary.z;
        const float2 e1 = t1 - t0;
        const float2 e2 = t2 - t0;
        uvArea = abs(e1.x * e2.y - e2.x * e1.y);
    }
    const float worldArea = length(cross(p1 - p0, p2 - p0));

    // Which side was hit (for glass: going in or coming out). The mesh's own normals say which way
    // is out, whatever winding its file used; without them, the triangle's winding, turned over by
    // a mirroring transform (negative scale).
    float3 outward = hit.geometryNormal;
    if (geometry.normalOffset != c_InvalidOffset)
    {
        if (dot(outward, shadingNormal) < 0)
            outward = -outward;
    }
    else
    {
        const float3x3 basis = (float3x3)instance.transform;
        if (dot(cross(basis[0], basis[1]), basis[2]) < 0)
            outward = -outward;
    }
    hit.frontFace = dot(outward, rayDir) < 0;

    // Both normals face the incoming ray, so back faces shade like front faces.
    if (dot(hit.geometryNormal, rayDir) > 0)
        hit.geometryNormal = -hit.geometryNormal;
    float side = 1.0;
    if (dot(shadingNormal, hit.geometryNormal) < 0)
    {
        shadingNormal = -shadingNormal;
        side = -1.0;
    }

    // The shadow terminator (Hanika, "Hacking the Shadow Terminator", Ray Tracing Gems II, ch. 4):
    // the point lifted onto the smooth surface the vertex normals describe: from each corner, the
    // hit projected onto that corner's tangent plane when it lies below it, and the barycentric
    // mean of the three. Flat where the vertex normals agree with the triangle (no lift).
    // Only for normals that follow the surface (foliage cards and the like often bend theirs far
    // from their triangles on purpose, to light them as a round clump; see also the end of this
    // function: thin, see-through and cut-out surfaces keep the flat triangle).
    hit.smoothNormal = hit.geometryNormal;
    hit.lift = 0.0;
    float3 m0 = vn0 * side, m1 = vn1 * side, m2 = vn2 * side;
    const float follows = min(dot(m0, hit.geometryNormal), min(dot(m1, hit.geometryNormal), dot(m2, hit.geometryNormal)));
    // Within about 75 degrees (2026-10-18: at 45, triangles where a steep sculpted bump meets
    // flat ground, one corner's normal still pointing up, fell back and went dark); a corner bent
    // past 60 degrees is eased towards the triangle for the lift, so a crease doesn't lift far.
    if (geometry.normalOffset != c_InvalidOffset && follows > 0.26)
    {
        hit.smoothNormal = shadingNormal;
        m0 = EaseTowards(m0, hit.geometryNormal, 0.5);
        m1 = EaseTowards(m1, hit.geometryNormal, 0.5);
        m2 = EaseTowards(m2, hit.geometryNormal, 0.5);
        const float3 lifted = hit.position
            - bary.x * min(0.0, dot(hit.position - p0, m0)) * m0
            - bary.y * min(0.0, dot(hit.position - p1, m1)) * m1
            - bary.z * min(0.0, dot(hit.position - p2, m2)) * m2;
        // (At most half the triangle's size: the lift is a few centimetres on a 2 m terrain triangle.)
        hit.lift = clamp(dot(lifted - hit.position, hit.smoothNormal), 0.0, 0.5 * sqrt(worldArea));
    }

    // The material's surface shader works out its inputs; its shading model turns them into what
    // the lighting reads (decision 0004).
    SurfaceInput input;
    input.position = hit.position;
    input.geometryNormal = hit.geometryNormal;
    input.normal = shadingNormal;
    input.uv = hit.texCoord;
    input.rayDirection = rayDir;
    input.textureLod = RayConeLodBase(uvArea, worldArea, coneWidth, dot(hit.geometryNormal, rayDir));
    input.tangent = tangent;
    input.time = SurfaceTime();
    input.uvPerMetre = worldArea > 0.0 ? sqrt(uvArea / worldArea) : 0.0;
    input.cameraRay = s_SurfaceCameraRay;
    uint shadingModel;
    s_SurfaceBlock = SurfaceBlockOf(geometry.materialIndex);
    SurfaceOutput surface;
    if (s_SurfacePlain)
    {
        surface = DefaultSurfaceOutput(input);
        surface.baseColor = 0.5;
        surface.roughness = 0.8;
        shadingModel = SHADING_MODEL_STANDARD;
    }
    else
    {
        const uint shaderNumber = shader == SURFACE_SHADER_OF_MATERIAL ? t_SurfaceProperties.Load(s_SurfaceBlock) : shader;
        surface = RunSurfaceShader(shaderNumber, input, shadingModel);
        hit.simulated = SurfaceShaderSimulated(shaderNumber);
        // Decals over it: for the camera's rays, not on water or glass (decision 0019).
        if (s_SurfaceCameraRay && shadingModel != SHADING_MODEL_TRANSPARENT)
            ApplyDecals(input, coneWidth, surface);
        // The scene's Surface Effect (surface effects, 2026-11-26): the project's own step after every
        // surface's shader (rain wetting everything, snow settling), for every ray, so bounced light
        // and reflections see it too. Not on water or glass, nor a material that ignores it. With no
        // effect on: one read.
        const uint effectShader = SurfaceEffectShader();
        if (effectShader != SURFACE_EFFECT_NONE && shadingModel != SHADING_MODEL_TRANSPARENT
            && !SurfaceIgnoresEffect())
        {
            const uint surfaceBlock = s_SurfaceBlock;
            // (Its light given off stays the surface's own: the light list asked the surface's shader
            // alone which triangles glow and how brightly, and the two must agree.)
            const float3 emission = surface.emission;
            s_SurfaceBlock = SURFACE_EFFECT_BLOCK;
            RunSurfaceEffect(effectShader, input, surface);
            s_SurfaceBlock = surfaceBlock;
            surface.emission = emission;
        }
    }
    hit.material = ShadeSurface(shadingModel, surface);
    hit.diffuseTransmission = SurfaceDiffuseTransmission(shadingModel, surface);
    hit.transparent = shadingModel == SHADING_MODEL_TRANSPARENT;
    // Wet ground (decision 0015): where the swash's water has been, any solid surface darkens, and
    // shines while a film lies on it, after its own shader (surface/Wet.h).
    if (!hit.transparent)
    {
        const float wetness = OceanWetness(hit.position);
        if (wetness > 0.0)
        {
            hit.material.diffuseAlbedo = WetAlbedo(hit.material.diffuseAlbedo, wetness);
            hit.material.baseColor = WetAlbedo(hit.material.baseColor, wetness);
            hit.material.roughness = WetRoughness(hit.material.roughness, wetness);
            // (Wet cloth: darker, its sheen lying flat; no film shines on it.)
            if (shadingModel == SHADING_MODEL_CLOTH)
            {
                hit.material.roughness = max(hit.material.roughness, BRDF_CLOTH_MIN_ROUGHNESS);
                hit.material.specularF0 *= 1.0 - 0.8 * saturate(wetness);
            }
            else if (shadingModel != SHADING_MODEL_HAIR_SIMPLE)   // (its highlights shine already)
                hit.material.specularF0 = max(hit.material.specularF0, WetFilm(wetness) * 0.02);
        }
    }
    hit.thin = surface.thin;
    hit.ior = max(surface.ior, 1.0);
    hit.skin = shadingModel == SHADING_MODEL_SKIN;
    hit.transmission = hit.skin ? max(surface.scatterDistance, 0.0) : saturate(surface.transmission);
    hit.transmissionDistance = max(surface.transmissionDistance, 1e-4);
    hit.scattering = hit.transparent && !hit.thin ? saturate(surface.scattering) : 0.0;
    hit.hair = shadingModel == SHADING_MODEL_HAIR;
    if (hit.hair)
    {
        const float3 way = dot(tangent.xyz, tangent.xyz) > 0.0 ? tangent.xyz : normalize(p1 - p0);
        hit.transmission = way;
        hit.transmissionDistance = HairTubeRadius(p0, p1, p2, way);
        hit.scattering = float3(saturate(surface.hairRoughnessAround), surface.hairTilt, 0.0);
    }
    // (Cloth, decision 0026, is marked in the coat's place: BrdfCloth.h.)
    hit.coat = shadingModel == SHADING_MODEL_STANDARD ? saturate(surface.coat) : shadingModel == SHADING_MODEL_CLOTH ? BRDF_CLOTH_COAT : 0.0;
    hit.coatRoughness = saturate(surface.coatRoughness);
    hit.cover = hit.transparent ? saturate(surface.cover) : 0.0;
    hit.coverColor = saturate(surface.coverColor);
    hit.coverShore = hit.transparent ? max(surface.coverShore, 0.0) : 0.0;
    hit.coverBreakup = saturate(surface.coverBreakup);
    // (Unit length, whatever the shader returned: the G-buffer carries the lift in its length.)
    hit.shadingNormal = dot(surface.normal, surface.normal) > 0 ? normalize(surface.normal) : hit.smoothNormal;
    if (shadingModel == SHADING_MODEL_HAIR_SIMPLE)   // (hair cards: which way the strands run, and their shine, in the coat's place: BrdfHair.h)
    {
        hit.coat = BrdfHairCoat(hit.shadingNormal, surface.hairDirection);
        hit.coatRoughness = saturate(surface.shine);
    }
    // Leaves, glass and cut-out cards keep the flat triangle: they're thin sheets lit from both
    // sides, often with normals bent on purpose, where a lift would start rays past their
    // neighbours and the smooth normal would call light from behind light from in front.
    const bool cutout = abs(asfloat(t_SurfaceProperties.Load(s_SurfaceBlock + 4))) > 0.0;   // (word 1: the Alpha Clip, 0 unless Cutout; its sign is Ignore Surface Effect)
    // (Cloth that lets no light through is a solid garment, as Standard is.)
    const bool thinSheet = shadingModel != SHADING_MODEL_STANDARD && !hit.skin && !hit.hair && !(shadingModel == SHADING_MODEL_CLOTH && !any(hit.diffuseTransmission > 0.0));
    if (thinSheet || cutout)
    {
        hit.smoothNormal = hit.geometryNormal;
        hit.lift = 0.0;
    }
    return hit;
}

// ---- Cutout (step S4a): holes where a material's Opacity is below its Alpha Clip ----
// Only Cutout materials' geometry is non-opaque in the BLAS, so only their candidate hits come
// here: every ray query (camera, shadows, bounces, the fog's) asks, through RAY_QUERY_PROCEED.

// Whether a candidate hit on a non-opaque triangle is solid there. `coneWidth`: the ray's footprint
// there (the texture's detail level, as for shading; 0: full detail). `shader`: the material's surface
// shader when the caller knows it (a ray tracing pipeline's hit group: every hit there is that
// shader's), so only its Opacity is compiled in (a hit library then holds only its own shader:
// per-shader compiling); by default looked up from the material.
bool SurfaceCandidateSolid(uint instanceIndex, uint geometryInBlas, uint primitiveIndex, float2 bary2, float3 rayDir, float coneWidth,
    uint shader = SURFACE_SHADER_OF_MATERIAL)
{
    if (s_SurfaceCutoutSolid)
        return true;
    GpuInstance instance = t_Instances[instanceIndex];
    GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + geometryInBlas) * c_SizeOfGeometryData);
    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];
    const uint3 indices = indexBuffer.Load3(geometry.indexOffset + primitiveIndex * c_SizeOfTriangleIndices);
    const float3 bary = float3(1.0 - bary2.x - bary2.y, bary2.x, bary2.y);
    const float3 p0 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition)), 1.0));
    const float3 p1 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition)), 1.0));
    const float3 p2 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition)), 1.0));

    SurfaceInput input;
    input.position = p0 * bary.x + p1 * bary.y + p2 * bary.z;
    input.geometryNormal = normalize(cross(p1 - p0, p2 - p0));
    if (dot(input.geometryNormal, rayDir) > 0)
        input.geometryNormal = -input.geometryNormal;
    input.normal = input.geometryNormal;   // (Opacity shouldn't need the smooth normal: it costs on every candidate)
    input.rayDirection = rayDir;
    input.uv = 0;
    float uvArea = 0;
    if (geometry.texCoord1Offset != c_InvalidOffset)
    {
        const float2 t0 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.x * c_SizeOfTexcoord));
        const float2 t1 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.y * c_SizeOfTexcoord));
        const float2 t2 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.z * c_SizeOfTexcoord));
        input.uv = t0 * bary.x + t1 * bary.y + t2 * bary.z;
        const float2 e1 = t1 - t0;
        const float2 e2 = t2 - t0;
        uvArea = abs(e1.x * e2.y - e2.x * e1.y);
    }
    input.textureLod = RayConeLodBase(uvArea, length(cross(p1 - p0, p2 - p0)), coneWidth, dot(input.geometryNormal, rayDir));
    input.tangent = 0;   // (Opacity has no use for normal maps)
    input.time = SurfaceTime();
    input.uvPerMetre = 0.0;   // (nor for parallax)
    input.cameraRay = false;  // (nor for detail)

    s_SurfaceBlock = SurfaceBlockOf(geometry.materialIndex);
    s_SurfaceCoverage = true;
    const bool solid = RunSurfaceOpacity(shader == SURFACE_SHADER_OF_MATERIAL ? t_SurfaceProperties.Load(s_SurfaceBlock) : shader, input)
        >= SurfaceAlphaClip();
    s_SurfaceCoverage = false;
    return solid;
}

// Runs a ray query to the end, committing a Cutout surface's candidate hit only where it is solid.
// `coneOrigin` and `coneSpread`: the ray's footprint at its origin and how fast it widens.
#define RAY_QUERY_PROCEED(query, coneOrigin, coneSpread) \
    while (query.Proceed()) \
    { \
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE \
            && SurfaceCandidateSolid(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), \
                query.CandidateTriangleBarycentrics(), query.WorldRayDirection(), (coneOrigin) + query.CandidateTriangleRayT() * (coneSpread))) \
            query.CommitNonOpaqueTriangleHit(); \
    }

SurfaceHit GetSurfaceHit(uint instanceIndex, uint geometryInBlas, uint primitiveIndex, float2 bary2, float3 rayDir, float coneWidth)
{
    return GetSurfaceHitWithShader(instanceIndex, geometryInBlas, primitiveIndex, bary2, rayDir, coneWidth, SURFACE_SHADER_OF_MATERIAL);
}

// ---- Smooth glass as a filter, in real time (S5b, docs/research/transparency.md) ----
// Transparent materials' geometry is non-opaque in the BLAS too (and reported once per ray), so
// rays that let light through glass see it as candidates. Shadow rays and the path tracer's bounce rays
// go straight through smooth glass (no bending: the reference shows what that misses), taking its
// colour, what it reflects away (Fresnel) and, for a solid object, the fade over the distance
// inside. The candidates come in any order, so the distance inside is added up as: minus the
// distance where the ray goes in, plus where it comes out; a ray that ends inside (going in with
// no way out before its end) adds its end for that object.
struct GlassFilter
{
    float3 transmittance;   // Fresnel and colour so far
    float3 opticalDepth;    // the fade: exp(-opticalDepth), plus the open part below
    float3 openAbsorption;  // absorption of objects gone into without coming out (going in adds, out subtracts)
    bool   stopAtLights;    // set by rays looking for lights: they stop at glowing glass (S6)
    bool   causticsTaken;   // the waves' caustics already taken (water R6: leaving the sea once)
};

GlassFilter NoGlass()
{
    GlassFilter f;
    f.transmittance = 1.0;
    f.opticalDepth = 0.0;
    f.openAbsorption = 0.0;
    f.stopAtLights = false;
    f.causticsTaken = false;
    return f;
}

// For rays that find lights by hitting them (the light picking's rays, the path tracer's bounces): glowing
// glass (neon, a bulb) is a light they must be able to hit, as their weighting against the light
// sampling assumes. Shadow rays pass it like any glass.
GlassFilter NoGlassStoppingAtLights()
{
    GlassFilter f = NoGlass();
    f.stopAtLights = true;
    return f;
}

bool MetGlass(GlassFilter f)
{
    return any(f.transmittance != 1.0) || any(f.opticalDepth != 0.0) || any(f.openAbsorption != 0.0);
}

// What the glass a ray passed lets through, the ray ending at `tMax`.
float3 GlassTransmittance(GlassFilter f, float tMax)
{
    return f.transmittance * exp(-max(f.opticalDepth + max(f.openAbsorption, 0.0) * tMax, 0.0));
}

// Whether a candidate hit lets the light through as glass (or is a Cutout hole in glass; frosted
// glass passes it as clear glass does, S5c);
// if so, its share goes into `filter`.
// `shader`: the surface shader when the caller knows it (a ray tracing pipeline's any-hit shader for
// that shader: only it is compiled in); by default looked up from the material.
bool SurfaceCandidateFilters(uint instanceIndex, uint geometryInBlas, uint primitiveIndex, float2 bary2, float3 rayDir,
    float t, float coneWidth, inout GlassFilter filter, uint shader = SURFACE_SHADER_OF_MATERIAL)
{
    const GpuInstance instance = t_Instances[instanceIndex];
    const GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + geometryInBlas) * c_SizeOfGeometryData);
    if (!SurfaceShaderTransparent(t_SurfaceProperties.Load(SurfaceBlockOf(geometry.materialIndex))))
        return false;   // (Cutout: SurfaceCandidateSolid decides)
    if (!SurfaceCandidateSolid(instanceIndex, geometryInBlas, primitiveIndex, bary2, rayDir, coneWidth, shader))
        return true;    // a hole in Cutout glass: through, untouched
    // (A light ray crossing it, not the camera's: shaders may skip fine detail, SurfaceInput.cameraRay.)
    const bool cameraRay = s_SurfaceCameraRay;
#ifndef RAY_SURFACE_FULL_DETAIL
    s_SurfaceCameraRay = false;
#endif
    const SurfaceHit hit = GetSurfaceHitWithShader(instanceIndex, geometryInBlas, primitiveIndex, bary2, rayDir, coneWidth, shader);
    s_SurfaceCameraRay = cameraRay;
    if (!hit.transparent)
        return false;
    if (filter.stopAtLights && any(hit.material.emissiveColor > 0))
        return false;   // glowing glass: a light (NoGlassStoppingAtLights)
    // (Straight through, so leaving at the angle it came in: Fresnel is the same both ways.)
    const float reflectance = DielectricFresnel(saturate(abs(dot(hit.shadingNormal, rayDir))), hit.ior);
    if (hit.thin)
        filter.transmittance *= (1 - ThinSheetReflectance(reflectance)) * hit.transmission;
    else
    {
        filter.transmittance *= 1 - reflectance;
        // Caustics (water R6): the sun's light leaving a simulated sea through its surface, upwards
        // (from under it towards the sun), the first time: the waves' gain where the ray started
        // (`t` back along it; OceanCaustics says 1 for any other light).
        if (!filter.causticsTaken && !hit.frontFace && rayDir.y > 0.0
            && SurfaceShaderSimulated(t_SurfaceProperties.Load(SurfaceBlockOf(geometry.materialIndex))))
        {
            filter.transmittance *= OceanCaustics(hit.position - rayDir * t, rayDir);
            filter.causticsTaken = true;
        }
        const float3 absorption = TransparentAbsorption(hit.transmission, hit.transmissionDistance);
        filter.opticalDepth += hit.frontFace ? -absorption * t : absorption * t;
        filter.openAbsorption += hit.frontFace ? absorption : -absorption;
    }
    return true;
}

// RAY_QUERY_PROCEED, letting light through smooth glass (adding up its effect in `filter`, a
// GlassFilter the caller starts with NoGlass()).
#define RAY_QUERY_PROCEED_THROUGH_GLASS(query, coneOrigin, coneSpread, filter) \
    while (query.Proceed()) \
    { \
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE \
            && !SurfaceCandidateFilters(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), \
                query.CandidateTriangleBarycentrics(), query.WorldRayDirection(), query.CandidateTriangleRayT(), \
                (coneOrigin) + query.CandidateTriangleRayT() * (coneSpread), filter) \
            && SurfaceCandidateSolid(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), \
                query.CandidateTriangleBarycentrics(), query.WorldRayDirection(), (coneOrigin) + query.CandidateTriangleRayT() * (coneSpread))) \
            query.CommitNonOpaqueTriangleHit(); \
    }

// Glass (and water) a bounce ray crossed, kept with where (performance, 2026-10-28): the crossings
// come in any order, some beyond the surface the ray ends up hitting, so before this the bounce
// traced a second ray up to that surface to find what lay in front of it (running the water's shader
// at its surface again). Keeping the first two crossings with their distances does the same with one
// ray; more than two (`count` above GLASS_KEPT) falls back to the second ray.
#define GLASS_KEPT 2
struct GlassKept
{
    uint count;
    float t0;
    float3 transmittance0;
    float3 openAbsorption0;   // (its optical depth is -openAbsorption * t: SurfaceCandidateFilters)
    float t1;
    float3 transmittance1;
    float3 openAbsorption1;
};

GlassKept NoGlassKept()
{
    GlassKept k = (GlassKept)0;
    return k;
}

// One crossing (`one`, a filter that started as NoGlass) added to all of them (`all`) and kept.
void KeepGlassCrossing(inout GlassFilter all, GlassFilter one, float t, inout GlassKept kept)
{
    all.transmittance *= one.transmittance;
    all.opticalDepth += one.opticalDepth;
    all.openAbsorption += one.openAbsorption;
    all.causticsTaken = all.causticsTaken || one.causticsTaken;
    if (kept.count == 0)
    {
        kept.t0 = t;
        kept.transmittance0 = one.transmittance;
        kept.openAbsorption0 = one.openAbsorption;
    }
    else if (kept.count == 1)
    {
        kept.t1 = t;
        kept.transmittance1 = one.transmittance;
        kept.openAbsorption1 = one.openAbsorption;
    }
    kept.count = min(kept.count + 1, GLASS_KEPT + 1);
}

// What the kept crossings nearer than `tMax` let through (as TraceTransmittance would, up to there).
float3 KeptGlassTransmittance(GlassKept kept, float tMax)
{
    GlassFilter f = NoGlass();
    if (kept.count > 0 && kept.t0 < tMax)
    {
        f.transmittance *= kept.transmittance0;
        f.openAbsorption += kept.openAbsorption0;
        f.opticalDepth -= kept.openAbsorption0 * kept.t0;
    }
    if (kept.count > 1 && kept.t1 < tMax)
    {
        f.transmittance *= kept.transmittance1;
        f.openAbsorption += kept.openAbsorption1;
        f.opticalDepth -= kept.openAbsorption1 * kept.t1;
    }
    return GlassTransmittance(f, tMax);
}

// RAY_QUERY_PROCEED_THROUGH_GLASS, keeping each crossing (`kept`, from NoGlassKept()) as well.
#define RAY_QUERY_PROCEED_THROUGH_GLASS_KEEPING(query, coneOrigin, coneSpread, filter, kept) \
    while (query.Proceed()) \
    { \
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) \
        { \
            GlassFilter one = NoGlass(); \
            one.stopAtLights = filter.stopAtLights; \
            one.causticsTaken = filter.causticsTaken; \
            if (SurfaceCandidateFilters(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), \
                    query.CandidateTriangleBarycentrics(), query.WorldRayDirection(), query.CandidateTriangleRayT(), \
                    (coneOrigin) + query.CandidateTriangleRayT() * (coneSpread), one)) \
                KeepGlassCrossing(filter, one, query.CandidateTriangleRayT(), kept); \
            else if (SurfaceCandidateSolid(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), \
                    query.CandidateTriangleBarycentrics(), query.WorldRayDirection(), (coneOrigin) + query.CandidateTriangleRayT() * (coneSpread))) \
                query.CommitNonOpaqueTriangleHit(); \
        } \
    }

// How much light gets from `origin` to `tMax` along `dir`: 0 if something solid is in the way,
// else what smooth glass on the way lets through (1 with none).
// `fromMicromaps` (performance P4): Cutout leaves' unsure edges settled from their opacity
// micromaps (two-state, exact to a few texels) instead of asking the material: for soft light only
// (the fog's light shafts, a bounce's glass), never the shadows the camera sees directly.
#ifdef RAY_TRANSMITTANCE_BY_PIPELINE
// (A ray tracing pipeline's ray generation shader defines it with TraceRay, so no surface shader is
// compiled into it: lighting/PathPipeline.hlsli.)
float3 TraceTransmittance(float3 origin, float3 dir, float tMax, bool fromMicromaps = false);
#else
// What stopped the last shadow ray traced here: its instance, or SHADOW_BLOCKER_NONE (nothing solid in the way; or the
// ray went through a ray tracing pipeline, which doesn't say). For RayDenoiser's moving-caster rule (DirectShade.hlsl).
static const uint SHADOW_BLOCKER_NONE = 0xffffffffu;
static uint s_ShadowBlocker = SHADOW_BLOCKER_NONE;
float3 TraceTransmittance(float3 origin, float3 dir, float tMax, bool fromMicromaps = false)
{
    s_ShadowBlocker = SHADOW_BLOCKER_NONE;
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0;
    ray.TMax = tMax;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
    query.TraceRayInline(t_SceneBVH, fromMicromaps ? RAY_FLAG_FORCE_OMM_2_STATE : RAY_FLAG_NONE, 0xFF, ray);
    GlassFilter filter = NoGlass();
    RAY_QUERY_PROCEED_THROUGH_GLASS(query, 0.0, RAY_CONE_BOUNCE_SPREAD, filter)
    if (query.CommittedStatus() != COMMITTED_NOTHING)
    {
        s_ShadowBlocker = query.CommittedInstanceID();
        return 0.0;
    }
    return GlassTransmittance(filter, tMax);
}
#endif
// The clouds (lights and sky K4a): every pass that sees the sky or the sun reads them from the engine's block.
#include "sky/Clouds.hlsli"

#endif // RAY_SCENE_ACCESS_HLSLI

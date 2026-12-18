// RayEngine - the GPU scene contract: what the renderer reads about the scene.
// Shared between C++ and HLSL. Built from the ECS by src/render/GpuScene; renderers never read
// the ECS directly (see docs/spec/02-rendering-and-environment.md, "The renderer seam").
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SCENE_TYPES_H
#define RAY_SCENE_TYPES_H

#ifdef __cplusplus
#include <cstdint>
namespace ray::shader
{
typedef uint32_t uint;
#endif

// One placed mesh. Its index in the instance buffer is also its TLAS instance ID.
// A solid particle's slot (particles P4): placed by particles/SolidInstances.hlsl, not the scene;
// no lights of its own (an emissive mesh's triangles aren't added per slot).
#define GPU_INSTANCE_SOLID_PARTICLE 1u
// A Water's tile (a Plane's or an Ocean's): its TLAS entry has instance mask RAY_MASK_WATER alone, so a
// ray traced with RAY_MASK_NOT_WATER passes through the water (the reflection layer's mirror rays,
// 2026-11-10). Every other entry has all the bits, so rays traced with
// 0xFF (all of them, normally) meet both.
#define GPU_INSTANCE_WATER 2u
// An instance the lean pass sways (deform/Lean.hlsl sets and clears it each dispatch): its transform changes every
// frame in wind without the object going anywhere, so the moving-caster rule (DirectShade.hlsl) leaves it out.
#define GPU_INSTANCE_LEANS 4u
#define RAY_MASK_WATER 0x02u
#define RAY_MASK_NOT_WATER 0xFDu

struct GpuInstance
{
#ifdef __cplusplus
    float transform[12];        // object to world, 3x4, rows of [rotation/scale | translation]
    float prevTransform[12];    // last frame's, for motion
#else
    row_major float3x4 transform;
    row_major float3x4 prevTransform;
#endif
    uint firstGeometryIndex;    // into the geometry buffer (a mesh's geometries are consecutive)
    uint geometryCount;
    uint firstGeometryInstance; // running count over instances of their geometries; indexes per-geometry-instance tables
    uint flags;                 // GPU_INSTANCE_* (0: an object of the scene)
};

#ifdef __cplusplus
static_assert(sizeof(GpuInstance) == 112, "GpuInstance layout must match HLSL");
} // namespace ray::shader
#endif

#endif // RAY_SCENE_TYPES_H

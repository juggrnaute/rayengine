// RayEngine - Volumes: boxes of mist, smoke or glow a Volume shader fills (decision 0025, step 2; the Volume component). Each has a grid
// of cells of its own, filled by fog/VolumeFill.hlsl; all of them lie in one 3D texture, one after another along its
// depth. This is one box as every pass that looks through it reads it (fog/VolumeBoxes.hlsli). Shared by the C++ side and the shaders.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_VOLUME_BOXES_H
#define RAY_VOLUME_BOXES_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

#define VOLUMES_MOST 8u            // boxes drawn at once, the nearest first
#define VOLUME_GROUP 4u            // the filling pass's groups, a side: a box's cells are a multiple of it

struct VolumeBox
{
    float4 toLocalX;               // the world to the box, 0 to 1 along each side: dot(xyz, position) + w
    float4 toLocalY;
    float4 toLocalZ;
    float3 atlasAt;                // where its cells start in the texture, 0 to 1
    float  strength;               // how much of its thickness and glow shows (it fades out towards its Max Distance)
    float3 atlasSize;              // and how much of the texture they take
    float  pad0;
    float3 halfCell;               // half a cell of the texture: reads stay this far inside, so a neighbour never shows
    float  pad1;
    float3 cells;                  // its cells along each side
    float  pad2;
};

// One box being filled (push constants).
struct VolumeFillConstants
{
    float4 toWorldX;               // the box, 0 to 1 along each side, to the world
    float4 toWorldY;
    float4 toWorldZ;
    uint3  cells;
    uint   block;                  // its shader's number and settings: which block of the pass's property buffer
    uint3  atlasAt;                // its first cell in the texture
    uint   slot;                   // which box it is (its thickest cell is kept there)
    float3 color;                  // the component's Color and Density
    float  density;
    float3 edge;                   // how far in from each side it fades, as a share of the box
    float  footprint;              // a cell's longest side, metres
};

// One glowing box made into lights (push constants; fog/VolumeLights.hlsl): it's split into chunks, a light each.
#define VOLUME_LIGHT_CHUNKS 4u     // chunks along its longest side (so at most 64 lights a box)
struct VolumeLightConstants
{
    float4 toWorldX;               // the box, 0 to 1 along each side, to the world
    float4 toWorldY;
    float4 toWorldZ;
    uint3  cells;
    uint   firstLight;             // its first light's number
    uint3  atlasAt;                // its first cell in the texture
    float  cellVolume;             // cubic metres a cell, times how much of its glow shows (VolumeBox's strength)
    uint3  chunks;
    uint   pad0;
};

#ifdef __cplusplus
static_assert(sizeof(VolumeLightConstants) == 96, "VolumeLightConstants as push constants (128 bytes at most)");
static_assert(sizeof(VolumeBox) == 112, "VolumeBox as the shaders read it");
static_assert(sizeof(VolumeFillConstants) == 112, "VolumeFillConstants as push constants (128 bytes at most)");
} // namespace ray::shader
#endif

#endif // RAY_VOLUME_BOXES_H

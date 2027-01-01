// RayEngine - the skinning pass's constants (animation A2), shared by C++ and HLSL.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SKIN_PARAMETERS_H
#define RAY_SKIN_PARAMETERS_H

#ifdef __cplusplus
#include <cstdint>
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

#define SKIN_GROUP_SIZE 64

struct SkinConstants
{
    uint vertexCount;
    uint positionOffset;    // byte offsets in both buffers (the rest pose and the vertices rays see)
    uint prevPositionOffset;
    uint normalOffset;      // 0xFFFFFFFF: none
    uint tangentOffset;     // 0xFFFFFFFF: none
    uint skinOffset;        // in the rest buffer: per vertex 4 bone numbers, then 4 weights, 16 bits each
    uint paletteOffset;     // the mesh's first bone in the palette (3 float4 rows a bone)
    uint boneCount;
    // Blend shapes, moved before the bones (docs/plans/blend-shapes.md).
    uint shapeOffset;       // in the rest buffer: each vertex's point, where each point's entries start (shapePoints + 1), then the entries; 0xFFFFFFFF: none, or all at 0
    uint shapeWeights;      // this copy's first weight in the palette (a float4 holds two shapes': position scale x weight, weight)
    uint shapeCount;
    uint shapePoints;       // the points the shapes move (a point is a vertex or several: a texture seam)
};

// One entry: a shape that moves the point, and how far at weight 1. 12 bytes.
//   x: the shape's number (low 16 bits), position x   y: position y, z   z: the normal's change, 10 bits each

#ifdef __cplusplus
static_assert(sizeof(SkinConstants) == 48, "SkinConstants must match HLSL");
} // namespace ray::shader
#endif

#endif // RAY_SKIN_PARAMETERS_H

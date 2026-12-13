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
};

#ifdef __cplusplus
static_assert(sizeof(SkinConstants) == 32, "SkinConstants must match HLSL");
} // namespace ray::shader
#endif

#endif // RAY_SKIN_PARAMETERS_H

// RayEngine - a normal map's direction from its colour. Many normal maps (BC5 .dds files) hold red and
// green alone, x and y, and the graphics card reads their blue as 0. The texture cache's copies have
// their blue made again (assets/DdsDecode), but until a copy is made the file itself is drawn: its z
// is made here, or the normal would face into the surface and come back out with its bumps 20 times
// too steep (Bistro's training captures, found 2026-12-30).
// Shared by the C++ side (its tests) and the shaders (SceneAccess.hlsli, Terrain.hlsli).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_NORMAL_MAP_H
#define RAY_NORMAL_MAP_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define NORMAL_MAP_INLINE inline
#else
#define NORMAL_MAP_INLINE
#endif

// The tangent-space normal (z out of the surface) `color` stands for, as stored, not normalised. A
// blue of 0 means the map has none: a baked normal never faces straight in.
NORMAL_MAP_INLINE float3 NormalMapDirection(float3 color)
{
    float3 t = color * 2.0f - 1.0f;
    if (color.z < 0.001f)
    {
        const float left = 1.0f - t.x * t.x - t.y * t.y;
        t.z = left > 0.0f ? sqrt(left) : 0.0f;
    }
    return t;
}

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_NORMAL_MAP_H

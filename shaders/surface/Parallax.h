// RayEngine - parallax occlusion mapping (demo scene, step 2, 2026-10-15; also called pixel
// displacement): a height map makes a flat surface look carved, by reading every
// texture where the ray would have met the bumpy surface instead of where it met the flat one.
// The triangles don't move: silhouettes stay flat, and shadows fall as on the flat surface.
// Shared by the C++ side (its tests) and the shaders (SceneAccess.hlsli's Parallax).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_PARALLAX_H
#define RAY_PARALLAX_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define PARALLAX_INLINE inline
#else
#define PARALLAX_INLINE
#endif

// The fewest and most steps down through the height: the most looking along the surface, where
// the shift is longest; the fewest looking straight down.
#define PARALLAX_MIN_STEPS 8
#define PARALLAX_MAX_STEPS 32
// Once the ray is under the map, this many more reads home in on where it crossed (the secant
// method: each read between the last point above and the first below, where the two lines meet).
// Without them the crossing is found only to within a step, which shows as terraces on steep
// slopes of the map seen at a low angle (2026-10-18).
#define PARALLAX_REFINE_STEPS 5

// Where the ray, coming in towards `view` (unit length, in the surface's tangent space: x along
// the texture's +U, y towards the image's top, z out of the surface), meets the height field, as
// texture coordinates. `uv`: where it met the flat surface. `depthUv`: the deepest the surface goes
// (black in the map; white is the flat surface itself), in texture units. `heights.Height(uv)`:
// the map, 0 to 1. Steps down through the depth until under the surface, then homes in on the
// crossing between the last two steps (PARALLAX_REFINE_STEPS reads), and takes the point where the
// ray's depth crosses the map's between the closest two (linearly).
template<typename Heights>
PARALLAX_INLINE float2 ParallaxMarch(Heights heights, float2 uv, float3 view, float depthUv)
{
    if (!(view.z > 1e-3) || !(depthUv > 0.0f))
        return uv;
    const float t = view.z > 1.0f ? 1.0f : view.z;
    const int steps = int(float(PARALLAX_MAX_STEPS) + (float(PARALLAX_MIN_STEPS) - float(PARALLAX_MAX_STEPS)) * t + 0.5f);
    const float stepDepth = 1.0f / float(steps);
    // Going a step deeper moves the point away from the viewer: across by the view's slope, in
    // texture units (+V runs down the image, the view's y up it).
    // (Along the surface, the slope is capped at 8, as a rasterizer's parallax is: the shift would
    // grow without end.)
    const float2 shift = float2(-view.x, view.y) * (depthUv * stepDepth / (view.z < 0.125f ? 0.125f : view.z));

    float2 at = uv;
    float depth = 0.0f;                          // the ray's, 0 at the flat surface to 1 at the deepest
    float surface = 1.0f - heights.Height(at);   // the map's, the same way
    float2 previousAt = at;
    float previousDepth = 0.0f;
    float previousSurface = surface;
    for (int i = 0; i < steps && depth < surface; ++i)
    {
        previousAt = at;
        previousDepth = depth;
        previousSurface = surface;
        at = at + shift;
        depth += stepDepth;
        surface = 1.0f - heights.Height(at);
    }
    if (depth < surface)
        return at;   // (still above it at the deepest: there)
    float above = previousSurface - previousDepth;   // how far above the map the last step was
    float below = depth - surface;                   // how far below this one is
    for (int k = 0; k < PARALLAX_REFINE_STEPS; ++k)
    {
        const float w = above + below > 0.0f ? above / (above + below) : 0.0f;
        const float2 middleAt = previousAt + (at - previousAt) * w;
        const float middleDepth = previousDepth + (depth - previousDepth) * w;
        const float middleSurface = 1.0f - heights.Height(middleAt);
        if (middleDepth < middleSurface)
        {
            previousAt = middleAt;   // still above: the crossing is past it
            previousDepth = middleDepth;
            above = middleSurface - middleDepth;
        }
        else
        {
            at = middleAt;           // under: the crossing is before it
            depth = middleDepth;
            below = middleDepth - middleSurface;
        }
    }
    const float w = above + below > 0.0f ? above / (above + below) : 0.0f;
    return previousAt + (at - previousAt) * w;
}

#undef PARALLAX_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_PARALLAX_H

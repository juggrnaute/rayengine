// RayEngine - a Transparent surface's cover (water plan W2, 2026-10-19): an opaque, rough layer
// over part of a clear surface, foam on water first (frost or dirt on glass could use it too).
// Where it covers, the surface is that layer: the camera sees it, it is lit as a rough surface, and
// no light passes. A shader gives the cover it wants (crest foam, from its waves) and, for foam
// along a shore, how deep the water may be for it to gather and a breakup pattern; the engine knows
// how deep the water is under the point (a ray down to what's below), and the two make the cover.
// Shared by the C++ side (its tests) and the shaders (SceneAccess.hlsli).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_COVER_H
#define RAY_COVER_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define COVER_INLINE inline
// (No standard headers: the shader build's include scanner reads past #ifdef and wants every file.)
inline float CoverSaturate(float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
#else
#define COVER_INLINE
#define CoverSaturate saturate
#endif

// The breakup's soft edge: how far the shore's closeness must pass the pattern for full cover.
#define COVER_SHORE_SOFTNESS 0.2

// Foam along a shore: from how deep the water is under the point (`depth`, metres, along the
// vertical), how deep it may be for foam to gather (`shoreDepth`, metres; 0: none) and the
// shader's breakup pattern there (0 to 1): at the water's edge, foam wherever the pattern is below
// about 0.8 (nearly all of it); half as deep as `shoreDepth`, only where it's low (lines and
// blotches); from `shoreDepth` down, none. Never a solid band: the pattern's highest parts stay
// clear even at the edge (2026-10-19: the first version's band looked painted on).
COVER_INLINE float ShoreCover(float depth, float shoreDepth, float breakup)
{
    if (!(shoreDepth > 0.0f) || !(depth < shoreDepth))
        return 0.0f;
    const float near = 1.0f - CoverSaturate(depth / shoreDepth);
    return CoverSaturate((near - CoverSaturate(breakup)) / COVER_SHORE_SOFTNESS);
}

// The whole cover: the shader's own (crest foam) or the shore's, whichever is more.
COVER_INLINE float SurfaceCover(float cover, float depth, float shoreDepth, float breakup)
{
    const float shore = ShoreCover(depth, shoreDepth, breakup);
    const float own = CoverSaturate(cover);
    return own > shore ? own : shore;
}

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_COVER_H

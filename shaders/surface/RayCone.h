// RayEngine - a ray's footprint on a surface (ray cones, after Akenine-Moller et al., "Improved
// Shader and Texture Level of Detail Using Ray Cones", 2021), shared by the C++ side (its tests)
// and the shaders. A rasterizer picks a texture's detail level from screen derivatives; a ray has
// none, so it carries a cone instead: its width grows with the distance travelled, and where it
// hits, the width over the size of a texel says which mip level to read. Without it every texture
// is read at full detail, which sparkles and shimmers in the distance (step S1b of
// docs/plans/master-shaders.md).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_RAY_CONE_H
#define RAY_RAY_CONE_H

#ifdef __cplusplus
#include <cmath>
namespace ray::shader
{
#define RAY_CONE_INLINE inline
inline float RayConeLog2(float x) { return std::log2(x); }
inline float RayConeAbs(float x) { return std::fabs(x); }
inline float RayConeMax(float a, float b) { return a > b ? a : b; }
#else
#define RAY_CONE_INLINE
#define RayConeLog2 log2
#define RayConeAbs abs
#define RayConeMax max
#endif

// The angle a camera ray's cone widens by per metre: one pixel's height at a distance of 1 m.
RAY_CONE_INLINE float RayConePixelSpread(float tanHalfFovY, float viewportHeight)
{
    return 2.0 * tanHalfFovY / RayConeMax(viewportHeight, 1.0);
}

// The spread after a bounce off a surface that isn't a mirror: rays from rough and diffuse
// surfaces scatter, and the textures they hit only show blurred in the light they bring (about 1
// degree; a fixed approximation of the paper's curvature and roughness terms).
#define RAY_CONE_BOUNCE_SPREAD 0.02

// The texture-independent part of the detail level at a hit (log2): from the triangle's texture
// area over its world area (`uvArea`, `worldArea`: any common factor, e.g. both doubled), the cone's
// width there (metres) and the cosine between the ray and the surface. Add 0.5 x log2(width x height)
// of a texture to get its mip level. Very low (full detail) when any of them is missing.
RAY_CONE_INLINE float RayConeLodBase(float uvArea, float worldArea, float coneWidth, float cosine)
{
    if (!(uvArea > 0.0) || !(worldArea > 0.0) || !(coneWidth > 0.0))
        return -100.0;
    return 0.5 * RayConeLog2(uvArea / worldArea) + RayConeLog2(coneWidth) - RayConeLog2(RayConeMax(RayConeAbs(cosine), 1e-3));
}

// A texture's mip level (0 = full detail) at a hit, from the base above.
RAY_CONE_INLINE float RayConeTextureLod(float lodBase, float textureWidth, float textureHeight)
{
    return RayConeMax(lodBase + 0.5 * RayConeLog2(RayConeMax(textureWidth * textureHeight, 1.0)), 0.0);
}

// The base level for one reading that stands for a whole triangle (the light list's emission, one
// value per triangle): a footprint the size of the triangle's texture area (`uvArea` doubled, as
// above), so the reading is the texture's average over it. Full detail when it has no texture area.
RAY_CONE_INLINE float RayConeTriangleLodBase(float uvArea)
{
    if (!(uvArea > 0.0))
        return -100.0;
    return 0.5 * RayConeLog2(0.5 * uvArea);
}

#undef RAY_CONE_INLINE
#ifndef __cplusplus
#undef RayConeLog2
#undef RayConeAbs
#undef RayConeMax
#endif

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_RAY_CONE_H

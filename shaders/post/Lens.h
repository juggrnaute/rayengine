// RayEngine - lens effects (post effects; 2026-10-15, spec 03 "Post effects to come"): what
// the Vignette, Lens Distortion and Film Grain components do, as functions of where a pixel is. Each
// a few instructions in the post pass's last step. Shared by the C++ side (its tests) and the post
// pass (shaders/post/Post.hlsl).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LENS_H
#define RAY_LENS_H

#ifdef __cplusplus
#include <cmath>
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define LENS_INLINE inline
#define LENS_POW(x, y) std::pow(x, y)
#else
#define LENS_INLINE
#define LENS_POW(x, y) pow(x, y)
#endif

// How much light reaches `uv` (0 to 1 across the screen) through the Vignette: 1 at the centre,
// falling off towards the edges and most in the corners. `aspect` (width / height) keeps it round.
LENS_INLINE float VignetteMask(float2 uv, float intensity, float smoothness, float aspect)
{
    const float2 d = float2((uv.x - 0.5f) * aspect, uv.y - 0.5f) * (2.0f * intensity / (aspect > 1.0f ? aspect : 1.0f));
    float open = 1.0f - (d.x * d.x + d.y * d.y);
    open = open < 0.0f ? 0.0f : open;
    return LENS_POW(open, 0.2f + 5.0f * smoothness);
}

// Where the pixel at `uv` reads the image from, through Lens Distortion: positive `amount` bows
// straight lines outward (barrel, a wide lens: towards the edges each pixel reads from further out,
// so more is squeezed in), negative inward (pincushion); `scale` above 1 zooms in (hides the edges,
// which barrel distortion reads from beyond the image). 0 and 1: `uv` itself.
LENS_INLINE float2 LensDistort(float2 uv, float amount, float scale, float aspect)
{
    float2 p = (uv - float2(0.5f, 0.5f)) / (scale > 0.01f ? scale : 0.01f);
    const float2 q = float2(p.x * aspect, p.y);
    const float r2 = (q.x * q.x + q.y * q.y) / (aspect * aspect * 0.25f + 0.25f);   // 1 in the corners
    p = p * (1.0f + 0.5f * amount * r2);
    return p + float2(0.5f, 0.5f);
}

#undef LENS_INLINE
#undef LENS_POW

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_LENS_H

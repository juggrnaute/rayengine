// RayEngine - a limit on lamps mirrored in glass behind glass (2026-12-31: bright specks in Bistro's bar shelves, a still
// camera, every denoiser). The inner wall of a bottle mirrors a few percent of a lamp far brighter than the picture's white, and a
// curved wall shrinks the lamp below a pixel: the frame's one ray hits it (a white speck) or misses it (nothing). Limited, a hit is
// no brighter than the picture shows anyway; a lamp that fills its pixels every frame, as in a flat window's far side, stays bright.
// Off by default (a measurement): the author, the same day, "only 'a quarter' makes it slightly less noisy", so the noise is mostly not
// that bright; what helps DLSS-RR is denoising it (GBufferCommon.hlsli, lampsInLayer).
// Not in the Reference, a Final film or a training capture (the limit is 0 there). Limiting one sample's light to calm such specks
// is an old practice in path tracing ("firefly clamping"); this one is relative to the exposure, and only for this reflection.
// Shared with C++: the tests run it.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_GLASS_LIMITS_H
#define RAY_GLASS_LIMITS_H

#ifdef __cplusplus
#define GLASS_LIMIT_INLINE inline
#else
#define GLASS_LIMIT_INLINE
#endif

// What light of this brightness is multiplied by. `limit`: 0, none.
GLASS_LIMIT_INLINE float LampInGlassScale(float luminance, float limit)
{
    return limit > 0.0f && luminance > limit ? limit / luminance : 1.0f;
}

#endif

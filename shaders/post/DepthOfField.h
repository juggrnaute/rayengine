// RayEngine - depth of field (post effects, 2026-10-27; spec 03 "Post effects to come"): what's
// nearer or further than the focus distance blurred, as a camera lens does, on the finished image
// (each pixel's distance from the renderer's depth), not traced through a lens: the real-time
// renderer's lighting and its denoisers expect a pinhole camera (docs/plans/milestone-1.md). The
// blur's size is a real lens's (a thin lens: focal length, f-number, focus distance), so the same
// settings look like a camera's. Shared by the C++ side (its tests) and the pass
// (shaders/post/DepthOfField.hlsl).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_DEPTH_OF_FIELD_H
#define RAY_DEPTH_OF_FIELD_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define DOF_INLINE inline
#else
#define DOF_INLINE
#endif

#define DOF_GROUP 8u
#define DOF_TILE 8u                 // half-size pixels to a tile (the nearest blur's reach is kept per tile)

struct DofConstants
{
    uint2  fullSize;        // the image's size
    uint2  halfSize;        // the blur's (half the image's, rounded up)
    uint2  depthSize;       // the renderer's depth's size (smaller when the image is enlarged)
    uint2  tiles;           // tiles across and down
    float  focusDistance;   // metres (Manual), or where to start (Centre)
    float  lens;            // focal length / f-number, in metres: the aperture's diameter
    float  focalLength;     // metres
    float  pixelsPerUnit;   // image height / (2 tan(vertical field of view / 2)): a sensor-sized blur in pixels
    float  maxRadius;       // the largest blur, in half-size pixels
    uint   samples;         // per pixel (Quality)
    uint   autoFocus;       // 1: focus on what's at the centre of the screen
    float  focusBlend;      // Centre: the share of the way to what's there now, this frame
};

// The blur's size (its circle's diameter, signed: negative nearer than the focus, positive further)
// for something `distance` metres away, in the same units as `pixelsPerUnit` makes it.
DOF_INLINE float CircleOfConfusion(float distance, float focusDistance, float aperture, float focalLength, float pixelsPerUnit)
{
    const float focus = focusDistance > focalLength * 1.01f ? focusDistance : focalLength * 1.01f;
    const float d = distance > 1e-4f ? distance : 1e-4f;
    return aperture * focalLength / (focus - focalLength) * (d - focus) / d * pixelsPerUnit / focalLength;
}

#undef DOF_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_DEPTH_OF_FIELD_H

// RayEngine - constants shared between the editor's C++ and its HLSL passes.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_EDITOR_PARAMETERS_H
#define RAY_EDITOR_PARAMETERS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

// Picking: rays from the camera (the cursor's, or a brush's samples), traced through the scene's
// TLAS. Instances whose bit is set in the ignore list are passed through (what is being placed or
// dragged, so a ray never lands on it).
#define PICK_MAX_RAYS 256
#define PICK_GROUP_SIZE 64

struct PickConstants
{
    uint rayCount;
    uint ignoreWords;       // 32-bit words in the ignore list (0: nothing ignored)
    uint pad0;
    uint pad1;
};

struct PickRay
{
    float3 origin;
    float  pad0;
    float3 direction;       // unit length
    float  pad1;
};

// What a ray hit: the TLAS instance (= index in the GPU scene's instance list), the distance and
// the triangle's normal in the world (facing the ray), or hit = 0.
struct PickResult
{
    uint   hit;
    uint   instanceIndex;
    float  distance;
    uint   geometryIndex;   // which part of the mesh (one per material slot, in the mesh's order)
    float3 normal;
    uint   pad;
};

// Selection outline: a camera like the renderers' (pixel-centre rays), the panel's size, and the
// outline's look. Pass 1 writes which instance each pixel shows; pass 2 draws the outline.
struct OutlineConstants
{
    float3 cameraPosition;
    uint   width;               // the Scene panel's size in pixels
    float3 cameraForward;
    uint   height;
    float3 cameraRight;         // scaled by tan(fovY/2) * aspect
    uint   thickness;           // outline width in pixels
    float3 cameraUp;            // scaled by tan(fovY/2)
    uint   instanceCount;       // entries in the selection mask (bits)
    float4 colour;              // sRGB-encoded, as the image
    // Dense mesh colliders (physics, 2026-11-03): their outline, dashed, in this colour (a: 0, none);
    // their mask follows the selection's in the same buffer.
    float4 colliderColour;
    // Glass (the Transparent shading model): one bit per geometry, after the two instance masks. The
    // instance-ID rays pass through unselected glass, so what's selected behind a window is outlined
    // (2026-11-16: through glass the orange outline was missing and the green one wrong).
    uint   geometryCount;
    uint3  padding;
};

#define OUTLINE_GROUP_SIZE 8

#ifdef __cplusplus
}
#endif

#endif // RAY_EDITOR_PARAMETERS_H

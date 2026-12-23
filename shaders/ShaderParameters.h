// RayEngine - constants shared between C++ and HLSL.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SHADER_PARAMETERS_H
#define RAY_SHADER_PARAMETERS_H

#include "SunParameters.h"
#include "FogParameters.h"

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

// Reference path tracer. Each float3 is followed by a 4-byte field so the C++ and
// HLSL constant-buffer layouts match (16-byte rows).
struct PathTraceConstants
{
    float3 cameraPosition;
    uint   frameIndex;          // random seed

    float3 cameraRight;         // scaled by tan(fovY/2) * aspect
    uint   accumulatedFrames;   // rounds every pixel has had (0: the picture was just started over; each pixel counts its own samples)

    float3 cameraUp;            // scaled by tan(fovY/2)
    uint   maxBounces;

    float3 cameraForward;
    float  exposure;            // linear multiplier before tone mapping

    float2 viewportSize;
    uint   jitter;              // 1 = random sub-pixel jitter (anti-aliasing while accumulating)
    uint   lightCount;          // lights in the light list: emissive triangles, then Point and Spot lights

    uint   step;                // one pixel in step x step traced a frame (pathtrace/ReferenceSteps.h; 1: all)
    uint   turn;                // which cell of each block this frame's (ReferenceStepCell)
    uint   pad0;
    uint   pad1;
};

// The reference path tracer's scene: what doesn't fit beside the camera in its push constants
// (128 bytes at most), in a constant buffer (b1).
struct PathTraceSceneConstants
{
    FogConstants fog;           // the height fog
    SunConstants sun;           // the sun (lights and sky L1): sampled at every surface and fog point
    uint   localLightCount;     // the Point and Spot lights: the last this many of the light list (L2)
    uint   particleShapes;      // 1: sharp particles' shapes to trace (P5d, pathtrace/ReferenceParticles.hlsli)
    uint   volumeCount;         // Volumes to look through (fog/VolumeBoxes.hlsli; 0: none)
    uint   pad2;
    // Smoke (P5d, pathtrace/ReferenceSmoke.hlsli): the smoke's volume (t_SmokeVolume) as the real-time
    // fog's passes fill it, its corner, its cells' size in metres along x, y and z, its cells a side.
    float3 smokeOrigin;
    uint   smokeOn;
    float3 smokeCell;
    uint   smokeCells;
};

#define PATH_TRACE_GROUP_SIZE 8

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_SHADER_PARAMETERS_H

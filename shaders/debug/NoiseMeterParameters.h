// RayEngine - the noise meter's layout, shared by shaders/debug/NoiseMeter.hlsl and src/render/NoiseMeter.cpp.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_NOISE_METER_PARAMETERS_H
#define RAY_NOISE_METER_PARAMETERS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cstdint>
namespace ray::shader
{
using donut::math::uint2;
typedef uint32_t uint;
#endif

// The picture is summed up in tiles this many pixels to a side, two float4 each: the pixels' mean light (rgb) added up and
// how many pixels (those with a surface), then their noise power added up (one frame's, of the light's brightness).
#define NOISE_TILE 16

struct NoiseMeterConstants
{
    uint2 size;     // the picture's pixels
    uint  frame;    // frames added before this one (0: start again)
    uint  pad;
};

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_NOISE_METER_PARAMETERS_H

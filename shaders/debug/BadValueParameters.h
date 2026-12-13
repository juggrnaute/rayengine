// RayEngine - the bad pixel finder's layout, shared by shaders/debug/BadValues.hlsl and
// src/render/BadValueCheck.cpp.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_BAD_VALUE_PARAMETERS_H
#define RAY_BAD_VALUE_PARAMETERS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cstdint>
namespace ray::shader
{
using donut::math::uint2;
typedef uint32_t uint;
#endif

// Brighter than this is a bad value (relative light: the sun's disc is tens of thousands, so the
// sky, clouds and surfaces after it should never be; the cloud panorama keeps 60000 at most).
#define BAD_VALUE_BRIGHTEST 50000.0
#define BAD_VALUE_SLOTS 8          // textures checked a frame, at most
#define BAD_VALUE_SLOT_WORDS 6     // a slot's words:
#define BAD_VALUE_COUNT 0          //   how many bad pixels
#define BAD_VALUE_KINDS 1          //   what kinds (BAD_VALUE_NAN, ...), together
#define BAD_VALUE_FIRST_AT 2       //   the first bad one (y x width + x; 0xFFFFFFFF: none)
#define BAD_VALUE_MOST 3           //   the largest finite value (its float's bits)
#define BAD_VALUE_MOST_AT 4        //   where it is
#define BAD_VALUE_NAN 1u
#define BAD_VALUE_INFINITE 2u
#define BAD_VALUE_TOO_BRIGHT 4u

struct BadValueConstants
{
    uint2 size;    // the texture's (its first level's) pixels
    uint  slot;
    uint  pad;
};

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_BAD_VALUE_PARAMETERS_H

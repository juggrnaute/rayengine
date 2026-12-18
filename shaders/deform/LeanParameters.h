// RayEngine - the lean pass's constants (Deform D1), shared by C++ and HLSL.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LEAN_PARAMETERS_H
#define RAY_LEAN_PARAMETERS_H

#ifdef __cplusplus
#include <cstdint>
#include <donut/core/math/math.h>
namespace ray::shader
{
using uint = uint32_t;
using namespace donut::math;
#endif

#define LEAN_GROUP_SIZE 64
#define LEAN_MAX_ANGLE_TAN 1.0   // (45 degrees: a plant can't lie down)

// Sway Distance (the Wind's): an instance leans fully nearer than 80% of it, not at all past it. Each
// view is a camera position (xyz) and the Sway Distance then (w; 0: everywhere). An instance past it
// for this dispatch and the two before is skipped: it was written standing upright two dispatches ago
// (its previous transform as well), and the instance buffers hold it so since. Every instance a
// scene change rewrites is written as placed, which is upright too.
struct LeanConstants
{
    uint count;     // leaning instances in the list
    uint frozenTime; // Freeze Wind: the surface time held (a float's bits; 0: not held), as DeformConstants'
    uint pad1;
    uint pad2;
    float4 view;        // this frame's
    float4 viewBefore;  // the last dispatch's (its previous transforms lean as then)
    float4 viewEarlier; // the one before that
};

#ifdef __cplusplus
static_assert(sizeof(LeanConstants) == 64, "LeanConstants must match HLSL");
} // namespace ray::shader
#endif

#endif // RAY_LEAN_PARAMETERS_H

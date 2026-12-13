// RayEngine - the reference path tracer's pacing (decision 0016's follow-up, 2026-10-23: "Still a
// slideshow" in thick volumetric clouds): when a frame of it would take too long, it traces one pixel
// in each `step` x `step` block a frame, the blocks' cells in turn in an even order (a Bayer matrix's),
// so the editor stays responsive and the picture still converges to the same image (each pixel's
// mean counts only its own samples). While the first round is under way, a traced pixel stands in for
// the cells of its block not yet traced: a blocky picture that sharpens. Shared by the shaders
// (pathtrace/PathTracePath.hlsli) and the C++ side (render/ReferencePacing.h, tested).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_REFERENCE_STEPS_H
#define RAY_REFERENCE_STEPS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define REFSTEP_INLINE inline
#else
#define REFSTEP_INLINE
#endif

#define REFERENCE_STEP_MOST 16u   // at most one pixel in 16 x 16 a frame

// Which turn the cell (x, y) of a `step` x `step` block (step 1, 2, 4, 8 or 16) takes: 0 to step^2 - 1, the
// cells spread out evenly in time (each turn's cells as far from the earlier ones as can be).
REFSTEP_INLINE uint ReferenceStepOrder(uint x, uint y, uint step)
{
    uint order = 0u;
    for (uint bit = 1u; bit < step; bit <<= 1u)
    {
        const uint bx = (x & bit) != 0u ? 1u : 0u;
        const uint by = (y & bit) != 0u ? 1u : 0u;
        order = (order << 2u) | (((bx ^ by) << 1u) | by);
    }
    return order;
}

// The cell of a `step` x `step` block whose turn is `order` (ReferenceStepOrder's inverse).
REFSTEP_INLINE uint2 ReferenceStepCell(uint order, uint step)
{
    uint bits = 0u;
    for (uint s = 1u; s < step; s <<= 1u)
        ++bits;
    uint2 cell = uint2(0u, 0u);
    for (uint i = 0u; i < bits; ++i)
    {
        const uint d = (order >> (2u * (bits - 1u - i))) & 3u;
        const uint by = d & 1u;
        const uint bx = ((d >> 1u) & 1u) ^ by;
        cell.x |= bx << i;
        cell.y |= by << i;
    }
    return cell;
}

#undef REFSTEP_INLINE
#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_REFERENCE_STEPS_H

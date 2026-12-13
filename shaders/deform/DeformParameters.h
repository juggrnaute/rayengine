// RayEngine - the deform pass's constants (Deform D2), shared by C++ and HLSL.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_DEFORM_PARAMETERS_H
#define RAY_DEFORM_PARAMETERS_H

#ifdef __cplusplus
#include <cstdint>
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

#define DEFORM_GROUP_SIZE 64
#define DEFORM_NO_OFFSET 0xFFFFFFFFu

// DeformConstants.previousValid: held this frame (see DeformHoldsThisFrame).
#define DEFORM_HOLD 2u

struct DeformConstants
{
    uint vertexCount;
    uint shader;            // the surface shader whose Deform runs
    uint materialBlock;     // its material's block, in bytes (SurfaceBlockOf)
    uint positionOffset;    // byte offsets of each range, in both buffers (DEFORM_NO_OFFSET: none)
    uint prevPositionOffset;
    uint normalOffset;
    uint tangentOffset;
    uint texCoordOffset;
    // Object to world, rows of [rotation and scale | translation] (Deform D5). Per Instance: the
    // instance's own. Shared copies: where the copy stands in for its instances in the wind field
    // (a translation only).
    float4 toWorld0;
    float4 toWorld1;
    float4 toWorld2;
    float phase;            // 0 to 1: which copy (Per Instance: from the instance's scene ID)
    uint maskOffset;        // byte offset in the rest buffer of a bit per vertex: moved or not (DEFORM_NO_OFFSET: all move)
    uint previousValid;     // 1: the vertex buffer holds last frame's result (it ran last frame): last frame's place is that.
                            // DEFORM_HOLD: not bent this frame (Bend Copies in Turn): last frame's place set to where it is, nothing else
    // A measurement (View > Debug > Measurements > Freeze Wind, 2026-10-30): the time the Deform
    // functions see held here (asfloat; 0: not held), this frame's and last frame's alike, so
    // swaying meshes stay still in a swayed pose. (Water's waves come from the ocean's own textures.)
    uint frozenTime;
    // The mesh's own bounds, in its space (a tree's height and crown: TreeSway).
    float4 boundsMin;
    float4 boundsMax;
};

#ifdef __cplusplus
static_assert(sizeof(DeformConstants) == 128, "DeformConstants must match HLSL");

// Whether a mesh's vertex buffer holds last frame's place (DeformConstants.previousValid): it was
// moved (`ranAt`, the deform pass's frame count then; 0: never since its buffers were made) the
// frame before this one (`runs`).
inline bool DeformPreviousValid(uint64_t ranAt, uint64_t runs)
{
    return ranAt != 0 && ranAt + 1 == runs;
}

// Bend Copies in Turn (a measurement switch, 2026-11-22: Deform and its refit halved, each shared
// copy bent every other frame, the even ones on one frame and the odd ones on the next so every
// frame costs the same): whether copy `job` is held this frame instead of bent. Only a shared copy
// (Per Instance ones are water's waves and the like, every frame), and only right after a frame it
// was bent (`bentAt`), so its buffer holds its latest pose; a copy that wasn't bends now and then
// alternates.
inline bool DeformHoldsThisFrame(bool inTurn, bool perInstance, size_t job, uint64_t bentAt, uint64_t runs)
{
    return inTurn && !perInstance && ((runs + job) & 1u) != 0 && bentAt != 0 && bentAt + 1 == runs;
}
} // namespace ray::shader
#endif

#endif // RAY_DEFORM_PARAMETERS_H

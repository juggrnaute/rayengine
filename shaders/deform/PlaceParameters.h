// RayEngine - the place pass's list (deform/Place.hlsl, render/LeanPass): instances placed straight
// into the GPU scene's lists on the GPU, each a jump (its previous transform the same), from a
// compact list rather than uploading runs of the lists themselves. Terrain grass and trees streaming
// as the camera travels changed thousands of scattered instances at a time, and uploads of the
// runs covering them climbed to 10 ms (2026-11-19).
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#ifdef __cplusplus
#include <cstdint>
namespace ray::shader
{
using uint = uint32_t;
struct PlaceRow { float x, y, z, w; };
#else
#define PlaceRow float4
#endif

#define PLACE_GROUP_SIZE 64
#define PLACE_NOT_LEANING 0xffffffffu

// One placed instance, 64 bytes.
struct PlacedInstance
{
    uint instance;      // its index in the instance buffer and the TLAS's instance list
    uint leanSlot;      // its index in the lean pass's placed list, or PLACE_NOT_LEANING
    uint blasLow;       // its TLAS entry's BLAS address (0: inactive, scaled to nothing)
    uint blasHigh;
    PlaceRow row0;      // its transform, as GpuInstance::transform
    PlaceRow row1;
    PlaceRow row2;
};

struct PlaceConstants
{
    uint count;
    uint pad0;
    uint pad1;
    uint pad2;
};

#ifdef __cplusplus
static_assert(sizeof(PlacedInstance) == 64, "PlacedInstance layout must match HLSL");
static_assert(sizeof(PlaceConstants) == 16, "PlaceConstants layout must match HLSL");
}
#endif

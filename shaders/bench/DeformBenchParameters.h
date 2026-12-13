// RayEngine - Deform's measurement (D0): the trace pass's constants, shared by C++ and HLSL.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_DEFORM_BENCH_PARAMETERS_H
#define RAY_DEFORM_BENCH_PARAMETERS_H

#ifdef __cplusplus
#include <cstdint>
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

#define DEFORM_BENCH_GROUP_SIZE 8

struct DeformBenchConstants
{
    uint2 size;
    float2 pad0;
    float3 origin;
    float pad1;
    float3 forward;
    float pad2;
    float3 right;     // (scaled by the half field of view)
    float pad3;
    float3 up;
    float pad4;
};

#ifdef __cplusplus
static_assert(sizeof(DeformBenchConstants) == 80, "DeformBenchConstants must match HLSL");
} // namespace ray::shader
#endif

#endif // RAY_DEFORM_BENCH_PARAMETERS_H

// RayEngine - automatic exposure (post effects; 2026-10-14: "auto exposure later, as an
// option, never forced"; decision 0005): the Exposure component's Automatic mode. Each frame the post
// pass measures the image's brightness (a histogram of its pixels' brightness, in stops, the darkest
// and brightest few left out) and moves the exposure towards what puts that at middle grey, quickly
// towards a brighter scene, more slowly towards a darker one, as eyes adapt. Shared by the C++ side
// (its tests) and the pass (shaders/post/Exposure.hlsl).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_AUTO_EXPOSURE_H
#define RAY_AUTO_EXPOSURE_H

#ifdef __cplusplus
#include <cmath>
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define AE_INLINE inline
#define AE_EXP2(x) std::exp2(x)
#else
#define AE_INLINE
#define AE_EXP2(x) exp2(x)
#endif

// The histogram: 64 bins from 2^-12 to 2^12 (the light's brightness, before exposure).
#define EXPOSURE_BINS 64u
#define EXPOSURE_LOG2_MIN -12.0f
#define EXPOSURE_LOG2_MAX 12.0f
#define EXPOSURE_GROUP 16u                  // one group of 16 x 16 threads measures the whole image
#define EXPOSURE_SAMPLES_SIDE 64u           // 64 x 64 places across the image (16 a thread)

struct ExposureConstants
{
    uint2 sourceSize;       // the light's size used, in pixels
    float deltaTime;        // seconds since the last frame
    float compensation;     // stops added to what's measured (the Exposure field)
    float minimum;          // the exposure's limits, in stops
    float maximum;
    float adaptToLight;     // how fast it darkens towards a brighter scene (stops' share a second)
    float adaptToDark;      // how fast it brightens towards a darker one
    uint  reset;            // 1: no adapting, straight to what's measured (a scene just opened)
    float lowPercent;       // the darkest and brightest shares of the pixels left out (0 to 1)
    float highPercent;
    float fixedExposure;    // the stops used before anything's measured
};

AE_INLINE float ExposureBinLog2(float bin)
{
    return EXPOSURE_LOG2_MIN + (bin + 0.5f) * (EXPOSURE_LOG2_MAX - EXPOSURE_LOG2_MIN) / float(EXPOSURE_BINS);
}

// The exposure (stops) that makes light of this average brightness (log2) middle grey, kept within
// the limits, then the compensation added.
AE_INLINE float ExposureTarget(float averageLog2, float compensation, float minimum, float maximum)
{
    float e = -2.4739312f - averageLog2;   // log2(0.18) - the average
    e = e < minimum ? minimum : (e > maximum ? maximum : e);
    return e + compensation;
}

// The exposure moved towards `target` over `deltaTime`: a share of the way each second.
AE_INLINE float ExposureAdapt(float current, float target, float deltaTime, float adaptToLight, float adaptToDark)
{
    const float speed = target < current ? adaptToLight : adaptToDark;
    const float t = 1.0f - AE_EXP2(-deltaTime * speed);
    return current + (target - current) * t;
}

#undef AE_INLINE
#undef AE_EXP2

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_AUTO_EXPOSURE_H

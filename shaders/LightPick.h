// RayEngine - picking a light from the light list in proportion to its power (step F4b of the fog
// spike), shared by the C++ side (and its tests) and the shaders.
//
// The light list holds every emissive triangle. Drawn uniformly, a candle is as likely as a big
// panel, so scenes with many small lights got grainy light where one big one mattered. Drawn by
// power instead (brightness times area): the LightPower pass writes the running total of the
// lights' powers (a cumulative table, `cdf`), and a light is found by halving the table.
// The chance of a light is worked out from the same table, so the two always agree.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHT_PICK_H
#define RAY_LIGHT_PICK_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define LIGHT_PICK_INLINE inline
#define LIGHT_PICK_TABLE const float*
#else
#define LIGHT_PICK_INLINE
#define LIGHT_PICK_TABLE StructuredBuffer<float>
#endif

#define LIGHT_POWER_GROUP 1024
// PickLightMixed's uniform share for the fog. On FogTorches (fogsim, three seeds) it flickers about
// as little as by power alone (and much less than uniform picks); it bounds how rare a light gets.
// (A first single-seed measurement suggested power alone flickered badly; it didn't hold up.)
#define LIGHT_PICK_UNIFORM_SHARE 0.25

struct LightPick
{
    uint index;
    float probability;   // the chance this light is picked
};

// A light, for `u` in [0, 1). With no power at all in the table (or no table), uniformly.
LIGHT_PICK_INLINE LightPick PickLightByPower(LIGHT_PICK_TABLE cdf, uint count, float u)
{
    LightPick pick;
    pick.index = 0;
    pick.probability = 0.0;
    if (count == 0)
        return pick;
    const float total = cdf[count - 1];
    if (!(total > 0.0))
    {
        pick.index = uint(u * float(count));
        pick.index = pick.index < count - 1 ? pick.index : count - 1;
        pick.probability = 1.0 / float(count);
        return pick;
    }
    // The first light whose running total passes u x total.
    const float target = u * total;
    uint lo = 0;
    uint hi = count - 1;
    while (lo < hi)
    {
        const uint mid = (lo + hi) / 2;
        if (cdf[mid] > target)
            hi = mid;
        else
            lo = mid + 1;
    }
    pick.index = lo;
    const float before = lo > 0 ? cdf[lo - 1] : 0.0;
    pick.probability = (cdf[lo] - before) / total;
    return pick;
}

// The chance PickLightMixed picks light `index`: for weighing a light found another way (a ray
// that hit it) against picking it, with the same table, so the two always agree.
LIGHT_PICK_INLINE float LightPickProbabilityMixed(LIGHT_PICK_TABLE cdf, uint count, uint index, float uniformShare)
{
    if (count == 0 || index >= count)
        return 0.0;
    const float total = cdf[count - 1];
    if (!(total > 0.0))
        return 1.0 / float(count);   // (uniform: there's no power to go by)
    const float before = index > 0 ? cdf[index - 1] : 0.0;
    return uniformShare / float(count) + (1.0 - uniformShare) * (cdf[index] - before) / total;
}

// A light picked partly by power and partly uniformly: `uniformShare` of the picks ignore power
// (a mixture, so the chance is the blend of both). By power alone, a small light next to a big one
// can be picked rarely enough that the cells beside it, which it lights far more than the big one,
// get its light in rare, large samples; the uniform share bounds how rare any light can get.
LIGHT_PICK_INLINE LightPick PickLightMixed(LIGHT_PICK_TABLE cdf, uint count, float u, float uniformShare)
{
    LightPick pick;
    pick.index = 0;
    pick.probability = 0.0;
    if (count == 0)
        return pick;
    const float total = cdf[count - 1];
    if (!(total > 0.0))
        return PickLightByPower(cdf, count, u);   // (uniform: there's no power to go by)
    if (u < uniformShare)
    {
        const uint i = uint(u / uniformShare * float(count));   // (uniformShare >= 1: always this branch)
        pick.index = i < count - 1 ? i : count - 1;
    }
    else
        pick.index = PickLightByPower(cdf, count, (u - uniformShare) / (1.0 - uniformShare)).index;
    pick.probability = LightPickProbabilityMixed(cdf, count, pick.index, uniformShare);
    return pick;
}

// The power the table is built from: brightness (luminance of the emitted radiance) times area.
LIGHT_PICK_INLINE float LightPower(float3 radiance, float doubleArea)
{
    const float luminance = radiance.x * 0.2126 + radiance.y * 0.7152 + radiance.z * 0.0722;
    return luminance > 0.0 ? luminance * 0.5 * doubleArea : 0.0;
}

#undef LIGHT_PICK_INLINE
#undef LIGHT_PICK_TABLE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_LIGHT_PICK_H

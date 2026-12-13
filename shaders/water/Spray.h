// RayEngine - spray and mist (water realism R5, docs/plans/water.md): the fine water thrown up where
// the shore's waves break, hanging over the surf as a mist the light shines through. A density of
// spray (its extinction, per metre) kept in a small 3D grid over the water round the camera
// (SPRAY_NX x SPRAY_NY x SPRAY_NZ cells of SPRAY_CELL metres, from just under the water's level up),
// carried by the wind, settling, fading; added where breaking lips curl and fall. The fog draws it
// (fog/FogLight.hlsl lights it, fog/FogIntegrate.hlsl adds it to the fog along each view ray), so the
// sun and every light shine through it, with shadows. Shared by the C++ side (SprayPass, the tests)
// and the shaders (water/Spray.hlsl moves it; fog/FogCommon.hlsli reads it).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SPRAY_H
#define RAY_SPRAY_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
#include <cstdint>
namespace ray::shader
{
using namespace donut::math;
#define SPRAY_INLINE inline
inline float SprayFloor(float x) { return std::floor(x); }
inline float SprayExp(float x) { return std::exp(x); }
inline float SprayMax(float a, float b) { return a > b ? a : b; }
inline float SprayMin(float a, float b) { return a < b ? a : b; }
inline float SprayClamp(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
#else
#define SPRAY_INLINE
#define SprayExp exp
#define SprayMax max
#define SprayMin min
#define SprayClamp clamp
#define SprayFloor floor
#endif

#define SPRAY_NX 128                // the grid: across x
#define SPRAY_NY 32                 // up
#define SPRAY_NZ 128                // across z
#define SPRAY_CELL 0.5f             // metres a cell
#define SPRAY_BELOW 1.0f            // metres the grid reaches under the water's level (the troughs)
#define SPRAY_STEP 4.0f             // metres the grid moves by across, following the camera
#define SPRAY_EDGE 4.0f             // metres over which it fades out at its sides and top

// How the spray looks: water drops scatter nearly all the light that meets them (a little absorbed),
// strongly forwards (bright looking towards the sun through it), whatever its colour.
#define SPRAY_ALBEDO 0.95f
#define SPRAY_ANISOTROPY 0.7f

// How it moves: the drops lag the wind (about half its speed), fall slowly, and the mist they make
// thins out (evaporating, settling) over a few seconds.
#define SPRAY_WIND_SHARE 0.5f
#define SPRAY_FALL 0.15f            // metres a second down
#define SPRAY_LIFETIME 3.0f         // seconds to fade to about a third
#define SPRAY_SPREAD 0.25f          // how much of its neighbours' it takes a second (it spreads out)
#define SPRAY_RATE 1.5f             // extinction a second added where a lip curls fully, at Spray Amount 1
#define SPRAY_MOST 2.0f             // the most it holds (extinction per metre: about half a metre's sight)

// The spray pass's push constants (water/Spray.hlsl; render/SprayPass fills them).
struct SprayPassConstants
{
    float3 origin;          // the grid's corner (x, y, z), this frame
    float dt;               // seconds since last frame (0: time stands still)
    float3 previousOrigin;  // last frame's (whole cells from this one)
    uint fresh;             // 1: no spray last frame
    float2 wind;            // the wind's velocity over the water (x, z; metres a second)
    float waterLevel;
    float amount;           // Spray Amount
    float2 shoreOrigin;     // the shore's swell (ShoreParameters), as the engine's block has it
    float2 shoreSwellWay;
    float shoreOmega;
    float shoreAmplitude;
    float time;             // seconds (the shore's waves' moment)
    float curlFootprint;    // metres: the spacing at which the breaking lips are measured (ShoreSurf)
};

// The grid's corner for a camera at (`cameraX`, `cameraZ`) over water at `waterLevel`: centred on it
// across, in steps of SPRAY_STEP (whole cells, so the spray moves across with it), from SPRAY_BELOW
// under the water up.
SPRAY_INLINE float3 SprayOrigin(float cameraX, float cameraZ, float waterLevel)
{
    const float sizeX = SPRAY_NX * SPRAY_CELL, sizeZ = SPRAY_NZ * SPRAY_CELL;
    return float3(SprayFloor((cameraX - 0.5f * sizeX) / SPRAY_STEP) * SPRAY_STEP, waterLevel - SPRAY_BELOW,
        SprayFloor((cameraZ - 0.5f * sizeZ) / SPRAY_STEP) * SPRAY_STEP);
}

// What's added a second at a point `above` metres over the breaking crest's surface (below it: none;
// the water itself), where the crest curls or crashes by `breaking` (0 to 1), its waves `height`
// metres tall: thickest at the crest, thinning upwards over about half the wave's height and a bit
// (spray thrown up by bigger waves goes higher).
SPRAY_INLINE float SpraySource(float breaking, float above, float height, float amount)
{
    if (!(breaking > 0.0f) || above < -0.25f)
        return 0.0f;
    const float reach = 0.4f + 0.5f * SprayMax(height, 0.0f);
    return SPRAY_RATE * amount * breaking * SprayExp(-SprayMax(above, 0.0f) / reach);
}

// A cell's spray after `dt` seconds: what was carried here (`carried`), taking SPRAY_SPREAD a second
// of its neighbours' mean (`neighbours`), faded over SPRAY_LIFETIME, plus what's added
// (`source`, a second), never more than SPRAY_MOST.
SPRAY_INLINE float SprayStep(float carried, float neighbours, float source, float dt)
{
    const float spread = SprayMin(SPRAY_SPREAD * dt, 1.0f);
    const float mixed = carried + (neighbours - carried) * spread;
    return SprayClamp(mixed * SprayExp(-dt / SPRAY_LIFETIME) + source * dt, 0.0f, SPRAY_MOST);
}

// How much of the grid's spray counts at `distance` metres in from its nearest side or its top (it
// fades out over SPRAY_EDGE, so its edges don't show as walls).
SPRAY_INLINE float SprayEdgeFade(float distance)
{
    return SprayClamp(distance / SPRAY_EDGE, 0.0f, 1.0f);
}

#undef SPRAY_INLINE
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef SprayExp
#undef SprayMax
#undef SprayMin
#undef SprayClamp
#undef SprayFloor
#endif

#endif // RAY_SPRAY_H

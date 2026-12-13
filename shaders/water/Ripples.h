// RayEngine - wakes and rings on the simulated water (docs/plans/water.md, "Wakes"): what moves
// through the water's surface (a Character wading, a Rigidbody floating by or dropped in) pushes the
// water aside, and the push spreads as rings and a wake that die away. A height kept from frame to
// frame over the water round the camera (RIPPLE_AREA metres, a RIPPLE_CELL a cell), stepped as waves
// on a membrane; the Water shader adds it to its surface (surface/Ocean.hlsli's OceanWake). Its own
// thing beside the sea's waves, the shore's and the swash: it reads none of them and changes none of
// them, and the shader lets it go where the water is too thin to carry it.
// Shared by the C++ side (RipplePass, the tests) and the shaders (water/Ripples.hlsl, the step;
// surface/Ocean.hlsli, the reading).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_RIPPLES_H
#define RAY_RIPPLES_H

#ifdef __cplusplus
#include <cmath>
namespace ray::shader
{
using std::floor;
#define RIPPLE_INLINE inline
inline float RippleClamp(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float RippleMin(float a, float b) { return a < b ? a : b; }
inline float RippleMax(float a, float b) { return a > b ? a : b; }
#else
#define RIPPLE_INLINE
#define RippleClamp clamp
#define RippleMin min
#define RippleMax max
#endif

#define RIPPLE_N 512            // the texture: RIPPLE_N x RIPPLE_N
#define RIPPLE_CELL 0.1f        // metres a cell: the water's mesh's spacing near the camera
#define RIPPLE_AREA 51.2f       // metres across, centred on the camera
#define RIPPLE_MOVE 8           // cells the area moves by at a time (whole cells: last frame's read exactly)
#define RIPPLE_SPEED 1.4f       // metres a second the rings travel
#define RIPPLE_STEP 0.02f       // the longest step, seconds (RIPPLE_SPEED * RIPPLE_STEP / RIPPLE_CELL = 0.28: stable under 0.7)
#define RIPPLE_FADE 0.6f        // of their height the waves lose each second (a wake trails some metres; rings reach a few)
#define RIPPLE_SMOOTH 0.35f     // how hard cell-to-cell jitter is smoothed away (the shortest waves die first)
#define RIPPLE_EDGE 3.0f        // metres at the area's edges over which waves die (none reflect off the square)
#define RIPPLE_MOST 0.5f        // metres: the most a wake raises or lowers the water
#define RIPPLE_MAX_BODIES 32    // things pushing the water at once
#define RIPPLE_PUSH 0.12f       // metres the water goes down under a thing arriving, up where it left (fully in the water)
#define RIPPLE_PUSH_MOST 0.1f   // metres: a push never takes the water further than this from flat (a thing moving as fast
                                // as the rings travel would otherwise pile its own wave up under itself without end)
#define OCEAN_WAKE_SHIFT 12     // the map's number (plus 1) in the engine's block's oceanCascades, from this bit up
#define RIPPLE_SOFT 0.15f       // metres over which a thing's footprint fades at its sides

// A thing in the water: its footprint on it (a box, x and z), how fast it moves along it, and how
// much of RIPPLE_PUSH it gives (0 to 1: how far it reaches into the water).
struct RippleBody
{
    float minX, minZ, maxX, maxZ;
    float velocityX, velocityZ;
    float push;
    float pad;
};

// How much of a point (x, z) a footprint covers: 1 well inside, 0 a RIPPLE_SOFT outside.
RIPPLE_INLINE float RippleCover(float x, float z, float minX, float minZ, float maxX, float maxZ)
{
    const float outX = RippleMax(RippleMax(minX - x, x - maxX), 0.0f);
    const float outZ = RippleMax(RippleMax(minZ - z, z - maxZ), 0.0f);
    const float out2 = outX * outX + outZ * outZ;
    const float t = RippleClamp(1.0f - out2 / (RIPPLE_SOFT * RIPPLE_SOFT), 0.0f, 1.0f);
    return t * t;
}

// What a body does to the water's height at (x, z) over `dt` seconds: down where it has arrived, up
// where it has left (where it was `dt` ago), nothing where it stays or isn't. So a thing standing
// still makes no waves, one moving twice as fast twice as much, and the water it lowers in front is
// the water it raises behind (none made, none lost).
RIPPLE_INLINE float RipplePush(float x, float z, RippleBody body, float dt)
{
    const float now = RippleCover(x, z, body.minX, body.minZ, body.maxX, body.maxZ);
    const float dx = body.velocityX * dt, dz = body.velocityZ * dt;
    const float before = RippleCover(x, z, body.minX - dx, body.minZ - dz, body.maxX - dx, body.maxZ - dz);
    return (before - now) * RIPPLE_PUSH * body.push;
}

// The height `height` after a push of `push` metres (RipplePush): pushed, but not past RIPPLE_PUSH_MOST
// from flat by the push (water already further than that, a ring passing, isn't cut back).
RIPPLE_INLINE float RipplePushed(float height, float push)
{
    const float low = RippleMin(height, -RIPPLE_PUSH_MOST), high = RippleMax(height, RIPPLE_PUSH_MOST);
    return RippleClamp(height + push, low, high);
}

// One step of `dt` seconds (RIPPLE_STEP at most) for a cell: its height and how fast it's rising,
// from its four neighbours' heights (`around`: their sum) and how much its place lets waves live
// (`alive`: 1 inside the area, towards 0 at its edges). Returns the height in x, the rise in y.
#ifdef __cplusplus
struct RippleCell { float height, rise; };
#else
#define RippleCell float2
#endif
RIPPLE_INLINE RippleCell RippleStepCell(float height, float rise, float around, float alive, float dt)
{
    const float c = RIPPLE_SPEED / RIPPLE_CELL;
    const float pull = around - 4.0f * height;                 // (how far below its neighbours it is, four times)
    float r = rise + c * c * pull * dt;
    float h = height + r * dt;
    // (The shortest waves, cell against cell, which the mesh can't hold and which only glitter: a
    // little of each cell's difference from its neighbours taken out.)
    h += RIPPLE_SMOOTH * 0.25f * pull * RippleMin(dt / RIPPLE_STEP, 1.0f) * 0.1f;
    const float keep = RippleClamp(1.0f - RIPPLE_FADE * dt, 0.0f, 1.0f) * alive;
    h *= keep;
    r *= keep;
    h = RippleClamp(h, -RIPPLE_MOST, RIPPLE_MOST);
#ifdef __cplusplus
    return RippleCell{ h, r };
#else
    return float2(h, r);
#endif
}

// The area's corner rides in the map's own first two texels (the engine's block has no room for it):
// each of x and z as a count of RIPPLE_MOVE-cell steps, in two numbers a half float holds exactly
// (`high` * 1024 + `low`, `low` 0 to 1023): texel (0, 0) x's, texel (1, 0) z's. They lie in the
// corner, where waves are dead anyway.
#define RIPPLE_ORIGIN_UNIT (RIPPLE_CELL * 8.0f)   // (RIPPLE_MOVE cells)
RIPPLE_INLINE float RippleOriginHigh(float steps)
{
    return floor(steps / 1024.0f);
}
RIPPLE_INLINE float RippleOriginLow(float steps)
{
    return steps - 1024.0f * floor(steps / 1024.0f);
}
RIPPLE_INLINE float RippleOriginFrom(float high, float low)
{
    return (high * 1024.0f + low) * RIPPLE_ORIGIN_UNIT;
}

// How much waves live at (u, v) of the area (0 to 1 each): 1 inside, falling to 0 over RIPPLE_EDGE
// metres towards its edges, and 0 for the last half metre (where the corner's two texels hold the
// area's place, not water). The step uses it (waves die there instead of bouncing back); the shader
// reading the map uses it too, so the square's edge never shows.
RIPPLE_INLINE float RippleAlive(float u, float v)
{
    const float edge = RippleMin(RippleMin(u, 1.0f - u), RippleMin(v, 1.0f - v)) * RIPPLE_AREA;   // metres from the nearest edge
    return RippleClamp((edge - 0.5f) / RIPPLE_EDGE, 0.0f, 1.0f);
}

// The foam a wake churns up (as an amount of the engine's living foam, water/Foam.h: 0 none, 1 the
// surface covered): where the water is steep (`slope`, metres up per metre along, its size) or moving
// up or down fast (`rise`, metres a second, its size), as at a wader's bow and where the water
// closes in behind; none for the gentle rings spreading away. White from the moment it's churned;
// it then drifts, thins to lace and fades as all the living foam does (the Water's Foam Lifetime).
RIPPLE_INLINE float RippleFoam(float slope, float rise)
{
    const float churn = RippleMax(slope - 0.12f, 0.0f) * 2.5f + RippleMax(rise - 0.25f, 0.0f) * 1.2f;
    return RippleClamp(churn, 0.0f, 1.0f) * 0.85f;
}

// How much of a wake water `depth` metres deep carries: none under 5 cm (the thin sheet on a beach is
// the swash's alone), all from 30 cm.
RIPPLE_INLINE float RippleDepthShare(float depth)
{
    return RippleClamp((depth - 0.05f) / 0.25f, 0.0f, 1.0f);
}

#ifdef __cplusplus
} // namespace ray::shader
#else
#undef RippleClamp
#undef RippleMin
#undef RippleMax
#endif

#endif // RAY_RIPPLES_H

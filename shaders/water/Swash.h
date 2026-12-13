// RayEngine - the swash (water realism R4b, docs/plans/water.md): the thin sheet of water each wave
// pushes up a beach, that slows, soaks into the sand and slides back. A small simulation of shallow
// water over the beach and the shallows round the camera (SWASH_N x SWASH_N cells of SWASH_CELL
// metres): each cell holds its water's depth and momentum, and between neighbours water, momentum and
// pressure flow by the shallow-water equations (the run-up solver below: SwashCellStep). Out in
// deeper water the cells are held to the sea's own surface and motion (the shore's waves, R4a), so
// the waves arriving run up the sand as bores. Shared by the C++ side (SwashPass, the tests) and the
// shaders (water/Swash.hlsl; surface/Ocean.hlsli reads its result). (Until 2026-10-23 a "virtual
// pipe" model, water by height alone, no momentum: retired once the run-up solver was seen on the GPU.)
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SWASH_H
#define RAY_SWASH_H

#ifdef __cplusplus
#include <cmath>
namespace ray::shader
{
#define SWASH_INLINE inline
inline float SwashExp(float x) { return std::exp(x); }
inline float SwashMax(float a, float b) { return a > b ? a : b; }
inline float SwashMin(float a, float b) { return a < b ? a : b; }
inline float SwashClamp(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float SwashSqrt(float x) { return std::sqrt(x); }
inline float SwashAbs(float x) { return x < 0.f ? -x : x; }
inline float SwashPow(float x, float y) { return std::pow(x, y); }
#define SWASH_OUT(type) type&
#else
#define SWASH_INLINE
#define SwashExp exp
#define SwashMax max
#define SwashMin min
#define SwashClamp clamp
#define SwashSqrt sqrt
#define SwashAbs abs
#define SwashPow pow
#define SWASH_OUT(type) out type
#endif

// The grid round the camera: SWASH_N x SWASH_N cells of SWASH_CELL metres, SWASH_AREA metres across.
// Change SWASH_N and SWASH_AREA together (the build stops if they disagree: they did once, and the
// waves near the shore vanished). 128 m since 2026-11-12 (the author, trying it: "its just extended enough
// that you dont really notice the fact that the effect is bounded", "the cost is marginal"; 64 m
// before): about 4 times the Stats panel's Swash row of 64 m, 23 MB of video memory.
#define SWASH_N 512
#define SWASH_CELL 0.25f
#define SWASH_AREA 128.0f
#ifdef __cplusplus
static_assert(SWASH_N * SWASH_CELL == SWASH_AREA, "water/Swash.h: SWASH_AREA must be SWASH_N x SWASH_CELL; change them together");
#endif
#define SWASH_GRAVITY 9.81f
#define SWASH_STEP (1.0f / 120.0f)  // seconds a step at most (the flow steady at these depths and cells)
#define SWASH_DRY 0.002f            // metres: less water than this, the sand counts as dry
#define SWASH_DEPTH_CAP 4.0f        // metres: the beds kept no deeper than this under the sea (the Bed pass:
                                    // deeper water is held to the sea anyway, and its fast waves would need shorter steps)
#define SWASH_LIFT 0.02f            // metres: the least a wet cell's sheet is drawn above its bed (SwashShownSurface)
#define SWASH_FOLLOW 0.05f          // seconds a cell held to the sea's surface takes to follow it
#define SWASH_DRYING 20.0f          // seconds wet sand takes to dry to about a third (decision 0015)

// Where the swash takes over from the shore's waves (R4c): from `breakingDepth` (Shore.h's
// ShoreBreakingDepth: where the swell first breaks; 0 none), the still water's depth above which the
// shore's waves decide the water (SwashHandover: past where their breaking lip has fallen, about
// half that depth; at least 1 m), and below which the swash decides it alone (SwashOwn: about a
// quarter of it; at least 50 cm, and at least 50 cm under the handover); a blend between. The swash
// is held to the shore's waves above the handover.
SWASH_INLINE float SwashHandover(float breakingDepth)
{
    return SwashMax(0.5f * breakingDepth, 1.0f);
}

SWASH_INLINE float SwashOwn(float breakingDepth)
{
    return SwashMin(SwashMax(0.25f * breakingDepth, 0.5f), SwashHandover(breakingDepth) - 0.5f);
}

// How much the swash decides the water rather than the shore's waves, where the still water is
// `stillDepth` deep (0 above the handover, 1 below its own depth; surface/Ocean.hlsli's blend).
SWASH_INLINE float SwashShare(float stillDepth, float breakingDepth)
{
    const float handover = SwashHandover(breakingDepth);
    return SwashClamp((handover - stillDepth) / (handover - SwashOwn(breakingDepth)), 0.0f, 1.0f);
}

// How strongly a cell is held to the sea's own surface: fully above the handover (the open water,
// where the shore's waves are right), not at all below the swash's own depth (the surf and the beach, the
// simulation's own), and fully at the grid's edges (so its waves don't bounce back).
SWASH_INLINE float SwashForcing(float stillDepth, float edgeCells, float breakingDepth)
{
    const float deep = 1.0f - SwashShare(stillDepth, breakingDepth);
    const float edge = SwashClamp(1.0f - (edgeCells - 2.0f) / 6.0f, 0.0f, 1.0f);
    return SwashMax(deep, edge);
}

// How wet the sand of a cell is (0 dry to 1 wet, decision 0015: the engine darkens and, while it's
// fresh, glosses the ground there): wetter the more water covers it, soaked (1) from SWASH_SOAKED_DEPTH of
// it; otherwise drying from `previous` over `dt` seconds, to about a third in SWASH_DRYING seconds
// (whichever is wetter). So each wave leaves a band of wet sand behind its backwash, darkest where
// the water was last.
// By how much water, not whether there is any: with any water at all soaking a cell, the cells along
// the water's edge were each fully wet or dry, and the wet band's border, blended between their
// centres 25 cm apart, was a sawtooth along the shore, a tile of it appearing at once as a cell got
// its first millimetres (2026-11-24: "the sawtooth/triangles on the edges of waves are wet
// sand, I confirmed. the actual waves are nice and smooth"; "its very obvious"). Now the border
// follows the water's own depth, which changes smoothly from cell to cell.
#define SWASH_SOAKED_DEPTH 0.015f   // metres of water over a cell from which its sand is soaked
SWASH_INLINE float SwashWetness(float previous, float depth, float dt)
{
    const float covered = SwashClamp((depth - SWASH_DRY) / (SWASH_SOAKED_DEPTH - SWASH_DRY), 0.0f, 1.0f);
    const float drying = previous * SwashExp(-dt / SWASH_DRYING);
    return SwashMax(covered, drying);
}

// How wet the ground a cell's water stands on looks (decision 0015): its wetness (SwashWetness)
// wherever there's no water or only a little on it, fading out by SWASH_WET_SEEN metres deep. So
// the sand bared as the backwash draws the sea down below its still level, and the sand under the
// thin sheet of an uprush, is wet ground; the sea floor under real depth stays as it is (wetting it
// within the swash's square alone would show the square's edge under the sea). (Until 2026-10-23
// only sand above the still water counted, which left that drawn-down strip dry: the author, "parts of
// the beach closer to the water dont get affected by wetness".)
#define SWASH_WET_SEEN 0.3f
SWASH_INLINE float SwashWetShown(float wetness, float depth)
{
    return wetness * SwashClamp(1.0f - depth / SWASH_WET_SEEN, 0.0f, 1.0f);
}

// How wet the ground is on average where the swash doesn't run (beaches beyond its square, from
// the shore map; decision 0015): at `stillDepth` metres under the still water (negative: that high
// above it), for a swell of amplitude `amplitude` metres. The sand at the waterline damp, drying up
// the beach to nothing at about the height the waves run up to (SWASH_DAMP_REACH amplitudes, and a
// little); under the water, as the swash shows it (SwashWetShown), fading out by SWASH_WET_SEEN.
// Never the fresh film (SWASH_DAMP_MOST, under WET_FILM_START): only the swash knows when a wave has
// just left. (2026-10-23: damp sand on the distant beaches.)
#define SWASH_DAMP_MOST 0.85f
#define SWASH_DAMP_REACH 2.5f
SWASH_INLINE float SwashDampBand(float stillDepth, float amplitude)
{
    if (stillDepth >= 0.0f)
        return SWASH_DAMP_MOST * SwashClamp(1.0f - stillDepth / SWASH_WET_SEEN, 0.0f, 1.0f);
    const float reach = SWASH_DAMP_REACH * SwashMax(amplitude, 0.0f) + 0.1f;
    const float t = SwashClamp(-stillDepth / reach, 0.0f, 1.0f);
    return SWASH_DAMP_MOST * (1.0f - t * t * (3.0f - 2.0f * t));
}

// A cell's water when the beds are traced again (every few seconds, or as the grid moves): one new to
// the grid (`inOld` false) starts as still water; where there was water, it's kept at the same
// height on the bed as it is now; where it was dry, it stays dry. (Not refilled to the still
// water: the backwash draws the water down below the sea's level, and refilling those cells made
// the water jump back up the beach every couple of seconds (2026-10-22: "when it recedes
// fully, sometimes it teleports back to be further up shore"); nor kept at its old ground's
// height, which, moved away, would leave a column of water standing.)
SWASH_INLINE float SwashKept(bool inOld, float oldDepth, float oldBed, float bed, float stillDepth)
{
    if (!inOld)
        return SwashMax(stillDepth, 0.0f);
    return oldDepth > SWASH_DRY ? SwashMax(oldBed + oldDepth - bed, 0.0f) : 0.0f;
}

// The lowest dry ground round a cell, a neighbour at a time: `lowest` so far, and the neighbour's bed
// and water. Only dry cells count: a wet one's water is drawn on it anyway, and counting a deep one
// (the sea at a rock's foot) dragged the drawn surface over the rock down to the sea floor, so the
// water hung in spikes along rocks standing in deep water (2026-10-22: "funky spiky areas
// around the interface between water and geometry").
SWASH_INLINE float SwashLowestDryBed(float lowest, float bed, float depth)
{
    return depth > SWASH_DRY ? lowest : SwashMin(lowest, bed);
}

// ---- The run-up solver (2026-10-23) ----
// The pipes before it carried water between cells by the difference in its height, but no momentum of
// its own: the water arriving up the sand spread at once into a sheet a millimetre or two thick, too
// thin to draw, and drained back as one body (2026-10-23: the backwash "teleports back to the
// main wave almost immediately, vs a real wave will linger much longer"). The run-up solver is the
// usual way of computing water running up and down beaches: each cell holds its water's depth and
// how fast it moves (its momentum, depth times velocity, x and z); between neighbours the water,
// its momentum and the pressure of its weight flow by the shallow-water equations (an HLL flux);
// the beds are met by hydrostatic reconstruction (Audusse, Bouchut, Bristeau, Klein and Perthame
// 2004), so still water on any slope stays still, no cell's water goes below nothing, and the water
// wets and dries the sand at its edge; the bottom drags it as sand does (Manning's law, rougher the
// thinner the water). A bore arriving keeps running up the beach as a sheet centimetres thick, slows,
// and slides back down over seconds, its edge receding as it thins.
#define SWASH_MANNING 0.02f          // the sand's roughness (Manning's n, seconds a metre to the third)
#define SWASH_SHOWN 0.02f            // metres: water thinner than this sinks under the sand as
                                     // it's drawn, so the waterline moves within a cell as the water there thins
                                     // (with 2 mm it sat on one cell for the whole slow turn at the top of the
                                     // run-up, 1.6 s on a 1 in 10 beach, then stepped: 2026-10-23, "it
                                     // pauses and doesnt move for a moment after peaking"; now 0.1 to 0.3 s)
#define SWASH_SOAK 0.006f            // metres a second thin water sinks into dry sand (with momentum the sheet is
                                     // centimetres thick; this dries the last millimetres of the backwash's film
                                     // within a second or two, as sand does, leaving the body to slide back)
#define SWASH_WET 0.001f             // metres: below this a cell's water has no speed of its own
#define SWASH_FASTEST 6.0f           // metres a second: no water in the swash moves faster

// The water's speed along one way from its depth `h` and momentum `hu` that way (its velocity, made
// 0 smoothly in the thinnest water, where dividing by the depth would blow up: Kurganov and Petrova's
// form), no faster than SWASH_FASTEST.
SWASH_INLINE float SwashVelocity(float h, float hu)
{
    const float h2 = h * h, h4 = h2 * h2, wet4 = SWASH_WET * SWASH_WET * SWASH_WET * SWASH_WET;
    const float u = h > 0.0f ? 1.41421356f * h * hu / SwashSqrt(h4 + SwashMax(h4, wet4)) : 0.0f;
    return SwashClamp(u, -SWASH_FASTEST, SWASH_FASTEST);
}

// What crosses one face between two cells in a second, a metre of face (`near` the cell on the
// face's lower side, `far` the other; along the face's normal `u`, along the face `v`): its water,
// its momentum across and its momentum along (`flux`: x, y, z), for water `hNear`, `hFar` deep on
// beds `bNear`, `bFar` moving `uNear`, `uFar` across and `vNear`, `vFar` along. The two waters are
// met at the face's bed `bedFace` (hydrostatic reconstruction, Chen and Noelle's 2017 form): the
// higher of the two beds, but no higher than the lower of the two water surfaces, so thin water on
// a steep slope still sees the slope (with the higher bed alone, water thinner than the step between
// two cells, 2.5 cm on a 1 in 10 beach, sat on flat terraces and crept over their edges: the sheet
// paused at the top of its run-up, 2026-10-23, "it pauses and doesnt move for a moment after
// peaking"); `hNearFace`, `hFarFace`, what each stands at the face, no more than it holds, which
// the cell's update needs for its weight's push along the bed (SwashCellStep).
SWASH_INLINE void SwashFaceFlux(float hNear, float bNear, float uNear, float vNear, float hFar, float bFar, float uFar, float vFar,
    SWASH_OUT(float) fluxH, SWASH_OUT(float) fluxU, SWASH_OUT(float) fluxV, SWASH_OUT(float) hNearFace, SWASH_OUT(float) hFarFace,
    SWASH_OUT(float) bedFace)
{
    const float surfaceNear = hNear + bNear, surfaceFar = hFar + bFar;
    bedFace = SwashMin(SwashMax(bNear, bFar), SwashMin(surfaceNear, surfaceFar));
    hNearFace = SwashMin(SwashMax(surfaceNear - bedFace, 0.0f), hNear);
    hFarFace = SwashMin(SwashMax(surfaceFar - bedFace, 0.0f), hFar);
    fluxH = 0.0f;
    fluxU = 0.0f;
    fluxV = 0.0f;
    if (!(hNearFace > 0.0f) && !(hFarFace > 0.0f))
        return;
    const float g = SWASH_GRAVITY;
    const float cNear = SwashSqrt(g * hNearFace), cFar = SwashSqrt(g * hFarFace);
    // The fastest waves each way from the face (a dry side: the front of water running onto it).
    float sNear = SwashMin(uNear - cNear, uFar - cFar);
    float sFar = SwashMax(uNear + cNear, uFar + cFar);
    if (!(hNearFace > 0.0f))
        sNear = uFar - 2.0f * cFar;
    if (!(hFarFace > 0.0f))
        sFar = uNear + 2.0f * cNear;
    const float qNear = hNearFace * uNear, qFar = hFarFace * uFar;
    const float fhNear = qNear, fuNear = qNear * uNear + 0.5f * g * hNearFace * hNearFace, fvNear = qNear * vNear;
    const float fhFar = qFar, fuFar = qFar * uFar + 0.5f * g * hFarFace * hFarFace, fvFar = qFar * vFar;
    if (sNear >= 0.0f)
    {
        fluxH = fhNear; fluxU = fuNear; fluxV = fvNear;
    }
    else if (sFar <= 0.0f)
    {
        fluxH = fhFar; fluxU = fuFar; fluxV = fvFar;
    }
    else
    {
        const float span = 1.0f / (sFar - sNear);
        fluxH = (sFar * fhNear - sNear * fhFar + sNear * sFar * (hFarFace - hNearFace)) * span;
        fluxU = (sFar * fuNear - sNear * fuFar + sNear * sFar * (qFar - qNear)) * span;
        fluxV = (sFar * fvNear - sNear * fvFar + sNear * sFar * (hFarFace * vFar - hNearFace * vNear)) * span;
    }
}

// The bottom's drag over `dt` seconds on water `h` deep moving at `speed` (Manning's law, taken
// implicitly so it never reverses the flow): the share of its momentum it keeps.
SWASH_INLINE float SwashFrictionKept(float h, float speed, float dt)
{
    if (!(h > SWASH_WET))
        return 0.0f;
    const float n2 = SWASH_MANNING * SWASH_MANNING;
    return 1.0f / (1.0f + dt * SWASH_GRAVITY * n2 * speed / SwashPow(h, 4.0f / 3.0f));
}

// The speed a long wave's water moves at under a crest `rise` metres above the still level, in water
// `stillDepth` deep (the cells held to the sea move with its waves, so the bores they send up the
// beach carry their momentum, not only their height).
SWASH_INLINE float SwashWaveSpeed(float rise, float stillDepth)
{
    return rise * SwashSqrt(SWASH_GRAVITY / SwashMax(stillDepth, 0.1f));
}

// A cell's water for the run-up solver: how deep (metres), its momentum (x, z: depth times velocity,
// square metres a second) and the bed under it.
struct SwashCell
{
    float h;
    float hu;
    float hv;
    float bed;
};

// A cell beyond the grid's edge, seen from `here` across x or z (`acrossX`): a wall, the same water
// with its momentum across the wall turned back, so nothing passes.
SWASH_INLINE SwashCell SwashWall(SwashCell here, bool acrossX)
{
    SwashCell wall = here;
    if (acrossX)
        wall.hu = -here.hu;
    else
        wall.hv = -here.hv;
    return wall;
}

// One step of `dt` seconds of a cell (`here`) of the run-up solver from its four neighbours (x: -1,
// +1; z: -1, +1; a wall where there's none, SwashWall): the water, momentum and pressure crossing
// its four faces (SwashFaceFlux, each face worked out the same way by the cells on both sides of it,
// so no water is made or lost), its weight's push down the bed between its faces (the face beds'
// difference times its mean depth at them: Chen and Noelle), the bottom's drag
// (SwashFrictionKept), and on sand above the sea's level (`aboveSea`) a little soaking in. Out: its
// water after the step (the bed unchanged).
SWASH_INLINE SwashCell SwashCellStep(SwashCell here, SwashCell left, SwashCell right, SwashCell down, SwashCell up, float dt, bool aboveSea)
{
    const float g = SWASH_GRAVITY;
    const float u = SwashVelocity(here.h, here.hu), v = SwashVelocity(here.h, here.hv);
    float fh, fu, fv, hNearFace, hFarFace, bedHigh, bedLow, hHigh, hLow;
    float dh = 0.0f, dhu = 0.0f, dhv = 0.0f;
    // x: the face to +x (this cell on its near side), then to -x (on its far side).
    SwashFaceFlux(here.h, here.bed, u, v, right.h, right.bed, SwashVelocity(right.h, right.hu), SwashVelocity(right.h, right.hv), fh, fu, fv, hNearFace, hFarFace, bedHigh);
    hHigh = hNearFace;
    dh -= fh;
    dhu -= fu;
    dhv -= fv;
    SwashFaceFlux(left.h, left.bed, SwashVelocity(left.h, left.hu), SwashVelocity(left.h, left.hv), here.h, here.bed, u, v, fh, fu, fv, hNearFace, hFarFace, bedLow);
    hLow = hFarFace;
    dh += fh;
    dhu += fu;
    dhv += fv;
    dhu -= g * 0.5f * (hLow + hHigh) * (bedHigh - bedLow);
    // z: the same with the ways swapped (across a z face the water moves at v, along it at u).
    SwashFaceFlux(here.h, here.bed, v, u, up.h, up.bed, SwashVelocity(up.h, up.hv), SwashVelocity(up.h, up.hu), fh, fv, fu, hNearFace, hFarFace, bedHigh);
    hHigh = hNearFace;
    dh -= fh;
    dhv -= fv;
    dhu -= fu;
    SwashFaceFlux(down.h, down.bed, SwashVelocity(down.h, down.hv), SwashVelocity(down.h, down.hu), here.h, here.bed, v, u, fh, fv, fu, hNearFace, hFarFace, bedLow);
    hLow = hFarFace;
    dh += fh;
    dhv += fv;
    dhu += fu;
    dhv -= g * 0.5f * (hLow + hHigh) * (bedHigh - bedLow);
    const float scale = dt / SWASH_CELL;
    SwashCell next = here;
    next.h = SwashMax(here.h + scale * dh, 0.0f);
    if (aboveSea && next.h < 0.05f)
        next.h = SwashMax(next.h - dt * SWASH_SOAK, 0.0f);
    float nu = SwashVelocity(next.h, here.hu + scale * dhu), nv = SwashVelocity(next.h, here.hv + scale * dhv);
    const float kept = SwashFrictionKept(next.h, SwashSqrt(nu * nu + nv * nv), dt);
    next.hu = next.h * nu * kept;
    next.hv = next.h * nv * kept;
    return next;
}

// A cell of the run-up solver held towards the sea's surface `target` (metres, its height) and the
// sea's water's momentum there (`targetHu`, `targetHv`) by `forcing` (SwashForcing) over `dt` seconds.
SWASH_INLINE SwashCell SwashCellForced(SwashCell here, float target, float targetHu, float targetHv, float forcing, float dt)
{
    const float follow = forcing * (1.0f - SwashExp(-dt / SWASH_FOLLOW));
    SwashCell next = here;
    next.h = here.h + (SwashMax(target - here.bed, 0.0f) - here.h) * follow;
    next.hu = here.hu + (targetHu - here.hu) * follow;
    next.hv = here.hv + (targetHv - here.hv) * follow;
    return next;
}

// The water's surface as the shaders draw it, over a cell with `depth` metres of water on its bed at
// `bed` (the lowest dry ground round it and its own `lowestBed`, SwashLowestDryBed; the sea's level
// `waterLevel`): the water's own surface, sinking smoothly as it thins below SWASH_SHOWN to under the
// sand (under the lowest dry ground round it, so it doesn't climb a rock between two dry cells; and
// under the sea's level, so under a pier's deck, which the rays down take for ground, the sea lies
// calm). Smoothly, so the water's edge
// slides back as the sheet drains rather than jumping a cell at a time (2026-10-22: "as it
// recedes, its choppy").
// A thin sheet is drawn at least SWASH_LIFT above its bed: the bed is known only at the cells'
// centres, 25 cm apart, and the sand between (its bumps, ripples, the terrain's own triangles) stands
// up to a centimetre or two above the line between them, so a sheet of a few millimetres drawn at
// its true height sank under the sand there (2026-10-23: the backwash "almost under the
// shore, or too faint to tell"). The lift doesn't make it look deeper: the water's colour comes from
// how far a ray goes through it to the sand, which is still the sheet's real thinness.
//
// Where the water beside a cell stands almost level with its sand (`wetBeside`: the highest wet
// surface among its neighbours and itself, bed plus water; -1e30 none), as on a beach the water runs
// up, it sinks only just under that cell's own sand (SWASH_UNDER) instead. The shaders blend the
// surface between the cells' centres, 25 cm apart: sunk to the lowest ground round it and the sea's
// level, a dry cell up the beach lay far below its sand, the blended surface fell steeply from the last
// wet cell, and the water's edge followed the grid's cells, a staircase that showed as teeth wherever
// the shoreline ran at a slant to the grid (2026-10-27: "sawtooth edges on water shore
// waves"). Just under its sand, the blended surface meets the sand halfway between the cells and moves
// with the water's depth. A cell standing well above the water beside it (SWASH_BEACH_STEP: a rock, a
// pier's deck) still sinks to the lowest ground round it, as before (the spikes along rocks).
#define SWASH_BEACH_STEP 0.15f      // metres: higher above the water beside it, a cell isn't beach
#define SWASH_UNDER 0.02f           // metres: how far under its own sand a dry beach cell's surface lies
SWASH_INLINE float SwashShownSurfaceBeside(float depth, float bed, float lowestBed, float waterLevel, float wetBeside)
{
    const bool beach = wetBeside > -1e29f && bed - wetBeside < SWASH_BEACH_STEP;
    const float dry = beach ? bed - SWASH_UNDER : SwashMin(lowestBed, waterLevel) - 0.05f;
    const float t = SwashClamp(depth / SWASH_SHOWN, 0.0f, 1.0f);
    const float wet = bed + (depth > SWASH_LIFT ? depth : SWASH_LIFT);
    return dry + (wet - dry) * t;
}

SWASH_INLINE float SwashShownSurface(float depth, float bed, float lowestBed, float waterLevel)
{
    return SwashShownSurfaceBeside(depth, bed, lowestBed, waterLevel, -1e30f);
}

// The highest wet surface round a cell, a neighbour at a time (SwashShownSurfaceBeside's `wetBeside`):
// `highest` so far, and the neighbour's bed and water.
SWASH_INLINE float SwashHighestWetSurface(float highest, float bed, float depth)
{
    return depth > SWASH_DRY ? SwashMax(highest, bed + depth) : highest;
}

// The water's edge (2026-11-24): how much of water's look the sheet keeps where it's `depth` metres
// deep (0: none, clear as air, so the sand shows as if nothing lay on it; 1: all of it). The drawn
// sheet doesn't thin to nothing: it's lifted to SWASH_LIFT over its bed and then drops under the sand
// within a cell (SwashShownSurface), so its edge was a raised lip cutting the sand in a smooth, hard
// line, a cell that had just got wet showed as a flat tile popping in, and a strip of clear water ran
// ahead of the front's foam (2026-11-24: "its almost like there's a meniscus effect", "rather
// than the water becoming thinner and thinner"; "the advancing edge being a perfect line"; patches
// "popping in and out"). So the Water shader fades the sheet's look out before that lip: none below
// SWASH_FILM_FROM (all of the lift's ramp, which ends at SWASH_SHOWN: starting at 1.2 cm, the ramp's
// upper half still showed, "still like a meniscus"), rising to all of it over `softness` metres more
// of depth (the Water's Edge Softness; a few centimetres made a band a hand wide on a steep bank,
// "see how rapidly the color changes from blue to dark? real water would be much more
// gradual"). `pattern` (0 to 1, fixed to the ground) with `breakup` (0 to 1, the Water's Edge Breakup)
// makes the fade start up to a whole `softness` deeper where the pattern is high, so the edge reaches
// further up the beach in some places than others and is lost in some, as over real sand's hollows.
#define SWASH_FILM_FROM 0.025f     // metres: thinner than this, none of water's look (above SWASH_SHOWN: the ramp unseen)
// The depth from which the sheet has all of water's look whatever the pattern (nothing to fade deeper).
SWASH_INLINE float SwashFilmReach(float softness, float breakup)
{
    return SWASH_FILM_FROM + SwashMax(softness, 0.0f) * (1.0f + SwashClamp(breakup, 0.0f, 1.0f));
}

SWASH_INLINE float SwashFilm(float depth, float pattern, float softness, float breakup)
{
    const float width = SwashMax(softness, 1e-4f);
    const float t = SwashClamp((depth - SWASH_FILM_FROM) / width - SwashClamp(breakup, 0.0f, 1.0f) * SwashClamp(pattern, 0.0f, 1.0f), 0.0f, 1.0f);
    return depth > SWASH_FILM_FROM ? t * t * (3.0f - 2.0f * t) : 0.0f;
}

#undef SWASH_INLINE
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef SwashExp
#undef SwashMax
#undef SwashMin
#undef SwashClamp
#endif

#endif // RAY_SWASH_H

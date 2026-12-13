// RayEngine - living foam on the simulated water (water realism R3, docs/plans/water.md): foam as
// an amount kept from frame to frame in a texture over the water round the camera, born where the
// waves bunch the surface together (their fold, OceanSurface), carried along with the water and
// fading; drawn as a pattern of bubbles and lace whose coverage follows the amount, so thin foam
// breaks into lace instead of fading evenly. Shared by the C++ side (FoamPass, the tests) and the
// shaders (water/Foam.hlsl, the update; surface/Ocean.hlsli, the reading).
//
// The texture holds foam by the still water's position (where a point of the surface rests, as
// the waves' textures do): the waves' own movement (up and down, and sideways towards the crests)
// moves it with the surface for free, and the water's slow drift with the wind moves it on.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_FOAM_H
#define RAY_FOAM_H

#include "Swash.h"   // (SWASH_DRY: where the swash's water counts as dry)

#ifdef __cplusplus
#include <cmath>
namespace ray::shader
{
#define FOAM_INLINE inline
inline float FoamExp(float x) { return std::exp(x); }
inline float FoamClamp(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
#else
#define FOAM_INLINE
#define FoamExp exp
#define FoamClamp clamp
#endif

#define FOAM_N 1024            // the texture: FOAM_N x FOAM_N
#define FOAM_AREA 256.0f       // metres it covers across, centred on the camera (25 cm a texel)
#define FOAM_MOST 4.0f         // the most foam a texel holds (1: the surface covered)
#define FOAM_EDGE 0.15f        // the share of the area, at its edges, over which foam fades out (no hard square)

// The fold below which a crest makes foam, from the Water shader's Whitecaps (0 to 1): 0 makes none;
// more makes it on gentler crests (the fold is 1 on flat water and falls towards 0 and below as the
// surface bunches together).
FOAM_INLINE float FoamThreshold(float whitecaps)
{
    return whitecaps > 0.0f ? 0.3f + 0.65f * FoamClamp(whitecaps, 0.0f, 1.0f) : -1.0e30f;
}

// One step of a texel's foam: last frame's (already carried to here), faded over `lifetime`
// seconds (to about a third), plus what this point's fold makes over `dt` seconds (more the further
// below the threshold: a crest folding hard makes white water fast).
FOAM_INLINE float FoamStep(float previous, float fold, float threshold, float dt, float lifetime)
{
    const float kept = previous * FoamExp(-dt / (lifetime > 0.05f ? lifetime : 0.05f));
    const float made = FoamClamp((threshold - fold) * 4.0f, 0.0f, 1.0f) * 3.0f * dt;
    return FoamClamp(kept + made, 0.0f, FOAM_MOST);
}

// The swash's front (R4b): thin water rushing up or down the sand churns white, the faster the
// more (`rush`, 0 to 1: SwashRush). The front is white from its first moment, as a real uprush's
// is (the bore carries its foam at its leading edge): the foam here is at least the rush, and
// grows past that over time. Before, it only grew, at 3 a second, so the front's first third of
// a second of ground ran clear ahead of the white (2026-10-23: "a clear section of water
// precedes the foam as the wave advances up the shore").
FOAM_INLINE float FoamAtFront(float foam, float rush, float dt)
{
    const float grown = FoamClamp(foam + rush * 3.0f * dt, 0.0f, FOAM_MOST);
    return grown > rush ? grown : rush;
}

// How much of the foam the shore's waves' breaking makes is kept where the still water is `stillDepth`
// deep (1 all, 0 none): none where the swash decides the water (`swashWeight`: 0 outside its grid to
// 1 well inside), all where the shore's waves do. There the waves that "break" aren't the water that's
// drawn, so their foam came in along crests that weren't there while the water's edge stayed put
// (2026-11-24: "the foam advances within the water bounded by the line, which feels weird",
// worst under a small swell, whose waves only break inside the swash's own water). The swash's water
// gets its foam from its own front (FoamAtFront) and what its flow carries in. `breakingDepth` 0 (no
// swash, or the test switch): all of it, as before.
FOAM_INLINE float FoamBreakingKept(float stillDepth, float breakingDepth, float swashWeight)
{
    if (!(breakingDepth > 0.0f))
        return 1.0f;
    return 1.0f - FoamClamp(swashWeight, 0.0f, 1.0f) * SwashShare(stillDepth, breakingDepth);
}

// How fast the swash's thin water at `depth` metres moving at `speed` metres a second churns white
// (0 to 1): from 0.3 m/s up, full at 1.5, and only in the thinnest 20 cm (the front and the sheet).
FOAM_INLINE float SwashRush(float depth, float speed)
{
    if (!(depth > SWASH_DRY) || !(depth < 0.2f))
        return 0.0f;
    return FoamClamp((speed - 0.3f) / 1.2f, 0.0f, 1.0f) * FoamClamp(1.0f - depth / 0.2f, 0.0f, 1.0f);
}

// How much of the surface the foam covers where its amount is `foam` and its pattern `detail` (0 to
// 1: high where foam lingers longest, the bubbles' walls and lace): an amount of 1 or more covers
// nearly all of it; less only the pattern's highest parts, so thinning foam turns into lace.
FOAM_INLINE float FoamCover(float foam, float detail)
{
    return FoamClamp((foam * 1.2f + detail - 1.0f) * 4.0f, 0.0f, 1.0f);
}

// Whitewater (water R8d): foam past covering the surface (`foam` above 1, up to FOAM_MOST) is a
// thickness of churning, aerated water standing on it, the white roll that runs ahead of a broken
// wave and the rush of the swash: this many metres thick, for a swell of amplitude `amplitude` (up to
// WHITEWATER_HEIGHT of it). The water's surface rises by it (the Water shader's Deform) and is
// covered white there by WhitewaterCover.
#define WHITEWATER_HEIGHT 0.6f
FOAM_INLINE float FoamThickness(float foam, float amplitude)
{
    const float over = FoamClamp((foam - 1.0f) / (FOAM_MOST - 1.0f), 0.0f, 1.0f);
    return WHITEWATER_HEIGHT * amplitude * over * over * (3.0f - 2.0f * over);
}

#define WHITEWATER_EXTINCTION 60.0f
// How much of the light a whitewater roll `thickness` metres thick stops (R8d-2): aerated water
// scatters light WHITEWATER_EXTINCTION times a metre (bubbles a millimetre or so, air a third of
// it), nearly all of it back out white, so what passes falls off as exp(-extinction x thickness):
// a centimetre lets half through (the roll's edges and the thin sheet of the swash show the water
// under them), three centimetres a sixth, a hand's width none. The cover (surface/Cover.h) is this
// share: the engine's rays see the roll in that share of frames or paths and the water through it
// in the rest, which adds up to the thin layer's scattering with no new work on the rays.
FOAM_INLINE float WhitewaterCover(float thickness)
{
    return thickness > 0.0f ? 1.0f - FoamExp(-WHITEWATER_EXTINCTION * thickness) : 0.0f;
}

#undef FOAM_INLINE
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef FoamExp
#undef FoamClamp
#endif

#endif // RAY_FOAM_H

// RayEngine - the post pass's settings (src/render/PostPass.h, shaders/post/Post.hlsl), shared by
// C++ and the shaders: one dispatch's, as push constants.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_POST_PARAMETERS_H
#define RAY_POST_PARAMETERS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

struct PostConstants
{
    uint2  targetSize;       // the image this dispatch writes, in pixels
    float2 sourceTexel;      // 1 / the size of the image it reads (the bloom's source level)
    float  exposure;         // the light's multiplier (Exposure: 2 to the power of its stops)
    float  bloomIntensity;   // 0: no bloom
    float  bloomBlend;       // how much of the wider level each upsampling step keeps (from Scatter)
    float  bloomThreshold;   // 0: every pixel glows a little (the physical way)
    float3 bloomTint;
    uint   toneMapper;       // TONE_MAPPER_* (post/ToneCurves.h)
    uint   firstLevel;       // 1: the downsample from the image itself (exposure, threshold, fireflies tamed)
    uint   pad0;
    uint   pad1;
    uint   pad2;
};

// The final step's lens effects and what it reads (a constant buffer, b1: each float3 with a scalar
// fills one 16-byte row, the same in C++ and HLSL). Each 0 is off.
struct PostFinalConstants
{
    float3 vignetteColour;  float vignetteIntensity;   // the colour the edges darken towards; 0: none
    float  vignetteSmoothness; float chromatic;        // how soft its edge is; colour fringes (0: none)
    float  distortion;      float distortionScale;     // barrel (+) or pincushion (-); the zoom that hides the edges
    float  grainIntensity;  float grainSize;           // film grain: how strong, how big (pixels)
    float  grainResponse;   uint  frame;               // less grain in bright areas (0 to 1); the frame, for the grain
    float  dirtIntensity;   uint  flags;               // the bloom's lens dirt; POST_FLAG_*
    float  aspect;          float pad0;                // width / height
    float3 halationColour;  float halation;            // the Bloom's halation (0: none)
    float  hazeIntensity;   float hazeStart;           // heat haze: how much; metres where it starts
    float  hazeFull;        float hazeSize;            // metres where it's strongest; its ripples' size
    float  hazeSpeed;       float time;                // how fast they move; seconds (animation)
    float  pad1;            float pad2;
    // The sun's lens flare (POST_FLAG_SUN_FLARE): where the sun is (0 to 1 across and down, outside
    // beyond the edges); how strong; how many ghosts.
    float2 flareSunUv;      float flareIntensity;      uint flareGhosts;
    float3 flareColour;     float flareGhostSize;      // the sun's colour (brightness 1) x Tint; times their sizes
    uint   flareBlades;     float flareCoating;        // the iris (0 round); how coloured the ghosts are
    float  flareFringe;     float flareGlow;
    float  flareStarburst;  float flareSunRadius;      // the rays' strength; the sun's radius (of the height)
    float  flareSmoothing;  float pad3;                // how much of last frame's cover stays (SunVisibility)
};

#define POST_FLAG_GRADING 1u        // the colour grading table (t3) instead of the tone curve
#define POST_FLAG_AUTO_EXPOSURE 2u  // the exposure measured (t2) instead of PostConstants::exposure
#define POST_FLAG_DIRT 4u           // the bloom's lens dirt (t4)
#define POST_FLAG_LENS 8u           // distortion, chromatic aberration or heat haze: the image sampled, not read
#define POST_FLAG_HAZE 16u          // heat haze (needs the renderer's distances, t6)
#define POST_FLAG_HALATION 32u      // halation (the bloom's tight level, t5)
#define POST_FLAG_SUN_FLARE 64u     // the sun's lens flare (its cover in t7, from SunVisibility)

#define POST_GROUP_SIZE 8
#define POST_BLOOM_LEVELS_MAX 8

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_POST_PARAMETERS_H

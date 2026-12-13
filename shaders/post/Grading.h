// RayEngine - colour grading (post effects; 2026-10-15, spec 03 "Post effects to come"): what
// the White Balance, Colour Adjustments, Channel Mixer, Lift Gamma Gain, Shadows Midtones Highlights
// and Split Toning components do to a colour, with the tone mapping between them. The post pass bakes
// it all into one small 3D table each time a setting changes (a colour lookup table: the LUT,
// docs/plans/milestone-1.md), so every pixel pays one lookup however many settings are used.
//   Before tone mapping, on the scene's light (linear, any brightness): white balance (in LMS, the
//   eye's cone responses), the colour filter, the channel mixer, contrast (around middle grey, in
//   stops), hue shift and saturation.
//   After it, on the screen's colours (0 to 1): lift, gamma and gain; shadows, midtones and
//   highlights; split toning (soft light towards two colours).
// Shared by the C++ side (its tests) and the post pass (shaders/post/Post.hlsl).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_GRADING_H
#define RAY_GRADING_H

#include "post/ToneCurves.h"

#ifdef __cplusplus
#include <cmath>
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define GRADE_INLINE inline
#define GRADE_LOG2(x) std::log2(x)
#define GRADE_EXP2(x) std::exp2(x)
#define GRADE_POW(x, y) std::pow(x, y)
#define GRADE_FRAC(x) ((x) - std::floor(x))
#define GRADE_ABS(x) std::fabs(x)
#define GRADE_COS(x) std::cos(x)
#define GRADE_SIN(x) std::sin(x)
#else
#define GRADE_INLINE
#define GRADE_LOG2(x) log2(x)
#define GRADE_EXP2(x) exp2(x)
#define GRADE_POW(x, y) pow(x, y)
#define GRADE_FRAC(x) frac(x)
#define GRADE_ABS(x) abs(x)
#define GRADE_COS(x) cos(x)
#define GRADE_SIN(x) sin(x)
#endif

// The table's size along each side, and the brightest light it covers (brighter is graded as this:
// every tone curve is all but white by then).
#define GRADING_LUT_SIZE 32u
#define GRADING_LUT_MAX 64.0f

// The bake's settings (a constant buffer: each float3 with a scalar fills one 16-byte row, the same
// in C++ and HLSL). Neutral: everything 1 that multiplies, 0 that adds.
struct GradingConstants
{
    float3 whiteBalance;    float contrast;         // LMS multipliers; contrast (1: none)
    float3 colourFilter;    float hueShift;         // a multiplier; hue shift in turns (-0.5 to 0.5)
    float3 mixRed;          float saturation;       // the channel mixer's rows; saturation (1: as it is)
    float3 mixGreen;        uint  toneMapper;       // TONE_MAPPER_*
    float3 mixBlue;         uint  userLut;          // 1: a Colour Lookup is applied
    float3 lift;            float userLutAmount;    // added to the darks; the lookup's share (0 to 1)
    float3 gamma;           float splitBalance;     // the midtones' exponent divisor; split toning's balance (-1 to 1)
    float3 gain;            float userLutSize;      // multiplies everything; the lookup's size along a side
    float3 shadows;         uint  userLutLog;       // multipliers where it's dark, middling and bright; 1: the lookup takes film log (Cineon)
    float3 midtones;        float pad1;
    float3 highlights;      float pad2;
    float3 splitShadows;    float pad3;             // split toning's colours, as stored (linear; grey: none)
    float3 splitHighlights; float pad4;
};

GRADE_INLINE float GradeLuma(float3 c)
{
    return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

GRADE_INLINE float GradeSaturate(float x)
{
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

GRADE_INLINE float3 GradeMax0(float3 c)
{
    return float3(c.x > 0.0f ? c.x : 0.0f, c.y > 0.0f ? c.y : 0.0f, c.z > 0.0f ? c.z : 0.0f);
}

// ---- The table's coordinates -------------------------------------------------------------------
// Light (0 to GRADING_LUT_MAX) to 0 to 1 and back: logarithmic, so the table's steps are about half a
// stop apart wherever the light is, yet 0 stays exactly 0 (black stays black).
#define GRADING_LUT_K 1024.0f

GRADE_INLINE float GradingLutEncode1(float c)
{
    return GradeSaturate(GRADE_LOG2(1.0f + (c > 0.0f ? c : 0.0f) * GRADING_LUT_K) / GRADE_LOG2(1.0f + GRADING_LUT_MAX * GRADING_LUT_K));
}

GRADE_INLINE float GradingLutDecode1(float u)
{
    return (GRADE_EXP2(u * GRADE_LOG2(1.0f + GRADING_LUT_MAX * GRADING_LUT_K)) - 1.0f) / GRADING_LUT_K;
}

GRADE_INLINE float3 GradingLutEncode(float3 c)
{
    return float3(GradingLutEncode1(c.x), GradingLutEncode1(c.y), GradingLutEncode1(c.z));
}

GRADE_INLINE float3 GradingLutDecode(float3 u)
{
    return float3(GradingLutDecode1(u.x), GradingLutDecode1(u.y), GradingLutDecode1(u.z));
}

// ---- Before tone mapping -----------------------------------------------------------------------
// White balance: the light's colour in LMS (CAT02), each cone's response multiplied, and back.
GRADE_INLINE float3 GradeWhiteBalance(float3 c, float3 lmsScale)
{
    const float3 lms = float3(
        0.3904725f * c.x + 0.5499410f * c.y + 0.0089264f * c.z,
        0.0708415f * c.x + 0.9631717f * c.y + 0.0013578f * c.z,
        0.0231082f * c.x + 0.1280211f * c.y + 0.9362717f * c.z);
    const float3 s = lms * lmsScale;
    return float3(
        2.8585600f * s.x - 1.6287900f * s.y - 0.0248910f * s.z,
        -0.2101820f * s.x + 1.1582000f * s.y + 0.0003243f * s.z,
        -0.0418120f * s.x - 0.1180970f * s.y + 1.0686700f * s.z);
}

GRADE_INLINE float3 GradeChannelMix(float3 c, float3 red, float3 green, float3 blue)
{
    return float3(dot(c, red), dot(c, green), dot(c, blue));
}

// Contrast around middle grey (0.18), in stops: 2 doubles every stop's distance from it.
GRADE_INLINE float3 GradeContrast(float3 c, float contrast)
{
    c = GradeMax0(c);
    return float3(0.18f * GRADE_POW(c.x / 0.18f, contrast), 0.18f * GRADE_POW(c.y / 0.18f, contrast), 0.18f * GRADE_POW(c.z / 0.18f, contrast));
}

// Hue turned (in turns of the colour wheel), brightness and saturation kept: about the grey axis.
GRADE_INLINE float3 GradeHueShift(float3 c, float turns)
{
    if (turns == 0.0f)
        return c;
    const float angle = turns * 6.28318530718f;
    const float cosA = GRADE_COS(angle), sinA = GRADE_SIN(angle);
    const float k = 0.57735026919f;   // 1 / sqrt(3): the grey axis
    // Rodrigues' rotation about (1, 1, 1) / sqrt(3).
    const float3 axis = float3(k, k, k);
    const float3 crossed = float3(axis.y * c.z - axis.z * c.y, axis.z * c.x - axis.x * c.z, axis.x * c.y - axis.y * c.x);
    return c * cosA + crossed * sinA + axis * (dot(axis, c) * (1.0f - cosA));
}

GRADE_INLINE float3 GradeSaturation(float3 c, float saturation)
{
    const float l = GradeLuma(c);
    return float3(l, l, l) + (c - float3(l, l, l)) * saturation;
}

// ---- After tone mapping (0 to 1) ---------------------------------------------------------------
GRADE_INLINE float3 GradeLiftGammaGain(float3 c, float3 lift, float3 gamma, float3 gain)
{
    c = gain * (c + lift * (float3(1.0f, 1.0f, 1.0f) - c));
    c = GradeMax0(c);
    return float3(GRADE_POW(c.x, 1.0f / gamma.x), GRADE_POW(c.y, 1.0f / gamma.y), GRADE_POW(c.z, 1.0f / gamma.z));
}

GRADE_INLINE float GradeSmooth(float edge0, float edge1, float x)
{
    const float t = GradeSaturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

// Each part of the range multiplied by its own colour: shadows below about 0.3, highlights above
// about 0.55 (blended between).
GRADE_INLINE float3 GradeShadowsMidtonesHighlights(float3 c, float3 shadows, float3 midtones, float3 highlights)
{
    const float l = GradeLuma(c);
    const float ws = 1.0f - GradeSmooth(0.0f, 0.3f, l);
    const float wh = GradeSmooth(0.55f, 1.0f, l);
    const float wm = 1.0f - ws - wh;
    return c * shadows * ws + c * midtones * wm + c * highlights * wh;
}

// Soft light (the "pegtop" formula): a blend colour of 0.5 changes nothing, lighter lightens, darker darkens.
GRADE_INLINE float3 GradeSoftLight(float3 a, float3 b)
{
    return (float3(1.0f, 1.0f, 1.0f) - 2.0f * b) * a * a + 2.0f * b * a;
}

GRADE_INLINE float GradeToGamma1(float x)
{
    return GRADE_POW(x > 0.0f ? x : 0.0f, 1.0f / 2.2f);
}

// Split toning: the darks soft-lit towards one colour, the brights towards another, `balance` moving
// where one gives way to the other. The colours are stored linear; their gamma-encoded values (grey
// 0.5) are what soft light takes, so grey, the default, changes nothing.
GRADE_INLINE float3 GradeSplitToning(float3 c, float3 shadowsColour, float3 highlightsColour, float balance)
{
    const float3 s = float3(GradeToGamma1(shadowsColour.x), GradeToGamma1(shadowsColour.y), GradeToGamma1(shadowsColour.z));
    const float3 h = float3(GradeToGamma1(highlightsColour.x), GradeToGamma1(highlightsColour.y), GradeToGamma1(highlightsColour.z));
    const float t = GradeSaturate(GradeLuma(c) + balance);
    const float3 grey = float3(0.5f, 0.5f, 0.5f);
    c = GradeSoftLight(c, grey + (s - grey) * (1.0f - t));
    c = GradeSoftLight(c, grey + (h - grey) * t);
    return c;
}

// ---- All of it, for one entry of the table -----------------------------------------------------
// From the light (exposed, before tone mapping) to the screen's linear colour, without the Colour
// Lookup (the pass applies that after, in its own encoding).
// The grading before the tone curve, on the light.
GRADE_INLINE float3 GradeScene(float3 c, GradingConstants g)
{
    c = GradeWhiteBalance(c, g.whiteBalance);
    c = GradeMax0(c * g.colourFilter);
    c = GradeMax0(GradeChannelMix(c, g.mixRed, g.mixGreen, g.mixBlue));
    c = GradeContrast(c, g.contrast);
    c = GradeHueShift(c, g.hueShift);
    return GradeMax0(GradeSaturation(c, g.saturation));
}

// The grading after it, on the screen's colours (0 to 1).
GRADE_INLINE float3 GradeScreen(float3 c, GradingConstants g)
{
    c = GradeLiftGammaGain(c, g.lift, g.gamma, g.gain);
    c = GradeShadowsMidtonesHighlights(c, g.shadows, g.midtones, g.highlights);
    c = GradeSplitToning(c, g.splitShadows, g.splitHighlights, g.splitBalance);
    return float3(GradeSaturate(c.x), GradeSaturate(c.y), GradeSaturate(c.z));
}

// Film log (Cineon, Kodak's scanning code values over 1023: black 95, middle grey about 470, white
// 685), what a print film emulation table (Kodak 2383 and the like) takes as its input: light in it,
// 0 to 1 out.
#define GRADE_CINEON_BLACK 0.0107977f   // 10^((95 - 685) / 300)
GRADE_INLINE float GradeCineon1(float x)
{
    const float v = (x > 0.0f ? x : 0.0f) * (1.0f - GRADE_CINEON_BLACK) + GRADE_CINEON_BLACK;
    return GradeSaturate((685.0f + 300.0f * 0.30103f * GRADE_LOG2(v)) / 1023.0f);
}

GRADE_INLINE float3 GradeCineon(float3 c)
{
    return float3(GradeCineon1(c.x), GradeCineon1(c.y), GradeCineon1(c.z));
}

// All of it without a lookup (or with one taking the screen's colours, applied after).
GRADE_INLINE float3 GradeColour(float3 c, GradingConstants g)
{
    return GradeScreen(ToneMapWith(g.toneMapper, GradeScene(c, g)), g);
}

#undef GRADE_INLINE
#undef GRADE_LOG2
#undef GRADE_EXP2
#undef GRADE_POW
#undef GRADE_FRAC
#undef GRADE_ABS
#undef GRADE_COS
#undef GRADE_SIN

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_GRADING_H

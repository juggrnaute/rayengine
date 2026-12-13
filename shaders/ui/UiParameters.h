// RayEngine - game UI's drawing (render/UiPass, ui/Ui.hlsl): what each rectangle carries. Shared by
// the C++ and the shader.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_UI_PARAMETERS_H
#define RAY_UI_PARAMETERS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

// One rectangle: a Panel (rounded, bordered, shadowed), an Image (a picture, tinted) or a letter of a
// Text (from the font sheet, by its distance: ui/UiText). A letter reads some of a Panel's fields its
// own way: `radius` how far its outline is pushed out (bold), `border` its outline's width and
// `borderColour` its colour, `shadowSize` how soft it is (a letter's shadow: 0 sharp); all pixels.
struct UiQuad
{
    float4 rect;            // x0, y0, x1, y1: pixels from the drawing's top-left
    float4 colour;          // display-encoded (sRGB) colour and opacity; an Image's tint
    float4 borderColour;
    float  radius;          // pixels
    float  border;          // pixels, inside the edge
    float  shadowSize;      // pixels it spreads
    float  shadowOffset;    // pixels down
    float  shadowOpacity;
    uint   textured;        // 1: an Image (the texture bound with its draw); 2: a letter (the font sheet bound)
    float  pixelsPerTexel;  // a letter: pixels of the drawing to a pixel of the sheet
    float  spread;          // a letter: the sheet's distance either side of the outline, its pixels
    float4 uv;              // u0, v0, u1, v1
    float  slant;           // across for each pixel up from `baseline` (italic letters); 0 upright
    float  baseline;        // pixels from the drawing's top
    float  clipRadius;      // the cut's rounded corners, pixels
    float  pad;
    float4 clip;            // x0, y0, x1, y1: what it is cut to (the Scroll Views it is inside); far outside the picture: nothing
};

struct UiConstants
{
    float2 size;            // the drawing's size in pixels (the viewport)
    uint   firstQuad;       // this draw's first quad (its instances follow)
    uint   pad0;
};

#ifdef __cplusplus
}
#endif

#endif

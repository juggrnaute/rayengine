// RayEngine - game UI from the scene (docs/plans/ui.md): every Screen that's on, its elements (the
// objects under it with a Rect) laid out (ui/UiLayout) and turned into the rectangles the UI pass
// draws, in pixels, back to front. No GPU: the renderer (render/UiPass) only draws the list.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/Flecs.h"
#include <donut/core/math/math.h>
#include "ui/UiLayout.h"
#include "ui/UiScroll.h"

#include <functional>
#include <string>
#include <vector>

namespace ray
{
    class SceneDocument;
    class SceneWorld;

    // One rectangle to draw (shaders/ui/UiParameters.h's UiQuad, filled from this).
    struct UiDrawQuad
    {
        float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;   // the element's rectangle, pixels from the top-left
        float colour[4] = { 0.f, 0.f, 0.f, 0.f };        // display (sRGB-encoded) colour, and opacity
        float radius = 0.f;                              // pixels
        float border = 0.f;                              // pixels, inside the edge
        float borderColour[4] = { 0.f, 0.f, 0.f, 0.f };
        float shadowSize = 0.f, shadowOffset = 0.f, shadowOpacity = 0.f;   // pixels; 0 to 1
        int texture = -1;                                // into UiDrawList::textures; -1: none
        // A letter of a Text (ui/UiText): `texture` is the font sheet (kUiFontAtlasTexture), drawn by
        // its distance, this many pixels of the drawing to a pixel of the sheet.
        // A letter reads radius, border, borderColour and shadowSize its own way (shader UiQuad: bold,
        // its outline, soft for a shadow); `slant` leans it right by that for each pixel up from
        // `baseline` (pixels from the top: italic).
        bool glyph = false;
        float pixelsPerTexel = 1.f;
        float slant = 0.f, baseline = 0.f;
        float u0 = 0.f, v0 = 0.f, u1 = 1.f, v1 = 1.f;
        // What it is cut to (U5a: the Scroll Views it is inside, their overlap), pixels, with rounded
        // corners of `clipRadius`; `clipped` false: nothing cuts it.
        bool clipped = false;
        float clipX0 = 0.f, clipY0 = 0.f, clipX1 = 0.f, clipY1 = 0.f, clipRadius = 0.f;
        flecs::entity_t entity = 0;                      // what it was made from (the UI view picks by it)
    };

    // The camera the picture under the UI was made with (U6a), for elements that follow a place in
    // the world: where it is, the three ways it faces (each of length 1, at right angles), and the
    // tangent of half its upright field of view. `valid` false: no camera (the UI view while editing),
    // and such elements stay where they are laid out.
    struct UiWorldView
    {
        bool valid = false;
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::float3 forward = { 0.f, 0.f, 1.f }, right = { 1.f, 0.f, 0.f }, up = { 0.f, 1.f, 0.f };
        float tanHalfFovY = 1.f;
    };
    // Where a place in the world shows in a picture `aspect` times as wide as tall: `u`, `v` from 0 at
    // its left and top to 1 at its right and bottom (outside that: out of the picture), `depth` metres
    // in front of the camera. False behind the camera (u, v then point the way to turn: mirrored, as
    // a marker at the edge wants).
    bool UiProject(const UiWorldView& view, const donut::math::float3& place, float aspect, float& u, float& v, float& depth);

    // A Scroll View as it was laid out (U5a), pixels: ui/UiInteraction scrolls from these.
    struct UiScrollArea
    {
        flecs::entity_t entity = 0;
        UiBox view;                          // where its contents show (its box inside its border)
        bool clipped = false;                // itself inside another Scroll View: cut to `clip`
        UiBox clip;
        float contentWidth = 0.f, contentHeight = 0.f;
        float shownX = 0.f, shownY = 0.f;    // how far it is drawn scrolled (its spring's stretch included)
        bool down = false, across = false;   // which ways it scrolls
        UiScrollBars bars;                   // as drawn (shown false: not drawn, not grabbed)
    };

    // A Text Field as it was drawn (U6b), pixels: where its text shows, and where the caret would sit
    // before each character and after the last (`places`: bytes of its text; `stops`: x), for a click
    // to find its place.
    struct UiTextFieldDrawn
    {
        flecs::entity_t entity = 0;
        UiBox inner;
        std::vector<int> places;
        std::vector<float> stops;
    };

    struct UiDrawList
    {
        std::vector<UiDrawQuad> quads;       // back to front
        std::vector<std::string> textures;   // the texture assets' GUIDs the quads use
        // Every element's box, pixels, for the UI view (selecting, handles): with its entity.
        std::vector<std::pair<flecs::entity_t, UiBox>> boxes;
        // For each of `boxes`: what it is cut to by the Scroll Views it is inside (a width below 0:
        // nothing). The pointer reaches an element only inside it.
        std::vector<UiBox> clips;
        std::vector<UiScrollArea> scrolls;   // the Scroll Views, outer before inner
        std::vector<UiTextFieldDrawn> fields;   // the Text Fields
        uint32_t elements = 0;               // laid out this frame (the Stats panel)
        float pixelsPerPoint = 1.f;          // the drawing's pixels a point (a Screen is 1080 points tall)
    };

    // UiDrawList::textures' name for the font sheet (render/UiPass owns its texture).
    inline constexpr const char* kUiFontAtlasTexture = "@font-atlas";

    class UiFonts;
    // Text's fonts: the fonts in use with their sheet, and a font asset's key for them from its GUID
    // ("" for the engine's own; the GUID with its content, so an edited font is read again).
    struct UiTextContext
    {
        UiFonts* fonts = nullptr;
        std::function<std::string(const std::string& guid)> keyOf;
    };

    // A texture's size in pixels (0, 0: not loaded yet), for an Image's Fit and Keep Shape.
    using UiTextureSize = std::function<bool(const std::string& guid, uint32_t& width, uint32_t& height)>;

    // The draw list for a picture `pixelsWide` x `pixelsTall`: the Screens that are on (and in the current
    // stage), by Order, then the Hierarchy's.
    void CollectUi(const SceneDocument& document, SceneWorld& world, float pixelsWide, float pixelsTall,
        const UiTextureSize& textureSize, UiDrawList& out, const UiTextContext& text = {}, const UiWorldView& view = {},
        const std::string* onTexture = nullptr);
    // (`onTexture`, U6c: which Screens. Null: all of them (the UI view while editing, where every one is
    // laid out to be worked on). "": the ones that show on the picture. A texture's GUID: the ones
    // drawn into that texture.)

    // A linear colour as the display shows it (sRGB-encoded, what the UI draws in).
    float LinearToDisplay(float linear);
}

// RayEngine - game UI's components (docs/plans/ui.md): a Screen holds a tree of UI elements (the HUD,
// a menu), each element has a Rect (its size and placement: ui/UiLayout), and draws as a Panel (a
// rectangle, rounded, bordered, shadowed) and, or, an Image. Plain data, set from their Inspector
// fields like the engine's other value components (scene/ValueComponents).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/ValueComponents.h"

#include <donut/core/math/math.h>

#include <string>

namespace ray
{
    // The root of a tree of UI: its children (and theirs) with a Rect are laid out over the whole screen
    // and drawn over the finished picture. Switched off, none of it shows (how a menu is hidden).
    struct Screen
    {
        int order = 0;          // higher draws over lower (a pause menu over the HUD)
        // U6c: where it shows. Over the picture, or drawn into a texture that materials use (a TV, a
        // sign, a terminal in the world): `texture` is a texture asset's GUID, whose own picture shows
        // while no Screen draws over it; drawn `textureWidth` x `textureHeight`, over `background`.
        uint8_t showsOn = 0;    // 0 the picture, 1 a texture
        std::string texture;
        int textureWidth = 1024, textureHeight = 576;
        uint8_t redraw = 0;     // 0 when it changes, 1 every frame, 2 so many times a second
        float redrawRate = 10.f;
        donut::math::float3 background = { 0.f, 0.f, 0.f };   // linear
        bool present = true;
    };

    // Whether a Screen drawn into a texture is drawn again this frame (U6c): by its Redraw, whether
    // what it shows changed, and the seconds since it was last drawn (below 0: never yet).
    bool UiTextureDue(uint8_t redraw, float timesASecond, bool changed, double secondsSinceDrawn);

    // An element's size and place (ui/UiLayout's UiElement, as the Inspector sets it).
    struct UiRect
    {
        uint8_t widthSize = 0, heightSize = 0;   // UiSize
        float width = 100.f, height = 100.f;     // points, when Fixed
        float fillWeight = 1.f;
        uint8_t pinX = 0, pinY = 0;              // UiPin
        float x = 0.f, y = 0.f;                  // from the pin, inward (Stretch: the start margin)
        float right = 0.f, bottom = 0.f;         // Stretch: the end margin
        uint8_t stack = 0;                       // UiStack
        float gap = 0.f;
        float paddingX = 0.f, paddingY = 0.f;
        uint8_t align = 0, cross = 0;            // UiAlign, UiCross
        bool wrap = false;
        bool ignoreStack = false;
        bool present = true;
    };

    // UI U3a: the controls. Each is a working control on its own, drawn with its element's Panel
    // (its box: a Slider's track, a Toggle's square). While playing, the pointer hovers and presses
    // them (ui/UiInteraction); code reads what the player did (include/rayengine/Ui.h).

    // Lighter when hovered, darker and a little smaller while pressed, faded when not interactable
    // (its Panel, Image and everything under it, its text too).
    struct Button
    {
        bool interactable = true;
        float hoverLighten = 0.12f;       // towards white, 0 to 1
        float pressDarken = 0.2f;         // towards black, 0 to 1
        float pressScale = 0.96f;         // its size while pressed, about its centre
        float disabledOpacity = 0.4f;     // everything under it, while not interactable
        bool present = true;
    };

    // A tick box: its Panel the box, a filled square inside when on.
    struct Toggle
    {
        bool on = false;
        bool interactable = true;
        donut::math::float3 markColour = { 0.9f, 0.9f, 0.92f };   // linear
        bool present = true;
    };

    // A value picked along its Rect, left to right: a thin track across its middle (over its Panel, if
    // it has one), filled to the round handle.
    struct Slider
    {
        float value = 0.5f;
        float minimum = 0.f, maximum = 1.f;
        bool wholeNumbers = false;
        bool interactable = true;
        donut::math::float3 trackColour = { 0.2f, 0.2f, 0.22f };    // linear
        float trackThickness = 6.f;       // points
        donut::math::float3 fillColour = { 0.25f, 0.5f, 0.85f };    // linear
        donut::math::float3 handleColour = { 0.9f, 0.9f, 0.92f };  // linear
        float handleSize = 20.f;          // points across (a circle)
        bool present = true;
    };

    // How full something is (health, loading): its Panel the empty bar, filled `value` (0 to 1) of
    // the way in its Direction.
    struct ProgressBar
    {
        float value = 0.5f;
        donut::math::float3 fillColour = { 0.25f, 0.5f, 0.85f };   // linear
        uint8_t direction = 0;            // 0 left to right, 1 right to left, 2 bottom to top, 3 top to bottom
        bool present = true;
    };

    // UI U5a: its children are its contents; where they are bigger than its Rect they scroll, and what
    // is outside its Rect isn't drawn (cut at its Panel's rounded corners). The wheel over it and its
    // bars' handles scroll it; so do the right stick and Page Up / Page Down; focus moving to a
    // control out of sight brings it into view (ui/UiInteraction).
    struct ScrollView
    {
        uint8_t direction = 0;            // 0 up and down, 1 left and right, 2 both
        float positionX = 0.f, positionY = 0.f;   // points scrolled to (where it is heading), from the contents' start
        uint8_t movement = 0;             // 0 glides there, 1 jumps there
        uint8_t ends = 0;                 // 0 springs past its ends and back, 1 stops at them
        float wheelSpeed = 120.f;         // points a step of the wheel
        uint8_t scrollbar = 0;            // 0 always shown, 1 when the contents don't fit, 2 while scrolling, 3 never
        float barThickness = 8.f;         // points
        donut::math::float3 barColour = { 0.2f, 0.2f, 0.22f };       // linear: the track
        donut::math::float3 handleColour = { 0.6f, 0.6f, 0.64f };    // linear
        bool present = true;
    };

    // UI U6b: a line of text the player types. On an element with a Text (its font, size and colour:
    // the Text's own words aren't shown) and usually a Panel (its box). Clicked, or pressed with Enter
    // or A while focused, it is typed into; Enter ends that (Submitted), Esc ends it and puts back
    // what it held. Code reads `text` and when it changed (include/rayengine/Ui.h).
    struct UiTextField
    {
        std::string text;                 // what it holds (UTF-8, one line)
        std::string placeholder;          // shown faint while it holds nothing ("Your name")
        int maxLength = 32;               // the most it takes, in bytes (a plain letter is one)
        uint8_t content = 0;              // UiTextContent: anything, a whole number, a number
        bool interactable = true;
        donut::math::float3 selectionColour = { 0.25f, 0.5f, 1.f };   // linear: behind what is selected
        bool present = true;
    };

    // A Text Field while it is typed into (ui/UiInteraction sets it; ui/UiScene draws from it and keeps
    // the caret in sight): the engine's, never saved.
    struct UiTextFieldState
    {
        bool editing = false;
        int caret = 0, anchor = 0;        // bytes of its text
        float scroll = 0.f;               // points its text is drawn moved left, the caret kept in its box
        float blink = 0.f;                // seconds since the caret last moved (it shows, then blinks)
        std::string before;               // what it held when typing began (Esc puts it back)
    };

    // UI U6a: a UI element kept over a place in the world (a name tag, a health bar, a marker): each
    // frame it is moved to where that place shows on screen. Flat UI: not lit, and not hidden by what
    // is in front of the place.
    struct UiFollow
    {
        std::string target;               // the object it stays over (an object field's value; "": none, `position` then)
        donut::math::float3 position = { 0.f, 0.f, 0.f };   // a place in the world, metres, when there is no target (code sets it)
        donut::math::float3 offset = { 0.f, 0.f, 0.f };     // added, metres, along the world's axes (above a head: 0, 2, 0)
        uint8_t pivot = 0;                // which part of the element sits on the place: 0 its bottom, 1 its centre, 2 its top
        uint8_t offScreen = 0;            // 0 hidden when the place is out of the picture, 1 kept at the picture's edge
        float edgeMargin = 40.f;          // points in from the edge, kept there
        float maxDistance = 0.f;          // metres from the camera past which it is hidden (0: any distance)
        float fadeDistance = 5.f;         // metres before that over which it fades out
        bool present = true;
    };

    // UI U5b: a long list, on a Scroll View. While playing, only the rows in view exist: instances of
    // `rowPrefab` under it, each `rowHeight` tall with `gap` between, reused as it scrolls; each has a
    // ListRow saying which of the `count` items it shows, for the game's code to fill in.
    struct UiList
    {
        std::string rowPrefab;            // the prefab's GUID ("": none)
        int count = 0;                    // how many items (code sets it)
        float rowHeight = 48.f;           // points
        float gap = 0.f;                  // points between rows
        bool present = true;
    };

    // On each row a List made: which item it shows now (0 the first), and whether that changed this
    // frame (it was just made, or reused for another item): the engine's, set before the frame's code.
    struct ListRow
    {
        int index = 0;
        bool fresh = false;
        bool present = true;
    };

    // On a Text: the game's credits fill it (project/LicenseReport.h: the sources of the assets the game
    // uses, NVIDIA's, the software it's built on), as a built game writes them into its Credits.txt. Under
    // a Scroll View, to scroll through them (the pause menu recipe's Credits page). 2026-11-20.
    struct GameCredits
    {
        bool present = true;
    };

    // Where a Scroll View is drawn now, while playing (ui/UiInteraction eases it; ui/UiScene draws
    // from it): the engine's, never saved.
    struct UiScrollState
    {
        float shownX = 0.f, shownY = 0.f;     // points: gliding towards its position
        float stretchX = 0.f, stretchY = 0.f; // points past an end (its spring)
        float stretchSpeedX = 0.f, stretchSpeedY = 0.f;   // points a second
        float quiet = 0.f;                    // seconds since it last moved (a bar shown only while scrolling)
        bool eased = false;                   // set at least once (the first time: straight to its position)
    };

    // What the player is doing to a control this frame (ui/UiInteraction; read by code through
    // ray::Button::Clicked and the rest). The engine's while playing; never saved.
    struct UiControlState
    {
        bool hovered = false;             // the pointer over it, nothing on top
        bool held = false;                // pressed on it and still down (the pointer on it; a Slider: anywhere)
        bool clicked = false;             // this frame: let go of over it, pressed on it
        bool changed = false;             // this frame: a Toggle flipped, a Slider moved, by the player
        bool focused = false;             // the keyboard's or controller's (U3b), shown: arrows, d-pad or stick moved to it
        bool editing = false;             // a Text Field being typed into (U6b)
        bool submitted = false;           // this frame: Enter ended a Text Field's typing
        // The looks, eased (U4a): each 0 to 1, moving towards its state over kUiTransitionSeconds, so a
        // control fades between its looks instead of jumping (pressing goes at once: it must feel instant).
        float hoverAmount = 0.f;          // hovered or focused, not held
        float pressAmount = 0.f;
        float focusAmount = 0.f;          // the focus ring
        float onAmount = 0.f;             // a Toggle's mark
        bool eased = false;               // the amounts set at least once (the first time: straight to its state)
    };

    // How long a control takes to change look (hover, focus, letting go, a Toggle's mark): short enough
    // to feel immediate, long enough not to flicker. One for every control: no setting (U4a).
    constexpr float kUiTransitionSeconds = 0.1f;

    // A rectangle drawn at its element's Rect.
    struct Panel
    {
        donut::math::float3 colour = { 0.09f, 0.09f, 0.1f };   // linear
        float opacity = 1.f;
        float cornerRadius = 0.f;         // points
        float borderWidth = 0.f;          // points, inside the edge
        donut::math::float3 borderColour = { 0.4f, 0.4f, 0.42f };
        float shadowSize = 0.f;           // points: how far the soft shadow spreads
        float shadowOffset = 4.f;         // points down
        float shadowOpacity = 0.5f;
        bool present = true;
    };

    // A picture drawn at its element's Rect (over its Panel, if it has one).
    struct UiImage
    {
        std::string texture;              // the texture asset's GUID ("": none)
        donut::math::float3 tint = { 1.f, 1.f, 1.f };   // linear, multiplied
        float opacity = 1.f;
        bool keepAspect = true;           // fit inside the Rect at its own shape (else stretched to it)
        bool present = true;
    };

    // Text drawn at its element's Rect (over its Panel and Image), in any font, sharp at any size
    // (ui/UiText). With the Rect's size at Fit, the Rect is as big as its text (as wide as its longest
    // line; with Wrap, as wide as its parent allows, then taller). In code `ray::Label`: `ray::Text` is
    // the 63-character text field type (the Inspector calls this Text).
    struct Label
    {
        std::string text = "Text";        // UTF-8; a new line starts a line
        std::string font;                 // the font asset's GUID ("": the engine's own, Inter)
        float size = 32.f;                // points (a Screen is 1080 tall): the font's height
        donut::math::float3 colour = { 1.f, 1.f, 1.f };   // linear
        float opacity = 1.f;
        uint8_t align = 0;                // UiTextAlign: across its Rect
        uint8_t alignDown = 0;            // 0 top, 1 middle, 2 bottom
        bool wrap = true;                 // broken into lines at its Rect's width
        float lineSpacing = 1.f;          // times the font's own
        // U2b: smaller until it fits its Rect (not below minSize); an outline round its letters; a
        // soft shadow behind them. The outline at most 8% of its size, the shadow's softness what's
        // left of the distance the font sheet keeps round each letter (ui/UiText.h, kUiTextReach).
        bool shrinkToFit = false;
        float minSize = 12.f;             // points
        float outline = 0.f;              // points; 0 none
        donut::math::float3 outlineColour = { 0.f, 0.f, 0.f };   // linear
        bool shadow = false;
        donut::math::float3 shadowColour = { 0.f, 0.f, 0.f };    // linear
        float shadowOpacity = 0.6f;
        float shadowAcross = 2.f, shadowDown = 2.f;              // points
        float shadowSoftness = 2.f;       // points
        bool present = true;
    };

    // Their descriptions, for ValueComponents' list.
    const ValueType& ScreenType();
    const ValueType& UiRectType();
    const ValueType& PanelType();
    const ValueType& UiImageType();
    const ValueType& LabelType();
    const ValueType& ButtonType();
    const ValueType& ToggleType();
    const ValueType& SliderType();
    const ValueType& ProgressBarType();
    const ValueType& ScrollViewType();
    const ValueType& TextFieldType();
    const ValueType& UiFollowType();
    const ValueType& UiListType();
    const ValueType& ListRowType();
    const ValueType& GameCreditsType();
}

// RayEngine - the game UI's scrolling (docs/plans/ui.md, U5a): a Scroll View's arithmetic. How far
// it can scroll, where its bars and their handles are, the handle dragged back into a position, the
// glide towards where the wheel sent it and the spring past its ends. Plain numbers: no ECS, no GPU.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "ui/UiLayout.h"

namespace ray
{
    // How long a gliding Scroll View takes to cover most (63%) of what's left, and its spring to let
    // go of most of its stretch; how far past an end the spring gives, and how much of a push past
    // the end it takes up. Points and seconds.
    inline constexpr float kUiScrollGlideSeconds = 0.06f;
    inline constexpr float kUiScrollSpringRate = 14.f;    // a second: back in about a third of a second
    inline constexpr float kUiScrollSpringMost = 80.f;
    inline constexpr float kUiScrollSpringGive = 0.25f;
    // How fast the right stick scrolls a view, pushed all the way: points a second.
    inline constexpr float kUiScrollStickSpeed = 1400.f;
    // A bar shown only while scrolling stays this long after the last movement, then fades over this.
    inline constexpr float kUiScrollBarStays = 0.8f;
    inline constexpr float kUiScrollBarFades = 0.3f;
    // A bar's handle is never shorter than this (points), and sits this far in from the view's edge.
    inline constexpr float kUiScrollHandleLeast = 24.f;
    inline constexpr float kUiScrollBarInset = 3.f;

    // The most a view `view` long can scroll over contents `content` long (0: they fit).
    float UiScrollMost(float content, float view);

    // One bar along a view's edge: its track and the handle on it (the same units as the view's box).
    struct UiScrollBar
    {
        UiBox track, handle;
        bool shown = false;   // (the view scrolls that way and has room for a bar)
    };
    struct UiScrollBars
    {
        UiScrollBar down;     // along the right edge: scrolls up and down
        UiScrollBar across;   // along the bottom edge
    };
    // The bars of a view at `view`, its contents `contentWidth` x `contentHeight`, scrolled to
    // `shownX`, `shownY` (all one unit: pixels when drawing). `thickness` and `unit` (a point, in that
    // unit) size them. Each handle is as long, against its track, as the view is against the contents.
    UiScrollBars UiScrollBarsFor(const UiBox& view, float contentWidth, float contentHeight, float shownX, float shownY, bool down,
        bool across, float thickness, float unit);

    // The position a view is scrolled to with its handle's start at `handleStart` along the track
    // (`trackStart`, `trackLength`, `handleLength`, in the track's units), of `most`.
    float UiScrollFromHandle(float handleStart, float trackStart, float trackLength, float handleLength, float most);

    // A long list's rows in view (U5b): of `count` rows each `pitch` apart (a row's height and the
    // gap after it), in a view `view` long scrolled `scrolled` past the first row's top, the first and
    // the one past the last to make, with `extra` rows either side (so the next one is there to move
    // focus to, and none pops in). first == end: none.
    // How long `count` rows are, each `rowHeight` with `gap` between.
    float UiListLength(int count, float rowHeight, float gap);
    struct UiListWindow
    {
        int first = 0, end = 0;
    };
    UiListWindow UiListRowsInView(int count, float pitch, float view, float scrolled, int extra = 1);

    // `shown` moved towards `target` over `seconds` (most of the way in kUiScrollGlideSeconds).
    float UiScrollGlide(float shown, float target, float seconds);
    // A view's spring past an end: how far it is stretched and how fast that is changing (points,
    // points a second). `seconds` later: pulled back to nothing as fast as it can be without
    // swinging past (critically damped), so it moves smoothly however it was pushed.
    void UiScrollSpring(float& stretch, float& speed, float seconds);
    // A push of `amount` points past an end: a kick to the spring's speed, not a jump in its stretch
    // (the jump is what made the bounce jitter, 2026-11-16). A wheel step past the end
    // stretches it about a quarter of the step at its furthest; never past kUiScrollSpringMost.
    float UiScrollSpringKick(float speed, float amount);
}

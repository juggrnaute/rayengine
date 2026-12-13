// RayEngine - the UI view's edits (game UI U1, editor/EditorUi): the Rect fields that put an element at
// a box, given how it's pinned. No GPU, no editor: tested on its own.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/UiComponents.h"

#include <json/json.h>

namespace ray
{
    // The fields of `rect` that place it at `box` (x0, y0, x1, y1, points) inside its parent's inside
    // `inner` (the same). `resizedX`/`resizedY`: its size along that axis changed too (then the size
    // becomes Fixed at the box's). `stacked`: its parent's stack places it (only its size can change).
    // Offsets are whole points.
    Json::Value UiRectFieldsForBox(const UiRect& rect, const float (&box)[4], const float (&inner)[4], bool resizedX, bool resizedY,
        bool stacked);

    // Shift while resizing in the UI view (2026-11-09): `box`, dragged from `start` (both x0, y0,
    // x1, y1) by `handle` (bit 1 left, 2 right, 4 top, 8 bottom), made the same shape as `start`. A
    // corner: whichever way it was pulled further wins, the opposite corner stays; an edge: the other
    // way grows or shrinks to match, about the middle.
    void UiKeepShape(const float (&start)[4], int handle, float (&box)[4]);
}

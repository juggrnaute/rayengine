// RayEngine - the editor's icons (2026-11-18: "Asset type icons ... in Explorer, to the left of
// the asset's name"): one for each kind of asset, drawn as lines (sharp at any UI scale) from
// EditorIcons.generated.h (tools/icons/make_icons.py: Lucide's icons, ISC licence, and two drawn for the
// engine), each in its kind's colour. In the Explorer, the asset Inspector's title, and beside a prefab
// instance in the Hierarchy.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "editor/IconKinds.h"

#include <imgui.h>

namespace ray
{
    // Its colour (Prefab's is the blue its names are in).
    ImU32 IconColour(Icon icon);
    // Draws it with its top-left corner at `at`, `size` pixels square (the font's height, usually).
    void DrawIcon(ImDrawList* draw, ImVec2 at, float size, Icon icon, ImU32 colour);
    // The width an icon and the gap after it take before a name (DrawIcon at the text's start, the name
    // pushed along by this).
    float IconSpace();
    // The same as spaces in the current font, to put before a label that ImGui draws itself.
    const char* IconPadding();
    // After a tree node whose label starts with IconPadding: its icon drawn there, in its colour.
    void DrawIconInTreeNode(Icon icon);
}

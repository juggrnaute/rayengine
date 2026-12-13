// RayEngine - the editor's look: dark, neutral greys (no blue or warm tint, so the UI doesn't skew
// how colours in the viewport are judged), one accent colour for selection and focus, and the
// Inter font.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <imgui.h>

namespace ray
{
    // Applies the colours and spacing to the current ImGui context, sized for `scale` (the
    // display's DPI scale: 1 at 100%, 1.5 at 150%).
    void ApplyEditorTheme(float scale);

    // The accent, for things the editor draws itself (selection outlines in the Scene panel).
    inline constexpr ImU32 kEditorAccent = IM_COL32(69, 141, 214, 255);
    inline constexpr ImU32 kEditorAccentDim = IM_COL32(69, 141, 214, 140);
    // Hierarchy text for prefab instances and their parts (Unity's prefab blue, lighter than the
    // accent so it reads on the dark rows); Groups and other non-prefab rows stay white.
    inline const ImVec4 kPrefabTextColour = ImVec4(0.49f, 0.71f, 1.f, 1.f);

    // Lists' alternating row shades, for readability: the Hierarchy's, and the Console's, the
    // Explorer's and the Stats panel's (2026-10-15).
    inline const ImVec4 kRowShade = ImVec4(0.165f, 0.165f, 0.165f, 1.f);
    inline const ImVec4 kRowShadeAlt = ImVec4(0.19f, 0.19f, 0.19f, 1.f);
    // Shades the line about to be drawn (one text line tall, the window's full width) for row
    // `row` (counted from 0), for lists that aren't tables. Call it just before the row's widgets.
    void RowShade(int row);
    // For tables: their rows shaded the same way (with ImGuiTableFlags_RowBg). Pop with
    // ImGui::PopStyleColor(2).
    void PushTableRowShades();
}

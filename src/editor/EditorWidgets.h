// RayEngine - the Inspector's building blocks, in Unity's style: a collapsible header per
// component, rows of "label | value", and X/Y/Z number fields. Overridden values are marked the
// way Unity marks them: a blue bar at the left edge and a bold label. Components an instance adds
// are marked "+ Added"; those it removes stay listed, greyed and closed, marked "Removed".
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <imgui.h>

#include <string>

namespace ray::widgets
{
    // How a component (or one of its fields) relates to the prefab.
    enum class Origin
    {
        Prefab,      // inherited as is
        Overridden,  // this instance changes it
        Added,       // this instance adds it (not in the prefab): "+ Added"
        Removed,     // this instance removes its prefab's (headers only): greyed, closed, "Removed"
    };

    // Fonts and scale for the widgets below; set once per frame.
    struct Style
    {
        ImFont* bold = nullptr;
        float scale = 1.f;
    };
    void SetStyle(const Style& style);

    // A collapsible component header, open by default. Returns whether it is open.
    // `startOpen`: open the first time it's drawn (each header then stays as it's left).
    bool ComponentHeader(const char* name, Origin origin = Origin::Prefab, bool startOpen = true);

    // A two-column table of properties under a header. Call EndProperties only if this returns true.
    bool BeginProperties(const char* id);
    void EndProperties();
    // Starts a row: the label in the left column (marked when overridden); the value goes next.
    void PropertyLabel(const char* label, Origin origin = Origin::Prefab);
    // A heading row across both columns that folds the rows after it (a shader's [Section]),
    // indented so it reads as part of the component above, not one of its own (2026-10-24).
    // `openAtFirst`: how it starts (ImGui remembers it after). `on`: a checkbox in the heading (a
    // `switch` on the [Section] line; null: none), `mixed` when several selected instances differ.
    struct SectionState
    {
        bool open = false;       // the rows after it are shown
        bool switched = false;   // its checkbox was clicked this frame (`*on` flipped)
    };
    SectionState PropertySection(const char* label, bool openAtFirst, bool* on = nullptr, bool mixed = false);

    // What happened to an edited field this frame, for undo steps (one per drag) and for locking
    // the cursor while dragging so the drag doesn't stop at the screen's edge.
    struct FieldState
    {
        bool changed = false;
        bool activated = false;     // started being edited (a drag or typing)
        bool deactivated = false;   // stopped being edited
        bool dragging = false;      // being dragged with the mouse right now
        int axis = -1;              // which of X, Y, Z changed (when `changed`)
    };
    // Three number fields labelled X, Y, Z (drag a field, or click it to type). `mixed` (optional,
    // three flags): the selected instances differ on that axis, so it shows "—" (as Unity does)
    // until it is set; dragging it starts from the value in `xyz`.
    FieldState Vector3(const char* id, float* xyz, float speed, const bool* mixed = nullptr);

    // What a field shows when the selected instances differ on it (Unity shows an em dash). A
    // plain hyphen: Donut's font atlas holds only basic Latin characters, so a dash drew as "?".
    inline constexpr const char* kMixedValue = "-";

    // An asset reference, like Unity's object field: the asset's name in a box (drop an asset on
    // it), and a picker button at its right. The box is the last item, for tooltips and drops.
    enum class AssetFieldClick { None, Field, Picker };
    AssetFieldClick AssetField(const char* id, const char* text);

    // A colour, as shown on screen (sRGB, 0 to 1): its red, green and blue (0 to 255) and a swatch
    // that opens the picker, with red/green/blue, hue/saturation/value on Unity's scales (hue in
    // degrees, 0 to 360; saturation and value 0 to 100: editor/ColorMath.h) and hexadecimal. The
    // swatch is the last item. Returns whether it changed.
    bool ColorField(const char* id, float* rgb);

    // Dims everything behind the current modal dialog. Call right after BeginPopupModal. (ImGui's
    // own dimming draws on top of the dialog with Donut's renderer: see EditorTheme.cpp.)
    void ModalBackdrop();

    // Up and Down through a search picker's list, Enter to pick (2026-11-21): the search box keeps
    // the keyboard while typing, so the keys are read here. One per picker per frame; for each item listed,
    // in order: Next() for its flags (the highlighted one drawn as hovered), then Enter() after drawing it
    // (true: Enter pressed on it; it's also scrolled into view when the keys moved to it).
    class PickerKeys
    {
    public:
        explicit PickerKeys(int& cursor);   // -1: nothing highlighted yet (the first Down goes to the top)
        ~PickerKeys();                       // the cursor kept on the list
        PickerKeys(const PickerKeys&) = delete;
        PickerKeys& operator=(const PickerKeys&) = delete;
        [[nodiscard]] int Next();            // ImGuiSelectableFlags for the item
        [[nodiscard]] bool Enter() const;
    private:
        int& m_cursor;
        int m_index = -1;
        bool m_moved = false, m_enter = false;
    };

    // One asset in a picker's list: its name (an object of a split file: the object's), then its folder
    // dimmed, the full path on hover (2026-11-21: "just the material name. hard to read it
    // otherwise"). True when clicked.
    bool PickerRow(const std::string& path, bool selected, int flags);

    // A button in the accent colour: the step forward (Next, Make, Open Import Assistant, Save).
    bool AccentButton(const char* label, const ImVec2& size = ImVec2(0.f, 0.f), bool enabled = true);

    // A selected row stays blue under the mouse, as the Hierarchy's and the Explorer's do: while it
    // lives, hovering or pressing a selected row draws it in the selection's colour. Put it around the
    // row's TreeNodeEx or Selectable only.
    class SelectedStaysBlue
    {
    public:
        explicit SelectedStaysBlue(bool selected);
        ~SelectedStaysBlue();
        SelectedStaysBlue(const SelectedStaysBlue&) = delete;
        SelectedStaysBlue& operator=(const SelectedStaysBlue&) = delete;
    private:
        bool m_pushed;
    };
}

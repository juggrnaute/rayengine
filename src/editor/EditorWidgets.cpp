// RayEngine - Inspector widgets.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/EditorWidgets.h"

#include "editor/ColorMath.h"
#include "editor/EditorTheme.h"

#include <imgui_internal.h>   // AssetField: the box stays the "last item" after the picker

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace ray::widgets
{
    static Style g_style;

    void SetStyle(const Style& style)
    {
        g_style = style;
    }

    static void PushBold()
    {
        if (g_style.bold)
            ImGui::PushFont(g_style.bold, 0.f);
    }

    static void PopBold()
    {
        if (g_style.bold)
            ImGui::PopFont();
    }

    // Unity's marker for "this differs from the prefab": a thin bar at the left edge.
    static void OverrideBar(const ImVec2& min, const ImVec2& max)
    {
        ImGui::GetWindowDrawList()->AddRectFilled(min, ImVec2(min.x + 3.f * g_style.scale, max.y), kEditorAccent);
    }

    bool ComponentHeader(const char* name, Origin origin, bool startOpen)
    {
        // Headers are a step lighter than the panel, so each component reads as one block.
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.215f, 0.215f, 0.215f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.255f, 0.255f, 0.255f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.285f, 0.285f, 0.285f, 1.f));
        ImGui::Spacing();
        const bool removed = origin == Origin::Removed;
        if (removed)
        {
            // Greyed and closed: there's nothing of it on this instance to edit.
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::SetNextItemOpen(false);
        }
        PushBold();
        const bool open = ImGui::CollapsingHeader(name, (startOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0) | ImGuiTreeNodeFlags_Framed);
        PopBold();
        if (removed)
            ImGui::PopStyleColor();
        ImGui::PopStyleColor(3);

        if (origin != Origin::Prefab)
        {
            const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
            OverrideBar(min, max);
            const char* tag = origin == Origin::Added ? "+ Added" : removed ? "Removed" : "Overridden";
            const ImVec2 size = ImGui::CalcTextSize(tag);
            ImGui::GetWindowDrawList()->AddText(ImVec2(max.x - size.x - 8.f * g_style.scale, min.y + (max.y - min.y - size.y) * 0.5f),
                kEditorAccent, tag);
        }
        return open && !removed;
    }

    bool BeginProperties(const char* id)
    {
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX))
            return false;
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.36f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.64f);
        return true;
    }

    void EndProperties()
    {
        ImGui::EndTable();
    }

    SectionState PropertySection(const char* label, bool openAtFirst, bool* on, bool mixed)
    {
        SectionState state;
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID(label);
        const float indent = 14.f * g_style.scale;
        ImGui::Indent(indent);
        // (No frame: a component's header has the coloured bar, its sections only an arrow and a bold
        // label; 2026-10-24, "get rid of the blue bars on each Layer".)
        const ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_NoTreePushOnOpen
            | ImGuiTreeNodeFlags_AllowOverlap | (openAtFirst ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        ImGui::AlignTextToFramePadding();   // (as tall as a field's row, so the checkbox fits)
        // (The arrow sits at the indented cursor; the item's rectangle spans the whole row from the
        // table's left edge, so measured from that the checkbox covered the arrow: 2026-10-26.)
        const float start = ImGui::GetCursorScreenPos().x;
        state.open = ImGui::TreeNodeEx("##section", flags);
        const ImVec2 min = ImGui::GetItemRectMin();
        float x = start + ImGui::GetTreeNodeToLabelSpacing();
        if (on)
        {
            // (After the arrow, before the label, as a component's Enabled reads in a header.)
            ImGui::SameLine(0.f, 0.f);
            ImGui::SetCursorScreenPos(ImVec2(x, min.y));
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
            state.switched = ImGui::Checkbox("##switch", on);
            ImGui::PopItemFlag();
            x = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemInnerSpacing.x;
        }
        // The label across both columns: drawn as the heading's frame is, behind the cells, since
        // the left column alone cut it short ("Layer 1: Cu", 2026-10-24).
        ImGui::TablePushBackgroundChannel();
        PushBold();
        ImGui::GetWindowDrawList()->AddText(ImVec2(x, min.y + ImGui::GetStyle().FramePadding.y), ImGui::GetColorU32(ImGuiCol_Text), label);
        PopBold();
        ImGui::TablePopBackgroundChannel();
        ImGui::Unindent(indent);
        ImGui::PopID();
        return state;
    }

    void PropertyLabel(const char* label, Origin origin)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        if (origin != Origin::Prefab)
        {
            const ImVec2 cursor = ImGui::GetCursorScreenPos();
            OverrideBar(ImVec2(cursor.x - 6.f * g_style.scale, cursor.y), ImVec2(cursor.x, cursor.y + ImGui::GetFrameHeight()));
            PushBold();
        }
        ImGui::TextUnformatted(label);
        if (origin != Origin::Prefab)
            PopBold();
        ImGui::TableNextColumn();
    }

    FieldState Vector3(const char* id, float* xyz, float speed, const bool* mixed)
    {
        FieldState state;
        ImGui::PushID(id);
        static const char* kAxes[3] = { "X", "Y", "Z" };
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float labelWidth = ImGui::CalcTextSize("X").x + spacing;
        const float fieldWidth = std::max((ImGui::GetContentRegionAvail().x - 3.f * labelWidth - 2.f * spacing) / 3.f, 20.f);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (axis > 0)
                ImGui::SameLine(0.f, spacing);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", kAxes[axis]);
            ImGui::SameLine(0.f, spacing);
            ImGui::SetNextItemWidth(fieldWidth);
            ImGui::PushID(axis);
            const bool differs = mixed && mixed[axis];
            if (ImGui::DragFloat("##value", &xyz[axis], speed, 0.f, 0.f, differs ? kMixedValue : "%.3f"))
            {
                state.changed = true;
                state.axis = axis;
            }
            state.activated |= ImGui::IsItemActivated();
            state.deactivated |= ImGui::IsItemDeactivated();
            state.dragging |= ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !ImGui::GetIO().WantTextInput;
            ImGui::PopID();
        }
        ImGui::PopID();
        return state;
    }

    AssetFieldClick AssetField(const char* id, const char* text)
    {
        AssetFieldClick click = AssetFieldClick::None;
        ImGui::PushID(id);
        const float pickerWidth = ImGui::GetFrameHeight();
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float width = std::max(ImGui::GetContentRegionAvail().x - pickerWidth - spacing, 20.f);

        // The box, looking like a text field, showing the asset's name.
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.f, 0.5f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive));
        if (ImGui::Button(text, ImVec2(width, 0.f)))
            click = AssetFieldClick::Field;
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        const ImGuiLastItemData box = GImGui->LastItemData;

        // The picker button at its right, with a dot as in Unity's object field.
        ImGui::SameLine(0.f, spacing);
        if (ImGui::Button("##picker", ImVec2(pickerWidth, 0.f)))
            click = AssetFieldClick::Picker;
        ImGui::SetItemTooltip("Choose an asset");
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddCircle(ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), (max.y - min.y) * 0.22f,
            ImGui::GetColorU32(ImGuiCol_Text), 0, 1.5f * g_style.scale);

        // Callers' tooltips and drop targets attach to the box.
        GImGui->LastItemData = box;
        ImGui::PopID();
        return click;
    }

    void ModalBackdrop()
    {
        // Draw the dim as its own command at the end of the dialog's draw list, then move both the
        // command and its six indices to the very front, so it is drawn first whether the renderer
        // honours each command's index offset (ImGui's backends) or walks the indices in order
        // (Donut's).
        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 min = viewport->Pos, max(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y);
        list->PushClipRect(min, max, false);
        list->AddDrawCmd();    // a command of its own (the clip may equal the window's, which would merge)
        const int firstIndex = list->IdxBuffer.Size;
        list->AddRectFilled(min, max, IM_COL32(0, 0, 0, 128));
        const int count = list->IdxBuffer.Size - firstIndex;
        list->AddDrawCmd();    // and what follows in another
        list->PopClipRect();
        // Find the dim's command: the one holding exactly the rectangle's indices.
        int dimCommand = -1;
        for (int i = list->CmdBuffer.Size - 1; i >= 0; --i)
            if (list->CmdBuffer[i].IdxOffset == unsigned(firstIndex))
            {
                dimCommand = i;
                break;
            }
        if (count <= 0 || dimCommand < 0 || list->CmdBuffer[dimCommand].ElemCount != unsigned(count))
            return;   // not laid out as expected (nothing drawn): leave it where it is
        ImDrawCmd dim = list->CmdBuffer[dimCommand];
        list->CmdBuffer.erase(list->CmdBuffer.Data + dimCommand);
        list->CmdBuffer.push_front(dim);
        std::rotate(list->IdxBuffer.Data, list->IdxBuffer.Data + firstIndex, list->IdxBuffer.Data + firstIndex + count);
        unsigned offset = 0;
        for (ImDrawCmd& command : list->CmdBuffer)
        {
            command.IdxOffset = offset;
            offset += command.ElemCount;
        }
    }
    bool ColorField(const char* id, float* rgb)
    {
        ImGui::PushID(id);
        bool changed = false;
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float swatch = ImGui::GetFrameHeight();
        ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - swatch - spacing, swatch));
        changed |= ImGui::ColorEdit3("##rgb", rgb, ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoPicker
            | ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayRGB);
        ImGui::SameLine(0.f, spacing);
        if (ImGui::ColorButton("##swatch", ImVec4(rgb[0], rgb[1], rgb[2], 1.f), ImGuiColorEditFlags_NoTooltip, ImVec2(swatch, swatch)))
            ImGui::OpenPopup("picker");

        if (ImGui::BeginPopup("picker"))
        {
            const float width = 220.f * std::max(g_style.scale, 1.f);
            ImGui::SetNextItemWidth(width);
            changed |= ImGui::ColorPicker3("##wheel", rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoSidePreview
                | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_PickerHueBar);

            // Three number fields side by side, each with its own range and prefix.
            const float third = (width - 2.f * spacing) / 3.f;
            auto three = [&](const char* row, int* values, const int* maxima, const char* const* formats) {
                bool edited = false;
                ImGui::PushID(row);
                for (int i = 0; i < 3; ++i)
                {
                    if (i > 0)
                        ImGui::SameLine(0.f, spacing);
                    ImGui::PushID(i);
                    ImGui::SetNextItemWidth(third);
                    edited |= ImGui::DragInt("##n", &values[i], 0.5f, 0, maxima[i], formats[i], ImGuiSliderFlags_AlwaysClamp);
                    ImGui::PopID();
                }
                ImGui::PopID();
                return edited;
            };

            // Red, green and blue, 0 to 255.
            int bytes[3];
            for (int i = 0; i < 3; ++i)
                bytes[i] = int(std::lround(std::clamp(rgb[i], 0.f, 1.f) * 255.f));
            const int byteMax[3] = { 255, 255, 255 };
            const char* const rgbFormat[3] = { "R:%d", "G:%d", "B:%d" };
            if (three("rgb", bytes, byteMax, rgbFormat))
            {
                for (int i = 0; i < 3; ++i)
                    rgb[i] = float(bytes[i]) / 255.f;
                changed = true;
            }

            // Hue, saturation and value, Unity's scales. The hue being edited is kept while the
            // colour is grey or black (which have none), as long as nothing else changed it.
            static ImGuiID s_hsvOwner = 0;
            static ColorHsv s_hsv;
            static float s_hsvFor[3] = { -1.f, -1.f, -1.f };
            const ImGuiID owner = ImGui::GetID("hsv");
            if (s_hsvOwner != owner || std::memcmp(s_hsvFor, rgb, sizeof(s_hsvFor)) != 0)
            {
                s_hsv = RgbToHsv(donut::math::float3(rgb[0], rgb[1], rgb[2]), s_hsvOwner == owner ? s_hsv : ColorHsv());
                s_hsvOwner = owner;
            }
            int hsv[3] = { int(std::lround(s_hsv.hue)) % 360, int(std::lround(s_hsv.saturation)), int(std::lround(s_hsv.value)) };
            const int hsvMax[3] = { 359, 100, 100 };
            const char* const hsvFormat[3] = { "H:%d", "S:%d", "V:%d" };
            if (three("hsv", hsv, hsvMax, hsvFormat))
            {
                s_hsv = ColorHsv{ float(hsv[0]), float(hsv[1]), float(hsv[2]) };
                const donut::math::float3 next = HsvToRgb(s_hsv);
                rgb[0] = next.x;
                rgb[1] = next.y;
                rgb[2] = next.z;
                changed = true;
            }
            std::memcpy(s_hsvFor, rgb, sizeof(s_hsvFor));

            // Hexadecimal, as Unity's field.
            char hex[16];
            std::snprintf(hex, sizeof(hex), "%s", RgbToHex(donut::math::float3(rgb[0], rgb[1], rgb[2])).c_str());
            ImGui::SetNextItemWidth(width);
            if (ImGui::InputText("##hex", hex, sizeof(hex), ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
                if (const auto parsed = HexToRgb(hex))
                {
                    rgb[0] = parsed->x;
                    rgb[1] = parsed->y;
                    rgb[2] = parsed->z;
                    changed = true;
                    std::memcpy(s_hsvFor, rgb, sizeof(s_hsvFor));
                    s_hsv = RgbToHsv(*parsed, s_hsv);
                }
            ImGui::SetItemTooltip("Hexadecimal, as on screen (sRGB): RRGGBB");
            ImGui::EndPopup();
        }
        ImGui::PopID();
        return changed;
    }

    SelectedStaysBlue::SelectedStaysBlue(bool selected) : m_pushed(selected)
    {
        if (!selected)
            return;
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::GetStyleColorVec4(ImGuiCol_Header));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImGui::GetStyleColorVec4(ImGuiCol_Header));
    }

    SelectedStaysBlue::~SelectedStaysBlue()
    {
        if (m_pushed)
            ImGui::PopStyleColor(2);
    }

    bool AccentButton(const char* label, const ImVec2& size, bool enabled)
    {
        ImGui::BeginDisabled(!enabled);
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kEditorAccent));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.36f, 0.62f, 0.90f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 1.f));
        const bool pressed = ImGui::Button(label, size);
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
        return pressed;
    }

    PickerKeys::PickerKeys(int& cursor) : m_cursor(cursor)
    {
        // (Read whoever owns the keys: the search box does while typing.)
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_Repeat, ImGuiKeyOwner_Any))
        {
            ++m_cursor;
            m_moved = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, ImGuiInputFlags_Repeat, ImGuiKeyOwner_Any) && m_cursor > 0)
        {
            --m_cursor;
            m_moved = true;
        }
        m_enter = m_cursor >= 0 && (ImGui::IsKeyPressed(ImGuiKey_Enter, ImGuiInputFlags_None, ImGuiKeyOwner_Any)
                                       || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, ImGuiInputFlags_None, ImGuiKeyOwner_Any));
    }

    PickerKeys::~PickerKeys()
    {
        if (m_cursor > m_index)
            m_cursor = m_index;   // (past the end: the last; an empty list: nothing)
    }

    int PickerKeys::Next()
    {
        ++m_index;
        return m_index == m_cursor ? ImGuiSelectableFlags_Highlight : ImGuiSelectableFlags_None;
    }

    bool PickerKeys::Enter() const
    {
        if (m_index != m_cursor)
            return false;
        if (m_moved)
            ImGui::SetScrollHereY(0.5f);
        return m_enter;
    }

    bool PickerRow(const std::string& path, bool selected, int flags)
    {
        // "Folder/Name.ext" -> "Name" and "Folder"; "Folder/Props.fbx>Barrel" -> "Barrel" and "Folder/Props.fbx".
        std::string name, folder;
        if (const size_t object = path.rfind('>'); object != std::string::npos)
        {
            name = path.substr(object + 1);
            const std::string file = path.substr(0, object);
            const size_t slash = file.rfind('/');
            folder = slash == std::string::npos ? file : file.substr(slash + 1);
        }
        else
        {
            const size_t slash = path.rfind('/');
            name = slash == std::string::npos ? path : path.substr(slash + 1);
            if (const size_t dot = name.rfind('.'); dot != std::string::npos && dot > 0)
                name.resize(dot);
            folder = slash == std::string::npos ? std::string() : path.substr(0, slash);
            if (const size_t parent = folder.rfind('/'); parent != std::string::npos)
                folder = folder.substr(parent + 1);
        }
        const bool clicked = ImGui::Selectable((name + "##" + path).c_str(), selected, flags);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("%s", path.c_str());
        if (!folder.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", folder.c_str());
        }
        return clicked;
    }
}

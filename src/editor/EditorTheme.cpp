// RayEngine - the editor's look.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/EditorTheme.h"

namespace ray
{
    static ImVec4 Grey(float value, float alpha = 1.f)
    {
        return ImVec4(value, value, value, alpha);
    }

    void ApplyEditorTheme(float scale)
    {
        ImGuiStyle& style = ImGui::GetStyle();
        style = ImGuiStyle();

        // Spacing close to Unity's: compact rows, a little air inside fields.
        style.WindowPadding = ImVec2(8.f, 8.f);
        style.FramePadding = ImVec2(6.f, 3.f);
        style.ItemSpacing = ImVec2(8.f, 4.f);
        style.ItemInnerSpacing = ImVec2(5.f, 4.f);
        style.IndentSpacing = 14.f;
        style.ScrollbarSize = 12.f;
        style.GrabMinSize = 10.f;
        style.WindowBorderSize = 1.f;
        style.FrameBorderSize = 0.f;
        style.TabBorderSize = 0.f;
        style.WindowRounding = 0.f;
        style.ChildRounding = 0.f;
        style.FrameRounding = 3.f;
        style.PopupRounding = 3.f;
        style.ScrollbarRounding = 6.f;
        style.GrabRounding = 3.f;
        style.TabRounding = 3.f;
        style.WindowMenuButtonPosition = ImGuiDir_None;   // panels don't need the collapse arrow
        style.SeparatorTextBorderSize = 1.f;

        const ImVec4 accent(0.27f, 0.55f, 0.84f, 1.f);
        const ImVec4 accentDim(0.27f, 0.55f, 0.84f, 0.55f);
        const ImVec4 accentFaint(0.27f, 0.55f, 0.84f, 0.30f);

        ImVec4* c = style.Colors;
        c[ImGuiCol_Text] = Grey(0.86f);
        c[ImGuiCol_TextDisabled] = Grey(0.50f);
        c[ImGuiCol_WindowBg] = Grey(0.165f);
        c[ImGuiCol_ChildBg] = Grey(0.165f, 0.f);
        c[ImGuiCol_PopupBg] = Grey(0.13f, 0.98f);
        c[ImGuiCol_Border] = Grey(0.09f);
        c[ImGuiCol_BorderShadow] = Grey(0.f, 0.f);
        c[ImGuiCol_FrameBg] = Grey(0.115f);
        c[ImGuiCol_FrameBgHovered] = Grey(0.20f);
        c[ImGuiCol_FrameBgActive] = Grey(0.24f);
        c[ImGuiCol_TitleBg] = Grey(0.12f);
        c[ImGuiCol_TitleBgActive] = Grey(0.14f);
        c[ImGuiCol_TitleBgCollapsed] = Grey(0.12f);
        c[ImGuiCol_MenuBarBg] = Grey(0.14f);
        c[ImGuiCol_ScrollbarBg] = Grey(0.14f, 0.f);
        c[ImGuiCol_ScrollbarGrab] = Grey(0.30f);
        c[ImGuiCol_ScrollbarGrabHovered] = Grey(0.38f);
        c[ImGuiCol_ScrollbarGrabActive] = Grey(0.45f);
        c[ImGuiCol_CheckMark] = accent;
        c[ImGuiCol_SliderGrab] = Grey(0.45f);
        c[ImGuiCol_SliderGrabActive] = accent;
        c[ImGuiCol_Button] = Grey(0.25f);
        c[ImGuiCol_ButtonHovered] = Grey(0.31f);
        c[ImGuiCol_ButtonActive] = Grey(0.37f);
        c[ImGuiCol_Header] = accentDim;             // selected rows
        c[ImGuiCol_HeaderHovered] = Grey(0.25f);
        c[ImGuiCol_HeaderActive] = accent;
        c[ImGuiCol_Separator] = Grey(0.09f);
        c[ImGuiCol_SeparatorHovered] = accentDim;
        c[ImGuiCol_SeparatorActive] = accent;
        c[ImGuiCol_ResizeGrip] = Grey(0.f, 0.f);
        c[ImGuiCol_ResizeGripHovered] = accentDim;
        c[ImGuiCol_ResizeGripActive] = accent;
        c[ImGuiCol_InputTextCursor] = Grey(0.9f);
        c[ImGuiCol_Tab] = Grey(0.135f);
        c[ImGuiCol_TabHovered] = Grey(0.24f);
        c[ImGuiCol_TabSelected] = Grey(0.165f);
        c[ImGuiCol_TabSelectedOverline] = accent;
        c[ImGuiCol_TabDimmed] = Grey(0.12f);
        c[ImGuiCol_TabDimmedSelected] = Grey(0.155f);
        c[ImGuiCol_TabDimmedSelectedOverline] = Grey(0.f, 0.f);
        c[ImGuiCol_DockingPreview] = accentDim;
        c[ImGuiCol_DockingEmptyBg] = Grey(0.10f);
        c[ImGuiCol_PlotLines] = Grey(0.6f);
        c[ImGuiCol_PlotLinesHovered] = accent;
        c[ImGuiCol_PlotHistogram] = Grey(0.6f);
        c[ImGuiCol_PlotHistogramHovered] = accent;
        c[ImGuiCol_TableHeaderBg] = Grey(0.19f);
        c[ImGuiCol_TableBorderStrong] = Grey(0.09f);
        c[ImGuiCol_TableBorderLight] = Grey(0.12f);
        c[ImGuiCol_TableRowBg] = Grey(0.f, 0.f);
        c[ImGuiCol_TableRowBgAlt] = Grey(1.f, 0.025f);
        c[ImGuiCol_TextLink] = accent;
        c[ImGuiCol_TextSelectedBg] = accentFaint;
        c[ImGuiCol_DragDropTarget] = accent;
        c[ImGuiCol_NavCursor] = accent;
        c[ImGuiCol_NavWindowingHighlight] = Grey(1.f, 0.7f);
        // ImGui's own dimming behind a modal dialog (or the Ctrl+Tab list) is drawn by moving a
        // draw command to the front of the dialog's list; Donut's ImGui renderer draws commands
        // by running through the index buffer in order, so the dim landed on top of the dialog.
        // Off here; dialogs dim behind themselves with widgets::ModalBackdrop instead.
        c[ImGuiCol_NavWindowingDimBg] = Grey(0.f, 0.f);
        c[ImGuiCol_ModalWindowDimBg] = Grey(0.f, 0.f);

        style.ScaleAllSizes(scale);
    }

    void RowShade(int row)
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float x0 = ImGui::GetWindowPos().x;
        const float height = ImGui::GetTextLineHeightWithSpacing();   // (rows touch: no gap between shades)
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x0, at.y), ImVec2(x0 + ImGui::GetWindowWidth(), at.y + height),
            ImGui::GetColorU32((row & 1) ? kRowShadeAlt : kRowShade));
    }

    void PushTableRowShades()
    {
        ImGui::PushStyleColor(ImGuiCol_TableRowBg, kRowShade);
        ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, kRowShadeAlt);
    }
}

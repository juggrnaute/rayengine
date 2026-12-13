// RayEngine - the editor's icons.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/EditorIcons.h"

#include "editor/EditorIcons.generated.h"
#include "editor/EditorTheme.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace ray
{
    ImU32 IconColour(Icon icon)
    {
        switch (icon)
        {
        case Icon::Scene: return IM_COL32(238, 112, 96, 255);   // (coral: 2026-11-18, "maybe give Scene a color")
        case Icon::Prefab: return ImGui::ColorConvertFloat4ToU32(kPrefabTextColour);   // (as its names)
        case Icon::Material: return IM_COL32(240, 122, 176, 255);
        case Icon::Texture: return IM_COL32(108, 196, 108, 255);
        case Icon::Mesh:
        case Icon::AnimatedMesh: return IM_COL32(240, 160, 80, 255);
        case Icon::Sound: return IM_COL32(180, 140, 240, 255);
        case Icon::Script: return IM_COL32(92, 200, 216, 255);
        case Icon::Shader: return IM_COL32(232, 200, 74, 255);
        case Icon::Folder:
        case Icon::FolderFull: return IM_COL32(236, 236, 236, 255);   // (white: 2026-11-18)
        case Icon::Theme: return IM_COL32(240, 122, 176, 255);
        case Icon::Text:
        case Icon::Font:
        case Icon::None: break;
        }
        return IM_COL32(154, 154, 154, 255);
    }

    void DrawIcon(ImDrawList* draw, ImVec2 at, float size, Icon icon, ImU32 colour)
    {
        if (!draw || icon == Icon::None || size <= 0.f)
            return;
        const icons::Shape& shape = icons::kShapes[int(icon)];
        const float scale = size / 24.f;
        // (Lines 2 of the 24 wide, at least a pixel; ImGui's ends are square, so each end gets a round dot.)
        std::vector<ImVec2> points;
        for (int s = shape.firstStroke; s < shape.firstStroke + shape.strokes; ++s)
        {
            const icons::Stroke& stroke = icons::kStrokes[s];
            const float width = std::max((stroke.thin ? 1.5f : 2.f) * scale, 1.f);
            points.clear();
            for (int p = stroke.first; p < stroke.first + stroke.count; ++p)
                points.emplace_back(at.x + icons::kPoints[p * 2] * scale, at.y + icons::kPoints[p * 2 + 1] * scale);
            if (stroke.filled && stroke.closed)
                draw->AddConcavePolyFilled(points.data(), int(points.size()), (colour & ~IM_COL32_A_MASK) | (((colour >> IM_COL32_A_SHIFT) & 0xFF) * 2 / 5) << IM_COL32_A_SHIFT);
            draw->AddPolyline(points.data(), int(points.size()), colour, stroke.closed ? ImDrawFlags_Closed : ImDrawFlags_None, width);
            if (!stroke.closed && width > 1.5f)
            {
                draw->AddCircleFilled(points.front(), width * 0.5f, colour, 8);
                draw->AddCircleFilled(points.back(), width * 0.5f, colour, 8);
            }
        }
        for (int d = shape.firstDot; d < shape.firstDot + shape.dots; ++d)
        {
            const icons::Dot& dot = icons::kDots[d];
            draw->AddCircleFilled(ImVec2(at.x + dot.x * scale, at.y + dot.y * scale), std::max(dot.r * scale, 0.75f), colour, 10);
        }
        for (int c = shape.firstCircle; c < shape.firstCircle + shape.circles; ++c)
        {
            const icons::Dot& circle = icons::kCircles[c];
            draw->AddCircle(ImVec2(at.x + circle.x * scale, at.y + circle.y * scale), circle.r * scale, colour, 0,
                std::max(2.f * scale, 1.f));
        }
    }

    float IconSpace()
    {
        return ImGui::GetFontSize() + ImGui::GetStyle().ItemInnerSpacing.x + 2.f;
    }

    const char* IconPadding()
    {
        // As many spaces as cover IconSpace in the current font (kept for the last font size asked).
        static float s_for = -1.f;
        static std::string s_padding;
        const float font = ImGui::GetFontSize();
        if (font != s_for)
        {
            s_for = font;
            const float space = std::max(ImGui::CalcTextSize(" ").x, 1.f);
            s_padding.assign(size_t(std::ceil(IconSpace() / space)), ' ');
        }
        return s_padding.c_str();
    }

    void DrawIconInTreeNode(Icon icon)
    {
        if (icon == Icon::None)
            return;
        // (A tree node's label starts after its arrow's room: the font's height and twice the padding.)
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const float size = ImGui::GetFontSize();
        DrawIcon(ImGui::GetWindowDrawList(), ImVec2(std::floor(min.x + ImGui::GetTreeNodeToLabelSpacing()), std::floor(min.y + (max.y - min.y - size) * 0.5f)),
            size, icon, IconColour(icon));
    }
}

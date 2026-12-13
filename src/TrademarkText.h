// RayEngine - text with a trademark sign, drawn with Dear ImGui (the editor's and the player's own
// screens). Their fonts hold only Latin letters (Donut's font atlas: the sign, U+2122, drew as "?":
// 2026-11-26, "The TM isnt showing properly either"), so the sign is drawn as a small raised
// "TM" in its place. (A game's own text, the game UI's, has the real character: it doesn't come here.)
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include <imgui.h>
#include <string>

namespace ray
{
    inline constexpr const char* kTrademarkSign = "\xE2\x84\xA2";   // U+2122 in UTF-8
    inline constexpr float kTrademarkSize = 0.55f;                  // of the text's size

    // How big `text` is drawn by TextWithTrademark, on one line.
    inline ImVec2 CalcTrademarkTextSize(const std::string& text)
    {
        ImVec2 size(0.f, ImGui::GetFontSize());
        const float fontSize = ImGui::GetFontSize();
        size_t at = 0;
        for (;;)
        {
            const size_t sign = text.find(kTrademarkSign, at);
            const std::string part = text.substr(at, sign == std::string::npos ? std::string::npos : sign - at);
            size.x += ImGui::CalcTextSize(part.c_str()).x;
            if (sign == std::string::npos)
                break;
            ImGui::PushFont(nullptr, fontSize * kTrademarkSize);
            size.x += ImGui::CalcTextSize("TM").x + fontSize * 0.06f;
            ImGui::PopFont();
            at = sign + 3;
        }
        return size;
    }

    // Draws `text` on one line from the cursor, in `colour`, each trademark sign as a small raised "TM".
    inline void TextWithTrademark(const std::string& text, const ImVec4& colour)
    {
        const float fontSize = ImGui::GetFontSize();
        const float top = ImGui::GetCursorPosY();
        size_t at = 0;
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        for (;;)
        {
            const size_t sign = text.find(kTrademarkSign, at);
            const std::string part = text.substr(at, sign == std::string::npos ? std::string::npos : sign - at);
            ImGui::SetCursorPosY(top);
            ImGui::TextUnformatted(part.c_str());
            if (sign == std::string::npos)
                break;
            ImGui::SameLine(0.f, fontSize * 0.06f);
            ImGui::SetCursorPosY(top);   // (raised: its top at the letters' top)
            ImGui::PushFont(nullptr, fontSize * kTrademarkSize);
            ImGui::TextUnformatted("TM");
            ImGui::PopFont();
            at = sign + 3;
            if (at >= text.size())
                break;
            ImGui::SameLine(0.f, 0.f);
        }
        ImGui::PopStyleColor();
        // The line's height is the text's, whatever was drawn last (the small "TM" is shorter): an empty
        // item of the text's height ends the line. (An item, not the cursor moved: moving the cursor
        // past the last thing in a window with nothing after it is an error in Dear ImGui, which the
        // game's splash logged every frame: 2026-11-26.)
        ImGui::SameLine(0.f, 0.f);
        ImGui::SetCursorPosY(top);
        ImGui::Dummy(ImVec2(0.f, fontSize));
    }
}

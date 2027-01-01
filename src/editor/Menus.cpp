// RayEngine - the editor's menus (Menus.h).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Menus.h"

#include <imgui_internal.h>   // GetTopMostPopupModal

#include <chrono>
#include <cstdarg>
#include <cstdio>

namespace ray::menu
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        TopBar* g_bar = nullptr;
        double g_refresh = 0.1;
        Clock::time_point g_written;
        bool g_ever = false;

        bool g_writing = false;                // between BeginBar and EndBar, for a TopBar
        bool g_blocked = false;                // a dialog waits for its answer: nothing in the menus can be chosen, as in the window
        std::vector<Node> g_menus;
        std::vector<std::vector<Node>*> g_open;   // the menus being written, the innermost last
        std::string g_path;                    // the labels to the innermost, a line each
        std::string g_chosen;

        Node& Add(Node::Kind kind, const char* label, bool enabled)
        {
            Node& node = g_open.back()->emplace_back();
            node.kind = kind;
            node.label = label ? label : "";
            node.enabled = enabled && !g_blocked;
            return node;
        }

        void SetTip(const char* format, va_list arguments)
        {
            if (g_open.back()->empty() || !g_open.back()->back().tip.empty())
                return;
            char text[2048];
            std::vsnprintf(text, sizeof(text), format, arguments);
            g_open.back()->back().tip = text;
        }
    }

    void SetTopBar(TopBar* bar, double refreshSeconds)
    {
        g_bar = bar;
        g_refresh = refreshSeconds;
        g_ever = false;
        g_writing = false;
        g_menus.clear();
    }

    bool InTopBar() { return g_bar != nullptr; }

    bool BeginBar()
    {
        if (!g_bar)
            return ImGui::BeginMainMenuBar();
        g_chosen = g_bar->TakeChosen();
        const Clock::time_point now = Clock::now();
        if (g_ever && g_chosen.empty() && std::chrono::duration<double>(now - g_written).count() < g_refresh)
            return false;
        g_ever = true;
        g_written = now;
        g_blocked = ImGui::GetCurrentContext() && ImGui::GetTopMostPopupModal() != nullptr;
        g_writing = true;
        g_menus.clear();
        g_open = { &g_menus };
        g_path.clear();
        return true;
    }

    void EndBar()
    {
        if (!g_writing)
        {
            ImGui::EndMainMenuBar();
            return;
        }
        g_writing = false;
        g_chosen.clear();   // (chosen from a menu that has changed since: nothing)
        g_bar->Show(g_menus);
    }

    bool Chosen(std::string_view path)
    {
        return g_writing && !g_blocked && g_chosen == path;
    }

    bool Begin(const char* label, bool enabled)
    {
        if (!g_writing)
            return ImGui::BeginMenu(label, enabled);
        Node& node = Add(Node::Kind::Menu, label, enabled);
        if (!enabled)
            return false;
        g_path += node.label + "\n";
        g_open.push_back(&node.children);   // (its own menu isn't added to until this one ends, so the address holds)
        return true;
    }

    void End()
    {
        if (!g_writing)
        {
            ImGui::EndMenu();
            return;
        }
        g_open.pop_back();
        const size_t before = g_path.size() < 2 ? std::string::npos : g_path.rfind('\n', g_path.size() - 2);
        g_path.resize(before == std::string::npos ? 0 : before + 1);
    }

    bool Item(const char* label, const char* keys, bool checked, bool enabled)
    {
        if (!g_writing)
            return ImGui::MenuItem(label, keys, checked, enabled);
        Node& node = Add(Node::Kind::Item, label, enabled);
        node.keys = keys ? keys : "";
        node.checked = checked;
        if (g_chosen.empty() || !node.enabled || g_chosen != g_path + node.label)
            return false;
        g_chosen.clear();   // (once, where two share a name)
        return true;
    }

    bool Item(const char* label, const char* keys, bool* checked, bool enabled)
    {
        if (!Item(label, keys, checked && *checked, enabled))
            return false;
        if (checked)
            *checked = !*checked;
        return true;
    }

    void Line()
    {
        if (g_writing)
            Add(Node::Kind::Line, "", true);
        else
            ImGui::Separator();
    }

    void Heading(const char* text)
    {
        if (g_writing)
            Add(Node::Kind::Heading, text, true);
        else
            ImGui::SeparatorText(text);
    }

    void Tip(const char* format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        if (g_writing)
            SetTip(format, arguments);
        else
            ImGui::SetItemTooltipV(format, arguments);
        va_end(arguments);
    }

    void TipNow(const char* format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        if (g_writing)
            SetTip(format, arguments);
        else if (ImGui::IsItemHovered())
            ImGui::SetTooltipV(format, arguments);
        va_end(arguments);
    }

    std::string Shown(std::string_view label)
    {
        return std::string(label.substr(0, label.find("##")));
    }

    Keys ReadKeys(std::string_view text)
    {
        Keys keys;
        while (!text.empty())
        {
            const size_t plus = text.find('+', 1);   // (from 1: a key that is + itself)
            const std::string_view part = text.substr(0, plus);
            if (plus == std::string_view::npos)
                keys.key = part;
            else if (part == "Cmd")
                keys.command = true;
            else if (part == "Ctrl")
                keys.control = true;
            else if (part == "Option" || part == "Alt")
                keys.option = true;
            else if (part == "Shift")
                keys.shift = true;
            text = plus == std::string_view::npos ? std::string_view() : text.substr(plus + 1);
        }
        return keys;
    }
}

// RayEngine - the editor's menus, drawn in its window or handed to the system's own menu bar (a Mac's, at the top of the
// screen; 2026-12-31). The menus are written once, as Dear ImGui's are: an item asked each time whether it was chosen.
// Between BeginBar and EndBar with a TopBar set, nothing is drawn: what was asked is written down and shown there, and the item
// chosen there says so the next time it is asked. Everywhere else (no TopBar, right-click menus) these are ImGui's own calls.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <imgui.h>

#include <string>
#include <string_view>
#include <vector>

namespace ray::menu
{
    struct Node
    {
        enum class Kind { Item, Menu, Line, Heading };
        Kind kind = Kind::Item;
        std::string label;   // as ImGui takes it (what follows ## isn't shown: Shown)
        std::string keys;    // "Cmd+Shift+Z"; "" for none
        std::string tip;
        bool checked = false;
        bool enabled = true;
        std::vector<Node> children;
        bool operator==(const Node&) const = default;
    };

    // The system's menu bar. An item is named by the labels on the way to it, a line each.
    class TopBar
    {
    public:
        virtual ~TopBar() = default;
        virtual void Show(const std::vector<Node>& menus) = 0;
        // What was chosen since the last call, "" for nothing.
        virtual std::string TakeChosen() = 0;
    };

    // `refreshSeconds`: how often the menus are written down again (sooner when something was chosen).
    void SetTopBar(TopBar* bar, double refreshSeconds = 0.1);
    [[nodiscard]] bool InTopBar();

    // False: nothing to do this frame (no EndBar then).
    bool BeginBar();
    void EndBar();
    // An item of the system's own there ("About RayEngine" in a Mac's application menu): chosen? Between BeginBar and EndBar.
    [[nodiscard]] bool Chosen(std::string_view path);
    inline constexpr const char* kAbout = "application/about";

    bool Begin(const char* label, bool enabled = true);
    void End();
    bool Item(const char* label, const char* keys = nullptr, bool checked = false, bool enabled = true);
    bool Item(const char* label, const char* keys, bool* checked, bool enabled = true);
    void Line();
    void Heading(const char* text);
    // About the item just before: shown after a moment (Tip), or at once (TipNow).
    void Tip(const char* format, ...) IM_FMTARGS(1);
    void TipNow(const char* format, ...) IM_FMTARGS(1);

    [[nodiscard]] std::string Shown(std::string_view label);
    // "Cmd+Shift+Z" taken apart: the key itself ("Z", "F9", "Delete") and what is held with it.
    struct Keys
    {
        std::string key;
        bool command = false, control = false, option = false, shift = false;
    };
    [[nodiscard]] Keys ReadKeys(std::string_view keys);
}

// RayEngine - tests: the editor's menus handed to a system's own menu bar (src/editor/Menus.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <utility>
#include "editor/Menus.h"

using namespace ray;

namespace
{
    struct FakeBar : menu::TopBar
    {
        std::vector<menu::Node> shown;
        std::string chosen;
        int shows = 0;
        void Show(const std::vector<menu::Node>& menus) override
        {
            shown = menus;
            ++shows;
        }
        std::string TakeChosen() override { return std::exchange(chosen, {}); }
    };

    struct InBar   // (the bar set for one test, taken away after it)
    {
        explicit InBar(menu::TopBar& bar, double refresh = 0.0) { menu::SetTopBar(&bar, refresh); }
        ~InBar() { menu::SetTopBar(nullptr); }
    };

    struct Editor
    {
        int saves = 0, recents = 0, abouts = 0;
        bool ask = true, canSave = true, hasRecent = true;
        bool Draw()
        {
            if (!menu::BeginBar())
                return false;
            if (menu::Begin("File"))
            {
                if (menu::Item("Save", "Cmd+S", false, canSave))
                    ++saves;
                menu::Tip("%d saved", saves);
                menu::Line();
                if (menu::Begin("Open Recent", hasRecent))
                {
                    if (menu::Item("Save"))   // (the same words in another menu: another item)
                        ++recents;
                    menu::End();
                }
                menu::Item("Ask", nullptr, &ask);
                menu::End();
            }
            if (menu::Begin("Help"))
            {
                menu::Heading("More");
                menu::Item("Same##1");
                menu::End();
            }
            if (menu::Chosen(menu::kAbout))
                ++abouts;
            menu::EndBar();
            return true;
        }
    };
}

TEST_CASE("Menus: written down for the system's bar, as they'd be drawn")
{
    FakeBar bar;
    InBar in(bar);
    Editor editor;
    REQUIRE(editor.Draw());
    REQUIRE(bar.shown.size() == 2);
    CHECK(bar.shown[0].label == "File");
    const std::vector<menu::Node>& file = bar.shown[0].children;
    REQUIRE(file.size() == 4);
    CHECK(file[0].keys == "Cmd+S");
    CHECK(file[0].tip == "0 saved");
    CHECK(file[1].kind == menu::Node::Kind::Line);
    CHECK(file[2].kind == menu::Node::Kind::Menu);
    CHECK(file[2].children.size() == 1);
    CHECK(file[3].checked);
    CHECK(bar.shown[1].children[0].kind == menu::Node::Kind::Heading);
    CHECK(menu::Shown(bar.shown[1].children[1].label) == "Same");
    CHECK(editor.saves + editor.recents + editor.abouts == 0);
}

TEST_CASE("Menus: an item chosen in the system's bar is chosen once, and only that one")
{
    FakeBar bar;
    InBar in(bar);
    Editor editor;
    bar.chosen = "File\nOpen Recent\nSave";
    editor.Draw();
    editor.Draw();
    CHECK(editor.recents == 1);
    CHECK(editor.saves == 0);
    bar.chosen = "File\nSave";   // (after the submenu: the way back out of it is right)
    editor.Draw();
    CHECK(editor.saves == 1);
    bar.chosen = "File\nAsk";
    editor.Draw();
    CHECK_FALSE(editor.ask);
    bar.chosen = menu::kAbout;
    editor.Draw();
    CHECK(editor.abouts == 1);
    // Chosen just as it was switched off, or gone: nothing, then or later.
    editor.canSave = false;
    bar.chosen = "File\nSave";
    editor.Draw();
    editor.canSave = true;
    editor.Draw();
    CHECK(editor.saves == 1);
    editor.hasRecent = false;
    bar.chosen = "File\nOpen Recent\nSave";
    editor.Draw();
    CHECK(editor.recents == 1);
    CHECK_FALSE(bar.shown[0].children[2].enabled);
    CHECK(bar.shown[0].children[2].children.empty());
}

TEST_CASE("Menus: written down a few times a second, and at once when something is chosen")
{
    FakeBar bar;
    InBar in(bar, 1000.0);
    Editor editor;
    CHECK(editor.Draw());
    CHECK_FALSE(editor.Draw());
    bar.chosen = "File\nSave";
    CHECK(editor.Draw());
    CHECK(editor.saves == 1);
    CHECK(bar.shows == 2);
}

TEST_CASE("Menus: the keys written beside an item, taken apart")
{
    const menu::Keys redo = menu::ReadKeys("Cmd+Shift+Z");
    CHECK((redo.command && redo.shift && !redo.option && !redo.control && redo.key == "Z"));
    const menu::Keys toggle = menu::ReadKeys("Option+Shift+A");
    CHECK((toggle.option && toggle.shift && !toggle.command && toggle.key == "A"));
    CHECK(menu::ReadKeys("F9").key == "F9");
    CHECK(menu::ReadKeys("Cmd++").key == "+");
    CHECK(menu::ReadKeys("").key.empty());
}

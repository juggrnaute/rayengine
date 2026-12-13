// RayEngine - game UI's layout (ui/UiLayout, docs/plans/ui.md): pins, sizes, stacks, wrapping.
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiLayout.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ray;

namespace
{
    UiElement Fixed(float w, float h)
    {
        UiElement e;
        e.x.length = w;
        e.y.length = h;
        return e;
    }

    struct Tree
    {
        std::vector<UiElement> elements{ UiElement{} };   // 0: the Screen
        uint32_t Add(UiElement e, uint32_t parent = 0)
        {
            elements.push_back(e);
            const uint32_t i = uint32_t(elements.size() - 1);
            elements[parent].children.push_back(i);
            return i;
        }
        std::vector<UiBox> Layout(float width = 1920.f)
        {
            std::vector<UiBox> boxes;
            LayoutUi(elements, 0, width, kUiScreenHeight, boxes);
            return boxes;
        }
    };

    void CheckBox(const UiBox& b, float x, float y, float w, float h)
    {
        CHECK(b.x == doctest::Approx(x));
        CHECK(b.y == doctest::Approx(y));
        CHECK(b.width == doctest::Approx(w));
        CHECK(b.height == doctest::Approx(h));
    }
}

TEST_CASE("UI layout: pinned to a corner, the centre, or stretched between edges")
{
    Tree t;
    UiElement corner = Fixed(200.f, 100.f);   // a minimap, bottom right, 20 points in
    corner.x.pin = UiPin::End;
    corner.x.offset = 20.f;
    corner.y.pin = UiPin::End;
    corner.y.offset = 20.f;
    const uint32_t a = t.Add(corner);
    UiElement middle = Fixed(400.f, 300.f);   // a dialog, centred, nudged 10 right
    middle.x.pin = UiPin::Centre;
    middle.x.offset = 10.f;
    middle.y.pin = UiPin::Centre;
    const uint32_t b = t.Add(middle);
    UiElement bar = Fixed(0.f, 60.f);         // a bar along the top, 30 in from each side
    bar.x.pin = UiPin::Stretch;
    bar.x.offset = 30.f;
    bar.x.endMargin = 30.f;
    const uint32_t c = t.Add(bar);
    const std::vector<UiBox> boxes = t.Layout();
    CheckBox(boxes[0], 0.f, 0.f, 1920.f, 1080.f);
    CheckBox(boxes[a], 1920.f - 220.f, 1080.f - 120.f, 200.f, 100.f);
    CheckBox(boxes[b], 770.f, 390.f, 400.f, 300.f);
    CheckBox(boxes[c], 30.f, 0.f, 1860.f, 60.f);
    // A wider screen (ultrawide): the corner keeps to its corner, the centre to the centre.
    const std::vector<UiBox> wide = t.Layout(2560.f);
    CHECK(wide[a].x == doctest::Approx(2560.f - 220.f));
    CHECK(wide[b].x == doctest::Approx(1090.f));
}

TEST_CASE("UI layout: a row with a gap and padding, its size fitting its children")
{
    Tree t;
    UiElement row;
    row.x.size = UiSize::Fit;
    row.y.size = UiSize::Fit;
    row.stack = UiStack::Row;
    row.gap = 10.f;
    row.paddingX = 20.f;
    row.paddingY = 5.f;
    const uint32_t r = t.Add(row);
    const uint32_t a = t.Add(Fixed(100.f, 40.f), r);
    const uint32_t b = t.Add(Fixed(50.f, 60.f), r);
    const std::vector<UiBox> boxes = t.Layout();
    CheckBox(boxes[r], 0.f, 0.f, 20.f + 100.f + 10.f + 50.f + 20.f, 5.f + 60.f + 5.f);
    CheckBox(boxes[a], 20.f, 5.f, 100.f, 40.f);
    CheckBox(boxes[b], 130.f, 5.f, 50.f, 60.f);
}

TEST_CASE("UI layout: Fill shares what's left by weight; across a stack, Fill and Stretch take its inside")
{
    Tree t;
    UiElement column = Fixed(300.f, 500.f);
    column.stack = UiStack::Column;
    column.gap = 10.f;
    const uint32_t col = t.Add(column);
    const uint32_t header = t.Add(Fixed(300.f, 80.f), col);
    UiElement body;
    body.x.size = UiSize::Fill;
    body.y.size = UiSize::Fill;
    body.fillWeight = 3.f;
    const uint32_t big = t.Add(body, col);
    body.fillWeight = 1.f;
    const uint32_t small = t.Add(body, col);
    const std::vector<UiBox> boxes = t.Layout();
    CheckBox(boxes[header], 0.f, 0.f, 300.f, 80.f);
    // 500 - 80 - 2 gaps = 400 left: 300 and 100.
    CheckBox(boxes[big], 0.f, 90.f, 300.f, 300.f);
    CheckBox(boxes[small], 0.f, 400.f, 300.f, 100.f);
}

TEST_CASE("UI layout: aligning along a stack (Centre, End, Spread) and across it (Centre, End, Stretch)")
{
    Tree t;
    UiElement row = Fixed(400.f, 100.f);
    row.stack = UiStack::Row;
    row.align = UiAlign::Spread;
    row.cross = UiCross::Centre;
    const uint32_t r = t.Add(row);
    const uint32_t a = t.Add(Fixed(50.f, 20.f), r);
    const uint32_t b = t.Add(Fixed(50.f, 40.f), r);
    const uint32_t c = t.Add(Fixed(50.f, 60.f), r);
    std::vector<UiBox> boxes = t.Layout();
    CHECK(boxes[a].x == doctest::Approx(0.f));
    CHECK(boxes[b].x == doctest::Approx(175.f));
    CHECK(boxes[c].x == doctest::Approx(350.f));
    CHECK(boxes[a].y == doctest::Approx(40.f));
    CHECK(boxes[c].y == doctest::Approx(20.f));

    t.elements[r].align = UiAlign::End;
    t.elements[r].cross = UiCross::End;
    boxes = t.Layout();
    CHECK(boxes[a].x == doctest::Approx(250.f));
    CHECK(boxes[c].x == doctest::Approx(350.f));
    CHECK(boxes[a].y == doctest::Approx(80.f));

    t.elements[r].align = UiAlign::Centre;
    t.elements[r].cross = UiCross::Stretch;
    t.elements[a].y.size = UiSize::Fit;   // (Fixed keeps its height; Fit stretches)
    boxes = t.Layout();
    CHECK(boxes[a].x == doctest::Approx(125.f));
    CHECK(boxes[a].height == doctest::Approx(100.f));
    CHECK(boxes[b].height == doctest::Approx(40.f));
}

TEST_CASE("UI layout: wrapping onto more rows, and the stack's Fit height following them")
{
    Tree t;
    UiElement grid;
    grid.x.length = 320.f;
    grid.y.size = UiSize::Fit;
    grid.stack = UiStack::Row;
    grid.gap = 10.f;
    grid.wrap = true;
    const uint32_t g = t.Add(grid);
    std::vector<uint32_t> slots;
    for (int i = 0; i < 5; ++i)
        slots.push_back(t.Add(Fixed(100.f, 100.f), g));
    const std::vector<UiBox> boxes = t.Layout();
    // Three fit a row (100 + 10 + 100 + 10 + 100 = 320), two on the next.
    CheckBox(boxes[slots[2]], 220.f, 0.f, 100.f, 100.f);
    CheckBox(boxes[slots[3]], 0.f, 110.f, 100.f, 100.f);
    CHECK(boxes[g].height == doctest::Approx(210.f));
}

TEST_CASE("UI layout: a child that ignores its parent's stack is pinned; bad numbers don't break it")
{
    Tree t;
    UiElement button = Fixed(200.f, 60.f);
    button.stack = UiStack::Row;
    const uint32_t b = t.Add(button);
    const uint32_t label = t.Add(Fixed(80.f, 20.f), b);
    UiElement badge = Fixed(16.f, 16.f);   // a dot on its top-right corner
    badge.ignoreStack = true;
    badge.x.pin = UiPin::End;
    badge.x.offset = -8.f;
    badge.y.offset = -8.f;
    const uint32_t d = t.Add(badge, b);
    UiElement bad = Fixed(std::nanf(""), -50.f);
    bad.gap = -3.f;
    bad.paddingX = std::nanf("");
    const uint32_t x = t.Add(bad, b);
    const std::vector<UiBox> boxes = t.Layout();
    CheckBox(boxes[label], 0.f, 0.f, 80.f, 20.f);
    CheckBox(boxes[d], 200.f - 16.f + 8.f, -8.f, 16.f, 16.f);
    CHECK(boxes[x].width == 0.f);
    CHECK(boxes[x].height == 0.f);
    CHECK(boxes[x].x == doctest::Approx(80.f));
    CHECK(std::isfinite(boxes[x].y));
}

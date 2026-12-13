// RayEngine - the UI view's edits (ui/UiEdit): the Rect fields that put an element where it's dragged.
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiEdit.h"
#include "ui/UiLayout.h"

#include <doctest/doctest.h>

using namespace ray;

TEST_CASE("UI view: a dragged box becomes the Rect's offsets for how it's pinned, and its size when resized")
{
    const float inner[4] = { 0.f, 0.f, 1920.f, 1080.f };
    const float box[4] = { 1700.f, 960.f, 1900.f, 1060.f };   // 200 x 100, 20 in from the bottom right
    UiRect rect;
    // Pinned to the top left: offsets from the top left.
    Json::Value f = UiRectFieldsForBox(rect, box, inner, false, false, false);
    CHECK(f["x"].asFloat() == doctest::Approx(1700.f));
    CHECK(f["y"].asFloat() == doctest::Approx(960.f));
    CHECK_FALSE(f.isMember("width"));
    // Pinned to the bottom right: from those edges, inward.
    rect.pinX = uint8_t(UiPin::End);
    rect.pinY = uint8_t(UiPin::End);
    f = UiRectFieldsForBox(rect, box, inner, false, false, false);
    CHECK(f["x"].asFloat() == doctest::Approx(20.f));
    CHECK(f["y"].asFloat() == doctest::Approx(20.f));
    // Centred: from the centre.
    rect.pinX = uint8_t(UiPin::Centre);
    f = UiRectFieldsForBox(rect, box, inner, true, false, false);
    CHECK(f["x"].asFloat() == doctest::Approx(1700.f - (1920.f - 200.f) * 0.5f));
    CHECK(f["widthSize"].asString() == "Fixed");
    CHECK(f["width"].asFloat() == doctest::Approx(200.f));
    // Stretched: its two margins.
    rect.pinX = uint8_t(UiPin::Stretch);
    f = UiRectFieldsForBox(rect, box, inner, true, false, false);
    CHECK(f["x"].asFloat() == doctest::Approx(1700.f));
    CHECK(f["right"].asFloat() == doctest::Approx(20.f));
    CHECK_FALSE(f.isMember("width"));

    // In a stack: only its size.
    f = UiRectFieldsForBox(UiRect{}, box, inner, true, true, true);
    CHECK_FALSE(f.isMember("x"));
    CHECK(f["height"].asFloat() == doctest::Approx(100.f));

    // Laid out again, the fields put it back where it was dragged.
    rect = UiRect{};
    rect.pinX = uint8_t(UiPin::End);
    rect.pinY = uint8_t(UiPin::Centre);
    f = UiRectFieldsForBox(rect, box, inner, true, true, false);
    std::vector<UiElement> elements(2);
    elements[0].children = { 1 };
    elements[1].x.pin = UiPin::End;
    elements[1].x.offset = f["x"].asFloat();
    elements[1].x.length = f["width"].asFloat();
    elements[1].y.pin = UiPin::Centre;
    elements[1].y.offset = f["y"].asFloat();
    elements[1].y.length = f["height"].asFloat();
    std::vector<UiBox> boxes;
    LayoutUi(elements, 0, 1920.f, 1080.f, boxes);
    CHECK(boxes[1].x == doctest::Approx(1700.f));
    CHECK(boxes[1].y == doctest::Approx(960.f));
}

#include "editor/Commands.h"
#include "editor/EditorScene.h"
#include "scene/Components.h"
#include "scene/SceneDocument.h"
#include "scene/SceneWorld.h"

TEST_CASE("UI: Create > UI > Panel is one undo step adding its Rect and its Panel, under the Screen")
{
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    auto screen = std::make_unique<CreateObjectCommand>(BuiltinPrefabGuid(kGroupPrefab), "Screen", "Screen");
    const CreateObjectCommand* madeScreen = screen.get();
    REQUIRE(history.Execute(std::move(screen), scene));
    const std::string parent = madeScreen->PlacedId();

    Json::Value rect(Json::objectValue);
    rect["width"] = 300.0;
    rect["pinX"] = "Centre";
    auto panel = std::make_unique<CreateObjectCommand>(BuiltinPrefabGuid(kGroupPrefab), "UiRect", "Panel", parent);
    panel->SetFields(rect);
    panel->AlsoAdd("Panel", "Panel");
    const CreateObjectCommand* made = panel.get();
    REQUIRE(history.Execute(std::move(panel), scene));
    const flecs::entity e = document.Find(made->PlacedId());
    REQUIRE(e);
    REQUIRE(e.has<UiRect>());
    CHECK(e.get<UiRect>().width == doctest::Approx(300.f));
    CHECK(e.get<UiRect>().pinX == uint8_t(UiPin::Centre));
    CHECK(e.has<Panel>());
    CHECK(SceneWorld::ParentOf(e) == document.Find(parent));
    CHECK(scene.Selection() == std::vector<std::string>{ made->PlacedId() });

    // One undo takes both away (the object too); redo brings them back.
    history.Undo(scene);
    CHECK_FALSE(document.Find(made->PlacedId()));
    history.Redo(scene);
    REQUIRE(document.Find(made->PlacedId()));
    CHECK(document.Find(made->PlacedId()).has<Panel>());
}

TEST_CASE("UI view: Shift while resizing keeps the element's shape")
{
    const float start[4] = { 100.f, 100.f, 300.f, 200.f };   // 200 x 100
    // The bottom-right corner pulled 100 right and 10 down: the wider pull wins, the top left stays.
    float box[4] = { 100.f, 100.f, 400.f, 210.f };
    UiKeepShape(start, 2 | 8, box);
    CHECK(box[0] == doctest::Approx(100.f));
    CHECK(box[1] == doctest::Approx(100.f));
    CHECK(box[2] - box[0] == doctest::Approx(300.f));
    CHECK(box[3] - box[1] == doctest::Approx(150.f));
    // The top-left corner pulled in: the bottom right stays.
    float smaller[4] = { 200.f, 120.f, 300.f, 200.f };
    UiKeepShape(start, 1 | 4, smaller);
    CHECK(smaller[2] == doctest::Approx(300.f));
    CHECK(smaller[3] == doctest::Approx(200.f));
    CHECK((smaller[2] - smaller[0]) / (smaller[3] - smaller[1]) == doctest::Approx(2.f));
    // The right edge alone: the height follows, about the middle.
    float edge[4] = { 100.f, 100.f, 500.f, 200.f };
    UiKeepShape(start, 2, edge);
    CHECK(edge[3] - edge[1] == doctest::Approx(200.f));
    CHECK((edge[1] + edge[3]) * 0.5f == doctest::Approx(150.f));
}

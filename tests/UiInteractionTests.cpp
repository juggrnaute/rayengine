// RayEngine - the game UI's controls while playing (ui/UiInteraction, U3a): what the pointer is over,
// clicks, a Toggle flipped, a Slider dragged; and how the controls are drawn (ui/UiScene).
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "ui/UiInteraction.h"
#include "ui/UiScene.h"

#include <doctest/doctest.h>

using namespace ray;

namespace
{
    PrefabEntityData Entity(const std::string& id, const std::string& parent, std::vector<ComponentData> components)
    {
        PrefabEntityData e;
        e.id = id;
        e.name = id;
        e.parent = parent;
        e.components = std::move(components);
        return e;
    }

    // A Rect at (x, y) from the screen's top-left, w x h points (a Screen is 1080 tall: at 1920 x 1080
    // a point is a pixel).
    ComponentData At(float x, float y, float w, float h)
    {
        static int n = 0;
        ComponentData c{ "UiRect#r" + std::to_string(++n) };
        c.fields["x"] = x, c.fields["y"] = y, c.fields["width"] = w, c.fields["height"] = h;
        return c;
    }

    ComponentData With(const std::string& id, Json::Value fields = Json::Value(Json::objectValue))
    {
        ComponentData c{ id };
        c.fields = fields;
        return c;
    }

    // A HUD laid out once: its controls' entities by their names.
    struct Hud
    {
        SceneWorld world;
        SceneDocument document{ world };
        UiDrawList drawn;
        UiInteraction ui;

        std::vector<std::string> names;   // (the parts, in the order they're laid out: listed parents first)

        explicit Hud(std::vector<PrefabEntityData> parts)
        {
            PrefabFileData prefab;
            prefab.entities.push_back(Entity("s0000000", "", { ComponentData{ "Screen#s1" } }));
            for (PrefabEntityData& p : parts)
            {
                names.push_back(p.id);
                prefab.entities.push_back(std::move(p));
            }
            const Guid guid = Guid::Generate();
            document.SetPrefab(guid, "Hud.prefab", prefab);
            document.AddInstance(guid, donut::math::float3(0.f));
            Draw();
        }
        void Draw() { CollectUi(document, world, 1920.f, 1080.f, nullptr, drawn); }
        flecs::entity Named(const std::string& name)
        {
            for (size_t i = 0; i < names.size() && i < drawn.boxes.size(); ++i)
                if (names[i] == name)
                    return flecs::entity(world.World(), drawn.boxes[i].first);
            return flecs::entity();
        }
        // One frame of the pointer at (x, y) points, the button held or not (pressed: just went down).
        void Frame(float x, float y, bool held, bool pressed = false)
        {
            UiPointer p;
            p.over = true;
            p.x = x, p.y = y, p.held = held, p.pressed = pressed;
            ui.Update(world.World(), drawn, p);
        }
        // What the game's code reads for a control's field: the recorded values (CurrentValues), not
        // the component the engine draws (they must agree: 2026-11-12, "Toggle On never fires").
        Json::Value CodeSees(const std::string& name, const char* type, const char* field)
        {
            const Json::Value* values = CurrentValues(Named(name), *FindValueType(type));
            return values ? WithDefaults(*FindValueType(type), *values)[field] : Json::Value();
        }
        UiControlState State(const std::string& name)
        {
            const flecs::entity e = Named(name);
            const UiControlState* s = e ? e.try_get<UiControlState>() : nullptr;
            return s ? *s : UiControlState();
        }
    };
}

TEST_CASE("UI controls: hovering, pressing and clicking a Button; letting go elsewhere isn't a click")
{
    Hud hud({ Entity("play", "s0000000", { At(100, 100, 200, 60), With("Panel#p"), With("Button#b") }) });
    REQUIRE(hud.Named("play"));
    hud.Frame(10, 10, false);
    CHECK_FALSE(hud.State("play").hovered);
    hud.Frame(150, 130, false);
    CHECK(hud.State("play").hovered);
    CHECK_FALSE(hud.State("play").held);
    hud.Frame(150, 130, true, true);
    CHECK(hud.State("play").held);
    CHECK_FALSE(hud.State("play").clicked);
    hud.Frame(152, 131, false);
    CHECK(hud.State("play").clicked);   // (let go over it: clicked, for this frame)
    hud.Frame(152, 131, false);
    CHECK_FALSE(hud.State("play").clicked);   // (only that one frame)
    CHECK(hud.State("play").hovered);

    // Pressed on it, dragged off, let go: no click; not held while off it.
    hud.Frame(150, 130, true, true);
    hud.Frame(600, 600, true);
    CHECK_FALSE(hud.State("play").held);
    CHECK_FALSE(hud.State("play").hovered);
    hud.Frame(600, 600, false);
    CHECK_FALSE(hud.State("play").clicked);
    // Pressed on nothing, dragged onto it, let go: no click either (it shows hovered meanwhile, as on
    // a web page: nothing else was pressed).
    hud.Frame(600, 600, true, true);
    hud.Frame(150, 130, true);
    CHECK(hud.State("play").hovered);
    CHECK_FALSE(hud.State("play").held);
    hud.Frame(150, 130, false);
    CHECK_FALSE(hud.State("play").clicked);
}

TEST_CASE("UI controls: a Button's own words count as the Button; a Panel on top hides it; a faded one can't be pressed")
{
    Hud hud({ Entity("play", "s0000000", { At(100, 100, 200, 60), With("Panel#p"), With("Button#b") }),
        Entity("words", "play", { At(10, 10, 100, 40), With("Label#t") }),
        Entity("cover", "s0000000", { At(250, 100, 200, 60), With("Panel#p") }),
        Entity("stack", "s0000000", { At(0, 300, 400, 200) }),
        Entity("under", "stack", { At(0, 0, 200, 60), With("Panel#p"), With("Button#b") }),
        Entity("off", "s0000000", { At(100, 700, 200, 60), With("Panel#p"), With("Button#b", [] {
            Json::Value f(Json::objectValue);
            f["interactable"] = false;
            return f;
        }()) }) });
    hud.Frame(130, 130, false);   // (on its words)
    CHECK(hud.State("play").hovered);
    hud.Frame(275, 130, false);   // (where the cover lies over it)
    CHECK_FALSE(hud.State("play").hovered);
    hud.Frame(50, 330, false);    // (a Rect with nothing drawn, over a Button: the pointer goes through)
    CHECK(hud.State("under").hovered);
    hud.Frame(150, 730, true, true);
    hud.Frame(150, 730, false);
    CHECK_FALSE(hud.State("off").hovered);
    CHECK_FALSE(hud.State("off").clicked);
}

TEST_CASE("UI controls: clicking a Toggle flips it (Changed that frame); dragging a Slider moves its value, whole numbers if asked")
{
    Json::Value range(Json::objectValue);
    range["minimum"] = 0.0, range["maximum"] = 10.0, range["value"] = 0.0, range["handleSize"] = 20.0;
    Json::Value whole = range;
    whole["wholeNumbers"] = true;
    Hud hud({ Entity("tick", "s0000000", { At(100, 100, 32, 32), With("Panel#p"), With("Toggle#t") }),
        Entity("volume", "s0000000", { At(100, 300, 220, 28), With("Slider#s", range) }),
        Entity("count", "s0000000", { At(100, 400, 220, 28), With("Slider#s", whole) }) });
    CHECK_FALSE(hud.Named("tick").get<Toggle>().on);
    hud.Frame(116, 116, true, true);
    CHECK_FALSE(hud.Named("tick").get<Toggle>().on);   // (flips as it's let go, as a click)
    hud.Frame(116, 116, false);
    CHECK(hud.Named("tick").get<Toggle>().on);
    CHECK(hud.CodeSees("tick", "Toggle", "on").asBool());
    CHECK(hud.State("tick").changed);
    hud.Frame(116, 116, false);
    CHECK_FALSE(hud.State("tick").changed);
    hud.Frame(116, 116, true, true);
    hud.Frame(116, 116, false);
    CHECK_FALSE(hud.Named("tick").get<Toggle>().on);
    CHECK_FALSE(hud.CodeSees("tick", "Toggle", "on").asBool());

    // The handle's centre runs from 10 to 210 points along it (half a handle in from each end).
    hud.Frame(110, 314, true, true);
    CHECK(hud.Named("volume").get<Slider>().value == doctest::Approx(0.f));
    hud.Frame(160, 314, true);
    CHECK(hud.Named("volume").get<Slider>().value == doctest::Approx(2.5f));
    CHECK(hud.CodeSees("volume", "Slider", "value").asFloat() == doctest::Approx(2.5f));
    CHECK(hud.CodeSees("volume", "Slider", "maximum").asFloat() == doctest::Approx(10.f));   // (its other fields kept)
    CHECK(hud.State("volume").changed);
    CHECK(hud.State("volume").held);
    hud.Frame(160, 314, true);
    CHECK_FALSE(hud.State("volume").changed);   // (not moved this frame)
    hud.Frame(900, 600, true);                   // (dragged far off it: still dragged, to its end)
    CHECK(hud.Named("volume").get<Slider>().value == doctest::Approx(10.f));
    hud.Frame(900, 600, false);
    hud.Frame(50, 314, false);
    CHECK(hud.Named("volume").get<Slider>().value == doctest::Approx(10.f));   // (let go: it stays)

    hud.Frame(117, 414, true, true);
    hud.Frame(117, 414, true);
    CHECK(hud.Named("count").get<Slider>().value == doctest::Approx(0.f));   // (0.35 rounds down)
    hud.Frame(130, 414, true);
    CHECK(hud.Named("count").get<Slider>().value == doctest::Approx(1.f));   // (1.0)
}

TEST_CASE("UI controls drawn: a hovered Button lighter, a pressed one darker and smaller with its words, a faded one's words faded too")
{
    Hud hud({ Entity("play", "s0000000", { At(100, 100, 200, 60), With("Panel#p"), With("Button#b") }),
        Entity("words", "play", { At(0, 0, 200, 60), With("Panel#q") }) });
    const UiDrawQuad normal = hud.drawn.quads[0];
    const UiDrawQuad child = hud.drawn.quads[1];
    hud.Frame(150, 130, false);
    hud.Draw();
    CHECK(hud.drawn.quads[0].colour[0] > normal.colour[0]);   // (lighter)
    CHECK(hud.drawn.quads[0].x0 == doctest::Approx(normal.x0));
    hud.Frame(150, 130, true, true);
    hud.Draw();
    CHECK(hud.drawn.quads[0].colour[0] < normal.colour[0]);   // (darker)
    // 0.96 of its size about its centre (200, 130), and its child with it.
    CHECK(hud.drawn.quads[0].x0 == doctest::Approx(200.f - 100.f * 0.96f));
    CHECK(hud.drawn.quads[0].y1 == doctest::Approx(130.f + 30.f * 0.96f));
    CHECK(hud.drawn.quads[1].x0 == doctest::Approx(200.f - (200.f - child.x0) * 0.96f));
    hud.Frame(150, 130, false);

    Json::Value off(Json::objectValue);
    off["interactable"] = false;
    hud.Named("play").set<Button>([] {
        Button b;
        b.interactable = false;
        return b;
    }());
    hud.Draw();
    CHECK(hud.drawn.quads[0].colour[3] == doctest::Approx(0.4f));
    CHECK(hud.drawn.quads[1].colour[3] == doctest::Approx(0.4f));   // (its child too)
}

TEST_CASE("UI controls drawn: a Toggle's mark when on, a Slider's track, fill and handle, a Progress Bar's fill each way")
{
    Json::Value half(Json::objectValue);
    half["value"] = 0.25;
    Json::Value up = half;
    up["direction"] = "Bottom to Top";
    Json::Value slider(Json::objectValue);
    slider["value"] = 0.5, slider["handleSize"] = 20.0, slider["trackThickness"] = 6.0;
    Hud hud({ Entity("tick", "s0000000", { At(100, 100, 32, 32), With("Panel#p"), With("Toggle#t") }),
        Entity("bar", "s0000000", { At(100, 200, 400, 20), With("Panel#p"), With("ProgressBar#b", half) }),
        Entity("tall", "s0000000", { At(600, 200, 20, 400), With("Panel#p"), With("ProgressBar#b", up) }),
        Entity("volume", "s0000000", { At(100, 300, 220, 28), With("Slider#s", slider) }) });
    auto quadsOf = [&](const std::string& name) {
        std::vector<UiDrawQuad> found;
        for (const UiDrawQuad& q : hud.drawn.quads)
            if (q.entity == hud.Named(name).id())
                found.push_back(q);
        return found;
    };
    CHECK(quadsOf("tick").size() == 1);   // (off: just its box)
    hud.Named("tick").set<Toggle>([] {
        Toggle t;
        t.on = true;
        return t;
    }());
    hud.Draw();
    REQUIRE(quadsOf("tick").size() == 2);
    CHECK(quadsOf("tick")[1].x0 > 100.f);   // (inside the box)

    REQUIRE(quadsOf("bar").size() == 2);
    CHECK(quadsOf("bar")[1].x0 == doctest::Approx(100.f));
    CHECK(quadsOf("bar")[1].x1 == doctest::Approx(200.f));   // (a quarter of 400)
    REQUIRE(quadsOf("tall").size() == 2);
    CHECK(quadsOf("tall")[1].y1 == doctest::Approx(600.f));   // (from the bottom up)
    CHECK(quadsOf("tall")[1].y0 == doctest::Approx(500.f));

    const std::vector<UiDrawQuad> parts = quadsOf("volume");   // track, fill, handle
    REQUIRE(parts.size() == 3);
    CHECK(parts[0].y1 - parts[0].y0 == doctest::Approx(6.f));
    CHECK(parts[1].x1 == doctest::Approx(210.f));   // (to the handle's centre: 110 + 200 x 0.5)
    CHECK(parts[2].x1 - parts[2].x0 == doctest::Approx(20.f));
    CHECK(parts[2].radius == doctest::Approx(10.f));   // (round)
}

TEST_CASE("UI focus (U3b): the keys or a controller show it on the top-left control, move it to the nearest that way, press it")
{
    Json::Value range(Json::objectValue);
    range["minimum"] = 0.0, range["maximum"] = 10.0, range["value"] = 5.0;
    // Two buttons side by side, a toggle under the first, a slider under that.
    Hud hud({ Entity("play", "s0000000", { At(100, 100, 200, 60), With("Panel#p"), With("Button#b") }),
        Entity("quit", "s0000000", { At(400, 100, 200, 60), With("Panel#p"), With("Button#b") }),
        Entity("tick", "s0000000", { At(100, 200, 32, 32), With("Panel#p"), With("Toggle#t") }),
        Entity("volume", "s0000000", { At(100, 300, 220, 28), With("Slider#s", range) }) });
    auto step = [&](int x, int y, bool press = false) {
        UiPointer p;
        UiNavigation n;
        n.x = x, n.y = y, n.press = press;
        hud.ui.Update(hud.world.World(), hud.drawn, p, n);
    };
    step(0, 0);
    CHECK(hud.ui.Focused() == 0);   // (nothing until the keys or a controller are used)
    step(1, 0);
    CHECK(hud.ui.Focused() == hud.Named("play").id());   // (the first press shows it, top-left)
    CHECK(hud.State("play").focused);
    step(1, 0);
    CHECK(hud.ui.Focused() == hud.Named("quit").id());
    step(1, 0);
    CHECK(hud.ui.Focused() == hud.Named("quit").id());   // (nothing further right: stays)
    step(-1, 0);
    step(0, 1);
    CHECK(hud.ui.Focused() == hud.Named("tick").id());
    step(0, 0, true);
    CHECK(hud.Named("tick").get<Toggle>().on);   // (pressed: flipped)
    CHECK(hud.CodeSees("tick", "Toggle", "on").asBool());
    CHECK(hud.State("tick").changed);
    step(0, 1);
    CHECK(hud.ui.Focused() == hud.Named("volume").id());
    step(1, 0);   // (a Slider takes left and right as its value: a tenth of its range)
    CHECK(hud.Named("volume").get<Slider>().value == doctest::Approx(6.f));
    CHECK(hud.CodeSees("volume", "Slider", "value").asFloat() == doctest::Approx(6.f));
    CHECK(hud.State("volume").changed);
    step(0, -1);
    step(0, -1);
    CHECK(hud.ui.Focused() == hud.Named("play").id());
    // Pressed with Enter or A: clicked once, and held (the pressed look) until the key is let go.
    {
        UiNavigation n;
        n.press = n.held = true;
        hud.ui.Update(hud.world.World(), hud.drawn, UiPointer(), n);
        CHECK(hud.State("play").clicked);
        CHECK(hud.State("play").held);
        n.press = false;
        hud.ui.Update(hud.world.World(), hud.drawn, UiPointer(), n);
        CHECK_FALSE(hud.State("play").clicked);
        CHECK(hud.State("play").held);
        hud.ui.Update(hud.world.World(), hud.drawn, UiPointer(), UiNavigation());
        CHECK_FALSE(hud.State("play").held);
    }

    // The pointer moving hides the focus look (the focus stays, for the next key).
    UiPointer moved;
    moved.over = true, moved.x = 10, moved.y = 10, moved.moved = true;
    hud.ui.Update(hud.world.World(), hud.drawn, moved);
    CHECK_FALSE(hud.State("play").focused);
    CHECK(hud.ui.Focused() == hud.Named("play").id());
    step(1, 0);
    CHECK(hud.State("quit").focused);

    // Drawn: a light ring behind it.
    hud.Draw();
    size_t quit = 0;
    for (const UiDrawQuad& q : hud.drawn.quads)
        if (q.entity == hud.Named("quit").id())
            ++quit;
    CHECK(quit == 2);   // (its ring and its Panel)
}

TEST_CASE("UI focus (U3b): only on the topmost Screen with controls (a pause menu over the HUD keeps it)")
{
    PrefabFileData prefab;
    prefab.entities.push_back(Entity("h0000000", "", { With("Screen#s1") }));
    prefab.entities.push_back(Entity("hudbtn", "h0000000", { At(100, 100, 200, 60), With("Panel#p"), With("Button#b") }));
    Json::Value top(Json::objectValue);
    top["order"] = 5;
    prefab.entities.push_back(Entity("m0000000", "", { With("Screen#s2", top) }));
    prefab.entities.push_back(Entity("resume", "m0000000", { At(800, 500, 200, 60), With("Panel#p"), With("Button#b") }));
    SceneWorld world;
    SceneDocument document{ world };
    const Guid guid = Guid::Generate();
    document.SetPrefab(guid, "Two.prefab", prefab);
    document.AddInstance(guid, donut::math::float3(0.f));
    UiDrawList drawn;
    CollectUi(document, world, 1920.f, 1080.f, nullptr, drawn);
    REQUIRE(drawn.boxes.size() == 2);
    UiInteraction ui;
    UiNavigation n;
    n.x = 1;
    ui.Update(world.World(), drawn, UiPointer(), n);
    CHECK(ui.Focused() == drawn.boxes.back().first);   // (the menu's Resume, on the Screen drawn on top)
    n.x = -1;
    ui.Update(world.World(), drawn, UiPointer(), n);
    CHECK(ui.Focused() == drawn.boxes.back().first);   // (never down to the HUD's)
}

TEST_CASE("UI looks eased (U4a): hover fades in and out over kUiTransitionSeconds, pressing at once, a Toggle's mark grows in")
{
    Hud hud({ Entity("play", "s0000000", { At(100, 100, 200, 60), With("Panel#p"), With("Button#b") }),
        Entity("tick", "s0000000", { At(100, 300, 40, 40), With("Panel#p"), With("Toggle#t") }) });
    const float normal = hud.drawn.quads[0].colour[0];
    auto frame = [&](float x, float y, bool held, bool pressed, float seconds) {
        UiPointer p;
        p.over = true;
        p.x = x, p.y = y, p.held = held, p.pressed = pressed;
        hud.ui.Update(hud.world.World(), hud.drawn, p, {}, seconds);
        hud.Draw();
    };
    const float half = kUiTransitionSeconds * 0.5f;
    frame(150, 130, false, false, half);
    CHECK(hud.State("play").hoverAmount == doctest::Approx(0.5f));
    const float halfway = hud.drawn.quads[0].colour[0];
    CHECK(halfway > normal);
    frame(150, 130, false, false, half);
    CHECK(hud.State("play").hoverAmount == doctest::Approx(1.f));
    CHECK(hud.drawn.quads[0].colour[0] > halfway);   // (lighter still: all the way)
    frame(150, 130, true, true, 0.001f);
    CHECK(hud.State("play").pressAmount == doctest::Approx(1.f));   // (pressing: at once)
    frame(150, 130, false, false, half);
    CHECK(hud.State("play").pressAmount == doctest::Approx(0.5f));  // (letting go: eased)
    frame(900, 900, false, false, kUiTransitionSeconds);
    frame(900, 900, false, false, kUiTransitionSeconds);
    CHECK(hud.State("play").hoverAmount == doctest::Approx(0.f));
    CHECK(hud.drawn.quads[0].colour[0] == doctest::Approx(normal));

    // The Toggle: off from the start (no mark growing at the first frame), then clicked: its mark grows in.
    CHECK(hud.State("tick").onAmount == doctest::Approx(0.f));
    const size_t before = hud.drawn.quads.size();
    frame(120, 320, true, true, 0.001f);
    frame(120, 320, false, false, half);
    CHECK(hud.Named("tick").get<Toggle>().on);
    CHECK(hud.State("tick").onAmount == doctest::Approx(0.5f));
    REQUIRE(hud.drawn.quads.size() == before + 1);   // (the mark, part way)
    const UiDrawQuad& mark = hud.drawn.quads.back();
    CHECK(mark.colour[3] < 1.f);
    CHECK(mark.x1 - mark.x0 < 40.f * (1.f - 2.f * 0.22f));   // (smaller than its full size)
}

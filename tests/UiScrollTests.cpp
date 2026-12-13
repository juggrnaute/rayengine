// RayEngine - the game UI's Scroll View (U5a): its arithmetic (ui/UiScroll), its contents moved, cut
// and left out when out of sight (ui/UiScene), and the wheel, its bar's handle, the stick, the page
// keys and focus scrolling it (ui/UiInteraction).
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "ui/UiInteraction.h"
#include "ui/UiScene.h"
#include "ui/UiScroll.h"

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

    ComponentData Rect(float x, float y, float w, float h, const char* stack = nullptr)
    {
        static int n = 0;
        ComponentData c{ "UiRect#q" + std::to_string(++n) };
        c.fields["x"] = x, c.fields["y"] = y, c.fields["width"] = w, c.fields["height"] = h;
        if (stack)
            c.fields["stack"] = stack;
        return c;
    }

    ComponentData With(const std::string& id, Json::Value fields = Json::Value(Json::objectValue))
    {
        ComponentData c{ id };
        c.fields = fields;
        return c;
    }

    Json::Value Fields(std::initializer_list<std::pair<const char*, Json::Value>> list)
    {
        Json::Value v(Json::objectValue);
        for (const auto& [name, value] : list)
            v[name] = value;
        return v;
    }

    // A Screen at 1920 x 1080 (a point a pixel) with a Scroll View "list" at (100, 100), 300 x 200, and
    // `rows` Button rows of 280 x 50 stacked in it (a column, no gap or padding): 50 points a row.
    struct List
    {
        SceneWorld world;
        SceneDocument document{ world };
        UiDrawList drawn;
        UiInteraction ui;
        std::vector<std::string> names;

        explicit List(int rows, Json::Value view = Json::Value(Json::objectValue), std::vector<PrefabEntityData> more = {})
        {
            PrefabFileData prefab;
            prefab.entities.push_back(Entity("s0000000", "", { ComponentData{ "Screen#s1" } }));
            auto add = [&](PrefabEntityData e) {
                names.push_back(e.id);
                prefab.entities.push_back(std::move(e));
            };
            add(Entity("list", "s0000000", { Rect(100, 100, 300, 200, "Column"), With("Panel#p"), With("ScrollView#v", view) }));
            for (int i = 0; i < rows; ++i)
                add(Entity("row" + std::to_string(i), "list", { Rect(0, 0, 280, 50), With("Panel#p"), With("Button#b") }));
            for (PrefabEntityData& e : more)
                add(std::move(e));
            const Guid guid = Guid::Generate();
            document.SetPrefab(guid, "List.prefab", prefab);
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
        UiBox Box(const std::string& name)
        {
            for (size_t i = 0; i < names.size() && i < drawn.boxes.size(); ++i)
                if (names[i] == name)
                    return drawn.boxes[i].second;
            return {};
        }
        // A frame of `seconds`, then drawn again (the next frame's layout).
        void Frame(UiPointer pointer, UiNavigation navigation = {}, float seconds = 1.f / 60.f)
        {
            ui.Update(world.World(), drawn, pointer, navigation, seconds);
            Draw();
        }
        static UiPointer At(float x, float y, bool held = false, bool pressed = false, float wheel = 0.f)
        {
            UiPointer p;
            p.over = true;
            p.x = x, p.y = y, p.held = held, p.pressed = pressed, p.scroll = wheel;
            return p;
        }
        // Frames with the pointer away, until it has settled.
        void Settle(float seconds = 1.f)
        {
            for (int i = 0; i < int(seconds * 60.f); ++i)
                Frame(UiPointer());
        }
        float Position() { return Named("list").get<ScrollView>().positionY; }
        size_t QuadsOf(const std::string& name)
        {
            const flecs::entity_t id = Named(name).id();
            size_t n = 0;
            for (const UiDrawQuad& q : drawn.quads)
                n += q.entity == id ? 1 : 0;
            return n;
        }
    };
}

TEST_CASE("Scroll arithmetic: how far, the bars and their handles, a handle back to a position, the glide and the spring")
{
    CHECK(UiScrollMost(500.f, 200.f) == 300.f);
    CHECK(UiScrollMost(200.f, 200.f) == 0.f);
    CHECK(UiScrollMost(100.f, 200.f) == 0.f);

    // A view 300 x 200 at (100, 100), contents 500 tall, scrolled halfway: a bar 8 thick, 3 in.
    const UiBox view{ 100.f, 100.f, 300.f, 200.f };
    const UiScrollBars bars = UiScrollBarsFor(view, 300.f, 500.f, 0.f, 150.f, true, false, 8.f, 1.f);
    REQUIRE(bars.down.shown);
    CHECK_FALSE(bars.across.shown);
    CHECK(bars.down.track.x == doctest::Approx(389.f));
    CHECK(bars.down.track.y == doctest::Approx(103.f));
    CHECK(bars.down.track.height == doctest::Approx(194.f));
    CHECK(bars.down.handle.height == doctest::Approx(194.f * 200.f / 500.f));   // as the view is to the contents
    CHECK(bars.down.handle.y + bars.down.handle.height * 0.5f == doctest::Approx(200.f));   // halfway: in the middle
    // The handle back to the position.
    CHECK(UiScrollFromHandle(bars.down.handle.y, bars.down.track.y, bars.down.track.height, bars.down.handle.height, 300.f)
        == doctest::Approx(150.f));
    CHECK(UiScrollFromHandle(-50.f, bars.down.track.y, bars.down.track.height, bars.down.handle.height, 300.f) == 0.f);
    CHECK(UiScrollFromHandle(900.f, bars.down.track.y, bars.down.track.height, bars.down.handle.height, 300.f) == 300.f);
    // Contents that fit: the handle the whole bar. Huge contents: never shorter than the least.
    CHECK(UiScrollBarsFor(view, 300.f, 150.f, 0.f, 0.f, true, false, 8.f, 1.f).down.handle.height == doctest::Approx(194.f));
    CHECK(UiScrollBarsFor(view, 300.f, 1.0e6f, 0.f, 0.f, true, false, 8.f, 1.f).down.handle.height == doctest::Approx(kUiScrollHandleLeast));
    // Both: each stops short of the corner.
    const UiScrollBars both = UiScrollBarsFor(view, 900.f, 500.f, 0.f, 0.f, true, true, 8.f, 1.f);
    CHECK(both.down.shown);
    CHECK(both.across.shown);
    CHECK(both.down.track.y + both.down.track.height <= both.across.track.y);
    CHECK(both.across.handle.width == doctest::Approx(both.across.track.width * 300.f / 900.f));

    // The glide: most of the way in its time, there in the end, at once with no time.
    float shown = 0.f;
    shown = UiScrollGlide(shown, 100.f, kUiScrollGlideSeconds);
    CHECK(shown == doctest::Approx(63.2f).epsilon(0.01));
    for (int i = 0; i < 60; ++i)
        shown = UiScrollGlide(shown, 100.f, 1.f / 60.f);
    CHECK(shown == 100.f);
    CHECK(UiScrollGlide(0.f, 100.f, 0.f) == 100.f);
    // The spring: a kick starts it moving (no jump), it goes out about a quarter of the push and
    // comes back to nothing without swinging past, smoothly: no step bigger than the one before it
    // by more than the kick allows, and never past its most.
    float stretch = 0.f, speed = UiScrollSpringKick(0.f, 120.f);
    CHECK(speed > 0.f);
    float furthest = 0.f, biggestStep = 0.f, lowest = 0.f;
    for (int i = 0; i < 180; ++i)
    {
        const float was = stretch;
        UiScrollSpring(stretch, speed, 1.f / 60.f);
        furthest = std::max(furthest, stretch);
        lowest = std::min(lowest, stretch);
        biggestStep = std::max(biggestStep, std::abs(stretch - was));
    }
    CHECK(furthest == doctest::Approx(120.f * kUiScrollSpringGive).epsilon(0.05));
    CHECK(biggestStep < 20.f);     // (it used to jump 48 points in one frame)
    CHECK(lowest == 0.f);          // never past where it rests
    CHECK(stretch == 0.f);
    CHECK(speed == 0.f);
    // A huge push: never past its most. The same answer in few long frames as in many short ones.
    float far = 0.f, farSpeed = UiScrollSpringKick(0.f, 1.0e6f), reached = 0.f;
    for (int i = 0; i < 120; ++i)
    {
        UiScrollSpring(far, farSpeed, 1.f / 60.f);
        reached = std::max(reached, far);
    }
    CHECK(reached <= kUiScrollSpringMost);
    CHECK(reached > kUiScrollSpringMost * 0.9f);
    float a = 0.f, aSpeed = 500.f, b2 = 0.f, bSpeed = 500.f;
    UiScrollSpring(a, aSpeed, 0.1f);
    for (int i = 0; i < 10; ++i)
        UiScrollSpring(b2, bSpeed, 0.01f);
    CHECK(a == doctest::Approx(b2).epsilon(0.001));
}

TEST_CASE("Scroll View drawn: its contents moved by its Position, cut to its box, rows out of sight left out, its bar over them")
{
    // Ten rows of 50 in a view 200 tall: 500 of contents.
    List list(10);
    REQUIRE(list.drawn.scrolls.size() == 1);
    const UiScrollArea& area = list.drawn.scrolls[0];
    CHECK(area.view.height == 200.f);
    CHECK(area.contentHeight == 500.f);
    CHECK(area.down);
    CHECK_FALSE(area.across);
    CHECK(list.Box("row0").y == 100.f);
    CHECK(list.Box("row5").y == 350.f);   // (laid out, though out of sight: focus can go to it)
    // The rows that show are drawn, cut to the view; the ones below it aren't made at all.
    CHECK(list.QuadsOf("row0") == 1);
    CHECK(list.QuadsOf("row3") == 1);
    CHECK(list.QuadsOf("row5") == 0);
    CHECK(list.QuadsOf("row9") == 0);
    for (const UiDrawQuad& q : list.drawn.quads)
        if (q.entity == list.Named("row3").id())
        {
            CHECK(q.clipped);
            CHECK(q.clipY0 == 100.f);
            CHECK(q.clipY1 == 300.f);
            CHECK(q.clipX0 == 100.f);
            CHECK(q.clipX1 == 400.f);
        }
    // The view's own Panel isn't cut; its bar (track and handle) comes last, over the rows.
    const flecs::entity_t view = list.Named("list").id();
    REQUIRE(list.QuadsOf("list") == 3);
    CHECK(list.drawn.quads.front().entity == view);
    CHECK_FALSE(list.drawn.quads.front().clipped);
    CHECK(list.drawn.quads.back().entity == view);
    CHECK(list.drawn.quads.back().y1 - list.drawn.quads.back().y0 == doctest::Approx(area.bars.down.handle.height).epsilon(0.02));   // (on whole pixels)

    // Scrolled 120 (while editing: its Position as set): every row 120 higher, other rows showing.
    Json::Value fields = *CurrentValues(list.Named("list"), ScrollViewType());
    fields["positionY"] = 120.0;
    ScrollViewType().set(list.Named("list"), fields, true);
    list.Draw();
    CHECK(list.Box("row0").y == -20.f);
    CHECK(list.Box("row5").y == 230.f);
    CHECK(list.QuadsOf("row0") == 0);
    CHECK(list.QuadsOf("row2") == 1);   // (half in sight: drawn, cut)
    CHECK(list.QuadsOf("row5") == 1);
    CHECK(list.drawn.scrolls[0].shownY == 120.f);
    // Past its end: drawn at the end.
    fields["positionY"] = 5000.0;
    ScrollViewType().set(list.Named("list"), fields, true);
    list.Draw();
    CHECK(list.drawn.scrolls[0].shownY == 300.f);
    CHECK(list.Box("row9").y == 250.f);
}

TEST_CASE("Scroll View: contents that fit don't move; its bar always, only when needed, or never; a border and corners cut inside")
{
    {
        List fits(2);
        CHECK(UiScrollMost(fits.drawn.scrolls[0].contentHeight, fits.drawn.scrolls[0].view.height) == 0.f);
        CHECK(fits.drawn.scrolls[0].bars.down.shown);   // Always, the default
        UiNavigation page;
        page.page = 1;
        fits.Frame(List::At(200, 150, false, false, -3.f), page);
        CHECK(fits.Position() == 0.f);
        CHECK(fits.Box("row0").y == 100.f);
    }
    {
        List needed(2, Fields({ { "scrollbar", "When Needed" } }));
        CHECK_FALSE(needed.drawn.scrolls[0].bars.down.shown);
        CHECK(needed.QuadsOf("list") == 1);
        List needs(10, Fields({ { "scrollbar", "When Needed" } }));
        CHECK(needs.drawn.scrolls[0].bars.down.shown);
        List never(10, Fields({ { "scrollbar", "Never" } }));
        CHECK_FALSE(never.drawn.scrolls[0].bars.down.shown);
    }
    {
        // A 4-point border and 12-point corners on its Panel: the contents are cut inside the border.
        SceneWorld world;
        SceneDocument document{ world };
        PrefabFileData prefab;
        prefab.entities.push_back(Entity("s0000000", "", { ComponentData{ "Screen#s1" } }));
        prefab.entities.push_back(Entity("list", "s0000000", { Rect(100, 100, 300, 200, "Column"),
            With("Panel#p", Fields({ { "borderWidth", 4.0 }, { "cornerRadius", 12.0 } })), With("ScrollView#v") }));
        prefab.entities.push_back(Entity("row", "list", { Rect(0, 0, 280, 500), With("Panel#p2") }));
        const Guid guid = Guid::Generate();
        document.SetPrefab(guid, "Bordered.prefab", prefab);
        document.AddInstance(guid, donut::math::float3(0.f));
        UiDrawList drawn;
        CollectUi(document, world, 1920.f, 1080.f, nullptr, drawn);
        REQUIRE(drawn.scrolls.size() == 1);
        CHECK(drawn.scrolls[0].view.x == 104.f);
        CHECK(drawn.scrolls[0].view.height == 192.f);
        REQUIRE(drawn.quads.size() >= 2);
        CHECK(drawn.quads[1].clipped);
        CHECK(drawn.quads[1].clipY0 == 104.f);
        CHECK(drawn.quads[1].clipRadius == 8.f);
    }
}

TEST_CASE("Scroll View: the wheel over it glides it there (or jumps), and springs past an end (or stops)")
{
    List list(10);
    list.Frame(UiPointer());   // (its first frame: where it is, at once)
    // A step towards you: 120 points down the contents, gliding.
    list.Frame(List::At(200, 150, false, false, -1.f));
    CHECK(list.Position() == 120.f);
    CHECK(list.drawn.scrolls[0].shownY > 0.f);
    CHECK(list.drawn.scrolls[0].shownY < 120.f);   // on its way
    list.Settle();
    CHECK(list.drawn.scrolls[0].shownY == 120.f);
    CHECK(list.Box("row0").y == -20.f);
    // Not over it: nothing.
    list.Frame(List::At(900, 900, false, false, -1.f));
    CHECK(list.Position() == 120.f);
    // Far past the end: its position stops at the end (300), drawn stretched past it, then back.
    list.Frame(List::At(200, 150, false, false, -5.f));
    CHECK(list.Position() == 300.f);
    float furthest = 0.f, was = list.drawn.scrolls[0].shownY, biggestStep = 0.f;
    for (int i = 0; i < 30; ++i)
    {
        list.Frame(List::At(200, 150));
        furthest = std::max(furthest, list.drawn.scrolls[0].shownY);
        biggestStep = std::max(biggestStep, std::abs(list.drawn.scrolls[0].shownY - was));
        was = list.drawn.scrolls[0].shownY;
    }
    CHECK(furthest > 300.f);
    CHECK(furthest <= 300.f + kUiScrollSpringMost);
    CHECK(biggestStep < 70.f);   // (five wheel steps at once: fast, the glide's and the kick's first frame together, but each frame less than the last)
    list.Settle(2.f);
    CHECK(list.drawn.scrolls[0].shownY == 300.f);
    // Back up past the top: the same the other way.
    list.Frame(List::At(200, 150, false, false, 9.f));
    CHECK(list.Position() == 0.f);
    list.Settle(2.f);
    CHECK(list.drawn.scrolls[0].shownY == 0.f);

    // Jump, and Stop at its ends: there at once, never past.
    List plain(10, Fields({ { "movement", "Jump" }, { "ends", "Stop" } }));
    plain.Frame(List::At(200, 150, false, false, -1.f));
    CHECK(plain.drawn.scrolls[0].shownY == 120.f);
    plain.Frame(List::At(200, 150, false, false, -9.f));
    CHECK(plain.drawn.scrolls[0].shownY == 300.f);
    plain.Frame(List::At(200, 150));
    CHECK(plain.drawn.scrolls[0].shownY == 300.f);
}

TEST_CASE("Scroll View: its bar's handle dragged, the bar pressed beside it; rows cut away can't be clicked")
{
    List list(10);
    const UiScrollBar bar = list.drawn.scrolls[0].bars.down;
    REQUIRE(bar.shown);
    const float x = bar.handle.x + 2.f;
    // Taken by its middle and pulled down 40 pixels of a track with (194 - 77.6) to move in.
    const float middle = bar.handle.y + bar.handle.height * 0.5f;
    list.Frame(List::At(x, middle, true, true));
    CHECK(list.ui.ScrollHeld() == list.Named("list").id());
    CHECK(list.Position() == doctest::Approx(0.f));
    list.Frame(List::At(x, middle + 40.f, true));
    const float expected = 40.f / (bar.track.height - bar.handle.height) * 300.f;
    CHECK(list.Position() == doctest::Approx(expected).epsilon(0.01));
    CHECK(list.drawn.scrolls[0].shownY == doctest::Approx(std::round(expected)));   // under the hand: no glide
    // The pointer off to the side, still held: still dragging. Let go: done.
    list.Frame(List::At(900.f, 2000.f, true));
    CHECK(list.Position() == 300.f);
    list.Frame(List::At(900.f, 2000.f, false));
    CHECK(list.ui.ScrollHeld() == 0);
    // Pressing the bar above the handle: the handle's middle comes to the pointer.
    list.Frame(List::At(x, bar.track.y + 1.f, true, true));
    CHECK(list.Position() == 0.f);
    list.Frame(List::At(x, bar.track.y + 1.f, false));

    // A row scrolled out above the view can't be hovered where it would have been; one in sight can.
    list.Frame(List::At(200, 150, false, false, -1.f));
    list.Settle();
    REQUIRE(list.Box("row0").y == -20.f);
    list.Frame(List::At(200, 90));   // over row1's box (30 to 80)? No: above the view, cut away
    CHECK(list.ui.Hovered() == 0);
    list.Frame(List::At(200, 150));  // row3 (130 to 180)
    CHECK(list.ui.Hovered() == list.Named("row3").id());
}

TEST_CASE("Scroll View: focus moving to a row out of sight scrolls it into view; the stick and the page keys scroll")
{
    List list(10);
    UiNavigation down;
    down.y = 1;
    list.Frame(UiPointer(), down);   // shows focus, on row0
    CHECK(list.ui.Focused() == list.Named("row0").id());
    for (int i = 0; i < 4; ++i)
    {
        list.Frame(UiPointer(), down);
        list.Settle(0.5f);
    }
    // On row4 (200 to 250 of the contents): scrolled so it shows, with a little room under it.
    CHECK(list.ui.Focused() == list.Named("row4").id());
    CHECK(list.Position() == doctest::Approx(58.f));
    CHECK(list.Box("row4").y + 50.f <= 300.f);
    // Back up to row0: scrolled back to the top.
    UiNavigation up;
    up.y = -1;
    for (int i = 0; i < 4; ++i)
    {
        list.Frame(UiPointer(), up);
        list.Settle(0.5f);
    }
    CHECK(list.ui.Focused() == list.Named("row0").id());
    CHECK(list.Position() == 0.f);

    // Page Down: most of a view (180 of 200). End, Home: all the way. The right stick: by its push.
    UiNavigation page;
    page.page = 1;
    list.Frame(UiPointer(), page);
    CHECK(list.Position() == doctest::Approx(180.f));
    page.page = 2;
    list.Frame(UiPointer(), page);
    CHECK(list.Position() == 300.f);
    page.page = -2;
    list.Frame(UiPointer(), page);
    CHECK(list.Position() == 0.f);
    UiNavigation stick;
    stick.scrollY = 0.5f;
    list.Frame(UiPointer(), stick, 0.1f);
    CHECK(list.Position() == doctest::Approx(0.5f * kUiScrollStickSpeed * 0.1f));
}

TEST_CASE("Scroll View inside a Scroll View: cut to where both show; the wheel scrolls the inner one under the pointer")
{
    // In the list, after two rows: an inner view 280 x 100 with a 400-tall block.
    List list(2, Json::Value(Json::objectValue),
        { Entity("inner", "list", { Rect(0, 0, 280, 150, "Column"), With("Panel#p"), With("ScrollView#v2") }),
            Entity("block", "inner", { Rect(0, 0, 200, 400), With("Panel#p") }) });
    REQUIRE(list.drawn.scrolls.size() == 2);
    CHECK(list.drawn.scrolls[1].entity == list.Named("inner").id());
    // The inner view sits at 200 to 350; the outer shows 100 to 300: the block is cut to 200..300.
    for (const UiDrawQuad& q : list.drawn.quads)
        if (q.entity == list.Named("block").id())
        {
            CHECK(q.clipY0 == 200.f);
            CHECK(q.clipY1 == 300.f);
        }
    list.Frame(List::At(150, 250, false, false, -1.f));
    CHECK(list.Named("inner").get<ScrollView>().positionY == 120.f);
    CHECK(list.Position() == 0.f);
    // Over the outer's own rows: the outer one.
    list.Frame(List::At(150, 120, false, false, -1.f));
    CHECK(list.Position() == 50.f);   // (all it has: 250 of contents in 200)
}

TEST_CASE("A direction held steps again after a moment, then steadily; let go, or pressed afresh, it starts over")
{
    List list(10);
    UiNavigation press;
    press.y = 1, press.heldY = 1;
    UiNavigation held;
    held.heldY = 1;
    list.Frame(UiPointer(), press);   // shows focus, on row0
    CHECK(list.ui.Focused() == list.Named("row0").id());
    // Held, but not yet for the delay: still there.
    for (int i = 0; i < 20; ++i)
        list.Frame(UiPointer(), held);   // 0.33 s
    CHECK(list.ui.Focused() == list.Named("row0").id());
    // Past the delay: a step, then one every tenth of a second.
    for (int i = 0; i < 6; ++i)
        list.Frame(UiPointer(), held);   // 0.43 s
    CHECK(list.ui.Focused() == list.Named("row1").id());
    for (int i = 0; i < 18; ++i)
        list.Frame(UiPointer(), held);   // 0.3 s more
    CHECK(list.ui.Focused() == list.Named("row4").id());
    CHECK(list.Position() > 0.f);        // (and the list follows)
    // Let go: nothing more.
    for (int i = 0; i < 60; ++i)
        list.Frame(UiPointer());
    CHECK(list.ui.Focused() == list.Named("row4").id());
    // Held to the end of the list: it stops on the last row.
    list.Frame(UiPointer(), press);
    for (int i = 0; i < 240; ++i)
        list.Frame(UiPointer(), held);
    CHECK(list.ui.Focused() == list.Named("row9").id());
    // A long frame steps once, not many times.
    UiNavigation up;
    up.y = -1, up.heldY = -1;
    UiNavigation upHeld;
    upHeld.heldY = -1;
    list.Frame(UiPointer(), up);
    CHECK(list.ui.Focused() == list.Named("row8").id());
    list.Frame(UiPointer(), upHeld, 5.f);
    CHECK(list.ui.Focused() == list.Named("row7").id());
}

// RayEngine - UI that follows a place in the world (U6a): the projection (ui/UiScene's UiProject)
// and an element with a Follow in World moved to where its place shows, kept at the edge, hidden or
// faded (CollectUi).
// Copyright (c) 2026 RayEngine contributors.

#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "ui/UiScene.h"

#include <doctest/doctest.h>
#include <algorithm>

using namespace ray;
using namespace donut::math;

namespace
{
    // A camera at the origin looking along +Z, up +Y; 90 degrees upright (tan of half: 1).
    UiWorldView Camera()
    {
        UiWorldView view;
        view.valid = true;
        view.forward = float3(0.f, 0.f, 1.f);
        view.up = float3(0.f, 1.f, 0.f);
        view.right = normalize(cross(view.forward, view.up));
        view.up = cross(view.right, view.forward);
        view.tanHalfFovY = 1.f;
        return view;
    }

    // A Screen (1920 x 1080: a point a pixel) with one element 100 x 40 at (10, 10) that has a Panel, a
    // Follow in World with `fields`, and a child 20 x 20 at its top-left; and a "thing" in the world.
    struct Tagged
    {
        SceneWorld world;
        SceneDocument document{ world };
        UiDrawList drawn;
        flecs::entity thing;
        explicit Tagged(Json::Value fields)
        {
            PrefabFileData prefab;
            auto entity = [](const char* id, const char* parent, std::vector<ComponentData> components) {
                PrefabEntityData e;
                e.id = id, e.name = id, e.parent = parent, e.components = std::move(components);
                return e;
            };
            ComponentData rect{ "UiRect#r1" };
            rect.fields["x"] = 10.0, rect.fields["y"] = 10.0, rect.fields["width"] = 100.0, rect.fields["height"] = 40.0;
            ComponentData small{ "UiRect#r2" };
            small.fields["width"] = 20.0, small.fields["height"] = 20.0;
            ComponentData follow{ "UiFollow#f1" };
            follow.fields = fields;
            prefab.entities.push_back(entity("s0000000", "", { ComponentData{ "Screen#s1" } }));
            prefab.entities.push_back(entity("tag00000", "s0000000", { rect, ComponentData{ "Panel#p1" }, follow }));
            prefab.entities.push_back(entity("dot00000", "tag00000", { small, ComponentData{ "Panel#p2" } }));
            const Guid guid = Guid::Generate();
            document.SetPrefab(guid, "Tag.prefab", prefab);
            document.AddInstance(guid, float3(0.f));
            PrefabFileData plain;
            plain.entities.push_back(entity("a0b0c0d0", "", {}));
            const Guid thingGuid = Guid::Generate();
            document.SetPrefab(thingGuid, "Thing.prefab", plain);
            thing = document.AddInstance(thingGuid, float3(0.f, 0.f, 10.f));
            world.UpdateTransforms();
        }
        void Draw(const UiWorldView& view) { CollectUi(document, world, 1920.f, 1080.f, nullptr, drawn, {}, view); }
        UiBox Tag() const { return drawn.boxes.at(0).second; }
        UiBox Dot() const { return drawn.boxes.at(1).second; }
    };

    Json::Value At(float x, float y, float z, std::initializer_list<std::pair<const char*, Json::Value>> more = {})
    {
        Json::Value fields(Json::objectValue);
        fields["position"] = Json::Value(Json::arrayValue);
        fields["position"].append(x), fields["position"].append(y), fields["position"].append(z);
        for (const auto& [name, value] : more)
            fields[name] = value;
        return fields;
    }
}

TEST_CASE("A place in the world to a place in the picture: the middle, the sides, behind the camera")
{
    const UiWorldView view = Camera();
    float u = 0.f, v = 0.f, depth = 0.f;
    CHECK(UiProject(view, float3(0.f, 0.f, 10.f), 16.f / 9.f, u, v, depth));
    CHECK(u == doctest::Approx(0.5f));
    CHECK(v == doctest::Approx(0.5f));
    CHECK(depth == doctest::Approx(10.f));
    // 10 up at 10 away, 90 degrees upright: the top edge. To the camera's right: right of the middle.
    CHECK(UiProject(view, float3(0.f, 10.f, 10.f), 16.f / 9.f, u, v, depth));
    CHECK(v == doctest::Approx(0.f));
    const float3 toRight = view.right * 5.f + float3(0.f, 0.f, 10.f);
    CHECK(UiProject(view, toRight, 16.f / 9.f, u, v, depth));
    CHECK(u == doctest::Approx(0.5f + 0.5f * 5.f / (10.f * 16.f / 9.f)));
    CHECK(v == doctest::Approx(0.5f));
    // Behind: not in front, and far out on the side to turn towards (straight behind: below).
    CHECK_FALSE(UiProject(view, view.right * 5.f - float3(0.f, 0.f, 10.f), 16.f / 9.f, u, v, depth));
    CHECK(u > 10.f);
    CHECK_FALSE(UiProject(view, float3(0.f, 0.f, -10.f), 16.f / 9.f, u, v, depth));
    CHECK(v > 10.f);
}

TEST_CASE("Follow in World and the UI's controls can be added from the Inspector's Add Component, under the names it shows")
{
    for (const char* name : { "Label", "Button", "Toggle", "Slider", "ProgressBar", "ScrollView", "UiList", "UiFollow", "TextField" })
    {
        const ValueType* type = FindValueType(name);
        REQUIRE_MESSAGE(type, name);
        bool listed = false;
        for (const auto& [addable, label] : AddableComponents())
            if (addable == name)
            {
                listed = true;
                CHECK_MESSAGE(label == type->label, name);
            }
        CHECK_MESSAGE(listed, name);
    }
}

TEST_CASE("Follow in World: the element and what is under it move to where the place shows, by its pivot; no camera, they stay")
{
    // Straight ahead: the middle of the picture (960, 540). Sitting on its bottom.
    Tagged t(At(0.f, 0.f, 10.f));
    t.Draw(UiWorldView());   // no camera (the UI view): as laid out
    CHECK(t.Tag().x == 10.f);
    CHECK(t.Tag().y == 10.f);
    t.Draw(Camera());
    CHECK(t.Tag().x == 910.f);   // its middle at 960
    CHECK(t.Tag().y == 500.f);   // its bottom at 540
    CHECK(t.Tag().width == 100.f);
    CHECK(t.Dot().x == 910.f);   // its child with it
    CHECK(t.Dot().y == 500.f);
    REQUIRE(t.drawn.quads.size() == 2);
    CHECK(t.drawn.quads[0].x0 == 910.f);

    Tagged centre(At(0.f, 0.f, 10.f, { { "pivot", "Centre" } }));
    centre.Draw(Camera());
    CHECK(centre.Tag().y == 520.f);
    Tagged top(At(0.f, 0.f, 10.f, { { "pivot", "Top" } }));
    top.Draw(Camera());
    CHECK(top.Tag().y == 540.f);

    // An Offset of 5 up at 10 away: a quarter of the picture's height higher.
    Json::Value fields = At(0.f, 0.f, 10.f);
    fields["offset"] = Json::Value(Json::arrayValue);
    fields["offset"].append(0.0), fields["offset"].append(5.0), fields["offset"].append(0.0);
    Tagged lifted(fields);
    lifted.Draw(Camera());
    CHECK(lifted.Tag().y + 40.f == doctest::Approx(270.f));
}

TEST_CASE("Follow in World: an object followed, as it moves; gone, the element hides")
{
    Tagged t{ Json::Value(Json::objectValue) };
    // Its Follows set to the thing, by its address.
    t.Draw(Camera());
    const flecs::entity tag(t.world.World(), t.drawn.boxes.at(0).first);
    Json::Value follow = *CurrentValues(tag, UiFollowType());
    follow["target"] = t.document.ReferenceTo(tag, t.thing);
    UiFollowType().set(tag, follow, true);
    t.Draw(Camera());
    CHECK(t.Tag().x == 910.f);   // the thing is at (0, 0, 10)
    CHECK(t.drawn.quads.size() == 2);
    // The thing moved up 5: followed.
    SceneDocument::Placement placement = t.document.GetPlacement(t.thing);
    placement.position = float3(0.f, 5.f, 10.f);
    t.document.SetPlacement(t.thing, placement);
    t.world.UpdateTransforms();
    t.Draw(Camera());
    CHECK(t.Tag().y + 40.f == doctest::Approx(270.f));
    // The thing removed: nothing drawn, nothing to click.
    t.document.RemoveInstance(t.thing);
    t.Draw(Camera());
    CHECK(t.drawn.quads.empty());
    REQUIRE(t.drawn.clips.size() == 2);
    CHECK(t.drawn.clips[0].width == 0.f);
    CHECK(t.drawn.clips[1].width == 0.f);
}

TEST_CASE("Follow in World: out of the picture it hides, or waits at the edge; too far it fades and hides")
{
    // Far to the right and behind: hidden by default.
    Tagged hidden(At(500.f, 0.f, 10.f));
    hidden.Draw(Camera());
    CHECK(hidden.drawn.quads.empty());
    Tagged behind(At(0.f, 0.f, -10.f));
    behind.Draw(Camera());
    CHECK(behind.drawn.quads.empty());

    // Kept at the edge, 40 points in: its whole box inside the picture, on the place's side.
    const float3 right = Camera().right * 500.f + float3(0.f, 0.f, 10.f);   // far to the camera's right
    Tagged kept(At(right.x, right.y, right.z, { { "offScreen", "Stay at the Edge" } }));
    kept.Draw(Camera());
    REQUIRE(kept.drawn.quads.size() == 2);
    CHECK(kept.Tag().x + 100.f == doctest::Approx(1880.f));
    CHECK(kept.Tag().y + 20.f == doctest::Approx(540.f));   // level with the middle: the place is at the camera's height
    // Straight behind: at the bottom edge.
    Tagged back(At(0.f, 0.f, -10.f, { { "offScreen", "Stay at the Edge" } }));
    back.Draw(Camera());
    REQUIRE(back.drawn.quads.size() == 2);
    CHECK(back.Tag().y + 40.f == doctest::Approx(1040.f));
    CHECK(back.Tag().x + 50.f == doctest::Approx(960.f));

    // Hide Beyond 20 m, fading over the last 5: whole at 10, half at 17.5, gone at 25.
    auto opacityAt = [](float distance) {
        Tagged t(At(0.f, 0.f, distance, { { "maxDistance", 20.0 }, { "fadeDistance", 5.0 } }));
        t.Draw(Camera());
        return t.drawn.quads.empty() ? 0.f : t.drawn.quads[0].colour[3];
    };
    const float whole = opacityAt(10.f);
    CHECK(whole > 0.f);
    CHECK(opacityAt(17.5f) == doctest::Approx(whole * 0.5f));
    CHECK(opacityAt(25.f) == 0.f);
}

TEST_CASE("Add Component: every component offered is in one of its groups, in the menu's order (2026-11-16)")
{
    const std::vector<std::string>& groups = AddComponentGroups();
    REQUIRE(groups == std::vector<std::string>{ "Rendering", "Lights", "Atmosphere", "Environment", "Effects", "Post Processing", "Audio", "Physics",
                          "Animation", "UI", "Gameplay", "Project" });
    for (const auto& [type, label] : AddableComponents())
    {
        CAPTURE(type);
        const std::string group = AddComponentGroupOf(type);
        CHECK(std::find(groups.begin(), groups.end(), group) != groups.end());   // (a new one gets a group)
    }
    CHECK(AddComponentGroupOf("Character") == "Physics");
    CHECK(AddComponentGroupOf("Camera") == "Rendering");
    CHECK(AddComponentGroupOf("SoundSource") == "Audio");
    CHECK(AddComponentGroupOf("PostShader") == "Post Processing");
    CHECK(AddComponentGroupOf("UiFollow") == "UI");
    CHECK(AddComponentGroupOf("NotAComponent").empty());
}

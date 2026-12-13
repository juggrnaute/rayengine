// RayEngine - Screens that show on a texture (U6c): which Screens a draw list gathers (the picture's,
// a texture's, or all of them), laid out at the texture's size, and when one is drawn again.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "ui/UiScene.h"

#include <doctest/doctest.h>

using namespace ray;

namespace
{
    const std::string kTv = "aaaabbbbccccddddeeeeffff00001111";
    const std::string kSign = "99998888777766665555444433332222";

    // Three Screens, each with one Panel filling it: a HUD on the picture, one on the texture kTv, and
    // one set to a texture with none chosen.
    struct Screens
    {
        SceneWorld world;
        SceneDocument document{ world };
        std::vector<flecs::entity_t> panels;   // the HUD's, the TV's, the unset one's
        Screens()
        {
            auto screen = [&](const char* id, const char* panelId, Json::Value fields) {
                PrefabFileData prefab;
                PrefabEntityData top;
                top.id = id, top.name = id;
                ComponentData s{ "Screen#s1" };
                s.fields = fields;
                top.components = { s };
                PrefabEntityData panel;
                panel.id = panelId, panel.name = panelId, panel.parent = id;
                ComponentData rect{ "UiRect#r1" };
                rect.fields["pinX"] = "Stretch", rect.fields["pinY"] = "Stretch";
                panel.components = { rect, ComponentData{ "Panel#p1" } };
                prefab.entities = { top, panel };
                const Guid guid = Guid::Generate();
                document.SetPrefab(guid, std::string(id) + ".prefab", prefab);
                const flecs::entity line = document.AddInstance(guid, donut::math::float3(0.f));
                panels.push_back(document.Find(document.AddressOf(line) + "/" + panelId).id());
            };
            screen("hud00000", "hudpanel", Json::Value(Json::objectValue));
            Json::Value tv(Json::objectValue);
            tv["showsOn"] = "A Texture", tv["texture"] = kTv;
            screen("tv000000", "tvpanel0", tv);
            Json::Value unset(Json::objectValue);
            unset["showsOn"] = "A Texture";
            screen("unset000", "unsetpan", unset);
        }
        // Which panels a list drawn for `onTexture` holds, as "HUD", "TV", "unset".
        std::vector<std::string> Shown(const std::string* onTexture, float width = 1920.f, float height = 1080.f, UiDrawList* list = nullptr)
        {
            UiDrawList drawn;
            CollectUi(document, world, width, height, nullptr, drawn, {}, {}, onTexture);
            std::vector<std::string> names;
            for (const UiDrawQuad& q : drawn.quads)
                names.push_back(q.entity == panels[0] ? "HUD" : q.entity == panels[1] ? "TV" : q.entity == panels[2] ? "unset" : "?");
            if (list)
                *list = drawn;
            return names;
        }
    };
}

TEST_CASE("A draw list gathers the Screens that show where it is drawn: the picture's, one texture's, or all of them")
{
    Screens s;
    const std::string picture;
    CHECK(s.Shown(nullptr) == std::vector<std::string>{ "HUD", "TV", "unset" });   // the UI view: all, to be edited
    CHECK(s.Shown(&picture) == std::vector<std::string>{ "HUD" });
    CHECK(s.Shown(&kTv) == std::vector<std::string>{ "TV" });
    CHECK(s.Shown(&kSign).empty());   // a texture no Screen shows on
    // Laid out at the texture's size: still 1080 points tall, so 576 pixels is 576/1080 of a pixel a point.
    UiDrawList onTv;
    s.Shown(&kTv, 1024.f, 576.f, &onTv);
    CHECK(onTv.pixelsPerPoint == doctest::Approx(576.f / 1080.f));
    REQUIRE(onTv.quads.size() == 1);
    CHECK(onTv.quads[0].x1 == doctest::Approx(1024.f));
    CHECK(onTv.quads[0].y1 == doctest::Approx(576.f));
}

TEST_CASE("A Screen on a texture: its settings read from a file's fields, with their defaults")
{
    Screens s;
    size_t onTexture = 0;
    s.world.World().each([&](const Screen& screen) {
        if (screen.showsOn != 1 || screen.texture != kTv)
            return;
        ++onTexture;
        CHECK(screen.textureWidth == 1024);
        CHECK(screen.textureHeight == 576);
        CHECK(screen.redraw == 0);
        CHECK(screen.redrawRate == 10.f);
    });
    CHECK(onTexture == 1);
    CHECK(FindValueField(*FindValueType("Screen"), "showsOn") != nullptr);
}

TEST_CASE("When a Screen on a texture is drawn again: the first time; when it changes; every frame; so many times a second")
{
    // Never drawn yet: always.
    CHECK(UiTextureDue(0, 10.f, false, -1.0));
    // When It Changes.
    CHECK_FALSE(UiTextureDue(0, 10.f, false, 5.0));
    CHECK(UiTextureDue(0, 10.f, true, 0.001));
    // Every Frame.
    CHECK(UiTextureDue(1, 10.f, false, 0.001));
    // So Many Times a Second (10: a tenth of a second apart), and only if it changed.
    CHECK_FALSE(UiTextureDue(2, 10.f, true, 0.05));
    CHECK(UiTextureDue(2, 10.f, true, 0.11));
    CHECK_FALSE(UiTextureDue(2, 10.f, false, 5.0));
    CHECK(UiTextureDue(2, 0.f, true, 11.0));   // (a rate of nothing: once in ten seconds, not never)
}

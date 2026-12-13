// RayEngine - tests: the game UI's Theme (scene/Theme, U4b): its file, and UI fields linked to its
// values, given them wherever they're set, and again when the Theme changes.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "scene/Theme.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"

#include <doctest/doctest.h>

using namespace ray;

namespace
{
    Json::Value Colour(double r, double g, double b)
    {
        Json::Value c(Json::arrayValue);
        c.append(r), c.append(g), c.append(b);
        return c;
    }

    // A loader serving one Theme from memory, as the editor serves the asset's file.
    struct OneTheme
    {
        Guid guid = Guid::Generate();
        ThemeData data;
        explicit OneTheme(ThemeData d) : data(std::move(d))
        {
            SetThemeLoader([this](const Guid& theme, ThemeData& out) {
                if (theme != guid)
                    return false;
                out = data;
                return true;
            });
        }
        ~OneTheme() { SetThemeLoader({}); }
        std::string Link(const std::string& id) const { return MakeThemeLink(guid, id); }
    };
}

TEST_CASE("Theme files: values read back as written; a new value's name and id are its own")
{
    ThemeData theme = StarterTheme();
    ThemeData read;
    std::string error;
    REQUIRE(ParseTheme(FormatTheme(theme), read, error));
    REQUIRE(read.values.size() == theme.values.size());
    for (size_t i = 0; i < theme.values.size(); ++i)
    {
        CHECK(read.values[i].id == theme.values[i].id);
        CHECK(read.values[i].name == theme.values[i].name);
        CHECK(read.values[i].kind == theme.values[i].kind);
        CHECK(read.values[i].value == theme.values[i].value);
    }
    const ThemeValue& a = read.Add(ThemeKind::Colour);
    const std::string aId = a.id;
    const ThemeValue& b = read.Add(ThemeKind::Colour);
    CHECK(read.Find(aId)->name == "Colour");
    CHECK(b.name == "Colour 2");
    CHECK(b.id != aId);
    CHECK(b.id.size() == 8);

    // A bad value is left out, the rest kept.
    ThemeData partial;
    CHECK(ParseTheme(R"({"values": [{"id": "a", "name": "A", "kind": "colour", "value": 3},
                                    {"id": "b", "name": "B", "kind": "number", "value": 3}]})", partial, error));
    CHECK(partial.values.size() == 1);
    CHECK_FALSE(error.empty());
}

TEST_CASE("Theme links: only the UI's colours, numbers and fonts; a link is \"<theme>/<id>\" or \"\"")
{
    const ValueType& panel = *FindValueType("Panel");
    CHECK(ThemableType(panel));
    CHECK_FALSE(ThemableType(*FindValueType("PointLight")));
    std::string error;
    CHECK(CheckValueField(panel, "colour@theme", Json::Value("0123456789abcdef0123456789abcdef/accent00"), error));
    CHECK(CheckValueField(panel, "colour@theme", Json::Value(""), error));
    CHECK_FALSE(CheckValueField(panel, "colour@theme", Json::Value(3), error));
    CHECK_FALSE(CheckValueField(panel, "nothing@theme", Json::Value(""), error));
    Guid guid;
    std::string id;
    CHECK(ParseThemeLink(MakeThemeLink(Guid::Generate(), "abc"), guid, id));
    CHECK(id == "abc");
    CHECK_FALSE(ParseThemeLink("", guid, id));
}

TEST_CASE("Theme links: a prefab's Panel linked to Accent takes it; changing the Theme changes every copy; an instance can unlink")
{
    ThemeData data = StarterTheme();
    OneTheme theme(data);
    SceneWorld world;
    SceneDocument document(world);

    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "root0000";
    root.name = "Button";
    ComponentData panelData{ "Panel#p1" };
    panelData.fields["colour"] = Colour(0, 0, 0);
    panelData.fields["colour@theme"] = theme.Link("accent00");
    panelData.fields["opacity@theme"] = theme.Link("titlesiz");   // (48: kept to Opacity's 0 to 1)
    panelData.fields["cornerRadius"] = 3.0;
    panelData.fields["cornerRadius@theme"] = theme.Link("gone0000");   // (no such value: its own kept)
    root.components.push_back(panelData);
    prefab.entities.push_back(root);
    const Guid prefabGuid = Guid::Generate();
    document.SetPrefab(prefabGuid, "Button.prefab", prefab);
    const flecs::entity a = document.AddInstance(prefabGuid, donut::math::float3(0.f));
    const flecs::entity b = document.AddInstance(prefabGuid, donut::math::float3(1.f));

    auto colourOf = [](flecs::entity e) { return e.get<Panel>().colour; };
    CHECK(colourOf(a).x == doctest::Approx(0.25f));
    CHECK(colourOf(a).z == doctest::Approx(0.85f));
    CHECK(a.get<Panel>().opacity == doctest::Approx(1.f));
    CHECK(a.get<Panel>().cornerRadius == doctest::Approx(3.f));

    // b overrides another field of the Panel: the link still holds for it.
    std::string error;
    REQUIRE(document.SetOverride(b, "Panel#p1", "shadowSize", 4.0, error));
    CHECK(colourOf(b).x == doctest::Approx(0.25f));

    // Accent changes: every copy follows, once told.
    theme.data.values[0].value = Colour(1, 0, 0);
    ForgetTheme(theme.guid);
    document.ReapplyThemes();
    CHECK(colourOf(a).x == doctest::Approx(1.f));
    CHECK(colourOf(a).z == doctest::Approx(0.f));
    CHECK(colourOf(b).x == doctest::Approx(1.f));

    // b unlinks its colour and sets its own; a keeps the link.
    REQUIRE(document.SetOverride(b, "Panel#p1", "colour@theme", "", error));
    REQUIRE(document.SetOverride(b, "Panel#p1", "colour", Colour(0, 1, 0), error));
    CHECK(colourOf(b).y == doctest::Approx(1.f));
    CHECK(colourOf(a).x == doctest::Approx(1.f));

    // An instance links a field its prefab doesn't.
    REQUIRE(document.SetOverride(a, "Panel#p1", "borderColour@theme", theme.Link("text0000"), error));
    CHECK(a.get<Panel>().borderColour.y == doctest::Approx(1.f));
}

TEST_CASE("Theme roles: the starter Theme is exactly what Create > UI makes, so choosing it on a new control changes nothing")
{
    const ThemeData starter = StarterTheme();
    // Each kind of object Create > UI makes, its components and the fields Create sets on them.
    struct Made
    {
        ThemeObject object;
        std::vector<std::pair<std::string, Json::Value>> components;   // type, fields Create sets
    };
    const std::vector<Made> made = {
        { ThemeObject::Button, { { "Panel", UiCreatedPanel("Button") }, { "Button", Json::Value(Json::objectValue) }, { "Label", UiCreatedButtonWords() } } },
        { ThemeObject::Toggle, { { "Panel", UiCreatedPanel("Toggle") }, { "Toggle", Json::Value(Json::objectValue) } } },
        { ThemeObject::Slider, { { "Slider", Json::Value(Json::objectValue) } } },
        { ThemeObject::ProgressBar, { { "Panel", UiCreatedPanel("ProgressBar") }, { "ProgressBar", Json::Value(Json::objectValue) } } },
        { ThemeObject::Plain, { { "Panel", Json::Value(Json::objectValue) } } },
        { ThemeObject::Plain, { { "Label", Json::Value(Json::objectValue) } } },
    };
    int roles = 0;
    for (const Made& m : made)
        for (const auto& [name, set] : m.components)
        {
            const ValueType& type = *FindValueType(name);
            const Json::Value fields = WithDefaults(type, set);
            for (const ValueField& field : type.fields)
                if (const char* role = ThemeRoleOf(type, field, m.object))
                {
                    ++roles;
                    CHECK(ThemableField(field));
                    const ThemeValue* value = starter.Find(role);
                    REQUIRE_MESSAGE(value, name, ".", field.name, " -> ", role);
                    CHECK(ThemeKindFits(value->kind, field));
                    const Json::Value& own = fields[field.name];
                    if (value->kind == ThemeKind::Colour)
                        for (int i = 0; i < 3; ++i)
                            CHECK_MESSAGE(own[i].asDouble() == doctest::Approx(value->value[i].asDouble()).epsilon(1e-6), name, ".", field.name);
                    else if (value->kind == ThemeKind::Number)
                        CHECK_MESSAGE(own.asDouble() == doctest::Approx(value->value.asDouble()), name, ".", field.name);
                    else
                        CHECK_MESSAGE(own.asString() == value->value.asString(), name, ".", field.name);
                }
        }
    CHECK(roles > 15);
    // A plain Panel stays square: Corners are the controls'.
    CHECK(ThemeRoleOf(*FindValueType("Panel"), *FindValueField(*FindValueType("Panel"), "cornerRadius"), ThemeObject::Plain) == nullptr);
    CHECK(ThemeObjectOf({ "UiRect", "Panel", "Button", "Label" }) == ThemeObject::Button);
}

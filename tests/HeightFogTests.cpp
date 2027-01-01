// RayEngine - value components, with Height Fog (the fog spike, F1): on a prefab and inherited by
// its instances, overridden, reverted, removed and restored, added to an instance (a Group),
// checked, saved and read back, shown by the Inspector's reflection, and a drag of a number as one
// undo step.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <limits>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <random>
#include "render/Zeroed.h"
#include "editor/Commands.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneFiles.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kFogPrefab = Guid::Parse("f0f0f0f0a1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData FogPrefab()
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "e1f04c2a";
        root.name = "Fog";
        ComponentData fog{ "HeightFog#0f0f" };
        fog.fields["attenuationDistance"] = 20.0;
        fog.fields["baseHeight"] = 1.0;
        fog.fields["albedo"] = Json::Value(Json::arrayValue);
        for (float c : { 0.8f, 0.9f, 1.f })
            fog.fields["albedo"].append(c);
        root.components.push_back(fog);
        prefab.entities.push_back(root);
        return prefab;
    }

    struct Fixture
    {
        SceneWorld world;
        SceneDocument document{ world };
        EditorScene scene{ world, document };
        CommandHistory history;
        Fixture() { document.SetPrefab(kFogPrefab, "Fog.prefab", FogPrefab()); }
    };

    const HeightFog* FogOf(flecs::entity entity) { return entity.try_get<HeightFog>(); }
}

TEST_CASE("Value components: Height Fog's fields have defaults, are checked, and unknown fields are kept")
{
    const ValueType* fog = FindValueType("HeightFog");
    REQUIRE(fog);
    CHECK(std::string(fog->label) == "Fog");   // (2026-10-14; "HeightFog" in files)
    Json::Value fields(Json::objectValue);
    fields["baseHeight"] = 3.0;
    fields["anisotropy"] = "lots";     // wrong kind: its default
    fields["fromTheFuture"] = 7;       // a newer engine's: kept
    const Json::Value full = WithDefaults(*fog, fields);
    CHECK(full["baseHeight"].asFloat() == 3.f);
    CHECK(full["anisotropy"].asFloat() == doctest::Approx(0.6f));
    CHECK(full["enabled"].asBool());
    CHECK(full["albedo"].size() == 3);
    CHECK(full["fromTheFuture"].asInt() == 7);
    std::string error;
    CHECK(CheckValueField(*fog, "attenuationDistance", 5.0, error));
    CHECK_FALSE(CheckValueField(*fog, "attenuationDistance", "far", error));
    CHECK_FALSE(CheckValueField(*fog, "albedo", 1.0, error));
    CHECK_FALSE(CheckValueField(*fog, "enabled", 1.0, error));
    CHECK_FALSE(CheckValueField(*fog, "density", 1.0, error));
    // Out of range numbers are clamped when used.
    fields["anisotropy"] = 5.0;
    CHECK(NumberField(*fog, fields, "anisotropy") == doctest::Approx(0.95f));
}

TEST_CASE("Height Fog on a prefab: instances inherit it; an override, a revert, remove and restore")
{
    Fixture f;
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    const flecs::entity b = f.document.AddInstance(kFogPrefab, float3(5.f, 0.f, 0.f));
    REQUIRE(FogOf(a));
    CHECK(FogOf(a)->attenuationDistance == doctest::Approx(20.f));
    CHECK(FogOf(a)->baseHeight == doctest::Approx(1.f));
    CHECK(FogOf(a)->maximumHeight == doctest::Approx(50.f));   // a default (50 from 2026-10-18: the author)
    CHECK(FogOf(a)->albedo.x == doctest::Approx(0.8f));
    CHECK_FALSE(a.owns<HeightFog>());   // inherited, not copied

    std::string error;
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "attenuationDistance", 5.0, error));
    CHECK(FogOf(a)->attenuationDistance == doctest::Approx(5.f));
    CHECK(FogOf(a)->baseHeight == doctest::Approx(1.f));   // the rest from the prefab
    CHECK(FogOf(b)->attenuationDistance == doctest::Approx(20.f));
    CHECK_FALSE(f.document.SetOverride(a, "HeightFog#0f0f", "attenuationDistance", "thick", error));
    CHECK_FALSE(f.document.SetOverride(a, "HeightFog#0f0f", "albedo", 2.0, error));

    // The prefab changes: the override stays, the rest follows.
    PrefabFileData edited = FogPrefab();
    edited.entities[0].components[0].fields["baseHeight"] = 4.0;
    f.document.SetPrefab(kFogPrefab, "Fog.prefab", edited);
    CHECK(FogOf(a)->attenuationDistance == doctest::Approx(5.f));
    CHECK(FogOf(a)->baseHeight == doctest::Approx(4.f));
    CHECK(FogOf(b)->baseHeight == doctest::Approx(4.f));

    f.document.RevertOverride(a, "HeightFog#0f0f", "attenuationDistance");
    CHECK(FogOf(a)->attenuationDistance == doctest::Approx(20.f));
    CHECK_FALSE(a.owns<HeightFog>());

    // Removed on one instance: it's there but doesn't count.
    f.document.RemoveComponent(b, "HeightFog#0f0f");
    REQUIRE(FogOf(b));
    CHECK_FALSE(FogOf(b)->present);
    CHECK(FogOf(a)->present);
    CHECK(f.document.RestoreComponent(b, "HeightFog#0f0f"));
    CHECK(FogOf(b)->present);
}

TEST_CASE("Height Fog added to a Group: all its fields written out; edited; saved and read back")
{
    Fixture f;
    const flecs::entity group = f.document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(0.f), float3(0.f), float3(1.f), "", "Weather");
    CHECK_FALSE(FogOf(group));
    std::string error;
    const std::string id = f.document.AddComponent(group, "HeightFog", error);
    REQUIRE_FALSE(id.empty());
    REQUIRE(FogOf(group));
    CHECK(FogOf(group)->enabled);
    CHECK(FogOf(group)->attenuationDistance == doctest::Approx(200.f));
    const Json::Value added = SceneDocument::AddedComponents(group).at(id);
    CHECK(added.isMember("anisotropy"));   // every field, so the file shows what can be set
    CHECK(added.isMember("maxDistance"));
    CHECK(f.document.AddComponent(group, "HeightFog", error).empty());   // only one
    REQUIRE(f.document.SetOverride(group, id, "anisotropy", -0.3, error));
    CHECK(FogOf(group)->anisotropy == doctest::Approx(-0.3f));

    // Saved and loaded again: the same fog.
    const std::string text = FormatSceneFile(f.document.SaveScene());
    SceneFileData parsed;
    REQUIRE(ParseSceneFile(text, parsed, error));
    SceneWorld world2;
    SceneDocument document2(world2);
    document2.LoadScene(parsed);
    const flecs::entity again = document2.FindInstance(f.document.AddressOf(group));
    REQUIRE(again);
    REQUIRE(FogOf(again));
    CHECK(FogOf(again)->anisotropy == doctest::Approx(-0.3f));

    // Removed (an added one simply goes).
    f.document.RemoveComponent(group, id);
    CHECK_FALSE(FogOf(group));
}

TEST_CASE("Height Fog in the Inspector: its fields with their kinds, values, overrides and ranges")
{
    Fixture f;
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    std::string error;
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "enabled", false, error));
    const std::vector<ComponentView> view = InspectInstance(a, nullptr);
    REQUIRE(view.size() == 1);
    CHECK(view[0].label == "Fog");
    CHECK(view[0].overridden);
    const ValueType* fog = FindValueType("HeightFog");
    REQUIRE(view[0].fields.size() == fog->fields.size());
    for (const FieldView& field : view[0].fields)
    {
        REQUIRE(field.spec);
        if (field.name == "enabled")
        {
            CHECK(field.kind == FieldKind::Toggle);
            CHECK(field.overridden);
            CHECK(field.value == Json::Value(false));
            CHECK(field.prefabValue == Json::Value(true));
        }
        if (field.name == "albedo")
            CHECK(field.kind == FieldKind::Colour);
        if (field.name == "attenuationDistance")
        {
            CHECK(field.kind == FieldKind::Number);
            CHECK(field.value.asFloat() == doctest::Approx(20.f));
            CHECK(field.label == "Fog Attenuation Distance");
            CHECK(field.spec->min > 0.f);
        }
    }
    // Height Fog can be added from the Inspector's Add Component.
    bool listed = false;
    for (const auto& [type, label] : AddableComponents())
        listed = listed || type == "HeightFog";
    CHECK(listed);
}

TEST_CASE("Dragging a fog number: many overrides, one undo step back to the prefab's value")
{
    Fixture f;
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    const std::string id = f.document.AddressOf(a);
    for (double d : { 18.0, 15.0, 12.0 })
        REQUIRE(f.history.Execute(std::make_unique<OverrideCommand>(
                                      std::vector<OverrideCommand::Change>{ { id, "HeightFog#0f0f", "attenuationDistance", Json::Value(d) } },
                                      "Fog Attenuation Distance", 9),
            f.scene));
    f.history.EndGesture();
    CHECK(f.history.UndoCount() == 1);
    CHECK(FogOf(a)->attenuationDistance == doctest::Approx(12.f));
    REQUIRE(f.history.Undo(f.scene));
    CHECK(FogOf(f.document.FindInstance(id))->attenuationDistance == doctest::Approx(20.f));
    CHECK_FALSE(f.document.FindInstance(id).has<InstanceDetails>());
}

TEST_CASE("Height Fog in prefab mode: an override and an added fog fold into the prefab's file")
{
    Fixture f;
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    std::string error;
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "maximumHeight", 8.0, error));
    PrefabFileData folded;
    REQUIRE(f.document.FoldIntoPrefab(a, FogPrefab(), folded, error));
    REQUIRE(folded.Root());
    REQUIRE(folded.Root()->components.size() == 1);
    CHECK(folded.Root()->components[0].fields["maximumHeight"].asFloat() == doctest::Approx(8.f));
    CHECK(folded.Root()->components[0].fields["attenuationDistance"].asFloat() == doctest::Approx(20.f));

    // A Group's fog becomes a prefab's (an empty prefab gaining Height Fog in prefab mode).
    const flecs::entity group = f.document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(0.f));
    const std::string id = f.document.AddComponent(group, "HeightFog", error);
    REQUIRE_FALSE(id.empty());
    PrefabFileData empty;
    PrefabEntityData root;
    root.id = "aa11bb22";
    empty.entities.push_back(root);
    const Guid kEmpty = Guid::Parse("0123456789abcdef0123456789abcdef").value();
    f.document.SetPrefab(kEmpty, "Empty.prefab", empty);
    const flecs::entity e = f.document.AddInstance(kEmpty, float3(0.f));
    const std::string added = f.document.AddComponent(e, "HeightFog", error);
    REQUIRE_FALSE(added.empty());
    REQUIRE(f.document.FoldIntoPrefab(e, empty, folded, error));
    REQUIRE(folded.Root()->components.size() == 1);
    CHECK(folded.Root()->components[0].Type() == "HeightFog");
    CHECK(folded.Root()->components[0].fields.isMember("anisotropy"));
}

#include "FogParameters.h"

namespace
{
    // The optical depth by brute force: many small steps.
    float NumericDepth(const shader::FogConstants& fog, const float3& origin, const float3& dir, float distance)
    {
        const int steps = 200000;
        const float ds = distance / float(steps);
        double depth = 0.0;
        for (int i = 0; i < steps; ++i)
            depth += shader::FogDensityAt(fog, origin.y + dir.y * (float(i) + 0.5f) * ds) * ds;
        return float(depth);
    }
}

TEST_CASE("Fog math: the closed-form optical depth matches stepping through the fog, every way a ray can cross Base Height")
{
    shader::FogConstants fog = Zeroed<shader::FogConstants>();
    fog.enabled = 1;
    fog.density = 1.f / 20.f;     // see 20 m below the base
    fog.baseHeight = 2.f;
    fog.falloff = 4.f / 10.f;     // Maximum Height 12 m
    CHECK(shader::FogDensityAt(fog, 0.f) == doctest::Approx(0.05f));
    CHECK(shader::FogDensityAt(fog, 12.f) == doctest::Approx(0.05f * std::exp(-4.f)));

    struct Ray { float3 origin, dir; float distance; };
    const Ray rays[] = {
        { float3(0.f, 1.f, 0.f), float3(1.f, 0.f, 0.f), 30.f },                       // level, below
        { float3(0.f, 5.f, 0.f), float3(0.f, 0.f, 1.f), 30.f },                       // level, above
        { float3(0.f, 0.f, 0.f), normalize(float3(1.f, 0.5f, 0.f)), 40.f },           // up through the base
        { float3(0.f, 20.f, 0.f), normalize(float3(1.f, -0.7f, 0.f)), 40.f },         // down through the base
        { float3(0.f, 6.f, 0.f), normalize(float3(0.f, 1.f, 1.f)), 25.f },            // up, above
        { float3(0.f, 9.f, 0.f), normalize(float3(1.f, -0.2f, 0.f)), 10.f },          // down, staying above
        { float3(0.f, 1.f, 0.f), normalize(float3(0.f, -1.f, 0.3f)), 3.f },           // down, below
    };
    for (const Ray& r : rays)
    {
        const float closed = shader::FogOpticalDepth(fog, r.origin, r.dir, r.distance);
        const float numeric = NumericDepth(fog, r.origin, r.dir, r.distance);
        CHECK(closed == doctest::Approx(numeric).epsilon(0.002));
    }
    // 20 m below the base: transmittance e^-1.
    CHECK(shader::FogTransmittance(fog, float3(0.f, 1.f, 0.f), float3(1.f, 0.f, 0.f), 20.f) == doctest::Approx(std::exp(-1.f)));
    fog.enabled = 0;
    CHECK(shader::FogTransmittance(fog, float3(0.f), float3(1.f, 0.f, 0.f), 100.f) == doctest::Approx(1.f));
}

TEST_CASE("Fog math: with a floor (an Ocean's surface, water W3) there is no fog below it, and the closed form still matches")
{
    shader::FogConstants fog = Zeroed<shader::FogConstants>();
    fog.enabled = 1;
    fog.density = 1.f / 20.f;
    fog.baseHeight = 2.f;
    fog.falloff = 4.f / 10.f;
    fog.hasFloor = 1;
    fog.floorHeight = 0.5f;
    CHECK(shader::FogDensityAt(fog, 0.f) == 0.f);
    CHECK(shader::FogDensityAt(fog, 1.f) == doctest::Approx(0.05f));

    struct Ray { float3 origin, dir; float distance; };
    const Ray rays[] = {
        { float3(0.f, 0.f, 0.f), float3(1.f, 0.f, 0.f), 30.f },                       // level, under water: none
        { float3(0.f, 1.f, 0.f), float3(1.f, 0.f, 0.f), 30.f },                       // level, above the floor
        { float3(0.f, -5.f, 0.f), normalize(float3(1.f, 0.5f, 0.f)), 40.f },          // up out of the water and through the base
        { float3(0.f, 20.f, 0.f), normalize(float3(1.f, -0.7f, 0.f)), 40.f },         // down into the water
        { float3(0.f, 1.f, 0.f), normalize(float3(0.f, -1.f, 0.3f)), 3.f },           // down through the floor
        { float3(0.f, -3.f, 0.f), normalize(float3(0.f, -1.f, 0.3f)), 3.f },          // deeper: none
    };
    for (const Ray& r : rays)
    {
        const float closed = shader::FogOpticalDepth(fog, r.origin, r.dir, r.distance);
        const float numeric = NumericDepth(fog, r.origin, r.dir, r.distance);
        CHECK(closed == doctest::Approx(numeric).epsilon(0.002));
    }
    CHECK(shader::FogOpticalDepth(fog, float3(0.f, -1.f, 0.f), float3(1.f, 0.f, 0.f), 100.f) == 0.f);
}

#include "render/SceneFog.h"

TEST_CASE("The renderer's fog: the first Height Fog that is on and drawn; off, switched off or in another stage doesn't count")
{
    Fixture f;
    size_t count = 0;
    CHECK(SceneFog(f.world, &count).enabled == 0);
    CHECK(count == 0);
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    shader::FogConstants fog = SceneFog(f.world, &count);
    CHECK(count == 1);
    CHECK(fog.enabled == 1);
    CHECK(fog.density == doctest::Approx(1.f / 20.f));
    CHECK(fog.baseHeight == doctest::Approx(1.f));
    CHECK(fog.falloff == doctest::Approx(4.f / 49.f));   // (Maximum Height 50 by default)
    CHECK(fog.albedo.y == doctest::Approx(0.9f));

    std::string error;
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "enabled", false, error));
    CHECK(SceneFog(f.world).enabled == 0);
    f.document.RevertOverride(a, "HeightFog#0f0f", "enabled");
    f.document.SetActive(a, false);   // switched off in the Hierarchy
    CHECK(SceneFog(f.world).enabled == 0);
    f.document.SetActive(a, true);
    CHECK(SceneFog(f.world).enabled == 1);
    f.world.SetStageMode(true);       // prefab mode: the scene's fog isn't the prefab's
    CHECK(SceneFog(f.world).enabled == 0);
    f.world.SetStageMode(false);
    f.document.AddInstance(kFogPrefab, float3(0.f));
    SceneFog(f.world, &count);
    CHECK(count == 2);
}

TEST_CASE("The renderer's fog stops at an Ocean's surface (water W3); a Plane or a switched-off Ocean doesn't")
{
    Fixture f;
    f.document.AddInstance(kFogPrefab, float3(0.f));
    CHECK(SceneFog(f.world).hasFloor == 0);
    Transform at;
    at.position = float3(3.f, -1.5f, 7.f);
    flecs::entity sea = f.world.CreateEntity("Sea", at);
    Water water;
    water.mode = Water::Mode::Plane;
    sea.set<Water>(water);
    f.world.UpdateTransforms();
    CHECK(SceneFog(f.world).hasFloor == 0);   // (a Plane is local: the fog stays)
    water.mode = Water::Mode::Ocean;
    sea.set<Water>(water);
    shader::FogConstants fog = SceneFog(f.world);
    CHECK(fog.hasFloor == 1);
    CHECK(fog.floorHeight == doctest::Approx(-1.5f));
    water.enabled = false;
    sea.set<Water>(water);
    CHECK(SceneFog(f.world).hasFloor == 0);
}

TEST_CASE("Height Fog's Quality: Global (the game's, High) by default, one ray per cell in every preset, Custom's own values within their ranges")
{
    Fixture f;
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    shader::FogConstants fog = SceneFog(f.world);
    CHECK(fog.cellSize == 8);   // Global, the game's High (2026-10-20: "high as default"; 2026-10-31: the game's)
    CHECK(fog.sliceCount == 128);
    CHECK(fog.raysPerCell == 1);   // (2026-10-20: "1 ray actually looks pretty good too")
    // Global follows the game's Fog Quality.
    CHECK(SceneFog(f.world, nullptr, HeightFog::Quality::Low).cellSize == 16);
    CHECK(SceneFog(f.world, nullptr, HeightFog::Quality::Ultra).cellSize == 4);

    std::string error;
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "quality", "Ultra", error));
    fog = SceneFog(f.world);
    CHECK(fog.cellSize == 4);
    CHECK(fog.sliceCount == 128);
    CHECK(fog.raysPerCell == 1);
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "quality", "Medium", error));
    fog = SceneFog(f.world);
    CHECK(fog.cellSize == 8);   // the grid before the quality settings
    CHECK(fog.sliceCount == 64);
    CHECK(fog.raysPerCell == 1);
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "quality", "Low", error));
    fog = SceneFog(f.world);
    CHECK(fog.cellSize == 16);
    CHECK(fog.raysPerCell == 1);

    // Custom's values count only while Quality is Custom.
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "sliceCount", 200, error));
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "raysPerCell", 12, error));
    CHECK(SceneFog(f.world).sliceCount == 64);   // still Low
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "quality", "Custom", error));
    fog = SceneFog(f.world);
    CHECK(fog.cellSize == 8);   // not set: its default
    CHECK(fog.sliceCount == 200);
    CHECK(fog.raysPerCell == 12);

    // Out of range: clamped.
    HeightFog custom;
    custom.quality = HeightFog::Quality::Custom;
    custom.cellSize = 1;
    custom.sliceCount = 100000;
    custom.raysPerCell = 0;
    const FogGrid grid = FogGridOf(custom);
    CHECK(grid.cellSize == 4);
    CHECK(grid.sliceCount == 256);
    CHECK(grid.raysPerCell == 1);

    // The game's Fog Quality (its graphics settings, ray::Graphics: game builds GB5): a Global fog
    // follows it; a fog with a Quality of its own keeps it, higher or lower (2026-10-31: an
    // override per fog, no longer a cap).
    HeightFog global;
    CHECK(global.quality == HeightFog::Quality::Global);
    CHECK(FogGridOf(global, HeightFog::Quality::Low).cellSize == 16);
    CHECK(FogGridOf(global, HeightFog::Quality::Medium).sliceCount == 64);
    CHECK(FogGridOf(global, HeightFog::Quality::Ultra).cellSize == 4);
    CHECK(FogGridOf(global, HeightFog::Quality::Global).cellSize == 8);   // (nonsense: High)
    CHECK(FogGridOf(global).sliceCount == 128);                            // (High, the game's default)
    HeightFog ultra;
    ultra.quality = HeightFog::Quality::Ultra;
    CHECK(FogGridOf(ultra, HeightFog::Quality::Low).cellSize == 4);
    CHECK(FogGridOf(custom, HeightFog::Quality::Medium).sliceCount == 256);
    HeightFog low;
    low.quality = HeightFog::Quality::Low;
    CHECK(FogGridOf(low, HeightFog::Quality::Ultra).cellSize == 16);
    // Its memory (as FogPass counts it): 57 bytes a cell and 8 a column. High at 1920 x 1080: about 225 MB.
    const uint64_t highBytes = FogGridBytes(FogGridOf(global), 1920, 1080);
    CHECK(highBytes == 240ull * 135 * 128 * 57 + 240ull * 135 * 8);
    CHECK(highBytes > 220ull * 1024 * 1024);
    CHECK(highBytes < 230ull * 1024 * 1024);
}

TEST_CASE("Choice and whole-number fields: checked against their names and ranges, read with defaults")
{
    const ValueType* fog = FindValueType("HeightFog");
    REQUIRE(fog);
    const ValueField* quality = FindValueField(*fog, "quality");
    REQUIRE(quality);
    CHECK(quality->kind == ValueKind::Choice);
    CHECK(ChoiceNames(*quality) == std::vector<std::string>{ "Global", "Low", "Medium", "High", "Ultra", "Custom" });
    CHECK(DefaultValue(*quality) == Json::Value("Global"));
    std::string error;
    CHECK(CheckValueField(*fog, "quality", "High", error));
    CHECK(CheckValueField(*fog, "quality", "Ultra", error));
    CHECK_FALSE(CheckValueField(*fog, "quality", "Extreme", error));
    CHECK(error.find("Global, Low, Medium, High, Ultra, Custom") != std::string::npos);
    CHECK_FALSE(CheckValueField(*fog, "quality", 2, error));   // saved by name, not number

    CHECK(DefaultValue(*FindValueField(*fog, "sliceCount")) == Json::Value(64));
    CHECK(CheckValueField(*fog, "sliceCount", 96, error));
    CHECK_FALSE(CheckValueField(*fog, "sliceCount", 96.5, error));
    CHECK_FALSE(CheckValueField(*fog, "sliceCount", "lots", error));

    Json::Value fields(Json::objectValue);
    CHECK(ChoiceField(*fog, fields, "quality") == 0);   // missing: Global
    fields["quality"] = "Extreme";                      // a newer engine's name: the default
    CHECK(ChoiceField(*fog, fields, "quality") == 0);
    fields["quality"] = "Custom";
    CHECK(ChoiceField(*fog, fields, "quality") == 5);
    fields["raysPerCell"] = 40;
    CHECK(WholeField(*fog, fields, "raysPerCell") == 16);   // clamped
    // A file with a bad name keeps the default when read.
    fields["quality"] = 7;
    CHECK(WithDefaults(*fog, fields)["quality"] == Json::Value("Global"));
}

TEST_CASE("The Inspector shows Height Fog's Custom settings only when Quality is Custom (any selected instance)")
{
    Fixture f;
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    const flecs::entity b = f.document.AddInstance(kFogPrefab, float3(0.f));
    auto hidden = [](const std::vector<ComponentView>& view, const char* name) {
        for (const FieldView& field : view[0].fields)
            if (field.name == name)
                return field.hidden;
        FAIL("no field ", name);
        return false;
    };
    std::vector<ComponentView> view = InspectInstance(a, nullptr);
    CHECK_FALSE(hidden(view, "quality"));
    CHECK(hidden(view, "cellSize"));
    CHECK(hidden(view, "sliceCount"));
    CHECK(hidden(view, "raysPerCell"));
    for (const FieldView& field : view[0].fields)
        if (field.name == "quality")
        {
            CHECK(field.kind == FieldKind::Choice);
            CHECK(field.value == Json::Value("Global"));
        }
        else if (field.name == "sliceCount")
            CHECK(field.kind == FieldKind::Whole);

    std::string error;
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "quality", "Custom", error));
    view = InspectInstance(a, nullptr);
    CHECK_FALSE(hidden(view, "sliceCount"));
    // a Custom, b High: shown, so a's can still be edited.
    const SelectionView both = InspectInstances({ a, b }, nullptr);
    REQUIRE(both.components.size() == 1);
    CHECK_FALSE(hidden(both.components, "sliceCount"));
    CHECK(hidden(InspectInstance(b, nullptr), "sliceCount"));
}

TEST_CASE("Editing a fog value changes the document's values version (the Inspector reads the fields again)")
{
    Fixture f;
    const flecs::entity a = f.document.AddInstance(kFogPrefab, float3(0.f));
    const uint64_t before = f.document.ValuesVersion();
    const uint64_t look = f.document.LookVersion();
    std::string error;
    REQUIRE(f.document.SetOverride(a, "HeightFog#0f0f", "baseHeight", 3.0, error));
    CHECK(f.document.ValuesVersion() != before);
    CHECK(f.document.LookVersion() == look);   // no render meshes to work out again for fog
    const uint64_t afterEdit = f.document.ValuesVersion();
    f.document.SetPrefab(kFogPrefab, "Fog.prefab", FogPrefab());
    CHECK(f.document.ValuesVersion() != afterEdit);
}

TEST_CASE("Froxel grid math: slices thin near the camera, depth and slice convert both ways; the phase function sums to one and leans forward")
{
    const float maxDistance = 128.f;
    for (float slices : { 16.f, 64.f, 128.f, 256.f })   // Height Fog's Slice Count range
    {
        CHECK(shader::FogSliceDepth(0.f, maxDistance, slices) == doctest::Approx(0.f));
        CHECK(shader::FogSliceDepth(slices, maxDistance, slices) == doctest::Approx(maxDistance));
        float previousThickness = 0.f;
        for (int s = 0; s < int(slices); ++s)
        {
            const float thickness = shader::FogSliceDepth(float(s + 1), maxDistance, slices) - shader::FogSliceDepth(float(s), maxDistance, slices);
            CHECK(thickness > previousThickness);   // thicker the farther
            previousThickness = thickness;
            const float mid = float(s) + 0.37f;
            CHECK(shader::FogDepthToSlice(shader::FogSliceDepth(mid, maxDistance, slices), maxDistance, slices) == doctest::Approx(mid).epsilon(1e-4));
        }
        CHECK(shader::FogDepthToSlice(1000.f, maxDistance, slices) == doctest::Approx(slices));   // clamped at the end
        CHECK(shader::FogDepthToSlice(-1.f, maxDistance, slices) == doctest::Approx(0.f));
    }
    CHECK(shader::FogSliceDepth(1.f, maxDistance, 64.f) < 0.05f);   // the first slice: a few centimetres
    // Twice the slices: each slice boundary of the coarse grid is every other one of the fine grid.
    CHECK(shader::FogSliceDepth(10.f, maxDistance, 64.f) == doctest::Approx(shader::FogSliceDepth(20.f, maxDistance, 128.f)));

    // Henyey-Greenstein: integrates to 1 over the sphere for any anisotropy; g > 0 favours forward.
    for (float g : { -0.6f, 0.f, 0.3f, 0.9f })
    {
        const int steps = 20000;
        double sum = 0.0;
        for (int i = 0; i < steps; ++i)
        {
            const float c = -1.f + 2.f * (float(i) + 0.5f) / float(steps);
            sum += shader::FogPhase(c, g) * 2.0 * 3.14159265 * (2.0 / steps);
        }
        CHECK(sum == doctest::Approx(1.0).epsilon(0.01));
    }
    CHECK(shader::FogPhase(1.f, 0.6f) > shader::FogPhase(-1.f, 0.6f));
    CHECK(shader::FogPhase(1.f, 0.f) == doctest::Approx(shader::FogPhase(-1.f, 0.f)));
}

TEST_CASE("Froxel samples: the jitter sequence fills a cell evenly, each cell shifted its own way; the blur's weights sum to one")
{
    // 64 samples over a 4 x 4 x 4 split of the cell: an even sequence puts about one in each of the
    // 64 boxes (random points leave many empty); the same for any shift of the sequence.
    for (const float3 offset : { float3(0.f), float3(0.31f, 0.77f, 0.05f) })
    {
        int boxes[64] = {};
        for (uint32_t n = 0; n < 64; ++n)
        {
            const float3 p = shader::FogJitter(n, offset);
            CHECK(p.x >= 0.f);
            CHECK(p.x < 1.f);
            CHECK(p.y >= 0.f);
            CHECK(p.z < 1.f);
            ++boxes[int(p.x * 4.f) + 4 * int(p.y * 4.f) + 16 * int(p.z * 4.f)];
        }
        int empty = 0;
        for (int b : boxes)
            empty += b == 0 ? 1 : 0;
        CHECK(empty <= 16);   // random points: about 23 of 64 boxes empty
    }
    // A cell's shift changes where its samples fall.
    CHECK(length(shader::FogJitter(5, float3(0.f)) - shader::FogJitter(5, float3(0.5f, 0.f, 0.f))) > 0.1f);

    float sum = 0.f;
    for (int dz = -1; dz <= 1; ++dz)
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                sum += shader::FogBlurWeight(dx, dy, dz);
    CHECK(sum == doctest::Approx(1.f));
    CHECK(shader::FogBlurWeight(0, 0, 0) > shader::FogBlurWeight(1, 0, 0));
}

TEST_CASE("Froxel fireflies: the phase function stays in range for a direction that came out as NaN or a hair over 1")
{
    // The fog's fireflies (2026-10-13): sample points in the first slice landed on the camera
    // itself, the direction to the camera was normalize(0) = NaN, and the phase function returned
    // about 50,000 instead of at most a few. The cosine is now clamped first.
    const float g = 0.6f;
    const float top = shader::FogPhase(1.f, g);   // the most it can be: straight ahead
    CHECK(top < 4.f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(shader::FogPhase(nan, g) <= top);
    CHECK(std::isfinite(shader::FogPhase(nan, g)));
    CHECK(shader::FogPhase(1.0001f, g) == doctest::Approx(top));
    CHECK(shader::FogPhase(-1.2f, g) == doctest::Approx(shader::FogPhase(-1.f, g)));

    // And why the point can land on the camera: in the first slice it is under a millimetre away,
    // which disappears when added to a position tens of metres from the origin.
    const float3 camera(1.f, 2.5f, 20.f);
    const float depth = shader::FogSliceDepth(0.005f, 32.f, 64.f);
    CHECK(depth > 0.f);
    CHECK(all(camera + float3(0.f, 0.f, -1.f) * depth == camera));
}

TEST_CASE("Froxel light model: one-way light scatters like the phase function, light from all around evenly, and none is lost")
{
    const float g = 0.6f;
    const float3 s0(2.f, 1.f, 0.5f);
    const float lum = dot(s0, float3(0.2126f, 0.7152f, 0.0722f));
    const float3 fromAbove(0.f, 1.f, 0.f);   // the light comes from above (travels down)

    // All from one direction: exactly the phase function. Looking up at it (the camera below,
    // light travelling towards it) is forward scattering: brightest.
    const float3 oneWay = lum * fromAbove;
    const float3 toCameraBelow(0.f, -1.f, 0.f);
    CHECK(shader::FogInScattered(s0, oneWay, toCameraBelow, g).x == doctest::Approx(s0.x * shader::FogPhase(1.f, g)));
    CHECK(shader::FogInScattered(s0, oneWay, float3(0.f, 1.f, 0.f), g).x == doctest::Approx(s0.x * shader::FogPhase(-1.f, g)));

    // From all around: the same towards every direction, 1 / (4 pi) of it.
    for (const float3 v : { float3(1.f, 0.f, 0.f), float3(0.f, -1.f, 0.f), normalize(float3(1.f, 1.f, 1.f)) })
        CHECK(shader::FogInScattered(s0, float3(0.f), v, g).y == doctest::Approx(s0.y / (4.f * 3.14159265f)));

    // Whatever the mix, summed over every direction the camera could be in, all the light comes out.
    for (const float r : { 0.f, 0.3f, 0.8f, 1.f })
    {
        double total = 0.0;
        const int n = 20000;
        for (int i = 0; i < n; ++i)
        {
            const float c = -1.f + 2.f * (float(i) + 0.5f) / float(n);   // cosine to the light's direction, uniform over the sphere
            const float s = std::sqrt(std::max(0.f, 1.f - c * c));
            total += shader::FogInScattered(s0, r * lum * fromAbove, float3(s, c, 0.f), g).x * 4.0 * 3.14159265 / n;
        }
        CHECK(total == doctest::Approx(s0.x).epsilon(0.01));
    }
    CHECK(shader::FogInScattered(float3(0.f), float3(0.f), toCameraBelow, g).x == doctest::Approx(0.f));
}

TEST_CASE("Reference fog (F3): scattering distances follow the fog's transmittance, in thick fog, thin fog and across Base Height")
{
    shader::FogConstants fog = Zeroed<shader::FogConstants>();
    fog.enabled = 1;
    fog.density = 1.f / 20.f;
    fog.baseHeight = 1.f;
    fog.falloff = 4.f / 10.f;
    std::mt19937 random(7);
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    struct Ray { float3 origin, dir; float distance; };
    const Ray rays[] = {
        { float3(0.f, 0.f, 0.f), float3(1.f, 0.f, 0.f), 40.f },                    // below the base
        { float3(0.f, 0.f, 0.f), normalize(float3(1.f, 0.5f, 0.f)), 100.f },       // up through the base
        { float3(0.f, 30.f, 0.f), normalize(float3(1.f, -0.4f, 0.f)), 80.f },      // down from thin fog
        { float3(0.f, 50.f, 0.f), float3(0.f, 1.f, 0.f), 1.0e4f },                 // straight up, almost none
    };
    for (const Ray& ray : rays)
    {
        const float transmittance = shader::FogTransmittance(fog, ray.origin, ray.dir, ray.distance);
        const float half = ray.distance * 0.5f;
        const float throughHalf = shader::FogTransmittance(fog, ray.origin, ray.dir, half);
        const int n = 40000;
        int through = 0, pastHalf = 0;
        for (int i = 0; i < n; ++i)
        {
            const float tau = -std::log(1.f - uniform(random));
            const float t = shader::FogScatterDistance(fog, ray.origin, ray.dir, ray.distance, tau);
            if (t < 0.f)
            {
                ++through;
                ++pastHalf;
                continue;
            }
            CHECK(t <= ray.distance);
            // The distance found is where the optical depth reaches tau.
            CHECK(shader::FogOpticalDepth(fog, ray.origin, ray.dir, t) == doctest::Approx(tau).epsilon(1e-3));
            pastHalf += t > half ? 1 : 0;
        }
        // Gets through as often as the transmittance says; gets past half way as often as the
        // transmittance to there says.
        CHECK(float(through) / n == doctest::Approx(transmittance).epsilon(0.02).scale(1.f));
        CHECK(float(pastHalf) / n == doctest::Approx(throughHalf).epsilon(0.02).scale(1.f));
    }
    fog.enabled = 0;
    CHECK(shader::FogScatterDistance(fog, float3(0.f), float3(1.f, 0.f, 0.f), 100.f, 0.1f) < 0.f);
}

TEST_CASE("Reference fog (F3): directions drawn from the phase function have its mean cosine (g) and its shape")
{
    std::mt19937 random(11);
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    for (float g : { -0.5f, 0.f, 0.6f, 0.9f })
    {
        const int n = 200000;
        const int bins = 8;
        int counts[bins] = {};
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float c = shader::FogSamplePhaseCosine(g, uniform(random));
            REQUIRE(c >= -1.f);
            REQUIRE(c <= 1.f);
            sum += c;
            ++counts[std::min(int((c + 1.f) * 0.5f * bins), bins - 1)];
        }
        CHECK(sum / n == doctest::Approx(g).epsilon(0.01).scale(1.0));   // Henyey-Greenstein's mean cosine is g
        // Each bin of the cosine holds the phase function's share: its integral x 2 pi.
        for (int b = 0; b < bins; ++b)
        {
            const int steps = 200;
            double share = 0.0;
            for (int s = 0; s < steps; ++s)
            {
                const float c = -1.f + (b + (s + 0.5f) / steps) * 2.f / bins;
                share += shader::FogPhase(c, g) * 2.0 * 3.14159265 * (2.0 / bins / steps);
            }
            CHECK(double(counts[b]) / n == doctest::Approx(share).epsilon(0.01).scale(1.0));
        }
    }
}

TEST_CASE("Leaks at walls (F4c, tried in fogsim, not used): an edge weight takes almost nothing across a lit-to-dark edge, everything between equal cells")
{
    auto SFW = [](float a, float b) { return shader::FogEdgeWeight(a, b, FOG_EDGE_STRENGTH); };
    CHECK(SFW(1.f, 1.f) == doctest::Approx(1.f));
    CHECK(SFW(0.f, 0.f) == doctest::Approx(1.f));   // both dark: no edge
    CHECK(SFW(0.f, 1.f) < 0.01f);                   // dark fog beside lit fog (a wall between)
    CHECK(SFW(1.f, 0.f) == doctest::Approx(SFW(0.f, 1.f)));   // both ways (one way lost light)
    // Scale doesn't matter, only how different they are; and the more different, the less.
    CHECK(SFW(10.f, 12.f) == doctest::Approx(SFW(1.f, 1.2f)));
    float last = 1.f;
    for (float other : { 1.f, 1.1f, 1.5f, 2.f, 4.f, 10.f })
    {
        const float w = SFW(1.f, other);
        CHECK(w <= last);
        last = w;
    }
    // Judged on last frame's settled light, where noise is small, so it can be strict: 10% apart
    // keeps about two thirds, twice as bright about a thirtieth.
    CHECK(SFW(1.f, 1.1f) == doctest::Approx(0.633f).epsilon(0.01));
    CHECK(SFW(1.f, 2.f) == doctest::Approx(0.034f).epsilon(0.05));
}

TEST_CASE("Moving lights (F4d): the blend takes more of this frame only when last frame's light is far outside this frame's noise")
{
    const float alpha = 0.06f;
    CHECK(shader::FogHistoryAlpha(alpha, 0.f) == doctest::Approx(alpha));               // the same light
    CHECK(shader::FogHistoryAlpha(alpha, FOG_HISTORY_Z_START) == doctest::Approx(alpha)); // within the noise
    CHECK(shader::FogHistoryAlpha(alpha, FOG_HISTORY_Z_FULL) == doctest::Approx(FOG_HISTORY_ALPHA_MAX));
    CHECK(shader::FogHistoryAlpha(alpha, 1000.f) == doctest::Approx(FOG_HISTORY_ALPHA_MAX));
    float last = alpha;
    for (float z = 0.f; z < 12.f; z += 0.5f)
    {
        const float a = shader::FogHistoryAlpha(alpha, z);
        CHECK(a >= last);   // never less as it gets further out
        last = a;
    }
    CHECK(shader::FogHistoryAlpha(1.f, 20.f) == doctest::Approx(1.f));   // a full blend stays full

    // The softened light's spread: the cells' own spread times the tent's 0.2296. Cells 1, 3, 1, 3, ...
    // (mean 2, spread 1): 0.2296.
    CHECK(shader::FogSoftenedSpread(2.f, 5.f) == doctest::Approx(0.2296f));
    CHECK(shader::FogSoftenedSpread(2.f, 4.f) == doctest::Approx(0.f));     // all equal: no noise
    CHECK(shader::FogSoftenedSpread(2.f, 3.9f) == doctest::Approx(0.f));    // (rounding below zero: none)
    // The tent's factor: sqrt of the sum of its 27 weights squared.
    double sum = 0.0;
    for (int i = 0; i < 27; ++i)
    {
        const float w = shader::FogBlurWeight(i % 3 - 1, (i / 3) % 3 - 1, i / 9 - 1);
        sum += double(w) * w;
    }
    CHECK(std::sqrt(sum) == doctest::Approx(FOG_TENT_SPREAD).epsilon(1e-4));
}

TEST_CASE("Hidden cells (F4e): skipped only well behind the farthest surface; sample points kept in front of it")
{
    // The farthest surface around a column at slice 40: cells up to 2 slices past it are still lit
    // (the softening and the composite reach that far), beyond aren't.
    CHECK_FALSE(shader::FogCellHidden(40.f, 40.f));
    CHECK_FALSE(shader::FogCellHidden(42.f, 40.f));
    CHECK(shader::FogCellHidden(43.f, 40.f));
    // A cell the surface cuts through (slice 40, surface at 40.25): points only in its front quarter.
    CHECK(shader::FogSampleSlice(40.f, 0.f, 40.25f) == doctest::Approx(40.f));
    CHECK(shader::FogSampleSlice(40.f, 1.f, 40.25f) == doctest::Approx(40.25f));
    CHECK(shader::FogSampleSlice(40.f, 0.5f, 40.25f) == doctest::Approx(40.125f));
    // A cell in front of it, or one wholly behind it (lit for the columns beside): the whole cell.
    CHECK(shader::FogSampleSlice(30.f, 0.5f, 40.25f) == doctest::Approx(30.5f));
    CHECK(shader::FogSampleSlice(41.f, 0.5f, 40.25f) == doctest::Approx(41.5f));
    // The marker can't be mistaken for rays that got through (0 or more).
    CHECK(FOG_SKIPPED < 0.0);
}

TEST_CASE("Fog through a mirror: where the path turned, from the surface's real position and how far the light came")
{
    using namespace ray::shader;
    const float3 forward(0.f, 0.f, 1.f);
    // Straight back: a mirror 5 m ahead, the wall it shows 2 m in front of the camera (8 m travelled).
    CHECK(FogMirrorDistance(float3(0.f, 0.f, 2.f), forward, 8.f) == doctest::Approx(5.f));
    // At an angle: the reflection turns sideways at 5 m and goes 3 m (the surface at (3, 0, 5)).
    CHECK(FogMirrorDistance(float3(3.f, 0.f, 5.f), forward, 8.f) == doctest::Approx(5.f));
    // Behind the camera: the mirror 4 m ahead, the surface 2 m behind (10 m travelled).
    CHECK(FogMirrorDistance(float3(0.f, 0.f, -2.f), forward, 10.f) == doctest::Approx(4.f));
    // No mirror: the surface is on the ray, all the way.
    CHECK(FogMirrorDistance(float3(0.f, 0.f, 8.f), forward, 8.f) == doctest::Approx(8.f));
    CHECK(FogMirrorDistance(float3(0.f, 0.f, 8.0001f), forward, 8.f) == doctest::Approx(8.f));
}

TEST_CASE("The fog far away, lit by the sun beyond Max Distance: the 24-step sum matches a fine integral")
{
    shader::FogConstants fog = Zeroed<shader::FogConstants>();
    fog.enabled = 1;
    fog.density = 1.f / 300.f;
    fog.baseHeight = 0.f;
    fog.falloff = 4.f / 60.f;
    fog.albedo = float3(1.f);
    // Brute force: transmittance from the camera x extinction x transmittance towards the sun, in tiny steps.
    auto fine = [&](float3 origin, float3 dir, float t0, float t1, float3 sun) {
        double sum = 0.0;
        const int n = 200000;
        const double dt = (double(t1) - t0) / n;
        for (int i = 0; i < n; ++i)
        {
            const float t = float(t0 + (i + 0.5) * dt);
            const float3 p = origin + dir * t;
            sum += shader::FogTransmittance(fog, origin, dir, t) * shader::FogDensityAt(fog, p.y)
                * shader::FogTransmittance(fog, p, sun, 1.0e4f) * dt;
        }
        return sum;
    };
    const float3 camera(0.f, 2.f, 0.f);
    for (float3 dir : { float3(0.f, 0.02f, -1.f), float3(0.3f, 0.1f, -1.f), float3(0.f, -0.01f, -1.f) })
        for (float3 sun : { float3(0.f, 0.05f, -1.f), float3(0.5f, 0.6f, 0.4f) })
        {
            dir = normalize(dir);
            sun = normalize(sun);
            const float tEnd = dir.y < 0.f ? 200.f / -dir.y : 1.0e4f;   // (looking down: to the ground)
            const double expected = fine(camera, dir, 128.f, std::min(tEnd, 1.0e4f), sun);
            const float weight = shader::FogDistantSunWeight(fog, camera, dir, 128.f, std::min(tEnd, 1.0e4f), sun);
            CHECK(weight == doctest::Approx(expected).epsilon(0.03));
            CHECK(weight <= shader::FogTransmittance(fog, camera, dir, 128.f) + 1e-5f);   // (never more than the fog there can scatter)
        }
    // No fog, or nothing beyond: nothing.
    CHECK(shader::FogDistantSunWeight(fog, camera, float3(0.f, 0.f, -1.f), 200.f, 100.f, float3(0.f, 1.f, 0.f)) == 0.f);
    // A fog of no thickness (the Water's Spray keeps one for its grid): nothing, without the steps.
    const float density = fog.density;
    fog.density = 0.f;
    CHECK(shader::FogDistantSunWeight(fog, camera, float3(0.f, 0.f, -1.f), 128.f, 1.0e4f, float3(0.f, 1.f, 0.f)) == 0.f);
    fog.density = density;
    fog.enabled = 0;
    CHECK(shader::FogDistantSunWeight(fog, camera, float3(0.f, 0.f, -1.f), 128.f, 1.0e4f, float3(0.f, 1.f, 0.f)) == 0.f);
}

TEST_CASE("Sun Glow: a tight forward lobe added to the sun's phase function, brighter straight at the sun only")
{
    shader::FogConstants fog = Zeroed<shader::FogConstants>();
    fog.anisotropy = 0.8f;
    fog.glow = 0.2f;
    // Over the sphere: Anisotropy's lobe (1) plus Sun Glow's share of the tight one (0.2).
    double sum = 0.0;
    const int steps = 400000;
    for (int i = 0; i < steps; ++i)
    {
        const double u = (i + 0.5) / steps;
        const double c = 1.0 - 2.0 * u * u;   // (more points near c = 1, where the tight lobe is)
        const double dc = 4.0 * u / steps;
        sum += shader::FogSunPhase(fog, float(c)) * 2.0 * 3.14159265 * dc;
    }
    CHECK(sum == doctest::Approx(1.2).epsilon(5e-3));
    // Straight at the sun: far brighter than Anisotropy alone; 20 degrees off, nearly the same.
    CHECK(shader::FogSunPhase(fog, 1.f) > 10.f * shader::FogPhase(1.f, 0.8f));
    const float c20 = std::cos(20.f * 3.14159265f / 180.f);
    CHECK(shader::FogSunPhase(fog, c20) == doctest::Approx(shader::FogPhase(c20, 0.8f)).epsilon(0.02));
    fog.glow = 0.f;
    CHECK(shader::FogSunPhase(fog, 1.f) == doctest::Approx(shader::FogPhase(1.f, 0.8f)));
}

TEST_CASE("Fog in reflections, Point and Spot lights: equiangular steps add up a light's 1/d^2 along a ray")
{
    using namespace ray::shader;
    // A light 0.5 m from a 40 m ray, nearest 3 m along it: a sharp peak a fine sum needs many steps for.
    const float tClosest = 3.f, h = 0.5f, length = 40.f;
    auto falloff = [&](float t) { return 1.f / (h * h + (t - tClosest) * (t - tClosest)); };
    double fine = 0.0;
    const int fineSteps = 400000;
    for (int i = 0; i < fineSteps; ++i)
        fine += falloff((float(i) + 0.5f) * length / fineSteps) * length / fineSteps;
    // Eight equiangular steps: exact for 1/d^2 alone.
    double sum = 0.0;
    for (int k = 0; k < 8; ++k)
    {
        const float2 s = FogEquiangular(tClosest, h, length, (float(k) + 0.5f) / 8.f);
        CHECK(s.x >= 0.f);
        CHECK(s.x <= length);
        sum += falloff(s.x) * s.y / 8.0;
    }
    CHECK(sum == doctest::Approx(fine).epsilon(0.001));
    // Times a smooth fog (thinning with distance, a phase-like forward lobe): still close.
    auto smooth = [&](float t) { return std::exp(-t / 30.f) * (1.2f + 0.8f * (tClosest - t) / std::sqrt(h * h + (t - tClosest) * (t - tClosest))); };
    double fineSmooth = 0.0, sumSmooth = 0.0;
    for (int i = 0; i < fineSteps; ++i)
    {
        const float t = (float(i) + 0.5f) * length / fineSteps;
        fineSmooth += falloff(t) * smooth(t) * length / fineSteps;
    }
    for (int k = 0; k < 8; ++k)
    {
        const float2 s = FogEquiangular(tClosest, h, length, (float(k) + 0.5f) / 8.f);
        sumSmooth += falloff(s.x) * smooth(s.x) * s.y / 8.0;
    }
    CHECK(sumSmooth == doctest::Approx(fineSmooth).epsilon(0.03));
    // A light past the ray's end, or behind its start: the steps stay on the ray.
    for (const float tc : { -5.f, 60.f })
        for (int k = 0; k < 8; ++k)
        {
            const float2 s = FogEquiangular(tc, h, length, (float(k) + 0.5f) / 8.f);
            CHECK(s.x >= -1e-3f);
            CHECK(s.x <= length + 1e-3f);
            CHECK(s.y > 0.f);
        }
}

TEST_CASE("Fog in reflections: a light seen almost end on from far away still gets steps on the ray")
{
    using namespace ray::shader;
    double sum = 0.0;
    for (int k = 0; k < 8; ++k)
    {
        const float2 s = FogEquiangular(1.0e5f, 1e-3f, 40.f, (float(k) + 0.5f) / 8.f);
        CHECK(s.x >= 0.f);
        CHECK(s.x <= 40.f);
        sum += s.y / 8.0;
    }
    CHECK(sum == doctest::Approx(40.0).epsilon(0.01));   // (the steps cover the ray's length)
}

TEST_CASE("Far fog: the sun's sums over the sky read between every fourth pixel's are the pixel's own, nearly")
{
    // (lighting/FogFarWeights.hlsl works them out at every FOG_FAR_WEIGHT_STEPth pixel each way and
    // FogOverPixel reads between: here, the worst a pixel half way between two points is off by, in a
    // thin and a thick fog under a low sun, looking at the horizon and above it.)
    for (const float density : { 0.004f, 0.05f })
    {
        shader::FogConstants fog = Zeroed<shader::FogConstants>();
        fog.enabled = 1;
        fog.density = density;
        fog.baseHeight = 0.f;
        fog.falloff = 4.f / 60.f;
        fog.albedo = float3(1.f);
        fog.maxDistance = 128.f;
        const float3 camera(0.f, 2.f, 0.f);
        const float3 sun = normalize(float3(0.4f, 0.15f, -1.f));
        const float tanHalf = std::tan(0.5f * 60.f * 3.14159265f / 180.f);
        const float height = 400.f;   // (rendered pixels down the screen)
        auto weightAt = [&](float y, float tStart) {
            const float ndc = 1.f - 2.f * y / height;
            const float3 dir = normalize(float3(0.f, ndc * tanHalf, -1.f));
            const float start = tStart < 0.f ? fog.maxDistance / std::max(-dir.z, 1e-3f) : tStart;
            return shader::FogDistantSunWeight(fog, camera, dir, start, 1.0e4f, sun);
        };
        float worst = 0.f;
        for (const float tStart : { -1.f, 0.f })   // (from the grid's end; from the camera: the Sun Glow's)
            for (float y = 0.f; y + 4.f <= 0.5f * height; y += 4.f)   // (the sky: the upper half)
            {
                const float between = 0.5f * (weightAt(y, tStart) + weightAt(y + 4.f, tStart));
                worst = std::max(worst, std::abs(between - weightAt(y + 2.f, tStart)));
            }
        CAPTURE(density);
        // (Of a weight that runs from 0 to about 1. Worst in the last rows above the horizon, where
        // the fog thickens fastest with the angle; the 24-step sum itself is within 3% of exact.)
        CHECK(worst < 0.015f);
        float worstHigher = 0.f;   // (from 16 pixels above the horizon up: far closer)
        for (const float tStart : { -1.f, 0.f })
            for (float y = 0.f; y + 4.f <= 0.5f * height - 16.f; y += 4.f)
                worstHigher = std::max(worstHigher, std::abs(0.5f * (weightAt(y, tStart) + weightAt(y + 4.f, tStart)) - weightAt(y + 2.f, tStart)));
        CHECK(worstHigher < 0.004f);
    }
}

namespace
{
    // Leaves the stack full of something that isn't zero, so a value never set shows.
#if defined(_MSC_VER)
    __declspec(noinline)
#else
    __attribute__((noinline))
#endif
    void DirtyStack(unsigned char with)
    {
        volatile unsigned char bytes[16384];
        for (volatile unsigned char& b : bytes)
            b = with;
    }

    template <typename T>
    bool AllZero(const T& value)
    {
        const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
        return std::all_of(bytes, bytes + sizeof(T), [](unsigned char b) { return b == 0; });
    }
}

TEST_CASE("Fog: with no fog in the scene the constants are zero to the last byte, every time")
{
    // (The Reference starts again when they change, byte by byte: albedo left as the stack had it restarted it about twice a
    // second in any scene without a Fog. 2026-12-31.)
    SceneWorld world;
    size_t count = 7;
    DirtyStack(0xA5);
    const shader::FogConstants first = SceneFog(world, &count);
    CHECK(count == 0);
    CHECK(AllZero(first));
    DirtyStack(0x3C);
    const shader::FogConstants second = SceneFog(world, &count);
    CHECK(AllZero(second));
    CHECK(std::memcmp(&first, &second, sizeof(first)) == 0);
}

TEST_CASE("Structs shared with the shaders are never made with {}: it leaves Donut's vectors as memory had them (render/Zeroed.h)")
{
    namespace fs = std::filesystem;
    const auto each = [](const fs::path& folder, std::initializer_list<const char*> extensions, auto&& with) {
        for (const auto& entry : fs::recursive_directory_iterator(fs::path(RAY_SOURCE_DIR) / folder))
            if (std::find(extensions.begin(), extensions.end(), entry.path().extension().string()) != extensions.end())
            {
                std::ifstream file(entry.path());
                int number = 0;
                for (std::string line; std::getline(file, line);)
                    with(entry.path(), ++number, line.substr(0, line.find("//")));
            }
    };
    std::set<std::string> shared;
    const std::regex declared(R"(^\s*struct\s+(\w+))"), made(R"((\w+)\s*(?:&\s*)?(?:\w+\s*(?:=\s*)?)?\{\s*\}\s*[;,)])");
    each("shaders", { ".h" }, [&](const fs::path&, int, const std::string& line) {
        std::smatch m;
        if (std::regex_search(line, m, declared))
            shared.insert(m[1]);
    });
    CHECK(shared.count("FogConstants") == 1);
    for (const char* folder : { "src", "tests" })
        each(folder, { ".cpp", ".h" }, [&](const fs::path& path, int number, const std::string& line) {
            if (line.find("{") == std::string::npos)
                return;
            for (std::sregex_iterator m(line.begin(), line.end(), made), end; m != end; ++m)
                CHECK_MESSAGE(shared.count((*m)[1]) == 0, path.string() << ":" << number << ": " << line);
        });
}

// RayEngine - the Wind component and what shaders read of it (Deform D1, docs/plans/deform.md):
// render/SceneWind.h fills the engine block's wind; no Wind is still air.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/Zeroed.h"
#include "render/SceneWind.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

#include <cmath>

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kWindPrefab = Guid::Parse("5d5d5d5da1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData WindPrefab(double direction)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "b1b2c3d4";
        root.name = "Wind";
        ComponentData wind{ "Wind#5d5d" };
        wind.fields["direction"] = direction;
        wind.fields["strength"] = 5.0;
        root.components = { wind };
        prefab.entities.push_back(root);
        return prefab;
    }
}

TEST_CASE("Wind: a value component with a gentle breeze by default")
{
    const ValueType* type = FindValueType("Wind");
    REQUIRE(type);
    CHECK(ComponentLabel("Wind") == "Wind");
    const Json::Value w = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(w["enabled"].asBool());
    CHECK(w["strength"].asFloat() == doctest::Approx(3.f));
    CHECK(w["gustSize"].asFloat() > 1.f);
    CHECK(w["turbulence"].asFloat() < 1.f);
}

TEST_CASE("Wind: none in the scene is still air")
{
    SceneWorld world;
    shader::EngineBlock block = Zeroed<shader::EngineBlock>();
    block.windStrength = 7.f;
    size_t count = 9;
    SceneWind(world, block, &count);
    CHECK(count == 0);
    CHECK(block.windStrength == 0.f);
    CHECK(block.gustStrength == 0.f);
    CHECK(length(block.windDirection) == 0.f);
}

TEST_CASE("Wind: its direction in degrees around the up axis, level; off, still air")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kWindPrefab, "Wind.prefab", WindPrefab(90.0));
    const flecs::entity a = document.AddInstance(kWindPrefab, float3(0.f));
    shader::EngineBlock block = Zeroed<shader::EngineBlock>();
    size_t count = 0;
    SceneWind(world, block, &count);
    CHECK(count == 1);
    CHECK(block.windDirection.x == doctest::Approx(1.f));   // 90: towards +X
    CHECK(std::abs(block.windDirection.z) < 1e-5f);
    CHECK(block.windDirection.y == 0.f);
    CHECK(block.windStrength == doctest::Approx(5.f));

    std::string error;
    REQUIRE(document.SetOverride(a, "Wind#5d5d", "direction", 0.0, error));
    SceneWind(world, block);
    CHECK(block.windDirection.z == doctest::Approx(1.f));   // 0: towards +Z

    REQUIRE(document.SetOverride(a, "Wind#5d5d", "enabled", false, error));
    SceneWind(world, block, &count);
    CHECK(count == 0);
    CHECK(block.windStrength == 0.f);
}

TEST_CASE("Wind: Sway Distance, 60 m by default; none in the scene or 0 sways everywhere")
{
    const ValueType* type = FindValueType("Wind");
    REQUIRE(type);
    CHECK(WithDefaults(*type, Json::Value(Json::objectValue))["swayDistance"].asFloat() == doctest::Approx(60.f));

    SceneWorld world;
    shader::EngineBlock block = Zeroed<shader::EngineBlock>();
    float sway = 5.f;
    SceneWind(world, block, nullptr, &sway);
    CHECK(sway == 0.f);   // (no Wind: nothing leans anyway, and none is held upright)

    SceneDocument document(world);
    document.SetPrefab(kWindPrefab, "Wind.prefab", WindPrefab(90.0));
    const flecs::entity a = document.AddInstance(kWindPrefab, float3(0.f));
    SceneWind(world, block, nullptr, &sway);
    CHECK(sway == doctest::Approx(60.f));
    std::string error;
    REQUIRE(document.SetOverride(a, "Wind#5d5d", "swayDistance", 25.0, error));
    SceneWind(world, block, nullptr, &sway);
    CHECK(sway == doctest::Approx(25.f));
    REQUIRE(document.SetOverride(a, "Wind#5d5d", "swayDistance", -3.0, error));
    SceneWind(world, block, nullptr, &sway);
    CHECK(sway == 0.f);
}

// RayEngine - Point and Spot lights (lights and sky L2): their records for the light list (a
// sphere whose light at a distance adds up to Intensity / d^2, a spot's cone, the power table's
// share), and which ones the renderer takes from the scene, in what order and which way spots shine.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include "render/LightRemap.h"
#include "render/SceneLights.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    float FloatBits(uint32_t bits)
    {
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }

    const Guid kLampPrefab = Guid::Parse("1a1a1a1aa1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kSpotPrefab = Guid::Parse("2b2b2b2ba1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData LightPrefab(const char* type, const char* id)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = id;
        root.name = type;
        ComponentData light{ std::string(type) + "#1a1a" };
        light.fields["intensity"] = 5.0;
        light.fields["radius"] = 0.1;
        root.components.push_back(light);
        prefab.entities.push_back(root);
        return prefab;
    }
}

TEST_CASE("A Point Light's record: a sphere at its position whose light adds up to Intensity at 1 m")
{
    const shader::TriangleLight light = shader::MakeSphereLight(float3(1.f, 2.f, 3.f), float3(1.f, 0.5f, 0.25f), 10.f, 0.05f);
    CHECK(light.pad0 == LIGHT_TYPE_SPHERE);
    CHECK(light.base.y == doctest::Approx(2.f));
    CHECK(FloatBits(light.pad1) == doctest::Approx(0.05f));
    // Radiance times the area it shows from afar (pi r^2) gives back the intensity.
    CHECK(light.radiance.x * 3.14159265f * 0.05f * 0.05f == doctest::Approx(10.f));
    CHECK(light.radiance.y * 3.14159265f * 0.05f * 0.05f == doctest::Approx(5.f));
    // All round: no cone.
    CHECK(light.edge2.x < -1.f);
    // Power on the triangles' scale: luminance x intensity x 2 (all round, over 2 pi).
    const float luminance = 0.2126f + 0.5f * 0.7152f + 0.25f * 0.0722f;
    CHECK(FloatBits(light.pad3) == doctest::Approx(10.f * luminance * 2.f));
    // No light, no record; a tiny radius is kept at a millimetre.
    CHECK(shader::MakeSphereLight(float3(0.f), float3(1.f), 0.f, 0.05f).pad0 == LIGHT_TYPE_TRIANGLE);
    CHECK(FloatBits(shader::MakeSphereLight(float3(0.f), float3(1.f), 1.f, 0.f).pad1) == doctest::Approx(0.001f));
}

TEST_CASE("A Spot Light's record: its axis, and the cosines of its cone's half-angles")
{
    const shader::TriangleLight spot = shader::MakeSphereLight(float3(0.f), float3(1.f), 10.f, 0.05f, float3(0.f, -2.f, 0.f), 60.f, 40.f);
    CHECK(spot.edge1.y == doctest::Approx(-1.f));
    CHECK(spot.edge2.x == doctest::Approx(std::cos(30.f * 3.14159265f / 180.f)));
    CHECK(spot.edge2.y == doctest::Approx(std::cos(20.f * 3.14159265f / 180.f)));
    // Its power is only the cone's share.
    CHECK(FloatBits(spot.pad3) == doctest::Approx(10.f * (1.f - spot.edge2.x)));
    // An inner angle wider than the cone is the cone (a hard edge).
    const shader::TriangleLight hard = shader::MakeSphereLight(float3(0.f), float3(1.f), 1.f, 0.05f, float3(0.f, 0.f, -1.f), 30.f, 90.f);
    CHECK(hard.edge2.y == doctest::Approx(hard.edge2.x));
}

TEST_CASE("Point and Spot Light components: defaults a lamp can start from")
{
    for (const char* name : { "PointLight", "SpotLight" })
    {
        INFO(name);
        const ValueType* type = FindValueType(name);
        REQUIRE(type);
        const Json::Value fields = WithDefaults(*type, Json::Value(Json::objectValue));
        CHECK(fields["intensity"].asFloat() == doctest::Approx(10.f));
        CHECK(fields["radius"].asFloat() == doctest::Approx(0.05f));
    }
    CHECK(ComponentLabel("PointLight") == "Point Light");
    CHECK(ComponentLabel("SpotLight") == "Spot Light");
    const Json::Value spot = WithDefaults(*FindValueType("SpotLight"), Json::Value(Json::objectValue));
    CHECK(spot["spotAngle"].asFloat() == doctest::Approx(45.f));
    CHECK(spot["innerAngle"].asFloat() == doctest::Approx(30.f));
}

TEST_CASE("The renderer's Point and Spot lights: every one on and drawn, in a steady order, spots along their forward (+Z)")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kLampPrefab, "Lamp.prefab", LightPrefab("PointLight", "e1f04c2c"));
    document.SetPrefab(kSpotPrefab, "Spot.prefab", LightPrefab("SpotLight", "e1f04c2d"));
    CHECK(SceneLights(world).lights.empty());

    const flecs::entity lamp = document.AddInstance(kLampPrefab, float3(1.f, 2.f, 3.f));
    const flecs::entity spot = document.AddInstance(kSpotPrefab, float3(0.f, 4.f, 0.f), float3(90.f, 0.f, 0.f));   // pointing down (a positive tilt)
    world.UpdateTransforms();
    SceneLightList list = SceneLights(world);
    REQUIRE(list.lights.size() == 2);
    REQUIRE(list.entities.size() == 2);
    CHECK(list.entities[0] < list.entities[1]);
    // Find each by its entity: the lamp where it was placed, the spot shining down.
    const size_t lampAt = list.entities[0] == lamp.id() ? 0 : 1;
    const size_t spotAt = 1 - lampAt;
    CHECK(list.entities[spotAt] == spot.id());
    CHECK(list.lights[lampAt].base.z == doctest::Approx(3.f));
    CHECK(list.lights[lampAt].edge2.x < -1.f);
    CHECK(list.lights[spotAt].edge1.y == doctest::Approx(-1.f).epsilon(1e-4));
    CHECK(list.lights[spotAt].edge2.x > 0.f);
    // The same scene gives the same list, byte for byte (the renderer rewrites only what changed).
    const SceneLightList again = SceneLights(world);
    CHECK(std::memcmp(again.lights.data(), list.lights.data(), list.lights.size() * sizeof(shader::TriangleLight)) == 0);

    // Off, switched off in the Hierarchy, or in prefab mode: not drawn.
    std::string error;
    REQUIRE(document.SetOverride(lamp, "PointLight#1a1a", "enabled", false, error));
    CHECK(SceneLights(world).lights.size() == 1);
    document.RevertOverride(lamp, "PointLight#1a1a", "enabled");
    document.SetActive(spot, false);
    CHECK(SceneLights(world).lights.size() == 1);
    document.SetActive(spot, true);
    world.SetStageMode(true);
    CHECK(SceneLights(world).lights.empty());
    world.SetStageMode(false);
}

TEST_CASE("The light list's numbers: a Point Light added between frames keeps the others' history")
{
    // Triangles of one emissive instance, then two lamps; then a third lamp comes in before them.
    const std::vector<LightRange> before = { { 10, 0, 0, 4 }, { 20, 0xFFFFFFFFu, 4, 1 }, { 30, 0xFFFFFFFFu, 5, 1 } };
    const std::vector<LightRange> after = { { 10, 0, 0, 4 }, { 15, 0xFFFFFFFFu, 4, 1 }, { 20, 0xFFFFFFFFu, 5, 1 }, { 30, 0xFFFFFFFFu, 6, 1 } };
    const std::vector<uint32_t> remap = BuildLightRemap(before, 6, after, 7);
    REQUIRE(remap.size() == 7 + 6);
    CHECK(remap[4] == kNoLight);   // the new lamp
    CHECK(remap[5] == 4);          // lamp 20: was 4, now 5
    CHECK(remap[6] == 5);
    CHECK(remap[7 + 4] == 5);      // and back
}

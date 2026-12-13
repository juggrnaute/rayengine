// RayEngine - the sun (lights and sky L1): its constants (a disc whose light adds up to its
// Intensity), the Directional Light component, and which way the renderer's sun points.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include "render/SceneSun.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kSunPrefab = Guid::Parse("5a5a5a5aa1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData SunPrefab()
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "e1f04c2b";
        root.name = "Sun";
        ComponentData light{ "DirectionalLight#5a5a" };
        light.fields["intensity"] = 4.0;
        root.components.push_back(light);
        prefab.entities.push_back(root);
        return prefab;
    }
}

TEST_CASE("The sun's constants: a disc Angular Diameter across, whose light adds up to Colour x Intensity")
{
    const shader::SunConstants sun = shader::MakeSunConstants(float3(0.f, 2.f, 0.f), float3(1.f, 0.5f, 0.25f), 10.f, 0.53f);
    CHECK(shader::SunEnabled(sun));
    CHECK(sun.direction.y == doctest::Approx(1.f));
    const float radius = 0.265f * 3.14159265f / 180.f;
    CHECK(sun.cosRadius == doctest::Approx(std::cos(radius)));
    CHECK(sun.solidAngle == doctest::Approx(2.0 * 3.14159265 * (1.0 - std::cos(double(radius)))).epsilon(1e-4));
    // Radiance over the disc's solid angle gives back what a surface facing it receives.
    CHECK(shader::SunRadiance(sun).x * sun.solidAngle == doctest::Approx(10.f));
    CHECK(sun.irradiance.y == doctest::Approx(5.f));
    // No light, or no direction: no sun. A tiny diameter is kept at a tenth of a degree.
    CHECK_FALSE(shader::SunEnabled(shader::MakeSunConstants(float3(0.f, 1.f, 0.f), float3(1.f), 0.f, 0.53f)));
    CHECK_FALSE(shader::SunEnabled(shader::MakeSunConstants(float3(0.f), float3(1.f), 1.f, 0.53f)));
    CHECK(shader::MakeSunConstants(float3(0.f, 1.f, 0.f), float3(1.f), 1.f, 0.f).solidAngle > 0.f);
    // The drawn disc is the same unless Shadow Angle is set.
    CHECK(sun.drawnCosRadius == doctest::Approx(sun.cosRadius));
    CHECK(sun.drawnSolidAngle == doctest::Approx(sun.solidAngle));
}

TEST_CASE("The sun's shadows: a cone Shadow Angle wide, apart from the disc drawn")
{
    // Shadows from a 4-degree cone, the disc drawn the real sun's size (haze scattering the light).
    const shader::SunConstants sun = shader::MakeSunConstants(float3(0.f, 1.f, 0.f), float3(1.f), 10.f, 0.53f, 4.f);
    CHECK(sun.cosRadius == doctest::Approx(std::cos(2.f * 3.14159265f / 180.f)));
    CHECK(sun.drawnCosRadius == doctest::Approx(std::cos(0.265f * 3.14159265f / 180.f)));
    CHECK(sun.solidAngle > 50.f * sun.drawnSolidAngle);
    // The same light either way: each spread over its own size.
    CHECK(shader::SunRadiance(sun).x * sun.solidAngle == doctest::Approx(10.f));
    CHECK(sun.irradiance.x / sun.drawnSolidAngle * sun.drawnSolidAngle == doctest::Approx(10.f));
    // The constants as the shaders lay them out (a multiple of 16 bytes in a constant buffer).
    CHECK(sizeof(shader::SunConstants) == 48);
}

TEST_CASE("Directional Light: a value component with the real sun's size and a bright-but-not-blown default")
{
    const ValueType* type = FindValueType("DirectionalLight");
    REQUIRE(type);
    CHECK(std::string(type->label) == "Directional Light");
    CHECK(ComponentLabel("DirectionalLight") == "Directional Light");
    const Json::Value fields = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(fields["intensity"].asFloat() == doctest::Approx(10.f));
    CHECK(fields["angularDiameter"].asFloat() == doctest::Approx(0.53f));
    CHECK(fields["shadowAngle"].asFloat() == 0.f);   // (0: the disc's; a scene from before keeps its shadows)
    CHECK(fields["enabled"].asBool());
}

TEST_CASE("The renderer's sun: the first Directional Light that is on and drawn, shining along its entity's forward (+Z)")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kSunPrefab, "Sun.prefab", SunPrefab());
    size_t count = 0;
    CHECK_FALSE(shader::SunEnabled(SceneSun(world, &count)));
    CHECK(count == 0);

    // Unrotated it shines along +Z (decision 0017): the sun is towards -Z.
    const flecs::entity a = document.AddInstance(kSunPrefab, float3(0.f, 5.f, 0.f));
    world.UpdateTransforms();
    shader::SunConstants sun = SceneSun(world, &count);
    CHECK(count == 1);
    REQUIRE(shader::SunEnabled(sun));
    CHECK(sun.direction.z == doctest::Approx(-1.f));
    CHECK(sun.irradiance.x == doctest::Approx(4.f));   // (the prefab's Intensity, white-ish Colour's red is 1)

    // Tilted 90 degrees down (X 90: a positive tilt aims down): it shines straight down, the sun is
    // overhead. Its position doesn't matter (it's far away).
    document.SetPlacement(a, { float3(7.f, -3.f, 2.f), float3(90.f, 0.f, 0.f), float3(1.f) });
    world.UpdateTransforms();
    sun = SceneSun(world);
    CHECK(sun.direction.y == doctest::Approx(1.f).epsilon(1e-4));

    // Switched off, or in prefab mode: no sun. A second one is counted (only one is used).
    std::string error;
    REQUIRE(document.SetOverride(a, "DirectionalLight#5a5a", "enabled", false, error));
    CHECK_FALSE(shader::SunEnabled(SceneSun(world)));
    document.RevertOverride(a, "DirectionalLight#5a5a", "enabled");
    document.SetActive(a, false);
    CHECK_FALSE(shader::SunEnabled(SceneSun(world)));
    document.SetActive(a, true);
    world.SetStageMode(true);
    CHECK_FALSE(shader::SunEnabled(SceneSun(world)));
    world.SetStageMode(false);
    document.AddInstance(kSunPrefab, float3(0.f));
    world.UpdateTransforms();
    SceneSun(world, &count);
    CHECK(count == 2);
}

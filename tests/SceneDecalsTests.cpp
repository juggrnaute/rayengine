// RayEngine - tests: the Decal component and the scene's decals as the renderer takes them
// (render/SceneDecals, decals D1): the component's fields, which decals are drawn, their box in the
// world, and the stamp that says when the grid must be made again.

#include "render/SceneDecals.h"
#include "scene/DecalGrid.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

#include <doctest/doctest.h>

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kDecalPrefab = Guid::Parse("dec0dec0a1b24c3d8e9f0a1b2c3d4e5f").value();
    const char* kMaterial = "11112222333344445555666677778888";

    PrefabFileData DecalPrefab(const char* material = kMaterial)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "d1d2d3d4";
        root.name = "Grime";
        ComponentData decal{ "Decal#5b5b" };
        decal.fields["material"] = material;
        root.components = { decal };
        prefab.entities.push_back(root);
        return prefab;
    }
}

TEST_CASE("Decal: a value component with a Material, a Size of 1 by 1 by 0.5 m and an Opacity of 1")
{
    const ValueType* type = FindValueType("Decal");
    REQUIRE(type);
    REQUIRE(FindValueField(*type, "material"));
    CHECK(FindValueField(*type, "material")->kind == ValueKind::Material);
    const Json::Value defaults = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(defaults["size"][0].asFloat() == doctest::Approx(1.f));
    CHECK(defaults["size"][2].asFloat() == doctest::Approx(0.5f));
    CHECK(defaults["opacity"].asFloat() == doctest::Approx(1.f));
}

TEST_CASE("Decals: the scene's, with a material and drawn; its box is its Size at the object's place; the stamp follows changes")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kDecalPrefab, "Grime.prefab", DecalPrefab());
    const flecs::entity a = document.AddInstance(kDecalPrefab, float3(4.f, 1.f, -2.f));
    world.UpdateTransforms();
    std::vector<DecalSeen> seen = SceneDecals(world);
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].entity == a.id());
    CHECK(seen[0].material == Guid::Parse(kMaterial).value());
    CHECK(seen[0].opacity == doctest::Approx(1.f));
    // The box: 1 m wide and high, half a metre deep along +Z, centred on the object.
    const float3 corner = seen[0].boxToWorld.transformPoint(float3(0.5f, 0.5f, 0.5f));
    CHECK(corner.x == doctest::Approx(4.5f));
    CHECK(corner.y == doctest::Approx(1.5f));
    CHECK(corner.z == doctest::Approx(-1.75f));

    // As the grid takes it: a point in the box finds it, one past its depth doesn't.
    CHECK(seen[0].angleFade == doctest::Approx(75.f));   // (the component's defaults)
    CHECK(seen[0].priority == 0);
    const DecalGridData grid = BuildDecalGrid({ { seen[0].boxToWorld, 3u, seen[0].opacity } });
    CHECK(DecalsAt(grid, float3(4.2f, 1.2f, -2.1f)).size() == 1);
    CHECK(DecalsAt(grid, float3(4.2f, 1.2f, -1.6f)).empty());

    const uint64_t stamp = DecalsStamp(seen);
    CHECK(DecalsStamp(SceneDecals(world)) == stamp);   // (nothing changed)
    std::string error;
    REQUIRE(document.SetOverride(a, "Decal#5b5b", "opacity", 0.5, error));
    seen = SceneDecals(world);
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].opacity == doctest::Approx(0.5f));
    CHECK(DecalsStamp(seen) != stamp);

    const uint64_t before = DecalsStamp(seen);
    REQUIRE(document.SetOverride(a, "Decal#5b5b", "priority", 3.0, error));
    seen = SceneDecals(world);
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].priority == 3);
    CHECK(DecalsStamp(seen) != before);   // (the grid's order depends on it)

    // Opacity 0, or no material: not drawn.
    REQUIRE(document.SetOverride(a, "Decal#5b5b", "opacity", 0.0, error));
    CHECK(SceneDecals(world).empty());
    REQUIRE(document.SetOverride(a, "Decal#5b5b", "opacity", 1.0, error));
    REQUIRE(document.SetOverride(a, "Decal#5b5b", "material", std::string(), error));
    CHECK(SceneDecals(world).empty());
}

#include "editor/PlacementEdits.h"

namespace
{
    // Where the placement's own axis `local` points in the world.
    float3 Turned(const SceneDocument::Placement& placement, const float3& local)
    {
        return applyQuat(RotationFromEulerDegrees(placement.rotationDegrees), local);
    }
}

TEST_CASE("Decals: dropped on a surface, a decal faces into it, its top to the sky on a wall, turned about the way it projects")
{
    // A wall facing the viewer along +X: the decal projects along -X, its top up.
    SceneDocument::Placement wall = DecalPlacementOn(float3(3.f, 1.f, 2.f), float3(1.f, 0.f, 0.f), 0.f);
    CHECK(wall.position.x == doctest::Approx(3.f));
    CHECK(dot(Turned(wall, float3(0.f, 0.f, 1.f)), float3(-1.f, 0.f, 0.f)) == doctest::Approx(1.f).epsilon(1e-3));
    CHECK(dot(Turned(wall, float3(0.f, 1.f, 0.f)), float3(0.f, 1.f, 0.f)) == doctest::Approx(1.f).epsilon(1e-3));

    // A floor: it projects straight down.
    const SceneDocument::Placement floor = DecalPlacementOn(float3(0.f), float3(0.f, 1.f, 0.f), 0.f);
    CHECK(dot(Turned(floor, float3(0.f, 0.f, 1.f)), float3(0.f, -1.f, 0.f)) == doctest::Approx(1.f).epsilon(1e-3));

    // A slope, turned 90 degrees: still into the surface, its own top now where its side was.
    const float3 slope = normalize(float3(0.3f, 1.f, -0.4f));
    const SceneDocument::Placement upright = DecalPlacementOn(float3(0.f), slope, 0.f);
    const SceneDocument::Placement turned = DecalPlacementOn(float3(0.f), slope, 90.f);
    CHECK(dot(Turned(turned, float3(0.f, 0.f, 1.f)), -slope) == doctest::Approx(1.f).epsilon(1e-3));
    CHECK(std::abs(dot(Turned(turned, float3(0.f, 1.f, 0.f)), Turned(upright, float3(1.f, 0.f, 0.f)))) == doctest::Approx(1.f).epsilon(1e-3));

    // In the grid, the box it gives holds the point it was dropped on.
    DecalInput input;
    input.boxToWorld = scaling(float3(1.f, 1.f, 0.5f)) * affine3(RotationFromEulerDegrees(wall.rotationDegrees).toMatrix(), wall.position);
    CHECK(DecalsAt(BuildDecalGrid({ input }), float3(3.f, 1.f, 2.f)).size() == 1);
}

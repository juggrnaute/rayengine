// RayEngine - placing on surfaces (Milestone 1, step 8c): what a ray passes through while an
// instance is placed, the scatter brush's choices (filling its circle up to the density, spacing,
// rotation along the surface, sizes), and one brush stroke as one undo step.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/GizmoMath.h"
#include "editor/Placing.h"
#include "scene/SceneFiles.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kRockMesh = Guid::Parse("9a3c0b7e2f514c8d8e1f6a2b3c4d5e6f").value();
    const Guid kRock = Guid::Parse("77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b").value();
    const Guid kTorchMesh = Guid::Parse("1b2c3d4e5f60718293a4b5c6d7e8f901").value();
    const Guid kTorch = Guid::Parse("2c3d4e5f60718293a4b5c6d7e8f90112").value();

    PrefabFileData MeshPrefab(const char* name, const Guid& mesh, bool child)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "e1f04c2a";
        root.name = name;
        ComponentData staticMesh{ "StaticMesh#5b1d" };
        staticMesh.fields["mesh"] = mesh.ToString();
        root.components.push_back(staticMesh);
        root.components.push_back(ComponentData{ "MaterialSlots#c77e" });
        prefab.entities.push_back(root);
        if (child)
        {
            PrefabEntityData flame;
            flame.id = "5e7a91c0";
            flame.name = "Flame";
            flame.parent = "e1f04c2a";
            flame.position = float3(0.f, 1.f, 0.f);
            flame.components.push_back(staticMesh);
            prefab.entities.push_back(flame);
        }
        return prefab;
    }

    struct Fixture
    {
        SceneWorld world;
        SceneDocument document{ world };
        EditorScene scene{ world, document };
        CommandHistory history;
        Fixture()
        {
            document.SetPrefab(kRock, "Rocks/Rock.prefab", MeshPrefab("Rock", kRockMesh, false));
            document.SetPrefab(kTorch, "Props/Torch.prefab", MeshPrefab("Torch", kTorchMesh, true));
        }
        size_t Count(const Guid& prefab) const
        {
            size_t n = 0;
            for (const flecs::entity line : document.InstancesInOrder())
                n += line.get<InstanceInfo>().prefab == prefab ? 1 : 0;
            return n;
        }
    };

    bool Near(const float3& a, const float3& b, float tolerance = 1e-3f) { return length(a - b) < tolerance; }
}

TEST_CASE("Placing: a ray passes through the instance being placed, its parts and what hangs under it")
{
    Fixture f;
    const flecs::entity torch = f.document.AddInstance(kTorch, float3(0.f));
    const flecs::entity rock = f.document.AddInstance(kRock, float3(5.f, 0.f, 0.f));
    std::string error;
    REQUIRE(f.document.SetParent(rock, f.document.AddressOf(torch), true));
    const std::vector<flecs::entity_t> drawn = DrawnEntities(torch);
    CHECK(drawn.size() == 3);   // the torch, its flame, the rock hung under it
    CHECK(std::find(drawn.begin(), drawn.end(), rock.id()) != drawn.end());
    CHECK(std::find(drawn.begin(), drawn.end(), f.document.Find(f.document.AddressOf(torch) + "/5e7a91c0").id()) != drawn.end());
    CHECK(DrawnEntities(flecs::entity()).empty());
}

TEST_CASE("Scatter brush: points cover the disk, the circle's capacity follows the density, the radius on screen follows the distance")
{
    std::mt19937 random(7);
    const std::vector<float2> points = DiskPoints(2000, random);
    size_t innerHalf = 0;
    for (const float2& p : points)
    {
        CHECK(length(p) <= 1.0001f);
        innerHalf += length(p) < std::sqrt(0.5f) ? 1 : 0;
    }
    CHECK(innerHalf == doctest::Approx(1000).epsilon(0.08));   // half the area inside radius sqrt(1/2)

    ScatterSettings settings;
    settings.radius = 2.f;
    settings.density = 1.f;
    CHECK(ScatterTarget(settings) == 13);   // pi * 4
    settings.density = 0.001f;
    CHECK(ScatterTarget(settings) == 1);    // never less than one
    settings.density = 0.f;
    CHECK(ScatterTarget(settings) == 0);

    // 1 m at 10 m with a 60 degree view, 1000 pixels high: about 87 pixels.
    CHECK(BrushPixels(1.f, 10.f, 60.f, 1000.f) == doctest::Approx(86.6f).epsilon(0.01));
    CHECK(BrushPixels(1.f, 20.f, 60.f, 1000.f) == doctest::Approx(43.3f).epsilon(0.01));
}

TEST_CASE("Scatter brush: rotations are turns about up, or about the surface's normal")
{
    const float3 plain = ScatterRotation(float3(0.f, 1.f, 0.f), 30.f, false);
    CHECK(Near(plain, float3(0.f, 30.f, 0.f)));
    CHECK(Near(ScatterRotation(float3(0.f, 1.f, 0.f), 30.f, true), float3(0.f, 30.f, 0.f)));   // on flat ground: the same
    // On a wall facing +X, the instance's up points along +X.
    for (float yaw : { 0.f, 45.f, 200.f })
    {
        SceneDocument::Placement placement;
        placement.rotationDegrees = ScatterRotation(float3(1.f, 0.f, 0.f), yaw, true);
        const affine3 m = PlacementMatrix(placement);
        CHECK(Near(normalize(m.m_linear.row1), float3(1.f, 0.f, 0.f)));
    }
    // A slope: up follows it.
    SceneDocument::Placement slope;
    slope.rotationDegrees = ScatterRotation(normalize(float3(0.f, 1.f, 1.f)), 90.f, true);
    CHECK(Near(normalize(PlacementMatrix(slope).m_linear.row1), normalize(float3(0.f, 1.f, 1.f))));
}

TEST_CASE("Scatter brush: a dab fills the circle up to the density, keeps its spacing, skips what's outside, and stops when full")
{
    ScatterSettings settings;
    settings.prefabs = { kRock, kTorch };
    settings.radius = 2.f;
    settings.density = 1.f;     // 13 in the circle
    settings.spacing = 0.3f;
    settings.scaleMin = 0.5f;
    settings.scaleMax = 1.5f;
    std::mt19937 random(11);
    std::vector<ScatterHit> hits;
    for (const float2& p : DiskPoints(256, random))
        hits.push_back({ float3(p.x * 2.5f, 0.f, p.y * 2.5f), float3(0.f, 1.f, 0.f) });   // some fall outside the circle

    std::vector<float3> existing = { float3(0.f), float3(1.f, 0.f, 0.f) };
    const std::vector<ScatterPlacement> first = ChooseScatter(settings, float3(0.f), hits, existing, random);
    CHECK(first.size() == 11);   // 13, less the two already there
    bool both[2] = { false, false };
    for (const ScatterPlacement& p : first)
    {
        CHECK(length(p.placement.position) <= 2.f);
        CHECK(p.placement.scale.x >= 0.5f);
        CHECK(p.placement.scale.x <= 1.5f);
        CHECK(p.placement.scale.x == p.placement.scale.y);
        for (const float3& e : existing)
            CHECK(length(e - p.placement.position) >= 0.3f);
        both[p.prefab == kRock ? 0 : 1] = true;
    }
    CHECK(both[0]);
    CHECK(both[1]);
    for (size_t i = 0; i < first.size(); ++i)
        for (size_t j = i + 1; j < first.size(); ++j)
            CHECK(length(first[i].placement.position - first[j].placement.position) >= 0.3f);

    // Painting the same spot again adds nothing: the circle is full.
    for (const ScatterPlacement& p : first)
        existing.push_back(p.placement.position);
    CHECK(ChooseScatter(settings, float3(0.f), hits, existing, random).empty());
    // No prefabs: nothing.
    settings.prefabs.clear();
    CHECK(ChooseScatter(settings, float3(5.f, 0.f, 0.f), hits, {}, random).empty());
}

TEST_CASE("Scatter brush: a stroke (paint, more paint, erase) is one undo step; redo brings back the same instances; a Group takes them")
{
    Fixture f;
    const flecs::entity group = f.document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(10.f, 0.f, 0.f), float3(0.f), float3(1.f), "",
        "Rocks");
    const std::string groupId = f.document.AddressOf(group);
    f.scene.SetSelection({ groupId });
    auto rockAt = [](float x) {
        ScatterPlacement p;
        p.prefab = kRock;
        p.placement.position = float3(x, 0.f, 0.f);
        return p;
    };
    REQUIRE(f.history.Execute(std::make_unique<ScatterStrokeCommand>(std::vector<ScatterPlacement>{ rockAt(11.f), rockAt(12.f) }, groupId, 5), f.scene));
    REQUIRE(f.history.Execute(std::make_unique<ScatterStrokeCommand>(std::vector<ScatterPlacement>{ rockAt(13.f) }, groupId, 5), f.scene));
    CHECK(f.Count(kRock) == 3);
    // In the Group, where they were put in the world.
    std::vector<std::string> rocks;
    for (const flecs::entity line : f.document.InstancesInOrder())
        if (line.get<InstanceInfo>().prefab == kRock)
        {
            rocks.push_back(line.get<InstanceInfo>().id);
            CHECK(f.document.ParentAddress(line) == groupId);
        }
    f.world.UpdateTransforms();
    CHECK(Near(f.document.WorldOf(f.document.FindInstance(rocks[0])).m_translation, float3(11.f, 0.f, 0.f)));
    CHECK(Near(f.document.GetPlacement(f.document.FindInstance(rocks[0])).position, float3(1.f, 0.f, 0.f)));   // relative to the Group

    // Erasing in the same stroke (one of them).
    REQUIRE(f.history.Execute(std::make_unique<ScatterStrokeCommand>(std::vector<std::string>{ rocks[1] }, 5), f.scene));
    f.history.EndGesture();
    CHECK(f.Count(kRock) == 2);
    CHECK(f.history.UndoCount() == 1);
    CHECK(f.history.NextUndo()->Name() == "Scatter Brush");
    CHECK(f.scene.Selection() == std::vector<std::string>{ groupId });   // the selection stays

    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.Count(kRock) == 0);
    CHECK(f.document.FindInstance(groupId));
    REQUIRE(f.history.Redo(f.scene));
    CHECK(f.Count(kRock) == 2);
    CHECK(f.document.FindInstance(rocks[0]));
    CHECK(f.document.FindInstance(rocks[2]));
    CHECK_FALSE(f.document.FindInstance(rocks[1]));

    // A separate erase stroke at the top level, then its undo brings them back where they were.
    REQUIRE(f.history.Execute(std::make_unique<ScatterStrokeCommand>(std::vector<std::string>{ rocks[0], rocks[2] }, 6), f.scene));
    f.history.EndGesture();
    CHECK(f.history.NextUndo()->Name() == "Erase 2 instances");
    CHECK(f.Count(kRock) == 0);
    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.Count(kRock) == 2);
    CHECK(f.document.ParentAddress(f.document.FindInstance(rocks[0])) == groupId);

    // Painting into a Group that's gone: nothing happens.
    CHECK_FALSE(f.history.Execute(std::make_unique<ScatterStrokeCommand>(std::vector<ScatterPlacement>{ rockAt(0.f) }, "deadbeef", 7), f.scene));
}

// RayEngine - the 100,000-instance test (Milestone 1, step 5), CPU side: scene load and save,
// memory per instance, storage tables, a prefab edit reaching every instance, render variants,
// the GPU instance list and world transforms; and the editor's work on all of them at once
// (grouped Hierarchy and search, Inspector and Transform of a full selection, delete and undo). Prints its measurements; fails only on budgets
// from the spec (docs/spec/03-assets-and-editor.md, "Responsiveness budgets") with a wide margin,
// so a slow test machine doesn't fail it. Run with -ts=scale to see the numbers on their own.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/Commands.h"
#include "editor/GizmoMath.h"
#include "editor/HierarchyRows.h"
#include "editor/PlacementEdits.h"
#include "render/GpuSceneBuilder.h"
#include "scene/ComponentReflection.h"
#include "scene/RenderVariants.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "stats/ProcessMemory.h"
#include "stats/Stopwatch.h"

#include <cstdio>

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kRockMesh = Guid::Parse("9a3c0b7e2f514c8d8e1f6a2b3c4d5e6f").value();
    const Guid kBoulderMesh = Guid::Parse("1111111122223333444455556666777f").value();
    const Guid kStone = Guid::Parse("3f2a9c1e7b4d4e0f9a8b6c5d4e3f2a1b").value();
    const Guid kWetStone = Guid::Parse("b0c41d9e5f6a4b3c8d2e1f0a9b8c7d6e").value();
    const Guid kRockPrefab = Guid::Parse("77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b").value();
    const Guid kBoulderPrefab = Guid::Parse("c3b2a1f0e9d84c7b6a5f4e3d2c1b0a99").value();

    PrefabFileData MakePrefab(const char* name, const Guid& mesh, const Guid& material)
    {
        PrefabEntityData root;
        root.id = NewEntityId();
        root.name = name;
        ComponentData meshComponent{ "StaticMesh#5b1d" };
        meshComponent.fields["mesh"] = mesh.ToString();
        ComponentData slots{ "MaterialSlots#c77e" };
        slots.fields["Rock"] = material.ToString();
        root.components = { meshComponent, slots };
        PrefabFileData prefab;
        prefab.entities.push_back(root);
        return prefab;
    }

    // N instances on a grid with varied rotation and scale, 9 in 10 rocks and 1 in 10 boulders;
    // every 1000th instance overrides its material (a realistic handful of hand tweaks).
    SceneFileData MakeScene(uint32_t count)
    {
        SceneFileData scene;
        scene.instances.reserve(count);
        const uint32_t side = uint32_t(std::ceil(std::sqrt(double(count))));
        for (uint32_t i = 0; i < count; ++i)
        {
            InstanceData instance;
            char id[16];
            std::snprintf(id, sizeof(id), "%08x", i * 2654435761u);
            instance.id = id;
            const bool boulder = i % 10 == 9;
            instance.prefab = boulder ? kBoulderPrefab : kRockPrefab;
            instance.prefabPath = boulder ? "Rocks/Boulder.prefab" : "Rocks/Rock.prefab";
            instance.position = float3(float(i % side) * 2.f, 0.f, float(i / side) * 2.f);
            instance.rotation = float3(0.f, float(i % 360), 0.f);
            instance.scale = float3(0.8f + 0.1f * float(i % 5));
            if (i % 1000 == 0)
                instance.overrides["MaterialSlots#c77e"]["Rock"] = kWetStone.ToString();
            scene.instances.push_back(std::move(instance));
        }
        return scene;
    }

    // Two meshes, ray traced; indices are what RenderVariants::Apply hands out.
    MeshTable MakeMeshTable(size_t count)
    {
        MeshTable table(count);
        for (size_t i = 0; i < count; ++i)
        {
            table[i].rayTraced = true;
            table[i].firstGeometryIndex = uint32_t(i);
            table[i].geometryCount = 1;
        }
        return table;
    }

    void Report(const std::string& what, double ms)
    {
        const std::string line = what + ": " + std::to_string(int(ms + 0.5)) + " ms";
        MESSAGE(line);
    }
}

TEST_CASE("100,000 instances: load, memory, prefab edit, save" * doctest::test_suite("scale"))
{
    const uint32_t count = 100000;
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", MakePrefab("Rock", kRockMesh, kStone));
    document.SetPrefab(kBoulderPrefab, "Rocks/Boulder.prefab", MakePrefab("Boulder", kBoulderMesh, kStone));

    // The scene file as text, the way the engine reads it from disk.
    Stopwatch timer;
    const std::string text = FormatSceneFile(MakeScene(count));
    MESSAGE("Scene file: " << text.size() / 1024 << " KB for " << count << " instances");

    timer.Restart();
    SceneFileData parsed;
    std::string error;
    REQUIRE(ParseSceneFile(text, parsed, error));
    const double parseMs = timer.Milliseconds();
    Report("Parse scene file", parseMs);

    const uint64_t memoryBefore = HeapBytesInUse();
    timer.Restart();
    document.LoadScene(parsed);
    const double loadMs = timer.Milliseconds();
    Report("Create instances", loadMs);
    timer.Restart();
    world.UpdateTransforms();
    Report("World transforms (first time)", timer.Milliseconds());
    const uint64_t memoryAfter = HeapBytesInUse();
    CHECK(document.InstanceCount() == count);
    const uint64_t perInstance = memoryAfter > memoryBefore ? (memoryAfter - memoryBefore) / count : 0;
    if (memoryBefore > 0)   // measurable on Linux only
    {
        MESSAGE("Memory: " << perInstance << " bytes per instance (" << (memoryAfter - memoryBefore) / (1024 * 1024) << " MB in all)");
        CHECK(perInstance < 400);
    }
    // Rocks, boulders, rocks with a material override, the prefabs, and the built-in Group
    // prefab: five tables. A plain instance's components: Transform 40, WorldTransform 48,
    // InstanceInfo 64 (56 with a Mac's standard library, whose std::string is 24 bytes, not 32).
    CHECK(world.TableCount() == 5);
    CHECK(world.Tables().front().bytesPerEntity == 120 + sizeof(std::string));
    for (const SceneWorld::TableInfo& table : world.Tables())
        MESSAGE("Table with " << table.entities << " entities, " << table.bytesPerEntity << " bytes each: " << table.type);

    // Variants: the two prefabs plus the instances with a material override.
    timer.Restart();
    RenderVariants variants;
    variants.Collect(world);
    std::vector<uint32_t> meshIndex;
    for (size_t i = 0; i < variants.List().size(); ++i)
        meshIndex.push_back(uint32_t(i));
    variants.Apply(world, meshIndex);
    Report("Render variants (collect and apply)", timer.Milliseconds());
    CHECK(variants.List().size() == 3);   // rock, boulder, wet rock

    const MeshTable meshes = MakeMeshTable(8);
    GpuSceneData gpu;
    timer.Restart();
    BuildGpuSceneData(world, meshes, gpu);
    Report("GPU instance list", timer.Milliseconds());
    CHECK(gpu.instances.size() == count);

    // A prefab edit: the rock's material changes. Every rock without an override follows.
    timer.Restart();
    document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", MakePrefab("Rock", kRockMesh, kWetStone));
    variants.Collect(world);
    meshIndex.clear();
    for (size_t i = 0; i < variants.List().size(); ++i)
        meshIndex.push_back(uint32_t(i));
    variants.Apply(world, meshIndex);
    world.UpdateTransforms();
    BuildGpuSceneData(world, meshes, gpu);
    const double propagateMs = timer.Milliseconds();
    Report("Prefab edit reaching every instance (ECS + GPU instance list)", propagateMs);
    CHECK(gpu.instances.size() == count);
    CHECK(document.FindInstance(parsed.instances[1].id).get<MaterialSlots>().slots.at("Rock") == kWetStone);

    // Saving: back to file data and text.
    timer.Restart();
    const std::string saved = FormatSceneFile(document.SaveScene());
    const double saveMs = timer.Milliseconds();
    Report("Save scene (to text)", saveMs);
    CHECK(saved == text);

    // Budgets: edit a prefab and see all instances update under 1 s; open and save in a few seconds.
    CHECK(propagateMs < 1000.0);
    CHECK(parseMs + loadMs < 5000.0);
    CHECK(saveMs < 5000.0);
}

TEST_CASE("100,000 instances: the Hierarchy, the Inspector with all selected, delete all and undo" * doctest::test_suite("scale"))
{
    const uint32_t count = 100000;
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", MakePrefab("Rock", kRockMesh, kStone));
    document.SetPrefab(kBoulderPrefab, "Rocks/Boulder.prefab", MakePrefab("Boulder", kBoulderMesh, kStone));
    document.LoadScene(MakeScene(count));
    world.UpdateTransforms();

    // The Hierarchy's entries (as Editor::RebuildHierarchyEntries makes them), then its rows.
    Stopwatch timer;
    std::vector<HierarchyEntry> entries;
    std::vector<std::string> ids;
    for (flecs::entity instance : document.InstancesInOrder())
    {
        const InstanceInfo& info = instance.get<InstanceInfo>();
        const flecs::entity prefab = instance.target(flecs::IsA);
        entries.push_back({ info.id, instance.get<Name>().value, info.prefab.ToString(), prefab.get<Name>().value });
        ids.push_back(info.id);
    }
    const double entriesMs = timer.Milliseconds();
    Report("Hierarchy entries (after instances are added or removed)", entriesMs);
    timer.Restart();
    HierarchyRows rows = BuildHierarchyRows(entries, "", {});
    const double rowsMs = timer.Milliseconds();
    Report("Hierarchy rows, grouped by prefab", rowsMs);
    CHECK(rows.groups.size() == 2);
    CHECK(rows.rows.size() == count + 2);
    timer.Restart();
    rows = BuildHierarchyRows(entries, "boulder", {});
    const double searchMs = timer.Milliseconds();
    Report("Hierarchy search (one keystroke)", searchMs);
    CHECK(rows.rows.size() == count / 10 + 1);

    // Everything selected: the Inspector's shared components and Transform summary.
    timer.Restart();
    std::vector<flecs::entity> instances;
    for (const std::string& id : ids)
        instances.push_back(document.FindInstance(id));
    const SelectionView view = InspectInstances(instances, nullptr);
    const double inspectMs = timer.Milliseconds();
    Report("Inspector, all selected (shared components)", inspectMs);
    CHECK(view.components.size() == 2);
    CHECK(view.components[0].fields[0].mixed);   // rock and boulder meshes
    timer.Restart();
    const PlacementSummary summary = SummarizePlacements(document, ids, ids.back());
    const double summaryMs = timer.Milliseconds();
    Report("Inspector, all selected (Transform, mixed values)", summaryMs);
    CHECK(summary.mixed[0][0]);

    // Delete everything, then undo.
    EditorScene scene(world, document);
    CommandHistory history;
    scene.SetSelection(ids);
    timer.Restart();
    REQUIRE(history.Execute(std::make_unique<DeleteInstancesCommand>(ids), scene));
    world.UpdateTransforms();
    const double deleteMs = timer.Milliseconds();
    Report("Delete 100,000 instances", deleteMs);
    CHECK(document.InstanceCount() == 0);
    timer.Restart();
    REQUIRE(history.Undo(scene));
    world.UpdateTransforms();
    const double undoMs = timer.Milliseconds();
    Report("Undo the delete (all back, overrides included)", undoMs);
    CHECK(document.InstanceCount() == count);
    CHECK(scene.Selection().size() == count);

    // Budgets with a wide margin (the spec's "select all and move under 100 ms" is for step 9,
    // measured on the desktop).
    CHECK(entriesMs + rowsMs < 2000.0);
    CHECK(searchMs < 1000.0);
    CHECK(inspectMs + summaryMs < 1000.0);
    CHECK(deleteMs < 5000.0);
    CHECK(undoMs < 5000.0);
}

TEST_CASE("100,000 instances: select all and move with the gizmo (a drag, frame by frame)" * doctest::test_suite("scale"))
{
    // Step 9's budget: select all and move under 100 ms. What the editor does on the CPU for a
    // move-handle drag of the whole selection (EditorViewport.cpp's DrawGizmo): measuring the
    // selection when the drag begins, then every frame working out each instance's placement,
    // applying it (merged into one undo step), the world transforms, the GPU instance list's moved
    // entries, and the Inspector's Transform. (The GPU's own share, uploading the moved transforms
    // and rebuilding the TLAS, measured 1.3 ms for 100,000 on the desktop.)
    const uint32_t count = 100000;
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", MakePrefab("Rock", kRockMesh, kStone));
    document.SetPrefab(kBoulderPrefab, "Rocks/Boulder.prefab", MakePrefab("Boulder", kBoulderMesh, kStone));
    document.LoadScene(MakeScene(count));
    world.UpdateTransforms();
    RenderVariants variants;
    variants.Collect(world);
    std::vector<uint32_t> meshIndex;
    for (size_t i = 0; i < variants.List().size(); ++i)
        meshIndex.push_back(uint32_t(i));
    variants.Apply(world, meshIndex);
    const MeshTable meshes = MakeMeshTable(8);
    GpuSceneData gpu;
    BuildGpuSceneData(world, meshes, gpu);
    REQUIRE(gpu.instances.size() == count);
    GpuSceneMoves moves;
    moves.Reset(gpu);
    world.TakeMoved();

    EditorScene scene(world, document);
    CommandHistory history;
    std::vector<std::string> ids;
    for (flecs::entity instance : document.InstancesInOrder())
        ids.push_back(instance.get<InstanceInfo>().id);
    scene.SetSelection(ids);

    // The drag begins.
    Stopwatch timer;
    std::vector<SetPlacementCommand::Change> targets;
    std::vector<affine3> parents;
    targets.reserve(count);
    parents.reserve(count);
    for (const std::string& id : ids)
    {
        const flecs::entity instance = document.Find(id);
        const affine3 parentWorld = document.ParentWorld(instance);
        const SceneDocument::Placement local = document.GetPlacement(instance);
        targets.push_back({ id, local, WorldPlacement(local, parentWorld), instance.id() });
        parents.push_back(parentWorld);
    }
    const flecs::entity active = document.Find(ids.back());
    const affine3 start = GizmoFrame(WorldPlacement(document.GetPlacement(active), document.ParentWorld(active)),
        document.GetPlacement(active).position, true);
    const double beginMs = timer.Milliseconds();
    Report("Move all: the drag begins (the selection measured)", beginMs);
    timer.Restart();
    const PlacementSummary fullSummary = SummarizePlacements(document, ids, ids.back());
    Report("Move all: the Inspector's Transform worked out in full (when the drag ends)", timer.Milliseconds());

    // Ten frames of dragging, 10 cm further each.
    double worstFrameMs = 0.0, totalMs = 0.0, summaryWorstMs = 0.0;
    double parts[4] = {};   // placements, the command, transforms, GPU list
    for (int frame = 1; frame <= 10; ++frame)
    {
        timer.Restart();
        Stopwatch part;
        affine3 now = start;
        now.m_translation += float3(0.1f * float(frame), 0.f, 0.f);
        std::vector<SetPlacementCommand::Change> changes = targets;
        for (size_t i = 0; i < changes.size(); ++i)
            changes[i].after = LocalPlacement(ApplyGizmo(GizmoTool::Move, start, now, targets[i].after), parents[i], targets[i].before.rotationDegrees);
        parts[0] += part.Milliseconds();
        part.Restart();
        REQUIRE(history.Execute(std::make_unique<SetPlacementCommand>(std::move(changes), 42, "Move"), scene));
        parts[1] += part.Milliseconds();
        part.Restart();
        world.UpdateTransforms();
        parts[2] += part.Milliseconds();
        part.Restart();
        bool anyMoved = false;
        const std::vector<uint32_t> changed = ApplyMoves(world, world.TakeMoved(), gpu, moves, anyMoved);
        parts[3] += part.Milliseconds();
        CHECK(changed.size() == count);
        const double frameMs = timer.Milliseconds();
        // The Inspector's Transform during the drag: the shown values only (the full check of
        // every instance waits for the drag to end; see EditorPanels.cpp).
        timer.Restart();
        PlacementSummary summary = fullSummary;
        RefreshShownPlacement(summary, document, ids.back());
        const double summaryMs = timer.Milliseconds();
        summaryWorstMs = std::max(summaryWorstMs, summaryMs);
        worstFrameMs = std::max(worstFrameMs, frameMs + summaryMs);
        totalMs += frameMs + summaryMs;
        CHECK(summary.mixed[0][0]);
    }
    history.EndGesture();
    Report("Move all: a drag frame, average (placements, undo step, transforms, GPU list, Transform panel)", totalMs / 10.0);
    Report("Move all: a drag frame, worst", worstFrameMs);
    Report("Move all: of which the Inspector's Transform (mixed values)", summaryWorstMs);
    Report("Move all: of which placements worked out (average)", parts[0] / 10.0);
    Report("Move all: of which the move command (average)", parts[1] / 10.0);
    Report("Move all: of which world transforms (average)", parts[2] / 10.0);
    Report("Move all: of which the GPU instance list (average)", parts[3] / 10.0);
    CHECK(history.UndoCount() == 1);
    CHECK(document.GetPlacement(document.FindInstance(ids[0])).position.x == doctest::Approx(1.f));

    // Undo the whole drag.
    timer.Restart();
    REQUIRE(history.Undo(scene));
    world.UpdateTransforms();
    const double undoMs = timer.Milliseconds();
    Report("Move all: undo", undoMs);
    CHECK(document.GetPlacement(document.FindInstance(ids[0])).position.x == doctest::Approx(0.f));

    // The budget is 100 ms a frame (about 96 here when the machine is idle; the laptop's benchmark,
    // GPU included, 63). Checked with a wide margin, as the others, so a busy or slow machine
    // running the whole suite doesn't fail it; the numbers above are what to read.
    CHECK(beginMs < 1000.0);
    CHECK(worstFrameMs < 300.0);
    CHECK(undoMs < 1000.0);
}

namespace
{
    const Guid kWallMesh = Guid::Parse("33333333333333333333333333333333").value();
    const Guid kTorchMesh = Guid::Parse("11111111111111111111111111111111").value();
    const Guid kFlameMesh = Guid::Parse("22222222222222222222222222222222").value();
    const Guid kSmokeMesh = Guid::Parse("44444444444444444444444444444444").value();
    const Guid kTorchPrefab = Guid::Parse("40b742116dfd439aa9befe89edd972ad").value();
    const Guid kWallPrefab = Guid::Parse("1aa5e680d5c74ec29d9726913c4beaab").value();

    ComponentData MeshComponent(const char* id, const Guid& mesh)
    {
        ComponentData c{ id };
        c.fields["mesh"] = mesh.ToString();
        return c;
    }

    // Torch (mesh, wood) with a Flame child; `smoke` adds a Smoke child (a structural edit).
    PrefabFileData TorchPrefab(const Guid& wood, bool smoke)
    {
        PrefabFileData p;
        PrefabEntityData root;
        root.id = "7b20c4e1";
        root.name = "Torch";
        ComponentData slots{ "MaterialSlots#88c0" };
        slots.fields["Wood"] = wood.ToString();
        root.components = { MeshComponent("StaticMesh#1f3a", kTorchMesh), slots };
        p.entities.push_back(root);
        PrefabEntityData flame;
        flame.id = "c93d0a5f";
        flame.name = "Flame";
        flame.parent = "7b20c4e1";
        flame.position = float3(0.f, 0.45f, 0.f);
        flame.components = { MeshComponent("StaticMesh#a7d2", kFlameMesh), ComponentData{ "MaterialSlots#a7d3" } };
        p.entities.push_back(flame);
        if (smoke)
        {
            PrefabEntityData s = flame;
            s.id = "5a5a5a5a";
            s.name = "Smoke";
            s.components = { MeshComponent("StaticMesh#5555", kSmokeMesh), ComponentData{ "MaterialSlots#5556" } };
            p.entities.push_back(s);
        }
        return p;
    }

    PrefabFileData WallPrefab()
    {
        PrefabFileData p;
        PrefabEntityData root;
        root.id = "a3c51e09";
        root.name = "Wall";
        root.components = { MeshComponent("StaticMesh#5b1d", kWallMesh), ComponentData{ "MaterialSlots#5b1e" } };
        p.entities.push_back(root);
        PrefabEntityData torch;
        torch.id = "5e7a91c0";
        torch.parent = "a3c51e09";
        torch.prefab = kTorchPrefab;
        torch.position = float3(0.8f, 1.6f, 0.15f);
        p.entities.push_back(torch);
        return p;
    }

    // 100,000 walls on a grid; half of them in 10 Groups of 5,000; every 1000th wall's torch made
    // red at the scene level (an override two levels in).
    SceneFileData MakeWallScene(uint32_t count, uint32_t groups)
    {
        SceneFileData scene;
        const uint32_t side = uint32_t(std::ceil(std::sqrt(double(count))));
        for (uint32_t g = 0; g < groups; ++g)
        {
            InstanceData group;
            char id[16];
            std::snprintf(id, sizeof(id), "g%07x", g);
            group.id = id;
            group.prefab = BuiltinPrefabGuid(kGroupPrefab);
            group.name = "Group " + std::to_string(g);
            group.position = float3(0.f, 0.f, float(g) * 10.f);
            scene.instances.push_back(group);
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            InstanceData wall;
            char id[16];
            std::snprintf(id, sizeof(id), "%08x", i * 2654435761u);
            wall.id = id;
            wall.prefab = kWallPrefab;
            wall.prefabPath = "Walls/Wall.prefab";
            wall.position = float3(float(i % side) * 2.f, 0.f, float(i / side) * 2.f);
            if (i % 2 == 1 && groups > 0)
            {
                char parent[16];
                std::snprintf(parent, sizeof(parent), "g%07x", (i / 2) % groups);
                wall.parent = parent;
            }
            if (i % 1000 == 0)
                wall.overrides["5e7a91c0/MaterialSlots#88c0"]["Wood"] = kWetStone.ToString();
            scene.instances.push_back(std::move(wall));
        }
        return scene;
    }
}

TEST_CASE("100,000 walls with a torch and a flame, half of them in Groups: load, memory, tables, prefab edits, Hierarchy, save"
    * doctest::test_suite("scale"))
{
    const uint32_t count = 100000;
    const uint32_t groups = 10;
    const std::string text = FormatSceneFile(MakeWallScene(count, groups));

    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefabs({ { kTorchPrefab, "Props/Torch.prefab", TorchPrefab(kStone, false) },
        { kWallPrefab, "Walls/Wall.prefab", WallPrefab() } });

    Stopwatch timer;
    SceneFileData parsed;
    std::string error;
    REQUIRE(ParseSceneFile(text, parsed, error));
    const double parseMs = timer.Milliseconds();
    Report("Walls: parse scene file", parseMs);
    // Measured as the first scale test does: heap in use, after parsing, so it counts only what the
    // scene keeps.
    const uint64_t memoryBefore = HeapBytesInUse();
    timer.Restart();
    document.LoadScene(parsed);
    const double loadMs = timer.Milliseconds();
    Report("Walls: create walls, torches and flames, and hang half in Groups", loadMs);
    timer.Restart();
    world.UpdateTransforms();
    Report("Walls: world transforms (first time)", timer.Milliseconds());
    const uint64_t memoryAfter = HeapBytesInUse();
    CHECK(document.TakeWarnings().empty());
    CHECK(document.InstanceCount() == count + groups);
    CHECK(world.EntityCount() == 3 * count + groups);
    if (memoryBefore > 0)
    {
        const uint64_t perWall = (memoryAfter - memoryBefore) / count;
        MESSAGE("Walls: memory " << perWall << " bytes per wall with its torch and flame ("
                                 << (memoryAfter - memoryBefore) / (1024 * 1024) << " MB in all)");
        CHECK(perWall < 1000);   // 750 measured (2,160 when parts used flecs's Parent; see PartOf)
    }
    // Tables grow with prefabs and depth, not walls.
    CHECK(world.TableCount() < 16);
    for (const SceneWorld::TableInfo& table : world.Tables())
        MESSAGE("Walls: table with " << table.entities << " entities, " << table.bytesPerEntity << " bytes each: " << table.type);

    RenderVariants variants;
    auto collect = [&]() {
        variants.Collect(world);
        std::vector<uint32_t> meshIndex;
        for (size_t i = 0; i < variants.List().size(); ++i)
            meshIndex.push_back(uint32_t(i));
        variants.Apply(world, meshIndex);
    };
    timer.Restart();
    collect();
    Report("Walls: render variants (collect and apply)", timer.Milliseconds());
    const MeshTable meshes = MakeMeshTable(16);
    GpuSceneData gpu;
    timer.Restart();
    BuildGpuSceneData(world, meshes, gpu);
    Report("Walls: GPU instance list", timer.Milliseconds());
    CHECK(gpu.instances.size() == 3 * count);

    // An edit of the inner prefab: the Torch's wood. Every wall's torch follows (the Wall prefab is
    // rebuilt with it), except the ones the scene made red.
    timer.Restart();
    document.SetPrefab(kTorchPrefab, "Props/Torch.prefab", TorchPrefab(kWetStone, false));
    collect();
    world.UpdateTransforms();
    BuildGpuSceneData(world, meshes, gpu);
    const double innerEditMs = timer.Milliseconds();
    Report("Walls: Torch edit reaching every wall's torch (ECS + GPU instance list)", innerEditMs);
    const std::string first = parsed.instances[groups + 1].id;
    CHECK(document.Find(first + "/5e7a91c0").get<MaterialSlots>().slots.at("Wood") == kWetStone);

    // A structural edit: the Torch gains a Smoke child, so every wall gets one more part.
    timer.Restart();
    document.SetPrefab(kTorchPrefab, "Props/Torch.prefab", TorchPrefab(kWetStone, true));
    collect();
    world.UpdateTransforms();
    BuildGpuSceneData(world, meshes, gpu);
    const double structuralMs = timer.Milliseconds();
    Report("Walls: Torch gains a child, made on all 100,000 walls (ECS + GPU instance list)", structuralMs);
    CHECK(world.EntityCount() == 4 * count + groups);
    CHECK(document.Find(first + "/5e7a91c0/5a5a5a5a"));
    CHECK(gpu.instances.size() == 4 * count);

    // The Hierarchy: entries (as Editor::RebuildHierarchyEntries makes them), the tree closed, and
    // one Group (5,000 walls) open.
    timer.Restart();
    std::vector<HierarchyEntry> entries;
    for (flecs::entity line : document.InstancesInOrder())
    {
        HierarchyEntry entry;
        entry.id = line.get<InstanceInfo>().id;
        entry.name = SceneDocument::NameOf(line);
        entry.parent = document.ParentAddress(line);
        entry.inactive = !SceneWorld::ActiveInHierarchy(line);
        entry.hasChildren = line.has<Parts>();   // as Editor::RebuildHierarchyEntries
        entries.push_back(std::move(entry));
    }
    const double entriesMs = timer.Milliseconds();
    Report("Walls: Hierarchy entries (after instances come, go or move)", entriesMs);
    timer.Restart();
    HierarchyRows rows = BuildHierarchyTree(entries, "", {}, nullptr);
    Report("Walls: Hierarchy tree rows, all closed", timer.Milliseconds());
    CHECK(rows.rows.size() == count / 2 + groups);
    timer.Restart();
    rows = BuildHierarchyTree(entries, "", { "g0000000" }, nullptr);
    Report("Walls: Hierarchy tree rows, one Group of 5,000 open", timer.Milliseconds());
    CHECK(rows.rows.size() == count / 2 + groups + count / 2 / groups);

    // Moving a Group moves its 5,000 walls (and their torches and flames).
    world.TakeMoved();   // forget the Torch edit's moves above
    timer.Restart();
    document.SetPlacement(document.FindInstance("g0000000"), { float3(0.f, 5.f, 0.f), float3(0.f), float3(1.f) });
    world.UpdateTransforms();
    const size_t moved = world.TakeMoved().size();
    Report("Walls: move a Group (world transforms of its 5,000 walls and their parts)", timer.Milliseconds());
    CHECK(moved == 1 + 4 * (count / 2 / groups));

    // Save, and delete a Group with what's in it, then undo.
    timer.Restart();
    const std::string saved = FormatSceneFile(document.SaveScene());
    const double saveMs = timer.Milliseconds();
    Report("Walls: save scene (to text)", saveMs);
    CHECK(saved.find("\"parent\" : \"g0000000\"") != std::string::npos);
    EditorScene scene(world, document);
    CommandHistory history;
    timer.Restart();
    REQUIRE(history.Execute(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "g0000000" }), scene));
    Report("Walls: delete a Group with 5,000 walls", timer.Milliseconds());
    CHECK(document.InstanceCount() == count + groups - 1 - count / 2 / groups);
    timer.Restart();
    REQUIRE(history.Undo(scene));
    Report("Walls: undo it", timer.Milliseconds());
    CHECK(document.InstanceCount() == count + groups);
    CHECK(document.ChildInstances(document.FindInstance("g0000000")).size() == count / 2 / groups);

    CHECK(parseMs + loadMs < 10000.0);
    CHECK(innerEditMs < 1000.0);
    CHECK(saveMs < 5000.0);
}

TEST_CASE("100,000 instances: 15,000 grass clumps jump in one frame (streaming)" * doctest::test_suite("scale"))
{
    // 2026-11-19: "GPU scene (Moved instances) 10 ms frequently while moving" with grass
    // streamed four times a second (up to 15,000 jumps a frame).
    SceneWorld world;
    Transform t;
    std::vector<flecs::entity> clumps;
    clumps.reserve(100000);
    for (int i = 0; i < 100000; ++i)
    {
        t.position = float3(float(i % 300), 0.f, float(i / 300));
        flecs::entity e = world.CreateEntity("Clump", t);
        world.SetMesh(e, 0);
        clumps.push_back(e);
    }
    world.UpdateTransforms();
    GpuSceneData gpu;
    BuildGpuSceneData(world, MakeMeshTable(1), gpu);
    GpuSceneMoves moves;
    moves.Reset(gpu);
    world.TakeMoved();

    for (int round = 0; round < 2; ++round)
    {
        Stopwatch timer;
        for (int i = 0; i < 15000; ++i)
        {
            t.position = float3(float(i), 0.f, 900.f + float(round));
            world.SetTransform(clumps[size_t(i) * 6], t, true);
        }
        const double setMs = timer.Milliseconds();
        timer.Restart();
        world.UpdateTransforms();
        const double transformsMs = timer.Milliseconds();
        timer.Restart();
        bool anyMoved = false;
        MoveTally tally;
        const std::vector<uint32_t> changed = ApplyMoves(world, world.TakeMoved(), gpu, moves, anyMoved, &tally);
        const double applyMs = timer.Milliseconds();
        CHECK(changed.size() == 15000);
        CHECK(tally.jumped == 15000);
        Report("Grass jumps: set (15,000)", setMs);
        Report("Grass jumps: world transforms", transformsMs);
        Report("Grass jumps: the GPU instance list (ApplyMoves)", applyMs);
    }

    // The same 15,000 placed straight into the list (DirectPlacements), as terrain grass is.
    DirectPlacements direct;
    for (int round = 0; round < 3; ++round)
    {
        Stopwatch timer;
        for (int i = 0; i < 15000; ++i)
        {
            t.position = float3(float(i), 0.f, 950.f + float(round));
            direct.Place(clumps[size_t(i) * 6 + 1].id(), ToAffine(t));
        }
        MoveTally tally;
        const std::vector<uint32_t> changed = ApplyDirect(direct, gpu, moves, &tally);
        const double directMs = timer.Milliseconds();
        CHECK(changed.size() == 15000);
        CHECK(tally.jumped == 15000);
        Report("Grass jumps placed directly: all of it (15,000)", directMs);
        if (round == 2)
            CHECK(directMs < 6.0);   // (about 12 ms the other way; a loose bound for slow machines)
    }

    // A rebuilt list (the pool growing): every placement put back. Against the rebuild itself.
    for (int i = 0; i < 100000; ++i)
    {
        t.position = float3(float(i), 0.f, 990.f);
        direct.Place(clumps[size_t(i)].id(), ToAffine(t));
    }
    ApplyDirect(direct, gpu, moves);
    for (int round = 0; round < 2; ++round)
    {
        Stopwatch timer;
        BuildGpuSceneData(world, MakeMeshTable(1), gpu);
        moves.Reset(gpu);
        const double buildMs = timer.Milliseconds();
        timer.Restart();
        OverlayDirect(direct, gpu, moves);
        const double overlayMs = timer.Milliseconds();
        CHECK(direct.placed.size() == 100000);
        Report("Rebuilt list (100,000): BuildGpuSceneData and the index", buildMs);
        Report("Rebuilt list (100,000): grass put back (OverlayDirect)", overlayMs);
    }
}

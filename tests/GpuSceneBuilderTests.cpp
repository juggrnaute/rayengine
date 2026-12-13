// RayEngine - GPU scene contract tests: the instance list the renderer receives.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/GpuSceneBuilder.h"
#include "render/LightRemap.h"
#include "scene/SceneDocument.h"

using namespace ray;
using namespace donut::math;

namespace
{
    // Mesh 0: two geometries, ray traced. Mesh 1: one geometry, not ray traced (e.g. skinned).
    MeshTable TestMeshes()
    {
        MeshTable meshes(2);
        meshes[0] = { 4, 2, true, nullptr };
        meshes[1] = { 6, 1, false, nullptr };
        return meshes;
    }
}

TEST_CASE("GPU scene: one instance per drawable entity, with consecutive geometry instance numbering")
{
    SceneWorld scene;
    Transform t;
    for (int i = 0; i < 3; ++i)
    {
        t.position = float3(float(i), 0, 0);
        scene.SetMesh(scene.CreateEntity("Rock", t), 0);
    }
    scene.CreateEntity("Empty", t);                                 // no mesh: not drawn
    scene.SetMesh(scene.CreateEntity("Skinned", t), 1);        // not ray traced: skipped
    scene.SetMesh(scene.CreateEntity("Broken", t), 99);        // unknown mesh: skipped
    scene.UpdateTransforms();

    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);

    REQUIRE(data.instances.size() == 3);
    CHECK(data.geometryInstanceCount == 6);
    for (size_t i = 0; i < data.instances.size(); ++i)
    {
        CHECK(data.instances[i].firstGeometryIndex == 4);
        CHECK(data.instances[i].geometryCount == 2);
        CHECK(data.instances[i].firstGeometryInstance == uint32_t(i * 2));
        CHECK(data.meshes[i] == 0);
    }
}

TEST_CASE("GPU scene: a Water's tiles are marked water, so rays can pass them; everything else isn't")
{
    // (The reflection layer's mirror rays pass the water, 2026-11-10: the TLAS gives a
    // water instance its own mask bit, RAY_MASK_WATER, from this flag.)
    SceneWorld scene;
    Transform t;
    scene.SetMesh(scene.CreateEntity("Rock", t), 0);
    flecs::entity tile = scene.CreateEntity("Sea", t);
    scene.SetMesh(tile, 0);
    tile.add<WaterTile>();
    scene.UpdateTransforms();
    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    REQUIRE(data.instances.size() == 2);
    CHECK(data.instances[0].flags == 0u);
    CHECK(data.instances[1].flags == GPU_INSTANCE_WATER);
    CHECK((RAY_MASK_WATER & RAY_MASK_NOT_WATER) == 0u);    // (a ray with NOT_WATER passes the water)
    CHECK((0xFFu & RAY_MASK_NOT_WATER) != 0u);             // (and meets everything else)
}

TEST_CASE("GPU scene: instance transforms are the entities' world transforms, as 3x4 rows")
{
    SceneWorld scene;
    Transform parentT;
    parentT.position = float3(10, 0, 0);
    flecs::entity parent = scene.CreateEntity("Parent", parentT);
    Transform childT;
    childT.position = float3(0, 3, 0);
    scene.SetMesh(scene.CreateEntity("Child", childT, parent), 0);
    scene.UpdateTransforms();

    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    REQUIRE(data.instances.size() == 1);

    // Row-major 3x4: translation is the last column of each row.
    const float* m = data.instances[0].transform;
    CHECK(m[3] == doctest::Approx(10));
    CHECK(m[7] == doctest::Approx(3));
    CHECK(m[11] == doctest::Approx(0));
    CHECK(m[0] == doctest::Approx(1));     // no rotation or scale
}

TEST_CASE("GPU scene: moving changes the structure only when something is added; moves are reported")
{
    SceneWorld scene;
    Transform t;
    flecs::entity rock = scene.CreateEntity("Rock", t);
    scene.SetMesh(rock, 0);
    scene.UpdateTransforms();
    scene.TakeMoved();
    const uint64_t structure = scene.StructureVersion();
    const uint64_t render = scene.RenderVersion();

    t.position = float3(1, 0, 0);
    scene.SetTransform(rock, t);
    scene.UpdateTransforms();
    CHECK(scene.StructureVersion() == structure);   // a move: same instance list
    CHECK(scene.RenderVersion() != render);         // but the picture changed
    CHECK(scene.TakeMoved() == std::vector<flecs::entity_t>{ rock.id() });
    CHECK(scene.TakeMoved().empty());

    scene.CreateEntity("Another", t);
    CHECK(scene.StructureVersion() != structure);
}

TEST_CASE("GPU scene: a move updates just that instance, keeping last frame's transform for motion")
{
    SceneWorld scene;
    Transform t;
    flecs::entity a = scene.CreateEntity("A", t);
    flecs::entity b = scene.CreateEntity("B", t);
    flecs::entity empty = scene.CreateEntity("Empty", t);   // draws nothing
    scene.SetMesh(a, 0);
    scene.SetMesh(b, 0);
    scene.UpdateTransforms();

    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    GpuSceneMoves moves;
    moves.Reset(data);
    scene.TakeMoved();
    const uint32_t ib = moves.index.at(b.id());

    // Frame 1: B moves to x = 2 (and the empty entity, which isn't in the list).
    t.position = float3(2, 0, 0);
    scene.SetTransform(b, t);
    scene.SetTransform(empty, t);
    scene.UpdateTransforms();
    bool anyMoved = false;
    std::vector<uint32_t> changed = ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved);
    CHECK(anyMoved);
    CHECK(changed == std::vector<uint32_t>{ ib });
    CHECK(data.instances[ib].transform[3] == 2.f);       // x translation now
    CHECK(data.instances[ib].prevTransform[3] == 0.f);   // and last frame

    // Frame 2: B moves on to x = 5: its previous transform is frame 1's.
    t.position = float3(5, 0, 0);
    scene.SetTransform(b, t);
    scene.UpdateTransforms();
    changed = ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved);
    CHECK(changed == std::vector<uint32_t>{ ib });
    CHECK(data.instances[ib].transform[3] == 5.f);
    CHECK(data.instances[ib].prevTransform[3] == 2.f);

    // Frame 3: nothing moves, but B's previous transform catches up so it stops "moving".
    changed = ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved);
    CHECK_FALSE(anyMoved);
    CHECK(changed == std::vector<uint32_t>{ ib });
    CHECK(data.instances[ib].prevTransform[3] == 5.f);

    // Frame 4: settled; nothing to do.
    changed = ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved);
    CHECK(changed.empty());
    CHECK_FALSE(anyMoved);
}

TEST_CASE("GPU scene: a jump (teleport) has no motion: last frame's transform is the new one, nothing settles")
{
    SceneWorld scene;
    Transform t;
    flecs::entity tile = scene.CreateEntity("Ocean", t);
    scene.SetMesh(tile, 0);
    scene.UpdateTransforms();
    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    GpuSceneMoves moves;
    moves.Reset(data);
    scene.TakeMoved();
    const uint32_t i = moves.index.at(tile.id());

    t.position = float3(8, 0, 0);   // (an Ocean's step with the camera, water W3)
    scene.SetTransform(tile, t, true);
    scene.UpdateTransforms();
    bool anyMoved = false;
    std::vector<uint32_t> changed = ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved);
    CHECK(anyMoved);   // (the TLAS follows)
    CHECK(changed == std::vector<uint32_t>{ i });
    CHECK(data.instances[i].transform[3] == 8.f);
    CHECK(data.instances[i].prevTransform[3] == 8.f);
    CHECK(moves.settling.empty());
    CHECK_FALSE(tile.has<Teleported>());

    // An ordinary move after it is motion again.
    t.position = float3(9, 0, 0);
    scene.SetTransform(tile, t);
    scene.UpdateTransforms();
    ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved);
    CHECK(data.instances[i].prevTransform[3] == 8.f);
}

TEST_CASE("GPU scene: an entity reported twice in one frame keeps its real previous transform")
{
    SceneWorld scene;
    Transform t;
    flecs::entity a = scene.CreateEntity("A", t);
    scene.SetMesh(a, 0);
    scene.UpdateTransforms();
    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    GpuSceneMoves moves;
    moves.Reset(data);
    scene.TakeMoved();

    t.position = float3(3, 0, 0);
    scene.SetTransform(a, t);
    scene.UpdateTransforms();
    scene.SetTransform(a, t);   // set again (same place), resolved again
    scene.UpdateTransforms();
    bool anyMoved = false;
    ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved);
    CHECK(data.instances[0].transform[3] == 3.f);
    CHECK(data.instances[0].prevTransform[3] == 0.f);
}

TEST_CASE("GPU scene: a switched-off (inactive) entity isn't drawn, and comes back when switched on")
{
    SceneWorld scene;
    Transform t;
    const flecs::entity a = scene.CreateEntity("A", t);
    scene.SetMesh(a, 0);
    scene.SetMesh(scene.CreateEntity("B", t), 0);
    scene.UpdateTransforms();
    a.add<Inactive>();
    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    CHECK(data.instances.size() == 1);
    a.remove<Inactive>();
    BuildGpuSceneData(scene, TestMeshes(), data);
    CHECK(data.instances.size() == 2);
}

TEST_CASE("Light remap: last frame's light numbers follow their triangles when the list is rebuilt")
{
    // Before: instance 10 (3 triangles, lights 0-2), instance 20 (2, lights 3-4), instance 30 part 1
    // (4, lights 5-8). After: 20 switched off, so 10 keeps 0-2 and 30 moves to 3-6; a new
    // instance 40 adds 7-8; 30's part 1 keeps its triangle count.
    const std::vector<LightRange> before = { { 10, 0, 0, 3 }, { 20, 0, 3, 2 }, { 30, 1, 5, 4 } };
    const std::vector<LightRange> after = { { 10, 0, 0, 3 }, { 30, 1, 3, 4 }, { 40, 0, 7, 2 } };
    const std::vector<uint32_t> table = BuildLightRemap(before, 9, after, 9);
    REQUIRE(table.size() == 18);
    // New -> old.
    CHECK(table[0] == 0);
    CHECK(table[2] == 2);
    CHECK(table[3] == 5);          // 30's first triangle was light 5
    CHECK(table[6] == 8);
    CHECK(table[7] == kNoLight);   // 40 is new
    // Old -> new (after the first 9 entries).
    CHECK(table[9 + 1] == 1);
    CHECK(table[9 + 3] == kNoLight);   // 20 is gone (switched off)
    CHECK(table[9 + 4] == kNoLight);
    CHECK(table[9 + 5] == 3);
    CHECK(table[9 + 8] == 6);

    // Another mesh on the same instance (different triangle count): no counterpart either way.
    const std::vector<LightRange> swapped = { { 10, 0, 0, 5 } };
    const std::vector<uint32_t> swappedTable = BuildLightRemap(before, 9, swapped, 5);
    CHECK(swappedTable[0] == kNoLight);
    CHECK(swappedTable[5 + 0] == kNoLight);
}

TEST_CASE("GPU scene: an empty scene gives an empty instance list (the TLAS gets a placeholder that rays never hit)")
{
    SceneWorld scene;
    Transform t;
    const flecs::entity only = scene.CreateEntity("Only", t);
    scene.SetMesh(only, 0);
    scene.UpdateTransforms();
    only.add<Inactive>();
    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    CHECK(data.instances.empty());
    CHECK(data.geometryInstanceCount == 0);
}

TEST_CASE("Deform copies (D3): a key always gets the same copy, in range, and copies are shared out evenly")
{
    CHECK(DeformCopyFor(12345, 1) == 0);
    CHECK(DeformCopyFor(12345, 0) == 0);
    std::vector<int> counts(8, 0);
    for (uint64_t entity = 1000; entity < 9000; ++entity)
    {
        const uint32_t copy = DeformCopyFor(entity, 8);
        REQUIRE(copy < 8);
        CHECK(DeformCopyFor(entity, 8) == copy);
        ++counts[copy];
    }
    for (int count : counts)
    {
        CHECK(count > 800);    // (8,000 entities over 8 copies: about 1,000 each)
        CHECK(count < 1200);
    }
    // Neighbouring entities (placed one after another) mostly get different copies.
    int same = 0;
    for (uint64_t entity = 500; entity < 600; ++entity)
        same += DeformCopyFor(entity, 8) == DeformCopyFor(entity + 1, 8);
    CHECK(same < 30);
}

TEST_CASE("Deform copies (D3): picked by the instance's scene ID, so it's the same in every session")
{
    const Guid prefab = Guid::Parse("6e6e6e6ea1b24c3d8e9f0a1b2c3d4e5f").value();
    PrefabFileData data;
    PrefabEntityData root;
    root.id = "c1c2c3c4";
    root.name = "Clump";
    data.entities.push_back(root);
    uint64_t keys[2] = {};
    for (int session = 0; session < 2; ++session)
    {
        SceneWorld world;
        SceneDocument document(world);
        document.SetPrefab(prefab, "Clump.prefab", data);
        if (session == 1)
            document.AddInstance(prefab, float3(5.f, 0.f, 0.f));   // (another first: entity IDs differ from the first session)
        SceneFileData scene;
        InstanceData instance;
        instance.id = "a42b42c4";
        instance.prefab = prefab;
        scene.instances.push_back(instance);
        document.LoadScene(scene);
        const flecs::entity clump = document.FindInstance("a42b42c4");
        REQUIRE(clump.is_alive());
        keys[session] = DeformCopyKey(world, clump.id());
    }
    CHECK(keys[0] == keys[1]);
    SceneWorld world;
    CHECK(DeformCopyKey(world, 123456) == 123456);   // (not an entity of this world: its own ID)
}

TEST_CASE("Deform copies (D5): Per Instance gives each instance a copy of its own and says when there are too few")
{
    // Mesh 0 deforms Per Instance with copies 0, 1, 2 (meshes 0, 1, 2); mesh 3 shares copies 3 and 4.
    MeshTable meshes(5);
    for (uint32_t m = 0; m < 5; ++m)
        meshes[m] = { 10 * m, 1, true, nullptr };
    std::unordered_map<uint32_t, std::vector<uint32_t>> copies = { { 0, { 0, 1, 2 } }, { 3, { 3, 4 } } };
    const std::unordered_set<uint32_t> perInstance = { 0 };
    auto make = [](const std::vector<uint32_t>& instanceMeshes) {
        GpuSceneData data;
        for (uint32_t mesh : instanceMeshes)
        {
            data.instances.push_back({});
            data.meshes.push_back(mesh);
        }
        return data;
    };
    const auto keyOf = [](size_t i) { return uint64_t(i + 1) * 0x9e3779b97f4a7c15ull; };

    // Two tiles and a shared plant: the tiles get copies 0 and 1, each its own; copy 2 is unused.
    GpuSceneData data = make({ 0, 3, 0 });
    DeformCopyAssignment assigned = AssignDeformCopies(data, meshes, copies, perInstance, 256, keyOf);
    CHECK(data.meshes[0] == 0);
    CHECK(data.meshes[2] == 1);
    CHECK(data.instances[2].firstGeometryIndex == 10);
    CHECK(assigned.instanceOfMesh[0] == 0);
    CHECK(assigned.instanceOfMesh[1] == 2);
    CHECK(assigned.instanceOfMesh[2] == UINT32_MAX);
    CHECK((data.meshes[1] == 3 || data.meshes[1] == 4));   // (the plant: one of the shared copies)
    CHECK(assigned.instanceOfMesh[3] == UINT32_MAX);       // (shared copies have no single owner)
    CHECK(assigned.instanceOfMesh[4] == UINT32_MAX);
    CHECK_FALSE(assigned.needsMore);
    CHECK(assigned.phaseOfMesh[0] >= 0.f);
    CHECK(assigned.phaseOfMesh[0] < 1.f);
    CHECK(assigned.phaseOfMesh[0] != assigned.phaseOfMesh[1]);
    // Which copies some instance draws (the deform pass moves only those): the tiles' two and the
    // plant's one; copy 2 and the plant's other copy are idle.
    REQUIRE(assigned.used.size() == meshes.size());
    CHECK(assigned.used[0] == 1);
    CHECK(assigned.used[1] == 1);
    CHECK(assigned.used[2] == 0);
    CHECK(assigned.used[3] + assigned.used[4] == 1);
    CHECK(assigned.used[data.meshes[1]] == 1);

    // No instances at all (an empty scene with plants loaded): no copy is drawn, none moved.
    data = make({});
    assigned = AssignDeformCopies(data, meshes, copies, perInstance, 256, keyOf);
    for (const uint8_t u : assigned.used)
        CHECK(u == 0);

    // Four tiles, three copies: the fourth shares the first copy (still placed by its first tile),
    // and more copies are asked for, unless the most are already made.
    data = make({ 0, 0, 0, 0 });
    assigned = AssignDeformCopies(data, meshes, copies, perInstance, 256, keyOf);
    CHECK(data.meshes[3] == 0);
    CHECK(assigned.instanceOfMesh[0] == 0);
    CHECK(assigned.needsMore);
    data = make({ 0, 0, 0, 0 });
    CHECK_FALSE(AssignDeformCopies(data, meshes, copies, perInstance, 3, keyOf).needsMore);

    // No deforming meshes: nothing changes.
    data = make({ 0, 3 });
    assigned = AssignDeformCopies(data, meshes, {}, {}, 256, keyOf);
    CHECK(data.meshes[0] == 0);
    CHECK(data.meshes[1] == 3);
    CHECK(assigned.instanceOfMesh.size() == meshes.size());
    CHECK(assigned.used[0] == 1);
    CHECK(assigned.used[3] == 1);
    CHECK(assigned.used[1] == 0);
}

TEST_CASE("Reopening a scene leaves none of the last one's prefabs behind")
{
    // (2026-10-22: the Stats panel's storage tables held twice the prefab entities after a
    // reopen: SceneWorld::Clear missed prefabs.)
    const Guid prefab = Guid::Parse("6e6e6e6ea1b24c3d8e9f0a1b2c3d4e5f").value();
    PrefabFileData data;
    PrefabEntityData root;
    root.id = "c1c2c3c4";
    root.name = "Clump";
    data.entities.push_back(root);
    PrefabEntityData leaf;
    leaf.id = "d1d2d3d4";
    leaf.name = "Leaf";
    leaf.parent = "c1c2c3c4";
    data.entities.push_back(leaf);
    SceneWorld world;
    const auto stored = [&] {
        uint32_t n = 0;
        for (const SceneWorld::TableInfo& table : world.Tables())
            n += table.entities;
        return n;
    };
    uint32_t first = 0;
    for (int open = 0; open < 3; ++open)
    {
        world.Clear();
        SceneDocument document(world);
        document.SetPrefab(prefab, "Clump.prefab", data);
        SceneFileData scene;
        InstanceData instance;
        instance.id = "a42b42c4";
        instance.prefab = prefab;
        scene.instances.push_back(instance);
        document.LoadScene(scene);
        if (open == 0)
            first = stored();
        CHECK(first > 0);
        CHECK(stored() == first);
    }
    world.Clear();
    CHECK(stored() == 0);
    CHECK(world.EntityCount() == 0);
}

TEST_CASE("GPU scene: grass placed straight into the list (DirectPlacements), kept when the list is rebuilt")
{
    SceneWorld scene;
    Transform t;
    flecs::entity a = scene.CreateEntity("Clump", t);
    flecs::entity b = scene.CreateEntity("Clump", t);
    scene.SetMesh(a, 0);
    scene.SetMesh(b, 0);
    scene.UpdateTransforms();
    GpuSceneData data;
    BuildGpuSceneData(scene, TestMeshes(), data);
    GpuSceneMoves moves;
    moves.Reset(data);
    const uint32_t ia = moves.index.at(a.id());
    scene.TakeMoved();   // (made: all included)

    DirectPlacements direct;
    t.position = float3(7, 0, 0);
    direct.Place(a.id(), ToAffine(t));
    MoveTally tally;
    std::vector<uint32_t> changed = ApplyDirect(direct, data, moves, &tally);
    CHECK(changed == std::vector<uint32_t>{ ia });
    CHECK(data.instances[ia].transform[3] == 7.f);
    CHECK(data.instances[ia].prevTransform[3] == 7.f);   // a jump: no motion
    CHECK(tally.jumped == 1);
    CHECK(tally.farthest == doctest::Approx(7.f));
    CHECK(scene.TakeMoved().empty());                     // (the ECS wasn't touched)
    CHECK(ApplyDirect(direct, data, moves).empty());      // nothing pending now

    // Rebuilt from the ECS (where the entity still says x = 0): the placement is put back.
    BuildGpuSceneData(scene, TestMeshes(), data);
    moves.Reset(data);
    CHECK(data.instances[moves.index.at(a.id())].transform[3] == 0.f);
    OverlayDirect(direct, data, moves);
    CHECK(data.instances[moves.index.at(a.id())].transform[3] == 7.f);

    // Its owner moved: shifted where it was placed.
    CHECK(direct.Shift(a.id(), float3(1, 0, 0)));
    CHECK_FALSE(direct.Shift(b.id(), float3(1, 0, 0)));   // (never placed here)
    ApplyDirect(direct, data, moves);
    CHECK(data.instances[moves.index.at(a.id())].transform[3] == 8.f);

    // Removed from the list: forgotten at the next rebuild.
    scene.DestroyEntity(a);
    scene.UpdateTransforms();
    BuildGpuSceneData(scene, TestMeshes(), data);
    moves.Reset(data);
    OverlayDirect(direct, data, moves);
    CHECK(direct.placed.empty());
}

TEST_CASE("GPU scene: changed entries uploaded in runs, near ones merged (UploadRuns)")
{
    const std::vector<uint32_t> changed = { 3, 4, 5, 10, 50, 51, 200 };
    const std::vector<UploadRun> exact = UploadRuns(changed, 0);
    REQUIRE(exact.size() == 4);
    CHECK((exact[0].first == 3 && exact[0].count == 3));
    CHECK((exact[3].first == 200 && exact[3].count == 1));
    const std::vector<UploadRun> merged = UploadRuns(changed, 32);
    REQUIRE(merged.size() == 3);   // 3..10 (the gap of 4 sent again), 50..51, 200
    CHECK((merged[0].first == 3 && merged[0].count == 8));
    CHECK((merged[1].first == 50 && merged[1].count == 2));
    CHECK(UploadRuns({}, 32).empty());

    // Grass streaming: 15,000 scattered among 60,000 become a handful of uploads, not thousands.
    std::vector<uint32_t> scattered;
    for (uint32_t i = 0; i < 60000; i += 4)
        scattered.push_back(1000 + i + (i / 4) % 3);
    CHECK(UploadRuns(scattered, kUploadGap).size() == 1);
}

TEST_CASE("GPU scene: an instance scaled to nothing is inactive in the TLAS (ScaledToNothing)")
{
    Transform t;
    t.position = float3(5, 6, 7);
    float values[12];
    affineToColumnMajor(ToAffine(t), values);
    CHECK_FALSE(ScaledToNothing(values));
    t.scale = float3(0.f);   // a hidden grass clump: its place kept, its size none
    affineToColumnMajor(ToAffine(t), values);
    CHECK(ScaledToNothing(values));
    t.scale = float3(0.f, 1.f, 0.f);   // flat but not nothing: still drawn
    affineToColumnMajor(ToAffine(t), values);
    CHECK_FALSE(ScaledToNothing(values));
}

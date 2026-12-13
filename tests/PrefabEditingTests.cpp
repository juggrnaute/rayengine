// RayEngine - prefab edit mode's data side (Milestone 1, step 8a): folding what an instance of a
// prefab changes into the prefab's file, the prefab's own structural edits, and counting the
// overrides a deletion takes away. No window or GPU.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/PrefabStage.h"
#include "render/GpuSceneBuilder.h"
#include "scene/PrefabEditing.h"
#include "scene/RenderVariants.h"
#include "scene/SceneDocument.h"

#include <algorithm>

using namespace ray;
using namespace donut::math;

namespace
{
    Guid G(const char* text) { return Guid::Parse(text).value(); }

    const Guid kTorchMesh = G("11111111111111111111111111111111");
    const Guid kFlameMesh = G("22222222222222222222222222222222");
    const Guid kWallMesh = G("33333333333333333333333333333333");
    const Guid kLanternMesh = G("55555555555555555555555555555555");
    const Guid kRockMesh = G("77777777777777777777777777777777");
    const Guid kWood = G("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1");
    const Guid kCharred = G("01db339bb1594679829e72cfe4a024af");
    const Guid kOak = G("c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3");
    const Guid kBlue = G("219a4e8ced8d4aa1b3ebd1305c4fceb7");

    const Guid kTorch = G("40b742116dfd439aa9befe89edd972ad");
    const Guid kWall = G("1aa5e680d5c74ec29d9726913c4beaab");
    const Guid kTorchBlue = G("9171d862ba394344bff7290f20ab4dc2");
    const Guid kLantern = G("95ac49332f7f42fdaab5527684558acc");
    const Guid kRock = G("77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b");

    ComponentData Mesh(const char* id, const Guid& mesh)
    {
        ComponentData c{ id };
        c.fields["mesh"] = mesh.ToString();
        return c;
    }
    ComponentData Slots(const char* id, const char* slot, const Guid& material)
    {
        ComponentData c{ id };
        c.fields[slot] = material.ToString();
        return c;
    }
    PrefabEntityData Entity(const char* id, const char* name, const char* parent, std::vector<ComponentData> components,
        const float3& position = float3(0.f))
    {
        PrefabEntityData e;
        e.id = id;
        e.name = name;
        e.parent = parent;
        e.components = std::move(components);
        e.position = position;
        return e;
    }
    PrefabEntityData Nested(const char* id, const char* parent, const Guid& prefab, const float3& position = float3(0.f))
    {
        PrefabEntityData e;
        e.id = id;
        e.parent = parent;
        e.prefab = prefab;
        e.position = position;
        return e;
    }

    PrefabFileData TorchPrefab()
    {
        PrefabFileData p;
        p.entities.push_back(Entity("7b20c4e1", "Torch", "", { Mesh("StaticMesh#1f3a", kTorchMesh), Slots("MaterialSlots#88c0", "Wood", kWood) }));
        p.entities.push_back(Entity("c93d0a5f", "Flame", "7b20c4e1", { Mesh("StaticMesh#a7d2", kFlameMesh), ComponentData{ "MaterialSlots#a7d3" } },
            float3(0.f, 0.45f, 0.f)));
        return p;
    }
    // A Wall with a Torch, whose wood the Wall chars.
    PrefabFileData WallPrefab()
    {
        PrefabFileData p;
        p.entities.push_back(Entity("a3c51e09", "Wall", "", { Mesh("StaticMesh#5b1d", kWallMesh), ComponentData{ "MaterialSlots#5b1e" } }));
        PrefabEntityData nested = Nested("5e7a91c0", "a3c51e09", kTorch, float3(0.8f, 1.6f, 0.15f));
        nested.edits.overrides["MaterialSlots#88c0"]["Wood"] = kCharred.ToString();
        p.entities.push_back(nested);
        return p;
    }
    PrefabFileData TorchBluePrefab()
    {
        PrefabFileData p;
        PrefabEntityData root = Nested("0f6b2d93", "", kTorch);
        root.name = "Torch Blue";
        root.edits.overrides["MaterialSlots#88c0"]["Wood"] = kBlue.ToString();
        p.entities.push_back(root);
        return p;
    }
    PrefabFileData LanternPrefab()
    {
        PrefabFileData p;
        p.entities.push_back(Entity("9d1e00aa", "Lantern", "", { Mesh("StaticMesh#77aa", kLanternMesh), Slots("MaterialSlots#3b3b", "Glass", kOak) }));
        return p;
    }
    PrefabFileData RockPrefab()
    {
        PrefabFileData p;
        p.entities.push_back(Entity("e1f04c2a", "Rock", "", { Mesh("StaticMesh#5b1d", kRockMesh), ComponentData{ "MaterialSlots#c77e" } }));
        return p;
    }

    // Prefab edit mode's stage: every prefab, and one instance of the prefab being edited.
    struct StageFixture
    {
        SceneWorld world;
        SceneDocument document{ world };
        std::map<Guid, PrefabFileData> files;
        flecs::entity line;

        explicit StageFixture(const Guid& edited)
        {
            files = { { kTorch, TorchPrefab() }, { kWall, WallPrefab() }, { kTorchBlue, TorchBluePrefab() }, { kLantern, LanternPrefab() },
                { kRock, RockPrefab() } };
            Load();
            line = document.AddInstance(edited, float3(0.f));
            world.UpdateTransforms();
            REQUIRE(document.TakeWarnings().empty());
        }
        void Load()
        {
            std::vector<SceneDocument::PrefabSource> sources;
            for (const auto& [guid, data] : files)
                sources.push_back({ guid, guid == kWall ? "Walls/Wall.prefab" : "Props/" + guid.ToString() + ".prefab", data });
            document.SetPrefabs(sources);
        }
        flecs::entity At(const std::string& key) { return document.Find(JoinAddress(document.AddressOf(line), key)); }
    };

    Guid MeshOf(flecs::entity e)
    {
        const MeshAsset* mesh = e.try_get<MeshAsset>();
        return mesh ? mesh->mesh : Guid();
    }
    Guid SlotOf(flecs::entity e, const std::string& slot)
    {
        const MaterialSlots* slots = e.try_get<MaterialSlots>();
        if (!slots)
            return Guid();
        const auto it = slots->slots.find(slot);
        return it != slots->slots.end() ? it->second : Guid();
    }
    float3 WorldPosition(SceneDocument& document, flecs::entity e) { return document.WorldOf(e).m_translation; }
    bool Near(const float3& a, const float3& b) { return length(a - b) < 1e-4f; }
}

TEST_CASE("Prefab mode: what the Wall's instance changes folds into the Wall's file; a fresh instance of the result looks the same")
{
    StageFixture s(kWall);
    std::string error;
    // The Wall's own mesh, its torch moved and re-wooded, the torch's flame switched off, the Wall's
    // Materials removed, Materials added on the flame... and a rock and a Group (with a mesh and a
    // rock inside) placed in the Wall.
    REQUIRE(s.document.SetOverride(s.line, "StaticMesh#5b1d", "mesh", kRockMesh.ToString(), error));
    s.document.SetPlacement(s.At("5e7a91c0"), { float3(-0.8f, 1.2f, 0.15f), float3(0.f, 0.f, 15.f), float3(1.f) });
    REQUIRE(s.document.SetOverride(s.At("5e7a91c0"), "MaterialSlots#88c0", "Wood", kOak.ToString(), error));
    s.document.SetActive(s.At("5e7a91c0/c93d0a5f"), false);
    s.document.RemoveComponent(s.line, "MaterialSlots#5b1e");
    const flecs::entity rock = s.document.AddInstance(kRock, float3(0.f, 0.f, 1.f), float3(0.f), float3(1.f), s.document.AddressOf(s.line));
    const flecs::entity group = s.document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(1.f, 2.f, 0.f), float3(0.f), float3(1.f),
        s.document.AddressOf(s.line), "Shelf");
    const std::string groupMesh = s.document.AddComponent(group, "StaticMesh", error);
    REQUIRE(s.document.SetOverride(group, groupMesh, "mesh", kTorchMesh.ToString(), error));
    REQUIRE(!s.document.AddComponent(group, "MaterialSlots", error).empty());
    s.document.AddInstance(kRock, float3(0.f, 0.5f, 0.f), float3(0.f), float3(1.f), s.document.AddressOf(group));
    s.world.UpdateTransforms();
    const float3 torchBefore = WorldPosition(s.document, s.At("5e7a91c0"));
    const float3 rockBefore = WorldPosition(s.document, rock);

    PrefabFileData folded;
    REQUIRE(s.document.FoldIntoPrefab(s.line, s.files[kWall], folded, error));
    const PrefabEntityData& root = folded.entities[size_t(FindPrefabEntity(folded, ""))];
    REQUIRE(root.components.size() == 1);   // its Materials removed
    CHECK(root.components[0].fields["mesh"].asString() == kRockMesh.ToString());
    const PrefabEntityData& torch = folded.entities[size_t(FindPrefabEntity(folded, "5e7a91c0"))];
    CHECK(torch.position.x == doctest::Approx(-0.8f));
    CHECK(torch.rotation.z == doctest::Approx(15.f));
    CHECK(torch.edits.overrides.at("MaterialSlots#88c0")["Wood"].asString() == kOak.ToString());
    CHECK(torch.edits.overrides.at("c93d0a5f")["active"].asBool() == false);
    REQUIRE(folded.entities.size() == 5);   // root, torch, rock, the Group (an ordinary entity), its rock
    const PrefabEntityData& shelf = folded.entities[size_t(FindPrefabEntity(folded, s.document.AddressOf(group)))];
    CHECK_FALSE(shelf.IsNested());
    CHECK(shelf.name == "Shelf");
    CHECK(shelf.components.size() == 2);
    CHECK(shelf.parent == root.id);
    // Written and read back the same.
    PrefabFileData parsed;
    REQUIRE(ParsePrefabFile(FormatPrefabFile(folded), parsed, error));
    CHECK(FormatPrefabFile(parsed) == FormatPrefabFile(folded));

    // A fresh instance of the folded Wall looks like the edited one did, changing nothing.
    s.files[kWall] = folded;
    StageFixture after(kTorch);
    after.files[kWall] = folded;
    after.Load();
    const flecs::entity wall = after.document.AddInstance(kWall, float3(0.f));
    after.world.UpdateTransforms();
    CHECK_FALSE(wall.has<InstanceDetails>());
    CHECK(MeshOf(wall) == kRockMesh);
    CHECK(Near(WorldPosition(after.document, after.document.Find(after.document.AddressOf(wall) + "/5e7a91c0")), torchBefore));
    CHECK(SlotOf(after.document.Find(after.document.AddressOf(wall) + "/5e7a91c0"), "Wood") == kOak);
    CHECK_FALSE(SceneDocument::IsActive(after.document.Find(after.document.AddressOf(wall) + "/5e7a91c0/c93d0a5f")));
    CHECK(Near(WorldPosition(after.document, after.document.Find(after.document.AddressOf(wall) + "/" + s.document.AddressOf(rock))), rockBefore));
    CHECK(MeshOf(after.document.Find(after.document.AddressOf(wall) + "/" + s.document.AddressOf(group))) == kTorchMesh);
    // The only message: the Wall's Materials were removed, so its own mesh isn't drawn (as asked).
    const auto warnings = after.document.TakeWarnings();
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find("Walls/Wall.prefab: has a Static Mesh but no Materials") == 0);
}

TEST_CASE("Prefab mode: a variant's changes fold into its root's overrides; a swapped nested prefab becomes the entity's prefab; the root's placement isn't the prefab's")
{
    std::string error;
    {
        StageFixture s(kTorchBlue);
        s.document.SetPlacement(s.At("c93d0a5f"), { float3(0.f, 0.6f, 0.f), float3(0.f), float3(2.f) });
        s.document.RemoveComponent(s.line, "StaticMesh#1f3a");
        s.document.SetPlacement(s.line, { float3(5.f, 0.f, 0.f), float3(0.f), float3(1.f) });   // the instance's own
        PrefabFileData folded;
        REQUIRE(s.document.FoldIntoPrefab(s.line, s.files[kTorchBlue], folded, error));
        REQUIRE(folded.entities.size() == 1);
        const PrefabEntityData& root = folded.entities[0];
        CHECK(root.edits.overrides.at("c93d0a5f")["scale"].asFloat() == doctest::Approx(2.f));
        CHECK(root.edits.overrides.at("MaterialSlots#88c0")["Wood"].asString() == kBlue.ToString());   // kept
        CHECK(root.edits.removed == std::vector<std::string>{ "StaticMesh#1f3a" });
        CHECK_FALSE(root.edits.overrides.count(root.id));
    }
    {
        StageFixture s(kWall);
        InstanceEdits swap;
        swap.overrides["5e7a91c0"]["prefab"] = kLantern.ToString();
        s.document.SetEdits(s.line, swap);
        PrefabFileData folded;
        REQUIRE(s.document.FoldIntoPrefab(s.line, s.files[kWall], folded, error));
        const PrefabEntityData& torch = folded.entities[size_t(FindPrefabEntity(folded, "5e7a91c0"))];
        CHECK(torch.prefab == kLantern);
        CHECK(torch.edits.overrides.empty());   // the Wall's charred wood belonged to the Torch (case G)
        CHECK(torch.position.x == doctest::Approx(0.8f));
    }
}

TEST_CASE("Prefab mode: the prefab's own entities deleted, moved, duplicated; components reordered; what a deletion takes away")
{
    std::string error;
    PrefabFileData wall = WallPrefab();
    wall.entities.push_back(Entity("b0b0b0b0", "Bracket", "5e7a91c0/c93d0a5f", { Mesh("StaticMesh#b0b1", kRockMesh) }));
    wall.entities.push_back(Entity("b1b1b1b1", "Bolt", "b0b0b0b0", { Mesh("StaticMesh#b1b2", kRockMesh) }));

    // Deleting the Torch takes what hangs on it with it.
    PrefabFileData without = wall;
    REQUIRE(DeletePrefabEntity(without, "5e7a91c0", error));
    CHECK(without.entities.size() == 1);
    const PrefabDeletion deletion = DiffPrefabs(wall, without);
    CHECK(deletion.entities == std::set<std::string>{ "5e7a91c0", "b0b0b0b0", "b1b1b1b1" });
    CHECK(deletion.components == std::set<std::string>{ "StaticMesh#b0b1", "StaticMesh#b1b2" });
    CHECK_FALSE(DeletePrefabEntity(without, "a3c51e09", error));   // not the root

    // Moving the Bracket to the Wall itself; not inside itself.
    PrefabFileData moved = wall;
    REQUIRE(ReparentPrefabEntity(moved, "b0b0b0b0", "", float3(1.f, 0.f, 0.f), float3(0.f), float3(1.f), error));
    CHECK(moved.entities[size_t(FindPrefabEntity(moved, "b0b0b0b0"))].parent == "a3c51e09");
    CHECK_FALSE(ReparentPrefabEntity(moved, "b0b0b0b0", "b1b1b1b1", float3(0.f), float3(0.f), float3(1.f), error));

    // Duplicating the Bracket copies the Bolt under it, with new IDs everywhere.
    PrefabFileData copied = wall;
    const std::string copy = DuplicatePrefabEntity(copied, "b0b0b0b0", error);
    REQUIRE(!copy.empty());
    CHECK(copied.entities.size() == 6);
    const PrefabEntityData& bracket = copied.entities[size_t(FindPrefabEntity(copied, copy))];
    CHECK(bracket.parent == "5e7a91c0/c93d0a5f");
    CHECK(bracket.components[0].id != "StaticMesh#b0b1");
    bool boltCopied = false;
    for (const PrefabEntityData& e : copied.entities)
        boltCopied = boltCopied || (e.name == "Bolt" && e.parent == copy);
    CHECK(boltCopied);
    PrefabFileData parsed;
    REQUIRE(ParsePrefabFile(FormatPrefabFile(copied), parsed, error));   // IDs unique: it reads back

    // Reordering an ordinary entity's components; a nested prefab's are its own prefab's business.
    PrefabFileData ordered = wall;
    REQUIRE(OrderPrefabComponents(ordered, "", { "MaterialSlots#5b1e", "StaticMesh#5b1d" }, error));
    CHECK(ordered.entities[0].components[0].id == "MaterialSlots#5b1e");
    CHECK(FormatPrefabFile(ordered).find("componentOrder") != std::string::npos);
    CHECK_FALSE(OrderPrefabComponents(ordered, "5e7a91c0", {}, error));
}

TEST_CASE("Prefab mode: counting the overrides a deletion takes away, wherever the prefab sits (itself, a variant, nested)")
{
    StageFixture s(kWall);
    // The Torch loses its Flame.
    PrefabFileData torch = TorchPrefab();
    PrefabFileData noFlame = torch;
    std::string error;
    REQUIRE(DeletePrefabEntity(noFlame, "c93d0a5f", error));
    const PrefabDeletion deletion = DiffPrefabs(torch, noFlame);

    // A torch placed alone, switched-off flame and a re-meshed flame: 2.
    InstanceEdits standalone;
    standalone.overrides["c93d0a5f"]["active"] = false;
    standalone.overrides["StaticMesh#a7d2"]["mesh"] = kRockMesh.ToString();
    standalone.overrides["MaterialSlots#88c0"]["Wood"] = kOak.ToString();   // the torch's own: not counted
    CHECK(s.document.CountDeletedReferences(kTorch, deletion, kTorch, standalone) == 2);
    // A Torch Blue (a variant of Torch) with its flame scaled: 1.
    InstanceEdits blue;
    blue.overrides["c93d0a5f"]["scale"] = 2.0;
    CHECK(s.document.CountDeletedReferences(kTorch, deletion, kTorchBlue, blue) == 1);
    // A wall whose torch's flame is overridden, plus a scene line hung on that flame: 2.
    InstanceEdits wall;
    wall.overrides["5e7a91c0/c93d0a5f"]["active"] = false;
    wall.overrides["5e7a91c0/MaterialSlots#88c0"]["Wood"] = kOak.ToString();
    CHECK(s.document.CountDeletedReferences(kTorch, deletion, kWall, wall, { "5e7a91c0/c93d0a5f" }) == 2);
    // A Lantern knows nothing of torches: 0.
    CHECK(s.document.CountDeletedReferences(kTorch, deletion, kLantern, standalone) == 0);
}

TEST_CASE("Prefab mode's stage: a second document in the same world; only its entities drawn in stage mode; each document keeps to its own; Clear leaves the scene")
{
    SceneWorld world;
    SceneDocument scene(world);
    scene.SetPrefabs({ { kTorch, "Props/Torch.prefab", TorchPrefab() }, { kWall, "Walls/Wall.prefab", WallPrefab() } });
    std::string error;
    const flecs::entity wall = scene.AddInstance(kWall, float3(0.f));
    REQUIRE(scene.SetOverride(wall, "StaticMesh#5b1d", "mesh", kRockMesh.ToString(), error));

    SceneDocument stage(world);
    stage.TagAsStage();
    stage.SetPrefabs({ { kTorch, "Props/Torch.prefab", TorchPrefab() }, { kWall, "Walls/Wall.prefab", WallPrefab() } });
    const flecs::entity preview = stage.AddInstance(kWall, float3(0.f));
    CHECK(preview.has<ray::Stage>());
    CHECK(stage.Find(stage.AddressOf(preview) + "/5e7a91c0").has<ray::Stage>());
    world.UpdateTransforms();

    // The viewer's walk over the stage (to fit the floor and light): only stage entities, each with
    // its world transform (the author's crash, 2026-10-12: Stage asked for as a value read a bad pointer).
    size_t staged = 0;
    world.ForEachStaged([&](flecs::entity entity, const ray::WorldTransform&) {
        CHECK(entity.has<ray::Stage>());
        ++staged;
    });
    CHECK(staged == 3);   // the Wall, its Torch and the Flame; not the scene's wall and its parts

    auto drawn = [&]() {
        RenderVariants variants;
        variants.Collect(world);
        variants.Apply(world, std::vector<uint32_t>(variants.List().size(), 0));
        MeshTable meshes(1);
        meshes[0] = { 0, 1, true, nullptr };
        GpuSceneData data;
        BuildGpuSceneData(world, meshes, data);
        return data.entities.size();
    };
    CHECK(drawn() == 3);   // the scene's wall, torch and flame
    world.SetStageMode(true);
    CHECK(drawn() == 3);   // the stage's
    CHECK(world.StageMode());

    // A prefab edit in the stage's document leaves the scene's instances to the scene's document.
    PrefabFileData torch = TorchPrefab();
    torch.entities[0].components[0].fields["mesh"] = kLanternMesh.ToString();
    stage.SetPrefab(kTorch, "Props/Torch.prefab", torch);
    CHECK(MeshOf(scene.Find(scene.AddressOf(wall) + "/5e7a91c0")) == kTorchMesh);
    CHECK(MeshOf(stage.Find(stage.AddressOf(preview) + "/5e7a91c0")) == kLanternMesh);
    CHECK(scene.GetEdits(wall).overrides.size() == 1);

    // Leaving: the stage's entities go, the scene's stay.
    stage.Clear();
    world.SetStageMode(false);
    CHECK(drawn() == 3);
    CHECK(world.EntityCount() == 3);
    CHECK(MeshOf(wall) == kRockMesh);
}

namespace
{
    // The scene (a wall whose torch's flame is switched off and wood re-coloured) and prefab mode
    // open on the Torch, writing "files" into a map.
    struct PrefabModeFixture
    {
        SceneWorld world;
        SceneDocument scene{ world };
        SceneDocument stageDocument{ world };
        std::map<Guid, PrefabFileData> written;
        size_t elsewhere = 0;
        std::unique_ptr<PrefabStage> stage;
        EditorScene editorScene{ world, stageDocument };
        CommandHistory history;
        flecs::entity wall;

        PrefabModeFixture()
        {
            const std::vector<SceneDocument::PrefabSource> prefabs = { { kTorch, "Props/Torch.prefab", TorchPrefab() },
                { kWall, "Walls/Wall.prefab", WallPrefab() }, { kRock, "Rocks/Rock.prefab", RockPrefab() } };
            scene.SetPrefabs(prefabs);
            wall = scene.AddInstance(kWall, float3(0.f));
            std::string error;
            scene.SetActive(scene.Find(scene.AddressOf(wall) + "/5e7a91c0/c93d0a5f"), false);
            REQUIRE(scene.SetOverride(scene.Find(scene.AddressOf(wall) + "/5e7a91c0"), "MaterialSlots#88c0", "Wood", kOak.ToString(), error));
            stageDocument.TagAsStage();
            stageDocument.SetPrefabs(prefabs);
            stage = std::make_unique<PrefabStage>(world, stageDocument, &scene, kTorch, "Props/Torch.prefab", TorchPrefab(),
                [this](const Guid& guid, const std::string&, const PrefabFileData& data) {
                    written[guid] = data;
                    return true;
                },
                [this](const Guid&, const PrefabDeletion&, size_t& files) {
                    files = elsewhere > 0 ? 2 : 0;
                    return elsewhere;
                });
            world.UpdateTransforms();
        }
        flecs::entity WallPart(const std::string& key) { return scene.Find(scene.AddressOf(wall) + "/" + key); }
    };
}

TEST_CASE("Prefab mode: deleting the Torch's Flame says how many overrides go (here and elsewhere), writes the file, updates the scene; undo brings it all back")
{
    PrefabModeFixture f;
    f.elsewhere = 3;
    PrefabFileData next = f.stage->Data();
    std::string error;
    REQUIRE(DeletePrefabEntity(next, "c93d0a5f", error));
    auto command = f.stage->Edit("Delete Flame", next, {});
    const PrefabEditCommand* edit = static_cast<const PrefabEditCommand*>(command.get());
    REQUIRE(f.history.Execute(std::move(command), f.editorScene));
    CHECK(edit->Report() == "Removes 4 overrides in 3 scenes and prefabs (undo brings them back)");
    CHECK(f.written.count(kTorch));                          // Auto Save
    CHECK_FALSE(f.WallPart("5e7a91c0/c93d0a5f"));           // gone from the scene's walls
    CHECK_FALSE(f.scene.GetEdits(f.wall).overrides.count("5e7a91c0/c93d0a5f"));
    CHECK_FALSE(f.stageDocument.Find(f.stage->PreviewId() + "/c93d0a5f"));
    CHECK(f.stage->TakeSceneChanged());

    f.history.Undo(f.editorScene);
    CHECK(f.WallPart("5e7a91c0/c93d0a5f"));
    CHECK_FALSE(SceneDocument::IsActive(f.WallPart("5e7a91c0/c93d0a5f")));   // its override back
    CHECK(f.stageDocument.Find(f.stage->PreviewId() + "/c93d0a5f"));
    CHECK(f.written[kTorch].entities.size() == 2);
}

TEST_CASE("Prefab mode: an edit of the preview is baked into the prefab when the gesture ends: one undo step; the preview is clean again")
{
    PrefabModeFixture f;
    std::string error;
    // The Torch's own mesh changed on the preview (as the Inspector does), then baked.
    REQUIRE(f.history.Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ f.stage->PreviewId() }), f.editorScene));
    const size_t mark = f.history.UndoCount();
    REQUIRE(f.history.Execute(std::make_unique<OverrideCommand>(std::vector<OverrideCommand::Change>{
        { f.stage->PreviewId(), "StaticMesh#1f3a", "mesh", Json::Value(kLanternMesh.ToString()) } }, "Mesh"), f.editorScene));
    std::unique_ptr<Command> baked = f.stage->Bake(f.editorScene, error);
    REQUIRE(baked);
    f.history.ReplaceSince(mark, std::move(baked));
    CHECK(f.history.UndoCount() == mark + 1);
    CHECK(f.written[kTorch].entities[0].components[0].fields["mesh"].asString() == kLanternMesh.ToString());
    CHECK_FALSE(f.stage->Preview().has<InstanceDetails>());            // clean: the change is the prefab's now
    CHECK(MeshOf(f.stage->Preview()) == kLanternMesh);
    CHECK(MeshOf(f.WallPart("5e7a91c0")) == kLanternMesh);           // the scene's walls follow
    CHECK(SlotOf(f.WallPart("5e7a91c0"), "Wood") == kOak);           // their own overrides stay

    // Nothing more to bake: no step.
    CHECK_FALSE(f.stage->Bake(f.editorScene, error));

    f.history.Undo(f.editorScene);
    CHECK(MeshOf(f.stage->Preview()) == kTorchMesh);
    CHECK(MeshOf(f.WallPart("5e7a91c0")) == kTorchMesh);
    f.history.Redo(f.editorScene);
    CHECK(MeshOf(f.WallPart("5e7a91c0")) == kLanternMesh);
}

TEST_CASE("Prefab mode without Auto Save: the stage follows, the file and the scene wait for Save")
{
    PrefabModeFixture f;
    f.stage->SetAutoSave(false);
    PrefabFileData next = f.stage->Data();
    next.entities[0].components[0].fields["mesh"] = kLanternMesh.ToString();
    REQUIRE(f.history.Execute(f.stage->Edit("Mesh", next, {}), f.editorScene));
    CHECK(f.stage->Unsaved());
    CHECK(f.written.empty());
    CHECK(MeshOf(f.stage->Preview()) == kLanternMesh);
    CHECK(MeshOf(f.WallPart("5e7a91c0")) == kTorchMesh);
    REQUIRE(f.stage->Save());
    CHECK_FALSE(f.stage->Unsaved());
    CHECK(f.written.count(kTorch));
    CHECK(MeshOf(f.WallPart("5e7a91c0")) == kLanternMesh);
}

TEST_CASE("Apply All on a prefab of parts (the Import Assistant's Parts): each part's material, set on the instance, goes to its own part")
{
    // An Empty with two parts sharing a slot name, as the Import Assistant's Parts makes them.
    const Guid kDesk = G("de5cde5cde5cde5cde5cde5cde5cde5c");
    PrefabFileData desk;
    desk.entities.push_back(Entity("d0000001", "Desk", "", {}));
    desk.entities.push_back(Entity("d0000002", "Top", "d0000001", { Mesh("StaticMesh#a001", kWallMesh), Slots("MaterialSlots#a002", "Material", kWood) }));
    desk.entities.push_back(Entity("d0000003", "Knob", "d0000001", { Mesh("StaticMesh#b001", kRockMesh), Slots("MaterialSlots#b002", "Material", kWood) },
        float3(0.5f, 0.7f, 0.f)));
    StageFixture s(kRock);
    s.files[kDesk] = desk;
    s.Load();
    s.line = s.document.AddInstance(kDesk, float3(0.f));
    s.world.UpdateTransforms();
    std::string error;
    REQUIRE(s.document.SetOverride(s.At("d0000002"), "MaterialSlots#a002", "Material", kOak.ToString(), error));
    REQUIRE(s.document.SetOverride(s.At("d0000003"), "MaterialSlots#b002", "Material", kBlue.ToString(), error));
    CHECK(SlotOf(s.At("d0000002"), "Material") == kOak);
    CHECK(SlotOf(s.At("d0000003"), "Material") == kBlue);

    PrefabFileData folded;
    REQUIRE(s.document.FoldIntoPrefab(s.line, s.files[kDesk], folded, error));
    StageFixture after(kRock);
    after.files[kDesk] = folded;
    after.Load();
    const flecs::entity fresh = after.document.AddInstance(kDesk, float3(0.f));
    after.world.UpdateTransforms();
    CHECK(SlotOf(after.document.Find(after.document.AddressOf(fresh) + "/d0000002"), "Material") == kOak);
    CHECK(SlotOf(after.document.Find(after.document.AddressOf(fresh) + "/d0000003"), "Material") == kBlue);
}

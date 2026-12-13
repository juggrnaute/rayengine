// RayEngine - step 7 tests: prefabs with children, nesting, variants, the spec's decided cases
// A to G, components added and removed on instances, the scene's own parenting, and built-in
// prefabs (decision 0003, "Extension for step 7"; docs/spec/01-data-model-and-prefabs.md).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/GpuSceneBuilder.h"
#include "scene/ComponentReflection.h"
#include "scene/RenderVariants.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"

#include <algorithm>

using namespace ray;
using namespace donut::math;

namespace
{
    Guid G(const char* text) { return Guid::Parse(text).value(); }

    const Guid kTorchMesh = G("11111111111111111111111111111111");
    const Guid kFlameMesh = G("22222222222222222222222222222222");
    const Guid kWallMesh = G("33333333333333333333333333333333");
    const Guid kSmokeMesh = G("44444444444444444444444444444444");
    const Guid kLanternMesh = G("55555555555555555555555555555555");
    const Guid kNewTorchMesh = G("66666666666666666666666666666666");
    const Guid kRockMesh = G("77777777777777777777777777777777");

    const Guid kWood = G("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1");
    const Guid kCharred = G("01db339bb1594679829e72cfe4a024af");
    const Guid kBlue = G("219a4e8ced8d4aa1b3ebd1305c4fceb7");
    const Guid kRed = G("b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2");
    const Guid kOak = G("c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3");
    const Guid kGlass = G("d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4");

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

    // A Materials component setting no slot: the mesh's own assignments, drawn (a Static Mesh
    // without Materials isn't drawn).
    ComponentData NoSlots(const char* id) { return ComponentData{ id }; }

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

    Json::Value Material(const Guid& guid)
    {
        Json::Value v;
        v["Wood"] = guid.ToString();
        return v;
    }

    // Torch (mesh, wood) with a Flame child 0.45 m up: the sample in decision 0003.
    PrefabFileData TorchPrefab()
    {
        PrefabFileData p;
        p.entities.push_back(Entity("7b20c4e1", "Torch", "", { Mesh("StaticMesh#1f3a", kTorchMesh), Slots("MaterialSlots#88c0", "Wood", kWood) }));
        p.entities.push_back(Entity("c93d0a5f", "Flame", "7b20c4e1", { Mesh("StaticMesh#a7d2", kFlameMesh), NoSlots("MaterialSlots#a7d3") }, float3(0.f, 0.45f, 0.f)));
        return p;
    }

    // Wall with a Torch, whose wood the Wall chars.
    PrefabFileData WallPrefab(const Guid& torch = kTorch)
    {
        PrefabFileData p;
        p.entities.push_back(Entity("a3c51e09", "Wall", "", { Mesh("StaticMesh#5b1d", kWallMesh), NoSlots("MaterialSlots#5b1e") }));
        PrefabEntityData nested = Nested("5e7a91c0", "a3c51e09", torch, float3(0.8f, 1.6f, 0.15f));
        nested.edits.overrides["MaterialSlots#88c0"] = Material(kCharred);
        p.entities.push_back(nested);
        return p;
    }

    // Torch Blue: a variant of Torch, blue wood and a bigger flame.
    PrefabFileData TorchBluePrefab()
    {
        PrefabFileData p;
        PrefabEntityData root = Nested("0f6b2d93", "", kTorch);
        root.name = "Torch Blue";
        root.edits.overrides["MaterialSlots#88c0"] = Material(kBlue);
        root.edits.overrides["c93d0a5f"]["scale"] = 1.5;
        p.entities.push_back(root);
        return p;
    }

    PrefabFileData LanternPrefab()
    {
        PrefabFileData p;
        p.entities.push_back(Entity("9d1e00aa", "Lantern", "", { Mesh("StaticMesh#77aa", kLanternMesh), Slots("MaterialSlots#3b3b", "Glass", kGlass) }));
        return p;
    }

    // A rock with only a mesh (no Materials component).
    // A Static Mesh without Materials: an invisible mesh (not drawn), which Add Component >
    // Materials makes visible on one instance.
    PrefabFileData RockPrefab()
    {
        PrefabFileData p;
        p.entities.push_back(Entity("e1f04c2a", "Rock", "", { Mesh("StaticMesh#5b1d", kRockMesh) }));
        return p;
    }

    InstanceData Line(const char* id, const Guid& prefab, const float3& position, const char* parent = "")
    {
        InstanceData line;
        line.id = id;
        line.prefab = prefab;
        line.position = position;
        line.parent = parent;
        return line;
    }

    Guid MeshOf(flecs::entity e)
    {
        const MeshAsset* mesh = e ? e.try_get<MeshAsset>() : nullptr;
        return mesh ? mesh->mesh : Guid();
    }

    Guid SlotOf(flecs::entity e, const std::string& slot)
    {
        const MaterialSlots* slots = e ? e.try_get<MaterialSlots>() : nullptr;
        return slots && slots->slots.count(slot) ? slots->slots.at(slot) : Guid();
    }

    bool Contains(const std::vector<std::string>& messages, const std::string& text)
    {
        return std::any_of(messages.begin(), messages.end(), [&](const std::string& m) { return m.find(text) != std::string::npos; });
    }

    float3 WorldPosition(flecs::entity e) { return e.get<WorldTransform>().value.m_translation; }

    bool Near(const float3& a, const float3& b) { return length(a - b) < 1e-4f; }

    // A standalone torch (a0000001), two walls (a0000002, a0000003; the second's torch red at
    // the scene level), and a second standalone torch whose wood the scene makes red (a0000004).
    struct Scene
    {
        SceneWorld world;
        SceneDocument document{ world };

        explicit Scene(bool load = true)
        {
            document.SetPrefabs({ { kTorch, "Props/Torch.prefab", TorchPrefab() },
                { kWall, "Walls/Wall.prefab", WallPrefab() },
                { kTorchBlue, "Props/Torch Blue.prefab", TorchBluePrefab() },
                { kLantern, "Props/Lantern.prefab", LanternPrefab() },
                { kRock, "Rocks/Rock.prefab", RockPrefab() } });
            // The Rock, a Static Mesh without Materials, says it isn't drawn; nothing else warns.
            const auto prefabWarnings = document.TakeWarnings();
            REQUIRE(prefabWarnings.size() == 1);
            CHECK(prefabWarnings[0].find("Rocks/Rock.prefab: has a Static Mesh but no Materials, so it isn't drawn") == 0);
            if (!load)
                return;
            SceneFileData scene;
            scene.instances.push_back(Line("a0000001", kTorch, float3(10.f, 0.f, 0.f)));
            scene.instances.push_back(Line("a0000002", kWall, float3(0.f, 0.f, 0.f)));
            InstanceData red = Line("a0000003", kWall, float3(5.f, 0.f, 0.f));
            red.overrides["5e7a91c0/MaterialSlots#88c0"] = Material(kRed);
            scene.instances.push_back(red);
            InstanceData redTorch = Line("a0000004", kTorch, float3(12.f, 0.f, 0.f));
            redTorch.overrides["MaterialSlots#88c0"] = Material(kRed);
            scene.instances.push_back(redTorch);
            document.LoadScene(scene);
            world.UpdateTransforms();
            const auto warnings = document.TakeWarnings();
            INFO((warnings.empty() ? std::string() : warnings[0]));
            CHECK(warnings.empty());
        }

        flecs::entity At(const std::string& address) { return document.Find(address); }
        void Edit(const Guid& guid, const char* path, const PrefabFileData& data)
        {
            document.SetPrefab(guid, path, data);
            world.UpdateTransforms();
        }
    };
}

// ---- The file format ---------------------------------------------------------------------------

TEST_CASE("Step 7 files: a prefab with a child, a nesting prefab, a variant and a scene round-trip byte for byte")
{
    // The samples in decision 0003 ("Extension for step 7"), as the engine writes them.
    const char* torch = R"({
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "7b20c4e1",
      "name" : "Torch",
      "components" : {
        "MaterialSlots#88c0" : { "Wood" : "" },
        "StaticMesh#1f3a" : { "mesh" : "6d0e..." }
      }
    },
    {
      "id" : "c93d0a5f",
      "name" : "Flame",
      "parent" : "7b20c4e1",
      "position" : [ 0, 0.45, 0 ],
      "components" : {
        "StaticMesh#a7d2" : { "mesh" : "b3f1..." }
      }
    }
  ]
}
)";
    const char* wall = R"({
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "a3c51e09",
      "name" : "Wall",
      "components" : {
        "StaticMesh#5b1d" : { "mesh" : "9a3c..." }
      }
    },
    {
      "id" : "5e7a91c0",
      "parent" : "a3c51e09",
      "prefab" : "40b742116dfd439aa9befe89edd972ad",
      "prefabPath" : "Props/Torch.prefab",
      "position" : [ 0.8, 1.6, 0.15 ],
      "rotation" : [ 0, 0, -20 ],
      "overrides" : { "MaterialSlots#88c0" : { "Wood" : "01db339bb1594679829e72cfe4a024af" } }
    }
  ]
}
)";
    const char* variant = R"({
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "0f6b2d93",
      "name" : "Torch Blue",
      "prefab" : "40b742116dfd439aa9befe89edd972ad",
      "prefabPath" : "Props/Torch.prefab",
      "overrides" : { "MaterialSlots#88c0" : { "Wood" : "219a4e8ced8d4aa1b3ebd1305c4fceb7" }, "c93d0a5f" : { "scale" : 1.5 } }
    }
  ]
}
)";
    const char* scene = R"({
  "type" : "scene",
  "version" : 2,
  "instances" : [
    { "id" : "a91f03c7", "prefab" : "1aa5e680d5c74ec29d9726913c4beaab", "prefabPath" : "Walls/Wall.prefab", "position" : [ 3, 0, -2 ], "overrides" : { "5e7a91c0" : { "active" : false }, "5e7a91c0/MaterialSlots#88c0" : { "Wood" : "219a4e8ced8d4aa1b3ebd1305c4fceb7" } } },
    { "id" : "4c0e88d2", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "position" : [ 5, 0, -1 ], "removed" : [ "MaterialSlots#c77e" ] },
    { "id" : "6a2f90b4", "prefab" : "c3b2a1f0e9d84c7b6a5f4e3d2c1b0a99", "prefabPath" : "Props/Lamp.prefab", "position" : [ 4, 0, 1 ], "added" : { "0b44d1e8" : { "MaterialSlots#3c9e" : { "Shade" : "01db339bb1594679829e72cfe4a024af" } } } },
    { "id" : "3d5c8e21", "prefab" : "builtin:Group", "name" : "Beach Rocks", "position" : [ 20, 0, 0 ] },
    { "id" : "f02b6d11", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "parent" : "3d5c8e21", "position" : [ 1, 0, 2 ] },
    { "id" : "0d9e3a70", "prefab" : "9171d862ba394344bff7290f20ab4dc2", "prefabPath" : "Props/Torch Blue.prefab", "parent" : "a91f03c7/5e7a91c0", "position" : [ 0, 0.3, 0 ] }
  ]
}
)";
    std::string error;
    for (const char* text : { torch, wall, variant })
    {
        PrefabFileData data;
        INFO(text);
        REQUIRE(ParsePrefabFile(text, data, error));
        CHECK(FormatPrefabFile(data) == text);
    }
    SceneFileData data;
    REQUIRE(ParseSceneFile(scene, data, error));
    CHECK(FormatSceneFile(data) == scene);
    CHECK(data.instances[3].prefab == BuiltinPrefabGuid("Group"));
    CHECK(data.instances[4].parent == "3d5c8e21");
    CHECK(data.instances[5].parent == "a91f03c7/5e7a91c0");

    // The variant's root is a nested instance of its base.
    PrefabFileData blue;
    REQUIRE(ParsePrefabFile(variant, blue, error));
    CHECK(blue.Root()->IsNested());
    CHECK(blue.Root()->prefab == kTorch);
}

TEST_CASE("Step 7 files: files using nothing new stay version 1; a built-in prefab this engine doesn't know is written back as it was")
{
    SceneFileData plain;
    plain.instances.push_back(Line("a91f03c7", kRock, float3(1.f, 0.f, 0.f)));
    plain.instances[0].overrides["StaticMesh#5b1d"]["mesh"] = kRockMesh.ToString();
    CHECK(FormatSceneFile(plain).find("\"version\" : 1") != std::string::npos);
    CHECK(FormatPrefabFile(RockPrefab()).find("\"version\" : 1") != std::string::npos);
    CHECK(FormatPrefabFile(TorchPrefab()).find("\"version\" : 2") != std::string::npos);

    const char* text = R"({
  "type" : "scene",
  "version" : 2,
  "instances" : [
    { "id" : "0000000a", "prefab" : "builtin:Fog", "position" : [ 0, 0, 0 ] }
  ]
}
)";
    SceneFileData data;
    std::string error;
    REQUIRE(ParseSceneFile(text, data, error));
    SceneWorld world;
    SceneDocument document(world);
    document.LoadScene(data);
    CHECK(Contains(document.TakeWarnings(), "builtin:Fog"));
    CHECK(FormatSceneFile(document.SaveScene()) == text);

    // Mistakes are named.
    PrefabFileData prefab;
    CHECK_FALSE(ParsePrefabFile(R"({ "type" : "prefab", "version" : 2, "entities" : [ { "id" : "a" }, { "id" : "a", "parent" : "a" } ] })", prefab, error));
    CHECK(error.find("used twice") != std::string::npos);
    CHECK_FALSE(ParseSceneFile(R"({ "type" : "scene", "version" : 2, "instances" : [ { "id" : "a", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "removed" : [ "notacomponent" ] } ] })", data, error));
    CHECK(error.find("removed") != std::string::npos);
    CHECK_FALSE(ParseSceneFile(R"({ "type" : "scene", "version" : 3, "instances" : [] })", data, error));
    CHECK(error.find("newer engine") != std::string::npos);
}

// ---- Children and nesting ----------------------------------------------------------------------

TEST_CASE("Step 7: a prefab's children are parts of every instance, placed relative to their parent")
{
    Scene s;
    const flecs::entity torch = s.At("a0000001");
    const flecs::entity flame = s.At("a0000001/c93d0a5f");
    REQUIRE(flame);
    CHECK(SceneDocument::IsPart(flame));
    CHECK(s.document.OwnerOf(flame) == torch);
    CHECK(s.document.AddressOf(flame) == "a0000001/c93d0a5f");
    CHECK(SceneDocument::NameOf(flame) == "Flame");
    CHECK(MeshOf(flame) == kFlameMesh);
    CHECK(Near(WorldPosition(flame), float3(10.f, 0.45f, 0.f)));

    // The wall's torch and the torch's flame: two levels of parts.
    const flecs::entity wallTorch = s.At("a0000003/5e7a91c0");
    const flecs::entity wallFlame = s.At("a0000003/5e7a91c0/c93d0a5f");
    REQUIRE(wallTorch);
    REQUIRE(wallFlame);
    CHECK(SceneDocument::NameOf(wallTorch) == "Torch");
    CHECK(Near(WorldPosition(wallTorch), float3(5.8f, 1.6f, 0.15f)));
    CHECK(Near(WorldPosition(wallFlame), float3(5.8f, 2.05f, 0.15f)));
    CHECK(s.document.ChildParts(s.At("a0000003")).size() == 1);
    CHECK(s.document.ChildParts(wallTorch).size() == 1);

    // Moving the wall moves its torch and flame.
    SceneDocument::Placement placement = s.document.GetPlacement(s.At("a0000003"));
    placement.position.y = 2.f;
    s.document.SetPlacement(s.At("a0000003"), placement);
    s.world.UpdateTransforms();
    CHECK(Near(WorldPosition(wallFlame), float3(5.8f, 4.05f, 0.15f)));
}

TEST_CASE("Step 7: a value resolves from the most specific level: the scene's override, then the Wall's, then the Torch's")
{
    Scene s;
    CHECK(SlotOf(s.At("a0000001"), "Wood") == kWood);                 // the Torch's own
    CHECK(SlotOf(s.At("a0000002/5e7a91c0"), "Wood") == kCharred);     // the Wall's override
    CHECK(SlotOf(s.At("a0000003/5e7a91c0"), "Wood") == kRed);         // this wall's, at the scene
    // The Inspector can say which level set what it masks.
    CHECK(FieldOrigin(s.At("a0000002/5e7a91c0"), "MaterialSlots#88c0", "Wood") == "Wall");
    CHECK(FieldOrigin(s.At("a0000001"), "MaterialSlots#88c0", "Wood").empty());
    const auto view = InspectInstance(s.At("a0000003/5e7a91c0"), nullptr);
    REQUIRE(view.size() == 2);
    CHECK(view[1].fields[0].overridden);
    CHECK(view[1].fields[0].prefabValue.asString() == kCharred.ToString());
    CHECK(view[1].fields[0].value.asString() == kRed.ToString());
}

TEST_CASE("Spec case A: the Torch changes a value nobody overrides (a new mesh): every torch everywhere updates")
{
    Scene s;
    const flecs::entity before = s.At("a0000002/5e7a91c0");
    PrefabFileData torch = TorchPrefab();
    torch.entities[0].components[0].fields["mesh"] = kNewTorchMesh.ToString();
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    for (const char* address : { "a0000001", "a0000002/5e7a91c0", "a0000003/5e7a91c0", "a0000004" })
    {
        INFO(address);
        CHECK(MeshOf(s.At(address)) == kNewTorchMesh);
    }
    CHECK(s.At("a0000002/5e7a91c0") == before);   // updated in place, not made again
}

TEST_CASE("Spec case B: the Torch changes a value the Wall overrides: standalone torches update, torches in walls keep the Wall's")
{
    Scene s;
    PrefabFileData torch = TorchPrefab();
    torch.entities[0].components[1].fields["Wood"] = kOak.ToString();
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    CHECK(SlotOf(s.At("a0000001"), "Wood") == kOak);
    CHECK(SlotOf(s.At("a0000002/5e7a91c0"), "Wood") == kCharred);
}

TEST_CASE("Spec case C: the Torch changes a value one scene instance overrides: all torches update except that one")
{
    Scene s;
    PrefabFileData torch = TorchPrefab();
    torch.entities[0].components[1].fields["Wood"] = kOak.ToString();
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    CHECK(SlotOf(s.At("a0000001"), "Wood") == kOak);
    CHECK(SlotOf(s.At("a0000004"), "Wood") == kRed);           // its own override survives
    CHECK(SlotOf(s.At("a0000003/5e7a91c0"), "Wood") == kRed);  // inside a wall too
}

TEST_CASE("Spec case D: the Torch adds a child (smoke): it appears on every torch, including inside walls")
{
    Scene s;
    const uint64_t structure = s.document.StructureVersion();
    PrefabFileData torch = TorchPrefab();
    torch.entities.push_back(Entity("5a5a5a5a", "Smoke", "7b20c4e1", { Mesh("StaticMesh#5555", kSmokeMesh), NoSlots("MaterialSlots#5556") }, float3(0.f, 1.f, 0.f)));
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    for (const char* address : { "a0000001/5a5a5a5a", "a0000002/5e7a91c0/5a5a5a5a", "a0000003/5e7a91c0/5a5a5a5a" })
    {
        INFO(address);
        REQUIRE(s.At(address));
        CHECK(MeshOf(s.At(address)) == kSmokeMesh);
    }
    CHECK(Near(WorldPosition(s.At("a0000003/5e7a91c0/5a5a5a5a")), float3(5.8f, 2.6f, 0.15f)));
    CHECK(s.document.StructureVersion() != structure);   // the Hierarchy lists the new parts
    // A variant of the Torch gets it too.
    s.document.AddInstance(kTorchBlue, float3(0.f));
    CHECK(s.document.ChildParts(s.document.InstancesInOrder().back()).size() == 2);
}

TEST_CASE("Spec case E: the Torch restructures (Flame moves under a new child): overrides on Flame still apply")
{
    Scene s;
    const flecs::entity flame = s.At("a0000002/5e7a91c0/c93d0a5f");
    std::string error;
    REQUIRE(s.document.SetOverride(flame, "StaticMesh#a7d2", "mesh", kSmokeMesh.ToString(), error));
    s.document.SetActive(s.At("a0000003/5e7a91c0/c93d0a5f"), false);

    PrefabFileData torch = TorchPrefab();
    torch.entities.push_back(Entity("11112222", "Holder", "7b20c4e1", {}, float3(0.f, 0.2f, 0.f)));
    torch.entities[1].parent = "11112222";
    torch.entities[1].position = float3(0.f, 0.25f, 0.f);
    s.Edit(kTorch, "Props/Torch.prefab", torch);

    const flecs::entity moved = s.At("a0000002/5e7a91c0/c93d0a5f");
    CHECK(moved == flame);   // the same entity, moved under the holder
    CHECK(MeshOf(moved) == kSmokeMesh);
    CHECK(SceneWorld::ParentOf(moved) == s.At("a0000002/5e7a91c0/11112222"));
    CHECK(Near(WorldPosition(moved), float3(0.8f, 2.05f, 0.15f)));
    CHECK_FALSE(SceneDocument::IsActive(s.At("a0000003/5e7a91c0/c93d0a5f")));
    CHECK(s.document.TakeWarnings().empty());
}

TEST_CASE("Spec case F: the Torch deletes a child or component someone overrides: those overrides are erased and reported")
{
    Scene s;
    std::string error;
    REQUIRE(s.document.SetOverride(s.At("a0000002/5e7a91c0/c93d0a5f"), "StaticMesh#a7d2", "mesh", kSmokeMesh.ToString(), error));
    REQUIRE(s.document.SetOverride(s.At("a0000003/5e7a91c0/c93d0a5f"), "StaticMesh#a7d2", "mesh", kSmokeMesh.ToString(), error));
    s.document.SetActive(s.At("a0000001/c93d0a5f"), false);
    s.document.TakeWarnings();

    // The flame's mesh goes: the two mesh overrides on it go too, with one message counting them.
    PrefabFileData torch = TorchPrefab();
    torch.entities[1].components.clear();
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    std::vector<std::string> warnings = s.document.TakeWarnings();
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find("StaticMesh#a7d2") != std::string::npos);
    CHECK(warnings[0].find("(2 times)") != std::string::npos);
    CHECK(s.document.GetEdits(s.At("a0000002")).overrides.empty());

    // The flame itself goes: its part goes, and the override switching it off on a0000001 too.
    torch.entities.pop_back();
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    CHECK_FALSE(s.At("a0000001/c93d0a5f"));
    CHECK_FALSE(s.At("a0000002/5e7a91c0/c93d0a5f"));
    CHECK(s.document.GetEdits(s.At("a0000001")).overrides.empty());
    CHECK(Contains(s.document.TakeWarnings(), "c93d0a5f"));
}

TEST_CASE("Spec case G: the Wall swaps its Torch for a Lantern: overrides on the old Torch are erased, nothing carries over by type")
{
    Scene s;
    s.document.TakeWarnings();
    s.Edit(kWall, "Walls/Wall.prefab", WallPrefab(kLantern));
    // The Wall's own override (MaterialSlots#88c0, the Torch's) no longer points at anything.
    std::vector<std::string> warnings = s.document.TakeWarnings();
    CHECK(Contains(warnings, "Wall: an override points at MaterialSlots#88c0"));
    // The scene's override on a0000003's torch is erased, though the Lantern has Materials too.
    CHECK(Contains(warnings, "MaterialSlots#88c0"));
    CHECK(s.document.GetEdits(s.At("a0000003")).overrides.empty());
    const flecs::entity lantern = s.At("a0000003/5e7a91c0");
    REQUIRE(lantern);
    CHECK(MeshOf(lantern) == kLanternMesh);
    CHECK(SlotOf(lantern, "Glass") == kGlass);
    CHECK(SlotOf(lantern, "Wood") == Guid());
    CHECK_FALSE(s.At("a0000003/5e7a91c0/c93d0a5f"));   // the Torch's flame is gone with it
}

// ---- Variants ----------------------------------------------------------------------------------

TEST_CASE("Variants: Torch Blue is a Torch with blue wood and a bigger flame; Torch edits reach it except what it overrides")
{
    Scene s;
    const flecs::entity blue = s.document.AddInstance(kTorchBlue, float3(0.f, 0.f, 3.f));
    s.world.UpdateTransforms();
    const std::string id = s.document.AddressOf(blue);
    CHECK(SceneDocument::NameOf(blue) == "Torch Blue");
    CHECK(SlotOf(blue, "Wood") == kBlue);
    CHECK(MeshOf(blue) == kTorchMesh);
    const flecs::entity flame = s.At(id + "/c93d0a5f");   // the base's flame, by the base's ID
    REQUIRE(flame);
    CHECK(s.document.GetPlacement(flame).scale.x == doctest::Approx(1.5f));

    PrefabFileData torch = TorchPrefab();
    torch.entities[0].components[0].fields["mesh"] = kNewTorchMesh.ToString();
    torch.entities[0].components[1].fields["Wood"] = kOak.ToString();
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    CHECK(MeshOf(s.At(id)) == kNewTorchMesh);   // followed the base
    CHECK(SlotOf(s.At(id), "Wood") == kBlue);    // kept its own

    // An override on a variant's instance uses the base's component IDs (the root adds no step).
    std::string error;
    REQUIRE(s.document.SetOverride(s.At(id), "MaterialSlots#88c0", "Wood", kRed.ToString(), error));
    CHECK(s.document.GetEdits(s.At(id)).overrides.count("MaterialSlots#88c0"));
    CHECK(FieldOrigin(s.At(id), "MaterialSlots#88c0", "Wood") == "Torch Blue");

    // A variant of a variant.
    PrefabFileData big;
    PrefabEntityData root = Nested("7a7a7a7a", "", kTorchBlue);
    root.edits.overrides["c93d0a5f"]["scale"] = 3.0;
    big.entities.push_back(root);
    s.Edit(G("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"), "Props/Torch Big.prefab", big);
    const flecs::entity bigOne = s.document.AddInstance(G("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"), float3(0.f));
    CHECK(SlotOf(bigOne, "Wood") == kBlue);
    CHECK(s.document.GetPlacement(s.At(s.document.AddressOf(bigOne) + "/c93d0a5f")).scale.x == doctest::Approx(3.f));
}

TEST_CASE("Nesting: a prefab that contains itself is refused at that level; nesting past 8 levels warns; a missing nested prefab is kept")
{
    // Torch nests the Wall, which nests the Torch.
    SceneWorld world;
    SceneDocument document(world);
    PrefabFileData torch = TorchPrefab();
    torch.entities.push_back(Nested("12121212", "7b20c4e1", kWall));
    document.SetPrefabs({ { kTorch, "Props/Torch.prefab", torch }, { kWall, "Walls/Wall.prefab", WallPrefab() } });
    CHECK(Contains(document.TakeWarnings(), "contains itself"));
    const flecs::entity wall = document.AddInstance(kWall, float3(0.f));
    CHECK(document.Find(document.AddressOf(wall) + "/5e7a91c0/12121212"));   // the inner Wall, kept empty

    // A chain of ten prefabs, each nesting the next.
    SceneWorld world2;
    SceneDocument chain(world2);
    std::vector<SceneDocument::PrefabSource> prefabs;
    for (int i = 0; i < 10; ++i)
    {
        PrefabFileData p;
        p.entities.push_back(Entity("00000001", "Level", "", {}));
        if (i < 9)
            p.entities.push_back(Nested("00000002", "00000001", Guid{ 0x1234, uint64_t(i + 2) }));
        prefabs.push_back({ Guid{ 0x1234, uint64_t(i + 1) }, "Level" + std::to_string(i) + ".prefab", p });
    }
    chain.SetPrefabs(prefabs);
    const auto warnings = chain.TakeWarnings();
    CHECK(Contains(warnings, "more than 8 levels deep"));

    // The Wall nests a prefab the project doesn't have: an empty entity, until it appears.
    SceneWorld world3;
    SceneDocument missing(world3);
    missing.SetPrefab(kWall, "Walls/Wall.prefab", WallPrefab());
    CHECK(Contains(missing.TakeWarnings(), "isn't in the project"));
    const flecs::entity line = missing.AddInstance(kWall, float3(0.f));
    const std::string id = missing.AddressOf(line);
    CHECK(missing.Find(id + "/5e7a91c0"));
    CHECK_FALSE(missing.Find(id + "/5e7a91c0/c93d0a5f"));
    missing.SetPrefab(kTorch, "Props/Torch.prefab", TorchPrefab());
    CHECK(missing.Find(id + "/5e7a91c0/c93d0a5f"));
    CHECK(SlotOf(missing.Find(id + "/5e7a91c0"), "Wood") == kCharred);
}

// ---- Instance overrides of parts, added and removed components ---------------------------------

TEST_CASE("Parts: a part's placement, active state and name are overrides on its scene line, saved and loaded")
{
    Scene s;
    const flecs::entity torch = s.At("a0000002/5e7a91c0");
    SceneDocument::Placement placement = s.document.GetPlacement(torch);
    CHECK(placement.position.y == doctest::Approx(1.6f));
    placement.position.y = 2.f;
    s.document.SetPlacement(torch, placement);
    s.document.SetActive(s.At("a0000002/5e7a91c0/c93d0a5f"), false);
    s.document.SetName(torch, "Left Torch");
    s.world.UpdateTransforms();
    CHECK(Near(WorldPosition(torch), float3(0.8f, 2.f, 0.15f)));
    CHECK(SceneDocument::NameOf(torch) == "Left Torch");

    const SceneFileData saved = s.document.SaveScene();
    const InstanceData& line = saved.instances[1];
    CHECK(line.overrides.at("5e7a91c0")["position"][1].asFloat() == doctest::Approx(2.f));
    CHECK(line.overrides.at("5e7a91c0")["name"].asString() == "Left Torch");
    CHECK(line.overrides.at("5e7a91c0/c93d0a5f")["active"].asBool() == false);

    Scene again(false);
    again.document.LoadScene(saved);
    again.world.UpdateTransforms();
    CHECK(Near(WorldPosition(again.At("a0000002/5e7a91c0")), float3(0.8f, 2.f, 0.15f)));
    CHECK_FALSE(SceneDocument::IsActive(again.At("a0000002/5e7a91c0/c93d0a5f")));
    CHECK(SceneDocument::NameOf(again.At("a0000002/5e7a91c0")) == "Left Torch");

    // Setting it back to the prefab's value takes the override out.
    again.document.SetPlacement(again.At("a0000002/5e7a91c0"), SceneDocument::Placement{ float3(0.8f, 1.6f, 0.15f), float3(0.f), float3(1.f) });
    again.document.SetName(again.At("a0000002/5e7a91c0"), "");
    again.document.SetActive(again.At("a0000002/5e7a91c0/c93d0a5f"), true);
    CHECK(again.document.GetEdits(again.At("a0000002")).overrides.empty());

    // A part switched off isn't drawn, and neither is a part under one.
    Scene drawn;
    RenderVariants variants;
    variants.Collect(drawn.world);
    variants.Apply(drawn.world, std::vector<uint32_t>(variants.List().size(), 0));
    drawn.document.SetActive(drawn.At("a0000002/5e7a91c0"), false);
    drawn.world.UpdateTransforms();
    MeshTable meshes(1);
    meshes[0] = { 0, 1, true, nullptr };
    GpuSceneData data;
    BuildGpuSceneData(drawn.world, meshes, data);
    auto drawnEntity = [&](flecs::entity e) { return std::find(data.entities.begin(), data.entities.end(), e.id()) != data.entities.end(); };
    CHECK_FALSE(drawnEntity(drawn.At("a0000002/5e7a91c0")));
    CHECK_FALSE(drawnEntity(drawn.At("a0000002/5e7a91c0/c93d0a5f")));
    CHECK(drawnEntity(drawn.At("a0000003/5e7a91c0/c93d0a5f")));
    CHECK(drawnEntity(drawn.At("a0000002")));
}

TEST_CASE("Add Component on an instance: a new component with a new ID, editable, saved under its entity, removable")
{
    Scene s;
    const flecs::entity rock = s.document.AddInstance(kRock, float3(0.f));
    const std::string id = s.document.AddressOf(rock);
    std::string error;
    const std::string slots = s.document.AddComponent(rock, "MaterialSlots", error);
    REQUIRE(!slots.empty());
    CHECK(slots.rfind("MaterialSlots#", 0) == 0);
    CHECK(s.document.AddComponent(rock, "MaterialSlots", error).empty());   // one is enough
    CHECK(error.find("already has") != std::string::npos);
    CHECK(s.document.AddComponent(rock, "StaticMesh", error).empty());      // the prefab has one
    REQUIRE(s.document.SetOverride(rock, slots, "Rock", kOak.ToString(), error));
    CHECK(SlotOf(rock, "Rock") == kOak);

    const auto view = InspectInstance(rock, nullptr);
    REQUIRE(view.size() == 2);
    CHECK(view[1].added);
    CHECK(view[1].componentId == slots);
    CHECK(view[1].fields[0].value.asString() == kOak.ToString());

    // Saved under the root's ID, as the decision's sample shows.
    const InstanceData line = s.document.TakeSnapshot(rock).data;
    REQUIRE(line.added.count("e1f04c2a"));
    CHECK(line.added.at("e1f04c2a")[slots]["Rock"].asString() == kOak.ToString());

    // Added on a part: under the part's address. (The Torch gains an Ember, a Static Mesh without
    // Materials, so there is something to add.)
    PrefabFileData torch = TorchPrefab();
    torch.entities.push_back(Entity("eeee0001", "Ember", "7b20c4e1", { Mesh("StaticMesh#ee01", kSmokeMesh) }));
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    s.document.TakeWarnings();
    const std::string emberSlots = s.document.AddComponent(s.At("a0000002/5e7a91c0/eeee0001"), "MaterialSlots", error);
    REQUIRE(!emberSlots.empty());
    CHECK(s.document.GetEdits(s.At("a0000002")).added.count("5e7a91c0/eeee0001"));

    // Removing an added component takes it out entirely (nothing to report).
    CHECK(s.document.RemoveComponent(rock, slots) == 0);
    CHECK(s.document.GetEdits(s.At(id)).added.empty());
    CHECK(SlotOf(rock, "Rock") == Guid());
}

TEST_CASE("Remove Component on an instance: kept visible as removed, its overrides erased and counted, Restore brings the prefab's back")
{
    Scene s;
    const flecs::entity torch = s.At("a0000003/5e7a91c0");   // the scene made its wood red
    CHECK(s.document.RemoveComponent(torch, "MaterialSlots#88c0") == 1);
    CHECK(s.document.IsRemoved(torch, "MaterialSlots#88c0"));
    CHECK(SlotOf(torch, "Wood") == Guid());   // the mesh's own materials
    const InstanceEdits edits = s.document.GetEdits(s.At("a0000003"));
    CHECK(edits.removed == std::vector<std::string>{ "5e7a91c0/MaterialSlots#88c0" });
    CHECK(edits.overrides.empty());
    const auto view = InspectInstance(torch, nullptr);
    REQUIRE(view.size() == 2);
    CHECK(view[1].removed);

    std::string error;
    CHECK_FALSE(s.document.SetOverride(torch, "MaterialSlots#88c0", "Wood", kOak.ToString(), error));   // restore first
    CHECK(s.document.RestoreComponent(torch, "MaterialSlots#88c0"));
    CHECK(SlotOf(torch, "Wood") == kCharred);   // the Wall's value; the scene's override is gone

    // Removing a Static Mesh: nothing drawn, rather than the prefab's mesh.
    const flecs::entity standalone = s.At("a0000001");
    s.document.RemoveComponent(standalone, "StaticMesh#1f3a");
    RenderVariants variants;
    variants.Collect(s.world);
    variants.Apply(s.world, std::vector<uint32_t>(variants.List().size(), 0));
    CHECK(standalone.get<StaticMesh>().mesh == UINT32_MAX);
    CHECK(s.At("a0000004").get<StaticMesh>().mesh != UINT32_MAX);
}

// ---- The scene's own hierarchy -----------------------------------------------------------------

TEST_CASE("Scene parenting: a Group holds instances; children follow it, are saved with a parent, and load back")
{
    Scene s;
    const flecs::entity group = s.document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(20.f, 0.f, 0.f), float3(0.f),
        float3(1.f), "", "Beach Rocks");
    const std::string groupId = s.document.AddressOf(group);
    CHECK(SceneDocument::NameOf(group) == "Beach Rocks");
    const flecs::entity rock = s.document.AddInstance(kRock, float3(1.f, 0.f, 2.f), float3(0.f), float3(1.f), groupId);
    s.world.UpdateTransforms();
    CHECK(s.document.ParentAddress(rock) == groupId);
    CHECK(Near(WorldPosition(rock), float3(21.f, 0.f, 2.f)));
    CHECK(s.document.ChildInstances(group).size() == 1);

    // Moving the group moves what's in it.
    s.document.SetPlacement(group, { float3(30.f, 0.f, 0.f), float3(0.f, 90.f, 0.f), float3(1.f) });
    s.world.UpdateTransforms();
    CHECK(Near(WorldPosition(rock), float3(32.f, 0.f, -1.f)));

    const SceneFileData saved = s.document.SaveScene();
    CHECK(FormatSceneFile(saved).find("\"prefab\" : \"builtin:Group\"") != std::string::npos);
    CHECK(FormatSceneFile(saved).find("\"parent\" : \"" + groupId + "\"") != std::string::npos);
    Scene again(false);
    again.document.LoadScene(saved);
    again.world.UpdateTransforms();
    CHECK(again.document.ParentAddress(again.At(s.document.AddressOf(rock))) == groupId);
    CHECK(Near(WorldPosition(again.At(s.document.AddressOf(rock))), float3(32.f, 0.f, -1.f)));
    CHECK(again.document.TakeWarnings().empty());
}

TEST_CASE("Scene parenting: reparenting keeps an instance where it is in the world; loops are refused; a part can be a parent")
{
    Scene s;
    const flecs::entity a = s.At("a0000001");
    const flecs::entity wall = s.At("a0000003");
    s.world.UpdateTransforms();
    const float3 before = s.document.WorldOf(a).m_translation;
    std::string why;
    REQUIRE(s.document.SetParent(a, "a0000003", true, &why));
    s.world.UpdateTransforms();
    CHECK(Near(WorldPosition(a), before));
    CHECK(Near(s.document.GetPlacement(a).position, float3(5.f, 0.f, 0.f)));

    // The wall can't go under the torch now inside it.
    CHECK_FALSE(s.document.SetParent(wall, "a0000001", true, &why));
    CHECK(why.find("itself") != std::string::npos);
    CHECK_FALSE(s.document.SetParent(wall, "a0000001/c93d0a5f", true, &why));

    // A part of an instance (the torch of a wall) as a parent: a banner hung from it.
    const flecs::entity banner = s.document.AddInstance(kRock, float3(0.f, 0.3f, 0.f), float3(0.f), float3(1.f), "a0000002/5e7a91c0");
    s.world.UpdateTransforms();
    CHECK(s.document.ParentAddress(banner) == "a0000002/5e7a91c0");
    CHECK(Near(WorldPosition(banner), float3(0.8f, 1.9f, 0.15f)));
    CHECK(s.document.Descendants(s.At("a0000002")).size() == 1);

    // Back to the top level.
    REQUIRE(s.document.SetParent(a, "", true, &why));
    CHECK(s.document.ParentAddress(a).empty());
    CHECK(Near(s.document.GetPlacement(a).position, float3(10.f, 0.f, 0.f)));
}

TEST_CASE("Scene parenting: deleting an instance deletes what hangs under it; snapshots bring them all back")
{
    Scene s;
    const flecs::entity group = s.document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(0.f));
    const std::string groupId = s.document.AddressOf(group);
    REQUIRE(s.document.SetParent(s.At("a0000001"), groupId, true));
    REQUIRE(s.document.SetParent(s.At("a0000002"), groupId, true));
    s.document.AddInstance(kRock, float3(0.f), float3(0.f), float3(1.f), "a0000002/5e7a91c0");

    std::vector<SceneDocument::Snapshot> snapshots = { s.document.TakeSnapshot(group) };
    for (flecs::entity line : s.document.Descendants(group))
        snapshots.push_back(s.document.TakeSnapshot(line));
    CHECK(snapshots.size() == 4);
    const size_t count = s.document.InstanceCount();
    s.document.RemoveInstance(group);
    CHECK(s.document.InstanceCount() == count - 4);
    CHECK_FALSE(s.At("a0000002/5e7a91c0"));

    for (const SceneDocument::Snapshot& snapshot : snapshots)   // parents first
        REQUIRE(s.document.RestoreInstance(snapshot));
    CHECK(s.document.InstanceCount() == count);
    CHECK(s.document.ParentAddress(s.At("a0000002")) == groupId);
    CHECK(s.document.Descendants(s.At(groupId)).size() == 3);
    CHECK(s.document.TakeWarnings().empty());
}

TEST_CASE("Scene parenting: a parent that no longer exists, or a loop in the file, leaves the instance at the top level with a warning")
{
    Scene s(false);
    SceneFileData scene;
    scene.instances.push_back(Line("a0000001", kRock, float3(0.f), "ffffffff"));
    scene.instances.push_back(Line("a0000002", kRock, float3(0.f), "a0000003"));
    scene.instances.push_back(Line("a0000003", kRock, float3(0.f), "a0000002"));
    s.document.LoadScene(scene);
    const auto warnings = s.document.TakeWarnings();
    CHECK(Contains(warnings, "a0000001: its parent ffffffff can't be used"));
    CHECK(Contains(warnings, "can't go inside itself"));
    CHECK(s.document.ParentAddress(s.At("a0000001")).empty());

    // A prefab edit removing the part something hangs under: it goes to the top level, where it was.
    Scene t;
    const flecs::entity banner = t.document.AddInstance(kRock, float3(0.f, 0.3f, 0.f), float3(0.f), float3(1.f), "a0000002/5e7a91c0");
    t.world.UpdateTransforms();
    const float3 where = WorldPosition(banner);
    PrefabFileData wall = WallPrefab();
    wall.entities.pop_back();   // no torch
    t.Edit(kWall, "Walls/Wall.prefab", wall);
    CHECK(t.document.ParentAddress(banner).empty());
    CHECK(Near(WorldPosition(banner), where));
    CHECK(Contains(t.document.TakeWarnings(), "now at the top level"));
}

TEST_CASE("Storage: 1,000 walls with a torch and a flame share a handful of tables, not one per wall")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefabs({ { kTorch, "Props/Torch.prefab", TorchPrefab() }, { kWall, "Walls/Wall.prefab", WallPrefab() } });
    const flecs::entity group = document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(0.f));
    for (int i = 0; i < 1000; ++i)
        document.AddInstance(kWall, float3(float(i), 0.f, 0.f), float3(0.f), float3(1.f), i % 2 ? document.AddressOf(group) : "");
    world.UpdateTransforms();
    CHECK(world.EntityCount() == 3001);
    // Walls at the top level and walls inside the Group (flecs keeps children of a parent apart by
    // how deep they hang, its ParentDepth); all torches; all flames (parts are linked by PartOf, not
    // flecs's Parent, so their depth doesn't split them); the prefab entities (one kind: each has
    // a Static Mesh and Materials), the Group's prefab and the Group: seven. Tables grow with prefabs
    // and depth, never with how many walls there are.
    const uint32_t tables = world.TableCount();
    CHECK(tables == 7);
    for (int i = 0; i < 1000; ++i)
        document.AddInstance(kWall, float3(float(i), 0.f, 5.f), float3(0.f), float3(1.f), i % 2 ? document.AddressOf(group) : "");
    CHECK(world.EntityCount() == 6001);
    CHECK(world.TableCount() == tables);
}

TEST_CASE("A Static Mesh is drawn only with a Materials component (2026-10-12): alone it is an invisible mesh")
{
    Scene s;
    const flecs::entity rock = s.document.AddInstance(kRock, float3(0.f));   // Static Mesh, no Materials
    const flecs::entity wall = s.At("a0000002");                            // Static Mesh and Materials
    auto drawn = [&](flecs::entity e) {
        RenderVariants variants;
        variants.Collect(s.world);
        variants.Apply(s.world, std::vector<uint32_t>(variants.List().size(), 0));
        const StaticMesh* mesh = e.try_get<StaticMesh>();
        return mesh && mesh->mesh != UINT32_MAX;
    };
    CHECK_FALSE(drawn(rock));
    CHECK(drawn(wall));

    // Add Component > Materials on the rock: drawn; removing it again: not.
    std::string error;
    const std::string slots = s.document.AddComponent(rock, "MaterialSlots", error);
    REQUIRE(!slots.empty());
    CHECK(drawn(rock));
    s.document.RemoveComponent(rock, slots);
    CHECK_FALSE(drawn(rock));

    // Remove Component > Materials on the wall: not drawn; Restore: drawn again.
    s.document.RemoveComponent(wall, "MaterialSlots#5b1e");
    CHECK_FALSE(drawn(wall));
    REQUIRE(s.document.RestoreComponent(wall, "MaterialSlots#5b1e"));
    CHECK(drawn(wall));

    // The mesh set to None (the Inspector's Delete on the field) draws nothing; reverting draws it.
    REQUIRE(s.document.SetOverride(wall, "StaticMesh#5b1d", "mesh", "", error));
    CHECK_FALSE(drawn(wall));
    s.document.RevertOverride(wall, "StaticMesh#5b1d", "mesh");
    CHECK(drawn(wall));
}

TEST_CASE("Swapping a nested prefab on one instance (2026-10-12): this wall's Torch becomes a Lantern")
{
    Scene s;
    const flecs::entity wall = s.At("a0000002");
    InstanceEdits edits;
    edits.overrides["5e7a91c0"]["prefab"] = kLantern.ToString();
    s.document.SetEdits(wall, edits);
    s.world.UpdateTransforms();

    // The Lantern, where the Torch was; the Torch's flame and the Wall's charred wood are gone with it.
    const flecs::entity lantern = s.At("a0000002/5e7a91c0");
    REQUIRE(lantern);
    CHECK(MeshOf(lantern) == kLanternMesh);
    CHECK(SlotOf(lantern, "Glass") == kGlass);
    CHECK_FALSE(s.At("a0000002/5e7a91c0/c93d0a5f"));
    CHECK(Near(WorldPosition(lantern), float3(0.8f, 1.6f, 0.15f)));
    // The other walls keep their torches.
    CHECK(MeshOf(s.At("a0000003/5e7a91c0")) == kTorchMesh);
    CHECK(s.At("a0000003/5e7a91c0/c93d0a5f"));

    // Another wall swapping the same way shares the same copy of the Wall (not one per wall).
    const flecs::entity other = s.document.AddInstance(kWall, float3(20.f, 0.f, 0.f));
    s.document.SetEdits(other, edits);
    CHECK(other.target(flecs::IsA) == wall.target(flecs::IsA));
    CHECK(wall.target(flecs::IsA) != s.document.Prefab(kWall));

    // A Lantern edit reaches the swapped ones; a Torch edit doesn't.
    PrefabFileData lanternPrefab = LanternPrefab();
    lanternPrefab.entities[0].components[0].fields["mesh"] = kRockMesh.ToString();
    s.Edit(kLantern, "Props/Lantern.prefab", lanternPrefab);
    CHECK(MeshOf(s.At("a0000002/5e7a91c0")) == kRockMesh);
    PrefabFileData torch = TorchPrefab();
    torch.entities[0].components[0].fields["mesh"] = kNewTorchMesh.ToString();
    s.Edit(kTorch, "Props/Torch.prefab", torch);
    CHECK(MeshOf(s.At("a0000002/5e7a91c0")) == kRockMesh);
    CHECK(MeshOf(s.At("a0000003/5e7a91c0")) == kNewTorchMesh);

    // Saved as an override with the reading aid; loaded back the same.
    const SceneFileData saved = s.document.SaveScene();
    const Json::Value& swap = saved.instances[1].overrides.at("5e7a91c0");
    CHECK(swap["prefab"].asString() == kLantern.ToString());
    CHECK(swap["prefabPath"].asString() == "Props/Lantern.prefab");
    Scene again(false);
    again.document.SetPrefab(kLantern, "Props/Lantern.prefab", lanternPrefab);
    again.document.TakeWarnings();
    again.document.LoadScene(saved);
    CHECK(MeshOf(again.At("a0000002/5e7a91c0")) == kRockMesh);
    CHECK(again.document.TakeWarnings().empty());

    // Swapped back (the override taken out): the Torch and its flame again, from the Wall itself.
    s.document.SetEdits(wall, InstanceEdits());
    CHECK(wall.target(flecs::IsA) == s.document.Prefab(kWall));
    CHECK(MeshOf(s.At("a0000002/5e7a91c0")) == kNewTorchMesh);
    CHECK(s.At("a0000002/5e7a91c0/c93d0a5f"));
    CHECK(s.document.TakeWarnings().empty());
}

TEST_CASE("Swapping a nested prefab inside a prefab file: a Wall variant with a Lantern; scene swaps win; parts that aren't nested prefabs can't be swapped")
{
    const Guid kWallLantern = Guid::Parse("aa11aa11aa11aa11aa11aa11aa11aa11").value();
    Scene s;
    PrefabFileData variant;
    PrefabEntityData root = Nested("bb22bb22", "", kWall);
    root.name = "Wall Lantern";
    root.edits.overrides["5e7a91c0"]["prefab"] = kLantern.ToString();
    variant.entities.push_back(root);
    s.Edit(kWallLantern, "Walls/Wall Lantern.prefab", variant);
    CHECK(s.document.TakeWarnings().empty());
    const flecs::entity line = s.document.AddInstance(kWallLantern, float3(0.f));
    CHECK(MeshOf(s.At(s.document.AddressOf(line) + "/5e7a91c0")) == kLanternMesh);

    // The scene swaps it back to a Torch on this one: the outer level wins.
    InstanceEdits edits;
    edits.overrides["5e7a91c0"]["prefab"] = kTorch.ToString();
    s.document.SetEdits(line, edits);
    CHECK(MeshOf(s.At(s.document.AddressOf(line) + "/5e7a91c0")) == kTorchMesh);

    // The flame is part of the Torch, not a nested prefab: a swap of it is ignored, with a warning.
    InstanceEdits flame;
    flame.overrides["5e7a91c0/c93d0a5f"]["prefab"] = kLantern.ToString();
    s.document.SetEdits(s.At("a0000002"), flame);
    CHECK(MeshOf(s.At("a0000002/5e7a91c0/c93d0a5f")) == kFlameMesh);
    CHECK(Contains(s.document.TakeWarnings(), "can't be swapped"));
}

namespace
{
    // As the editor's drag into the Explorer does: the line and what's inside it replaced by one
    // instance of `prefab`, same ID, placement, parent and place in the file, changing nothing.
    flecs::entity ReplaceWithPrefab(SceneDocument& document, flecs::entity line, const Guid& prefab, const std::string& path)
    {
        SceneDocument::Snapshot snapshot = document.TakeSnapshot(line);
        InstanceData after;
        after.id = snapshot.data.id;
        after.prefab = prefab;
        after.prefabPath = path;
        after.parent = snapshot.data.parent;
        after.active = snapshot.data.active;
        after.position = snapshot.data.position;
        after.rotation = snapshot.data.rotation;
        after.scale = snapshot.data.scale;
        document.RemoveInstance(line);
        return document.RestoreInstance({ after, snapshot.order });
    }
}

TEST_CASE("A prefab from a Group and what's inside it (2026-10-12): the instance that replaces it looks the same and changes nothing")
{
    const Guid kShelf = Guid::Parse("cc33cc33cc33cc33cc33cc33cc33cc33").value();
    Scene s;
    std::string error;
    // A Group given a Static Mesh and Materials, holding two walls (one with the scene's red
    // torch), and a rock hung on the first wall's torch.
    const flecs::entity group = s.document.AddInstance(BuiltinPrefabGuid(kGroupPrefab), float3(10.f, 0.f, 0.f), float3(0.f, 30.f, 0.f),
        float3(1.f), "", "Shelf");
    const std::string mesh = s.document.AddComponent(group, "StaticMesh", error);
    REQUIRE(s.document.SetOverride(group, mesh, "mesh", kRockMesh.ToString(), error));
    REQUIRE(!s.document.AddComponent(group, "MaterialSlots", error).empty());
    const std::string groupId = s.document.AddressOf(group);
    REQUIRE(s.document.SetParent(s.At("a0000002"), groupId, true));
    REQUIRE(s.document.SetParent(s.At("a0000003"), groupId, true));
    const flecs::entity rock = s.document.AddInstance(kRock, float3(0.f, 0.3f, 0.f), float3(0.f), float3(1.f), "a0000002/5e7a91c0");
    const std::string rockId = s.document.AddressOf(rock);
    s.document.SetActive(s.At("a0000003/5e7a91c0/c93d0a5f"), false);
    s.world.UpdateTransforms();
    const float3 torchBefore = WorldPosition(s.At("a0000002/5e7a91c0"));
    const float3 rockBefore = WorldPosition(rock);
    s.document.TakeWarnings();

    PrefabFileData data;
    REQUIRE(s.document.MakePrefabFrom(group, "Shelf", data, error));
    REQUIRE(data.entities.size() == 4);   // the root, two walls, the rock
    CHECK(data.entities[0].prefab.IsNull());
    CHECK(data.entities[0].components.size() == 2);
    // Written and read back the same.
    PrefabFileData parsed;
    REQUIRE(ParsePrefabFile(FormatPrefabFile(data), parsed, error));
    CHECK(FormatPrefabFile(parsed) == FormatPrefabFile(data));

    s.Edit(kShelf, "Props/Shelf.prefab", data);
    const flecs::entity shelf = ReplaceWithPrefab(s.document, group, kShelf, "Props/Shelf.prefab");
    s.world.UpdateTransforms();
    REQUIRE(shelf);
    CHECK_FALSE(shelf.has<InstanceDetails>());   // nothing overridden
    CHECK(s.document.InstanceCount() == 3);       // a0000001, a0000004 and the shelf
    CHECK(SceneDocument::NameOf(shelf) == "Shelf");
    CHECK(MeshOf(shelf) == kRockMesh);
    CHECK(Near(WorldPosition(s.At(groupId + "/a0000002/5e7a91c0")), torchBefore));
    CHECK(Near(WorldPosition(s.At(groupId + "/" + rockId)), rockBefore));
    CHECK(SlotOf(s.At(groupId + "/a0000003/5e7a91c0"), "Wood") == kRed);
    CHECK_FALSE(SceneDocument::IsActive(s.At(groupId + "/a0000003/5e7a91c0/c93d0a5f")));
    CHECK(s.document.TakeWarnings().empty());
}

TEST_CASE("A prefab from a changed instance of a prefab is a variant of it, with the instance's changes")
{
    const Guid kWallBare = Guid::Parse("dd44dd44dd44dd44dd44dd44dd44dd44").value();
    Scene s;
    std::string error;
    const flecs::entity wall = s.At("a0000003");   // its torch red
    REQUIRE(s.document.SetOverride(wall, "StaticMesh#5b1d", "mesh", kRockMesh.ToString(), error));
    PrefabFileData data;
    REQUIRE(s.document.MakePrefabFrom(wall, "Wall Bare", data, error));
    REQUIRE(data.entities.size() == 1);
    CHECK(data.entities[0].prefab == kWall);
    CHECK(data.entities[0].edits.overrides.count("5e7a91c0/MaterialSlots#88c0"));
    s.Edit(kWallBare, "Walls/Wall Bare.prefab", data);
    const flecs::entity bare = ReplaceWithPrefab(s.document, wall, kWallBare, "Walls/Wall Bare.prefab");
    CHECK_FALSE(bare.has<InstanceDetails>());
    CHECK(MeshOf(bare) == kRockMesh);
    CHECK(SlotOf(s.At("a0000003/5e7a91c0"), "Wood") == kRed);
    // A part can't become a prefab on its own.
    CHECK_FALSE(s.document.MakePrefabFrom(s.At("a0000002/5e7a91c0"), "Torch Part", data, error));
    CHECK(s.document.TakeWarnings().empty());
}

TEST_CASE("Component order (2026-10-12): kept in the file only when it differs from the default; the Inspector follows it")
{
    const char* text = R"({
  "type" : "prefab",
  "version" : 1,
  "entities" : [
    {
      "id" : "e1f04c2a",
      "name" : "Rock",
      "componentOrder" : [ "MaterialSlots#c77e", "StaticMesh#5b1d" ],
      "components" : {
        "MaterialSlots#c77e" : { "Rock" : "" },
        "StaticMesh#5b1d" : { "mesh" : "77777777777777777777777777777777" }
      }
    }
  ]
}
)";
    PrefabFileData data;
    std::string error;
    REQUIRE(ParsePrefabFile(text, data, error));
    REQUIRE(data.entities[0].components.size() == 2);
    CHECK(data.entities[0].components[0].id == "MaterialSlots#c77e");
    CHECK(FormatPrefabFile(data) == text);

    // The default order (Static Mesh, then Materials) isn't written.
    std::reverse(data.entities[0].components.begin(), data.entities[0].components.end());
    CHECK(FormatPrefabFile(data).find("componentOrder") == std::string::npos);

    // An instance's Inspector lists them in the prefab's order.
    REQUIRE(ParsePrefabFile(text, data, error));
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kRock, "Rocks/Rock.prefab", data);
    const flecs::entity rock = document.AddInstance(kRock, float3(0.f));
    const auto view = InspectInstance(rock, nullptr);
    REQUIRE(view.size() == 2);
    CHECK(view[0].type == "MaterialSlots");
    CHECK(view[1].type == "StaticMesh");
}

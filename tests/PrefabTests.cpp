// RayEngine - prefab and scene tests: the file format (decision 0003), prefab edits reaching
// every instance, per-field overrides surviving prefab edits, revert, save/load round trips,
// render variants and storage tables.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "ProjectContent.h"
#include "render/GpuSceneBuilder.h"
#include "scene/RenderVariants.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kRockMesh = Guid::Parse("9a3c0b7e2f514c8d8e1f6a2b3c4d5e6f").value();
    const Guid kBoulderMesh = Guid::Parse("1111111122223333444455556666777f").value();
    const Guid kStone = Guid::Parse("3f2a9c1e7b4d4e0f9a8b6c5d4e3f2a1b").value();
    const Guid kWetStone = Guid::Parse("b0c41d9e5f6a4b3c8d2e1f0a9b8c7d6e").value();
    const Guid kMoss = Guid::Parse("aaaabbbbccccddddeeeeffff00001111").value();
    const Guid kRockPrefab = Guid::Parse("77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b").value();
    const Guid kTreePrefab = Guid::Parse("c3b2a1f0e9d84c7b6a5f4e3d2c1b0a99").value();

    // The sample prefab from decision 0003.
    const char* kRockPrefabText = R"({
  "type" : "prefab",
  "version" : 1,
  "entities" : [
    {
      "id" : "e1f04c2a",
      "name" : "Rock",
      "components" : {
        "MaterialSlots#c77e" : { "Material.001" : "3f2a9c1e7b4d4e0f9a8b6c5d4e3f2a1b" },
        "StaticMesh#5b1d" : { "mesh" : "9a3c0b7e2f514c8d8e1f6a2b3c4d5e6f" }
      }
    }
  ]
}
)";

    // The sample scene's rocks from decision 0003.
    const char* kSceneText = R"({
  "type" : "scene",
  "version" : 1,
  "instances" : [
    { "id" : "a91f03c7", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "position" : [ 3, 0, -2 ], "rotation" : [ 0, 45, 0 ] },
    { "id" : "4c0e88d2", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "position" : [ 5, 0, -1 ], "scale" : 1.3, "overrides" : { "MaterialSlots#c77e" : { "Material.001" : "b0c41d9e5f6a4b3c8d2e1f0a9b8c7d6e" } } },
    { "id" : "f02b6d11", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "name" : "Big Rock", "position" : [ 8.5, 0, 0.25 ], "rotation" : [ 0, 120, 0 ], "scale" : [ 2, 1.5, 2 ] }
  ]
}
)";

    PrefabFileData Parse(const char* text)
    {
        PrefabFileData data;
        std::string error;
        INFO(error);
        REQUIRE(ParsePrefabFile(text, data, error));
        return data;
    }

    SceneFileData ParseScene(const std::string& text)
    {
        SceneFileData data;
        std::string error;
        INFO(error);
        REQUIRE(ParseSceneFile(text, data, error));
        return data;
    }

    PrefabFileData RockPrefab(const Guid& mesh, const Guid& material)
    {
        PrefabFileData data = Parse(kRockPrefabText);
        for (ComponentData& component : data.entities[0].components)
        {
            if (component.Type() == "StaticMesh")
                component.fields["mesh"] = mesh.ToString();
            else
                component.fields["Material.001"] = material.ToString();
        }
        return data;
    }

    // A loaded world with the sample prefab and scene.
    struct Fixture
    {
        SceneWorld world;
        SceneDocument document{ world };
        Fixture()
        {
            document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", Parse(kRockPrefabText));
            document.LoadScene(ParseScene(kSceneText));
            world.UpdateTransforms();
            CHECK(document.TakeWarnings().empty());
        }
        flecs::entity Plain() { return document.FindInstance("a91f03c7"); }
        flecs::entity Wet() { return document.FindInstance("4c0e88d2"); }
        flecs::entity Big() { return document.FindInstance("f02b6d11"); }
    };

    Guid SlotOf(flecs::entity entity, const std::string& slot)
    {
        const MaterialSlots* slots = entity.try_get<MaterialSlots>();
        if (!slots || !slots->slots.count(slot))
            return Guid();
        return slots->slots.at(slot);
    }
}

// ---- The file format --------------------------------------------------------------------------

TEST_CASE("Scene file: the sample reads and writes back exactly as written")
{
    const SceneFileData scene = ParseScene(kSceneText);
    REQUIRE(scene.instances.size() == 3);
    const InstanceData& wet = scene.instances[1];
    CHECK(wet.id == "4c0e88d2");
    CHECK(wet.prefab == kRockPrefab);
    CHECK(wet.scale.x == doctest::Approx(1.3f));
    CHECK(wet.scale.z == doctest::Approx(1.3f));      // one number = uniform scale
    CHECK(wet.overrides.at("MaterialSlots#c77e")["Material.001"].asString() == kWetStone.ToString());
    CHECK(scene.instances[2].name == "Big Rock");
    CHECK(scene.instances[0].rotation.y == doctest::Approx(45.f));

    CHECK(FormatSceneFile(scene) == kSceneText);       // byte for byte: diffs stay clean
}

TEST_CASE("Prefab file: the sample reads and writes back exactly as written")
{
    const PrefabFileData prefab = Parse(kRockPrefabText);
    REQUIRE(prefab.Root());
    CHECK(prefab.Root()->name == "Rock");
    REQUIRE(prefab.Root()->components.size() == 2);
    CHECK(FormatPrefabFile(prefab) == kRockPrefabText);
}

TEST_CASE("Scene file: defaults are left out; numbers stay short")
{
    SceneFileData scene;
    InstanceData instance;
    instance.id = "00000001";
    instance.prefab = kRockPrefab;
    instance.position = float3(0.1f, -0.f, 1234.5678f);
    scene.instances.push_back(instance);
    const std::string text = FormatSceneFile(scene);
    CHECK(text.find(R"("position" : [ 0.1, 0, 1234.57 ])") != std::string::npos);
    CHECK(text.find("rotation") == std::string::npos);
    CHECK(text.find("scale") == std::string::npos);
    CHECK(text.find("overrides") == std::string::npos);
    CHECK(text.find("\"name\"") == std::string::npos);

    SceneFileData empty;
    CHECK(FormatSceneFile(empty) == "{\n  \"type\" : \"scene\",\n  \"version\" : 1,\n  \"instances\" : []\n}\n");
}

TEST_CASE("Scene file: fields this engine doesn't know are kept and written back")
{
    const std::string text = R"({
  "type" : "scene",
  "version" : 1,
  "lighting" : { "sun" : 3 },
  "instances" : [
    { "id" : "a91f03c7", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "position" : [ 3, 0, -2 ], "overrides" : { "Light#0a9f" : { "intensity" : 3.5 } }, "layer" : "props" }
  ]
}
)";
    CHECK(FormatSceneFile(ParseScene(text)) == text);
}

TEST_CASE("Scene and prefab files: mistakes are named")
{
    SceneFileData scene;
    PrefabFileData prefab;
    std::string error;

    CHECK_FALSE(ParseSceneFile(R"({ "type" : "prefab", "version" : 1 })", scene, error));
    CHECK(error.find("\"scene\"") != std::string::npos);
    CHECK_FALSE(ParseSceneFile(R"({ "type" : "scene", "version" : 7 })", scene, error));
    CHECK(error.find("newer") != std::string::npos);
    CHECK_FALSE(ParseSceneFile(R"({ "type" : "scene", "version" : 1, "instances" : [ { "id" : "a", "prefab" : "Rock.prefab" } ] })", scene, error));
    CHECK(error.find("instance 1 (a)") != std::string::npos);
    CHECK_FALSE(ParseSceneFile(R"({ "type" : "scene", "version" : 1, "instances" : [
        { "id" : "a", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b" }, { "id" : "a", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b" } ] })", scene, error));
    CHECK(error.find("used twice") != std::string::npos);
    CHECK_FALSE(ParseSceneFile(R"({ "type" : "scene", "version" : 1, "instances" : [
        { "id" : "a", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "position" : [ 1, 2 ] } ] })", scene, error));
    CHECK(error.find("position") != std::string::npos);

    CHECK_FALSE(ParsePrefabFile(R"({ "type" : "prefab", "version" : 1, "entities" : [ { "id" : "e1", "components" : { "StaticMesh" : {} } } ] })", prefab, error));
    CHECK(error.find("Type#tag") != std::string::npos);
    CHECK_FALSE(ParsePrefabFile(R"({ "type" : "prefab", "version" : 1, "entities" : [] })", prefab, error));
}

TEST_CASE("IDs: entity IDs are 8 hex characters; component IDs carry their type")
{
    CHECK(NewEntityId().size() == 8);
    const std::string id = NewComponentId("StaticMesh");
    CHECK(id.rfind("StaticMesh#", 0) == 0);
    CHECK(id.size() == std::string("StaticMesh#").size() + 4);
}

TEST_CASE("Rotation: Euler degrees in Unity's order (Z, then X, then Y)")
{
    // Y 90 turns +Z (forward) to +X, as in Unity; X 90 turns +Y (up) to +Z, as in Unity.
    const affine3 yaw = RotationFromEulerDegrees(float3(0.f, 90.f, 0.f)).toAffine();
    CHECK(length(yaw.transformVector(float3(0.f, 0.f, 1.f)) - float3(1.f, 0.f, 0.f)) < 1e-5f);
    const affine3 pitch = RotationFromEulerDegrees(float3(90.f, 0.f, 0.f)).toAffine();
    CHECK(length(pitch.transformVector(float3(0.f, 1.f, 0.f)) - float3(0.f, 0.f, 1.f)) < 1e-5f);

    // Order: Z is applied first, then X, then Y. (0, 90, 90): +X -> (Z 90) +Y -> (Y 90) still +Y.
    const affine3 both = RotationFromEulerDegrees(float3(0.f, 90.f, 90.f)).toAffine();
    CHECK(length(both.transformVector(float3(1.f, 0.f, 0.f)) - float3(0.f, 1.f, 0.f)) < 1e-5f);
    // And +Z -> (Z 90) +Z -> (Y 90) +X.
    CHECK(length(both.transformVector(float3(0.f, 0.f, 1.f)) - float3(1.f, 0.f, 0.f)) < 1e-5f);
}

// ---- Prefabs in the world ----------------------------------------------------------------------

TEST_CASE("Prefabs: instances take the prefab's mesh, materials and name")
{
    Fixture f;
    CHECK(f.Plain().get<MeshAsset>().mesh == kRockMesh);
    CHECK(SlotOf(f.Plain(), "Material.001") == kStone);
    CHECK(f.Plain().get<Name>().value == "Rock");
    CHECK(f.Big().get<Name>().value == "Big Rock");
    CHECK_FALSE(f.Plain().owns<MeshAsset>());        // inherited, not copied
    CHECK(f.Plain().get<WorldTransform>().value.m_translation.x == doctest::Approx(3.f));
    CHECK(f.Big().get<Transform>().scale.y == doctest::Approx(1.5f));
    CHECK(f.document.InstanceCount() == 3);
}

TEST_CASE("Prefabs: editing the prefab reaches every instance, overrides survive (spec cases A and C)")
{
    Fixture f;
    CHECK(SlotOf(f.Wet(), "Material.001") == kWetStone);   // the override

    // Case A: change a value nobody overrides (the mesh).
    f.document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", RockPrefab(kBoulderMesh, kStone));
    CHECK(f.Plain().get<MeshAsset>().mesh == kBoulderMesh);
    CHECK(f.Wet().get<MeshAsset>().mesh == kBoulderMesh);
    CHECK(f.Big().get<MeshAsset>().mesh == kBoulderMesh);

    // Case C: change a value one instance overrides (the material).
    f.document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", RockPrefab(kBoulderMesh, kMoss));
    CHECK(SlotOf(f.Plain(), "Material.001") == kMoss);
    CHECK(SlotOf(f.Big(), "Material.001") == kMoss);
    CHECK(SlotOf(f.Wet(), "Material.001") == kWetStone);  // its own value stays
    CHECK(f.document.TakeWarnings().empty());
}

TEST_CASE("Prefabs: an override covers one field; the component's other fields follow the prefab")
{
    Fixture f;
    // The prefab gains a second slot; the wet rock overrides only the first.
    PrefabFileData twoSlots = RockPrefab(kRockMesh, kStone);
    for (ComponentData& component : twoSlots.entities[0].components)
        if (component.Type() == "MaterialSlots")
            component.fields["Moss"] = kMoss.ToString();
    f.document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", twoSlots);
    CHECK(SlotOf(f.Wet(), "Material.001") == kWetStone);
    CHECK(SlotOf(f.Wet(), "Moss") == kMoss);
}

TEST_CASE("Prefabs: overriding and reverting one field")
{
    Fixture f;
    std::string error;
    REQUIRE(f.document.SetOverride(f.Plain(), "MaterialSlots#c77e", "Material.001", kMoss.ToString(), error));
    CHECK(SlotOf(f.Plain(), "Material.001") == kMoss);
    CHECK(f.Plain().owns<MaterialSlots>());
    CHECK(SlotOf(f.Big(), "Material.001") == kStone);      // others untouched

    f.document.RevertOverride(f.Plain(), "MaterialSlots#c77e", "Material.001");
    CHECK(SlotOf(f.Plain(), "Material.001") == kStone);
    CHECK_FALSE(f.Plain().owns<MaterialSlots>());          // inherits again
    CHECK_FALSE(f.Plain().has<InstanceDetails>());         // and is a plain, small instance again
    CHECK(f.document.SaveScene().instances[0].overrides.empty());

    // Wrong component or wrong value: refused with a reason.
    CHECK_FALSE(f.document.SetOverride(f.Plain(), "Light#0a9f", "intensity", 2.0, error));
    CHECK(error.find("no component") != std::string::npos);
    CHECK_FALSE(f.document.SetOverride(f.Plain(), "MaterialSlots#c77e", "Material.001", "M_Wet.material", error));
}

TEST_CASE("Prefabs: deleting a component from the prefab removes the overrides on it (spec case F)")
{
    Fixture f;
    PrefabFileData noSlots = Parse(kRockPrefabText);
    std::erase_if(noSlots.entities[0].components, [](const ComponentData& c) { return c.id == "MaterialSlots#c77e"; });
    f.document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", noSlots);

    CHECK(f.Wet().try_get<MaterialSlots>() == nullptr);
    CHECK(f.Plain().try_get<MaterialSlots>() == nullptr);
    CHECK(f.document.SaveScene().instances[1].overrides.empty());
    // Two messages: the rock has no Materials now, so it isn't drawn; and the overrides went.
    const auto warnings = f.document.TakeWarnings();
    REQUIRE(warnings.size() == 2);
    CHECK(warnings[0].find("has a Static Mesh but no Materials, so it isn't drawn") != std::string::npos);
    CHECK(warnings[1].find("no longer has MaterialSlots#c77e") != std::string::npos);
}

TEST_CASE("Prefabs: save and load round trip")
{
    Fixture f;
    std::string error;
    REQUIRE(f.document.SetOverride(f.Big(), "MaterialSlots#c77e", "Material.001", kMoss.ToString(), error));
    f.document.AddInstance(kRockPrefab, float3(1.f, 2.f, 3.f), float3(0.f, 30.f, 0.f));
    const std::string saved = FormatSceneFile(f.document.SaveScene());

    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", Parse(kRockPrefabText));
    document.LoadScene(ParseScene(saved));
    CHECK(document.InstanceCount() == 4);
    CHECK(SlotOf(document.FindInstance("f02b6d11"), "Material.001") == kMoss);
    CHECK(FormatSceneFile(document.SaveScene()) == saved);

    // The order of instances in the file is kept, new ones go at the end.
    const SceneFileData data = ParseScene(saved);
    CHECK(data.instances[0].id == "a91f03c7");
    CHECK(data.instances[3].position.z == doctest::Approx(3.f));
    CHECK(data.instances[3].rotation.y == doctest::Approx(30.f));
}

TEST_CASE("Prefabs: an instance whose prefab is missing is kept, and connects when the prefab appears")
{
    SceneWorld world;
    SceneDocument document(world);
    const SceneFileData scene = ParseScene(kSceneText);
    document.LoadScene(scene);   // no prefabs known yet
    CHECK(document.InstanceCount() == 3);
    CHECK(document.TakeWarnings().size() == 3);
    CHECK(FormatSceneFile(document.SaveScene()) == kSceneText);   // nothing lost

    CHECK(document.FindInstance("a91f03c7").has<PrefabMissing>());

    document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", Parse(kRockPrefabText));
    CHECK(document.FindInstance("a91f03c7").get<MeshAsset>().mesh == kRockMesh);
    CHECK(SlotOf(document.FindInstance("4c0e88d2"), "Material.001") == kWetStone);
    CHECK_FALSE(document.FindInstance("a91f03c7").has<PrefabMissing>());
    CHECK_FALSE(document.FindInstance("a91f03c7").has<InstanceDetails>());   // its prefabPath came from the file only
    CHECK(document.FindInstance("4c0e88d2").has<InstanceDetails>());         // keeps its override
    CHECK(FormatSceneFile(document.SaveScene()) == kSceneText);
}

TEST_CASE("Prefabs: the prefabPath reading aid catches up on save")
{
    Fixture f;
    f.document.SetPrefab(kRockPrefab, "Nature/Rock.prefab", Parse(kRockPrefabText));   // moved
    for (const InstanceData& instance : f.document.SaveScene().instances)
        CHECK(instance.prefabPath == "Nature/Rock.prefab");
}

// ---- Rendering and storage ---------------------------------------------------------------------

TEST_CASE("Render variants: only prefabs the scene uses get a render mesh, until one is placed")
{
    // A second prefab nothing places (2026-11-04: an empty scene held every prefab's meshes
    // and textures on the graphics card).
    Fixture f;
    const Guid boulder = Guid::Parse("5d1e2f3a4b5c6d7e8f9a0b1c2d3e4f5a").value();
    const std::string boulderText = std::string(kRockPrefabText).replace(std::string(kRockPrefabText).find("e1f04c2a"), 8, "b0b0b0b0");
    f.document.SetPrefab(boulder, "Rocks/Boulder.prefab", Parse(boulderText.c_str()));
    RenderVariants variants;
    variants.Collect(f.world);
    CHECK(variants.List().size() == 2);   // the rock's look and the wet override; not the boulder's
    CHECK(variants.Covers(RenderVariants::UsedPrefabs(f.world)));

    // Placed: not covered, until collected again; then the boulder has its own render mesh.
    const flecs::entity placed = f.document.AddInstance(boulder, float3(0.f), float3(0.f));
    REQUIRE(placed);
    CHECK_FALSE(variants.Covers(RenderVariants::UsedPrefabs(f.world)));
    variants.Collect(f.world);
    CHECK(variants.Covers(RenderVariants::UsedPrefabs(f.world)));
    CHECK(variants.VariantOf(placed) < variants.List().size());

    // Gone again: the boulder isn't in use; a fresh Collect skips it, so placing it again needs one.
    const std::unordered_set<flecs::entity_t> withBoulder = RenderVariants::UsedPrefabs(f.world);
    f.document.RemoveInstance(placed);
    CHECK(RenderVariants::UsedPrefabs(f.world).size() < withBoulder.size());
    variants.Collect(f.world);
    CHECK_FALSE(variants.Covers(withBoulder));

    // Named in a field (a project component's Prefab field, say) without being placed: loaded with
    // the scene, so a game's code spawning it doesn't wait (2026-11-05).
    f.document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab",
        Parse(std::string(kRockPrefabText).replace(std::string(kRockPrefabText).find("\"StaticMesh#5b1d\""), 0,
            "\"Launcher#a1b2\" : { \"projectile\" : \"" + boulder.ToString() + "\" },\n        ").c_str()));
    CHECK(f.document.ReferencedPrefabs().count(boulder) == 1);
    const std::vector<flecs::entity_t> roots = ReferencedPrefabRoots(f.document);
    REQUIRE(roots.size() == 1);
    variants.SetReferencedPrefabs(roots);
    variants.Collect(f.world);
    CHECK(variants.Covers(withBoulder));
}

TEST_CASE("Render variants: one per distinct mesh and materials, not per instance")
{
    Fixture f;
    RenderVariants variants;
    variants.Collect(f.world);
    REQUIRE(variants.List().size() == 2);   // the prefab's look, and the wet override
    CHECK(variants.List()[0].mesh == kRockMesh);

    // How many instances draw each (Deform D5's Per Instance copies): plain and big share the
    // prefab's; the wet one has its own.
    const std::vector<uint32_t> drawn = variants.CountDrawn(f.world);
    REQUIRE(drawn.size() == 2);
    CHECK(drawn[0] == 2);
    CHECK(drawn[1] == 1);
    f.Big().add<Inactive>();   // (switched off: not drawn, not counted)
    CHECK(variants.CountDrawn(f.world)[0] == 1);
    f.Big().remove<Inactive>();

    variants.Apply(f.world, { 10, 11 });
    CHECK(f.Plain().get<StaticMesh>().mesh == 10);
    CHECK(f.Big().get<StaticMesh>().mesh == 10);
    CHECK_FALSE(f.Plain().owns<StaticMesh>());   // inherited from the prefab
    CHECK(f.Wet().get<StaticMesh>().mesh == 11);

    // The GPU scene sees all three instances, inherited meshes included.
    MeshTable table(12);
    for (MeshRecord& record : table)
    {
        record.rayTraced = true;
        record.geometryCount = 1;
    }
    GpuSceneData data;
    BuildGpuSceneData(f.world, table, data);
    CHECK(data.instances.size() == 3);
}

TEST_CASE("Storage: tables scale with prefabs and override combinations, not instances")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", Parse(kRockPrefabText));
    PrefabFileData tree = Parse(kRockPrefabText);
    tree.entities[0].name = "Tree";
    document.SetPrefab(kTreePrefab, "Trees/Tree.prefab", tree);

    std::string error;
    for (int i = 0; i < 1000; ++i)
    {
        flecs::entity rock = document.AddInstance(i % 2 ? kRockPrefab : kTreePrefab, float3(float(i), 0.f, 0.f));
        if (i % 10 == 0)
            REQUIRE(document.SetOverride(rock, "MaterialSlots#c77e", "Material.001", kMoss.ToString(), error));
    }
    world.UpdateTransforms();
    CHECK(world.EntityCount() == 1000);
    // Plain rocks, plain trees, trees with a material override (every 10th instance is a tree),
    // the prefabs themselves, and the built-in Group prefab (no components, so a table of its
    // own): five tables, not one per instance.
    CHECK(world.TableCount() == 5);
    const auto tables = world.Tables();
    CHECK(tables.front().entities == 500);   // the plain rocks, fullest first
}

TEST_CASE("Prefabs: a Static Mesh's Animated is read, overridden per instance, and splits render variants (animation A3)")
{
    Fixture f;
    // On unless set off (files from before it, like this one, have none).
    CHECK(f.Plain().get<MeshAsset>().animated);
    std::string error;
    CHECK_FALSE(f.document.SetOverride(f.Big(), "StaticMesh#5b1d", "animated", Json::Value("no"), error));
    REQUIRE(f.document.SetOverride(f.Big(), "StaticMesh#5b1d", "animated", Json::Value(false), error));
    CHECK_FALSE(f.Big().get<MeshAsset>().animated);
    CHECK(f.Big().get<MeshAsset>().mesh == kRockMesh);   // (the mesh still the prefab's)
    CHECK(f.Plain().get<MeshAsset>().animated);

    // A still one gets a render mesh of its own, in the pose its Animator holds.
    RenderVariants variants;
    variants.Collect(f.world, [](flecs::entity) { return std::string("held"); });
    REQUIRE(variants.List().size() == 3);
    const RenderVariant& big = variants.List()[variants.VariantOf(f.Big())];
    CHECK_FALSE(big.animated);
    CHECK(big.pose == "held");
    CHECK(variants.List()[variants.VariantOf(f.Plain())].animated);
    CHECK(variants.List()[variants.VariantOf(f.Plain())].pose.empty());

    // Saved as the override; reverted, the prefab's again.
    const SceneFileData saved = f.document.SaveScene();
    CHECK(saved.instances[2].overrides.at("StaticMesh#5b1d")["animated"].asBool() == false);
    f.document.RevertOverride(f.Big(), "StaticMesh#5b1d", "animated");
    CHECK(f.Big().get<MeshAsset>().animated);
    variants.Collect(f.world, [](flecs::entity) { return std::string("held"); });
    CHECK(variants.List().size() == 2);

    // In a prefab file.
    std::string text = kRockPrefabText;
    text.replace(text.find("\"mesh\" : \"9a3c"), 6, "\"animated\" : false, \"mesh\"");
    f.document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", Parse(text.c_str()));
    CHECK_FALSE(f.Plain().get<MeshAsset>().animated);
}

// RayEngine - project content tests: what the viewer draws for a project (the asset preview, an
// open scene) and the --create-prefabs / --create-scene commands, on a real project folder.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/Zeroed.h"
#include "play/GameRuntime.h"
#include "render/ScenePost.h"
#include "render/SceneWind.h"
#include "assets/ShaderHeader.h"
#include "post/ToneCurves.h"
#include "TestFiles.h"
#include "ProjectContent.h"
#include "WaterContent.h"
#include "assets/MaterialAsset.h"
#include "assets/MeshImport.h"
#include "assets/StarterCube.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneSun.h"
#include "render/SceneSky.h"
#include "project/AssetMeta.h"
#include "scene/ComponentReflection.h"
#include "scene/StarterObjects.h"

#include <set>

using namespace ray;
using namespace ray::test;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    // A project with the Cornell box as a mesh asset (four material slots: White, Red, Green, Light).
    struct ProjectFixture
    {
        TempFolder folder;
        std::optional<Project> project;
        std::unique_ptr<AssetDatabase> assets;

        ProjectFixture()
        {
            std::string error;
            project = Project::Create(folder / "Game", error);
            REQUIRE(project);
            fs::create_directories(project->AssetsFolder() / "Props");
            fs::copy_file(fs::path(RAY_SOURCE_DIR) / "tests/data/CornellBox.gltf", project->AssetsFolder() / "Props/SM_Box.gltf");
            assets = std::make_unique<AssetDatabase>(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
            Refresh();
        }
        // New files show up after the watcher's settle time (see FileWatcher).
        void Refresh()
        {
            for (int i = 0; i < 3; ++i)
                assets->Refresh();
        }
        std::string Read(const std::string& path) { return ReadFile(project->AssetsFolder() / path); }
    };
}

TEST_CASE("Project content: the startup scene is the last one opened, else the project's first, else a new empty SampleScene")
{
    ProjectFixture f;
    ProjectContent content(*f.project, *f.assets);
    // No scene yet: SampleScene is made (empty), with its sidecar.
    CHECK(content.StartupScene("") == "Scenes/SampleScene.scene");
    CHECK(fs::exists(f.project->AssetsFolder() / "Scenes/SampleScene.scene.meta"));
    SceneFileData scene;
    std::string error;
    REQUIRE(ParseSceneFile(f.Read("Scenes/SampleScene.scene"), scene, error));
    // The air, the camera's look and the sun, so they needn't be hunted for (2026-11-20).
    REQUIRE(scene.instances.size() == 3);
    CHECK(scene.instances[0].name == "Atmosphere");
    CHECK(scene.instances[1].name == "Post Processing");
    CHECK(scene.instances[2].name == "Sun");
    CHECK(donut::math::all(scene.instances[2].rotation == kDefaultSunRotation));
    // Asked again, it isn't made twice.
    CHECK(content.StartupScene("") == "Scenes/SampleScene.scene");
    CHECK_FALSE(fs::exists(f.project->AssetsFolder() / "Scenes/SampleScene 1.scene"));

    // Explorer > Create > Scene: numbered when taken.
    std::string made;
    REQUIRE(content.CreateEmptyScene("Scenes", "New Scene", made, error));
    CHECK(made == "Scenes/New Scene.scene");
    REQUIRE(content.CreateEmptyScene("Scenes", "New Scene", made, error));
    CHECK(made == "Scenes/New Scene 1.scene");
    REQUIRE(content.CreateEmptyScene("", "Level", made, error));
    CHECK(made == "Level.scene");
    f.Refresh();

    // The last scene opened wins if it still exists; else the project's first.
    CHECK(content.StartupScene("Scenes/New Scene.scene") == "Scenes/New Scene.scene");
    CHECK(content.StartupScene("Scenes/Gone.scene") == "Level.scene");
}

TEST_CASE("Project content: --create-prefabs, then --create-scene, then open it")
{
    ProjectFixture f;
    {
        ProjectContent content(*f.project, *f.assets);
        const std::vector<std::string> made = content.CreatePrefabs();
        REQUIRE(made.size() == 1);
        CHECK(made[0] == "Props/SM_Box.prefab");
        CHECK(fs::exists(f.project->AssetsFolder() / "Props/SM_Box.prefab.meta"));
        const std::string prefab = f.Read("Props/SM_Box.prefab");
        CHECK(prefab.find("\"name\" : \"SM_Box\"") != std::string::npos);
        CHECK(prefab.find(f.assets->FindByPath("Props/SM_Box.gltf")->guid.ToString()) != std::string::npos);

        std::string error;
        REQUIRE(content.CreateScene("Scenes/Test.scene", error));
        CHECK_FALSE(content.CreateScene("Scenes/Test.scene", error));   // never overwrites
        CHECK(error.find("already exists") != std::string::npos);
    }
    f.Refresh();
    REQUIRE(f.assets->FindByPath("Scenes/Test.scene"));
    REQUIRE(f.assets->FindByPath("Props/SM_Box.prefab"));

    // Running the command again makes nothing new.
    {
        ProjectContent content(*f.project, *f.assets);
        CHECK(content.CreatePrefabs().empty());
    }

    SceneWorld world;
    SceneDocument document(world);
    RenderVariants variants;
    Content result;
    ProjectContent content(*f.project, *f.assets);
    std::string error;
    REQUIRE(content.CollectScene("Scenes/Test.scene", world, document, variants, result, error));
    CHECK(document.InstanceCount() == 1);
    CHECK(variants.List().size() == 1);
    REQUIRE(result.variantItems.size() == 1);
    CHECK(result.variantItems[0] == 0);
    CHECK(result.items.size() == 1);                 // one render mesh: a scene has no stage floor or light
    CHECK(result.items[0].materials.size() == 4);
    CHECK_FALSE(result.bounds.isempty());
    CHECK(content.warnings.empty());
}

TEST_CASE("Project content: an instance's material override becomes its own render mesh")
{
    ProjectFixture f;
    {
        ProjectContent content(*f.project, *f.assets);
        content.CreatePrefabs();
    }
    // A material asset to override with.
    MaterialAsset gold;
    gold.Set("BaseColor", MaterialValue::MakeColor(float3(1.f, 0.8f, 0.2f)));
    gold.Set("Metallic", MaterialValue::MakeFloat(1.f));
    std::string error;
    REQUIRE(WriteMaterialFile(f.project->AssetsFolder() / "M_Gold.material", gold, error));
    f.Refresh();
    const Guid goldGuid = f.assets->FindByPath("M_Gold.material")->guid;
    const Guid prefabGuid = f.assets->FindByPath("Props/SM_Box.prefab")->guid;

    // The prefab has a Material Slots component (Create Prefab adds one): override its White slot
    // on one of two instances.
    PrefabFileData prefab;
    REQUIRE(ParsePrefabFile(f.Read("Props/SM_Box.prefab"), prefab, error));
    std::string slotsId;
    for (const ComponentData& component : prefab.entities[0].components)
        if (component.Type() == "MaterialSlots")
            slotsId = component.id;
    REQUIRE_FALSE(slotsId.empty());

    SceneFileData scene;
    InstanceData plain;
    plain.id = "00000001";
    plain.prefab = prefabGuid;
    InstanceData golden = plain;
    golden.id = "00000002";
    golden.position = float3(3.f, 0.f, 0.f);
    golden.overrides[slotsId]["White"] = goldGuid.ToString();
    scene.instances = { plain, golden };
    WriteFile(f.project->AssetsFolder() / "Scenes/Gold.scene", FormatSceneFile(scene));
    f.Refresh();

    SceneWorld world;
    SceneDocument document(world);
    RenderVariants variants;
    Content result;
    ProjectContent content(*f.project, *f.assets);
    REQUIRE(content.CollectScene("Scenes/Gold.scene", world, document, variants, result, error));
    REQUIRE(variants.List().size() == 2);
    // The golden box's White slot renders with M_Gold; the plain box's with the mesh's own colour.
    const ContentItem& goldenItem = result.items[size_t(result.variantItems[1])];
    const ContentItem& plainItem = result.items[size_t(result.variantItems[0])];
    CHECK(goldenItem.materials[0].material == "M_Gold.material");
    CHECK(goldenItem.materials[0].values.at("Metallic").number.x == doctest::Approx(1.f));
    CHECK(plainItem.materials[0].material.empty());
    CHECK(content.warnings.empty());
}

TEST_CASE("Project content: a scene that can't be read is reported, not guessed at")
{
    ProjectFixture f;
    WriteFile(f.project->AssetsFolder() / "Broken.scene", "{ \"type\" : \"scene\", \"version\" : 1, \"instances\" : [ { \"id\" : \"a\" } ] }");
    f.Refresh();
    SceneWorld world;
    SceneDocument document(world);
    RenderVariants variants;
    Content result;
    ProjectContent content(*f.project, *f.assets);
    std::string error;
    CHECK_FALSE(content.CollectScene("Broken.scene", world, document, variants, result, error));
    CHECK(error.find("Broken.scene: instance 1 (a)") != std::string::npos);
    CHECK_FALSE(content.CollectScene("Nowhere.scene", world, document, variants, result, error));
    CHECK(error.find("no scene") != std::string::npos);
}

TEST_CASE("Project content: several prefabs in one scene, each drawn with its own mesh")
{
    ProjectFixture f;
    fs::copy_file(fs::path(RAY_SOURCE_DIR) / "external/ufbx/data/blender_272_cube_7400_binary.fbx",
        f.project->AssetsFolder() / "Props/SM_Cube.fbx");
    f.Refresh();
    {
        ProjectContent content(*f.project, *f.assets);
        CHECK(content.CreatePrefabs().size() == 2);
        std::string error;
        REQUIRE(content.CreateScene("Scenes/Both.scene", error));
    }
    f.Refresh();
    const Guid box = f.assets->FindByPath("Props/SM_Box.prefab")->guid;
    const Guid cube = f.assets->FindByPath("Props/SM_Cube.prefab")->guid;

    // Add more of each by hand, as an artist would.
    std::string text = f.Read("Scenes/Both.scene");
    SceneFileData scene;
    std::string error;
    REQUIRE(ParseSceneFile(text, scene, error));
    REQUIRE(scene.instances.size() == 2);
    for (int i = 0; i < 4; ++i)
    {
        InstanceData extra = scene.instances[size_t(i % 2)];
        extra.id = "0000000" + std::to_string(i);
        extra.position.z += 3.f * float(i + 1);
        scene.instances.push_back(extra);
    }
    WriteFile(f.project->AssetsFolder() / "Scenes/Both.scene", FormatSceneFile(scene), 60);
    f.Refresh();

    SceneWorld world;
    SceneDocument document(world);
    RenderVariants variants;
    Content result;
    ProjectContent content(*f.project, *f.assets);
    REQUIRE(content.CollectScene("Scenes/Both.scene", world, document, variants, result, error));
    CHECK(content.warnings.empty());
    CHECK(document.InstanceCount() == 6);
    REQUIRE(variants.List().size() == 2);               // one render mesh per prefab
    CHECK(result.variantItems[0] != result.variantItems[1]);
    CHECK(result.items[size_t(result.variantItems[0])].mesh.TriangleCount()
        != result.items[size_t(result.variantItems[1])].mesh.TriangleCount());   // box vs cube

    // Every instance ends up with a render mesh from its own prefab.
    variants.Apply(world, { 100, 200 });
    int boxes = 0, cubes = 0;
    world.World().each([&](flecs::entity, const InstanceInfo& info, const StaticMesh& mesh) {
        if (info.prefab == box) { CHECK(mesh.mesh == document.Prefab(box).get<StaticMesh>().mesh); ++boxes; }
        if (info.prefab == cube) { CHECK(mesh.mesh == document.Prefab(cube).get<StaticMesh>().mesh); ++cubes; }
    });
    CHECK(boxes == 3);
    CHECK(cubes == 3);
    CHECK(document.Prefab(box).get<StaticMesh>().mesh != document.Prefab(cube).get<StaticMesh>().mesh);
}

TEST_CASE("Project content: --scatter places many instances at random spots on the ground")
{
    ProjectFixture f;
    ProjectContent content(*f.project, *f.assets);
    content.CreatePrefabs();
    std::string error;
    REQUIRE(content.CreateScene("Scenes/Field.scene", error, 2000));
    SceneFileData scene;
    REQUIRE(ParseSceneFile(f.Read("Scenes/Field.scene"), scene, error));
    REQUIRE(scene.instances.size() == 2000);

    // The Cornell box mesh stands on y = 0 already (its bounds start there), so nothing is lifted.
    std::set<std::string> ids;
    box3 area = box3::empty();
    for (const InstanceData& instance : scene.instances)
    {
        ids.insert(instance.id);
        area = area | instance.position;
        CHECK(instance.rotation.x == 0.f);   // turned about the vertical only, so it stays standing
        CHECK(instance.scale.x >= 0.8f);
        CHECK(instance.scale.x <= 1.2f);
        CHECK(instance.position.y == doctest::Approx(0.f));
    }
    CHECK(ids.size() == 2000);   // every ID different
    // Spread over a square field (box 2 m wide, spaced 4 m apart: about 180 m across).
    CHECK(area.diagonal().x > 100.f);
    CHECK(area.diagonal().z > 100.f);

    // The same seed every time: a second scene is identical apart from its IDs.
    REQUIRE(content.CreateScene("Scenes/Field2.scene", error, 2000));
    SceneFileData again;
    REQUIRE(ParseSceneFile(f.Read("Scenes/Field2.scene"), again, error));
    CHECK(again.instances[123].position.x == scene.instances[123].position.x);
}

TEST_CASE("Project content: a prefab edit updates the open scene in place")
{
    ProjectFixture f;
    {
        ProjectContent content(*f.project, *f.assets);
        content.CreatePrefabs();
        std::string error;
        REQUIRE(content.CreateScene("Scenes/Field.scene", error, 50));
    }
    f.Refresh();

    SceneWorld world;
    SceneDocument document(world);
    RenderVariants variants;
    Content result;
    std::string error;
    {
        ProjectContent content(*f.project, *f.assets);
        REQUIRE(content.CollectScene("Scenes/Field.scene", world, document, variants, result, error));
    }
    REQUIRE(variants.List().size() == 1);
    CHECK(variants.List()[0].slots.empty());
    const flecs::entity first = document.FindInstance(document.SaveScene().instances[0].id);

    // Someone gives the prefab a material for its "White" slot.
    MaterialAsset gold;
    gold.Set("BaseColor", MaterialValue::MakeColor(float3(1.f, 0.8f, 0.2f)));
    REQUIRE(WriteMaterialFile(f.project->AssetsFolder() / "Props/M_Gold.material", gold, error));
    f.Refresh();
    const Guid goldGuid = f.assets->FindByPath("Props/M_Gold.material")->guid;
    PrefabFileData prefab;
    REQUIRE(ParsePrefabFile(f.Read("Props/SM_Box.prefab"), prefab, error));
    // Create Prefab gave it a Material Slots component: set the slot there.
    ComponentData* slots = nullptr;
    for (ComponentData& component : prefab.entities[0].components)
        if (component.Type() == "MaterialSlots")
            slots = &component;
    REQUIRE(slots);
    slots->fields["White"] = goldGuid.ToString();
    WriteFile(f.project->AssetsFolder() / "Props/SM_Box.prefab", FormatPrefabFile(prefab), 5);
    f.Refresh();

    ProjectContent content(*f.project, *f.assets);
    CHECK(content.ReloadPrefabs(document) == 1);
    Content updated;
    content.CollectRenderMeshes(world, variants, updated);
    REQUIRE(variants.List().size() == 1);
    CHECK(variants.List()[0].slots.at("White") == goldGuid);   // the one render mesh now has gold
    CHECK(document.InstanceCount() == 50);
    CHECK(document.FindInstance(first.get<InstanceInfo>().id) == first);   // the same entity: not recreated
    CHECK(first.get<MaterialSlots>().slots.at("White") == goldGuid);
    CHECK(content.warnings.empty());
}

TEST_CASE("Project content: a prefab --create-scene can't use is named, and --scatter won't make an empty scene")
{
    ProjectFixture f;
    WriteFile(f.project->AssetsFolder() / "Props/Broken.prefab", "{ \"type\" : \"prefab\", ");   // cut off mid-save
    WriteFile(f.project->AssetsFolder() / "Props/Broken.prefab.meta", "{ \"guid\" : \"0123456789abcdef0123456789abcdef\" }\n");
    ProjectContent content(*f.project, *f.assets);
    std::string error;
    CHECK_FALSE(content.CreateScene("Scenes/Field.scene", error, 100));
    CHECK(error.find("no prefab to scatter") != std::string::npos);
    CHECK_FALSE(fs::exists(f.project->AssetsFolder() / "Scenes/Field.scene"));
    REQUIRE(content.warnings.size() == 1);
    CHECK(content.warnings[0].find("Left Props/Broken.prefab out of the scene") != std::string::npos);
}

TEST_CASE("Project content: Explorer > Create Prefab makes one next to the mesh, numbering repeats")
{
    ProjectFixture f;
    ProjectContent content(*f.project, *f.assets);
    std::string prefab, error;
    REQUIRE(content.CreatePrefabFor("Props/SM_Box.gltf", prefab, error));
    CHECK(prefab == "Props/SM_Box.prefab");
    CHECK(fs::exists(f.project->AssetsFolder() / "Props/SM_Box.prefab.meta"));
    CHECK(f.Read("Props/SM_Box.prefab").find(f.assets->FindByPath("Props/SM_Box.gltf")->guid.ToString()) != std::string::npos);

    REQUIRE(content.CreatePrefabFor("Props/SM_Box.gltf", prefab, error));
    CHECK(prefab == "Props/SM_Box 2.prefab");   // the first name is taken: never overwritten

    CHECK_FALSE(content.CreatePrefabFor("Props/SM_Box.prefab", prefab, error));   // not a mesh
    CHECK(error.find("isn't a mesh") != std::string::npos);

    // The new prefab is named after its file and lists the mesh's material slots, with the
    // materials its sidecar assigns, so the Inspector shows them and instances can override them.
    PrefabFileData made;
    REQUIRE(ParsePrefabFile(f.Read("Props/SM_Box 2.prefab"), made, error));
    CHECK(made.entities[0].name == "SM_Box 2");
    MetaMaterials assigned;
    REQUIRE(ReadMetaMaterials(MetaPathFor(f.project->AssetsFolder() / "Props/SM_Box.gltf"), assigned, error));
    REQUIRE_FALSE(assigned.slots.empty());
    const ComponentData* slots = nullptr;
    for (const ComponentData& component : made.entities[0].components)
        if (component.Type() == "MaterialSlots")
            slots = &component;
    REQUIRE(slots);
    for (const auto& [slot, material] : assigned.slots)
    {
        REQUIRE(slots->fields.isMember(slot));
        CHECK(slots->fields[slot].asString() == (material.IsNull() ? std::string() : material.ToString()));
    }
}

TEST_CASE("Project content: a renamed or duplicated prefab takes its file's name")
{
    ProjectFixture f;
    ProjectContent content(*f.project, *f.assets);
    std::string prefab, error;
    REQUIRE(content.CreatePrefabFor("Props/SM_Box.gltf", prefab, error));
    // Renamed outside the engine: the file still says SM_Box; the engine goes by the file name.
    fs::rename(f.project->AssetsFolder() / "Props/SM_Box.prefab", f.project->AssetsFolder() / "Props/SM_Test.prefab");
    PrefabFileData data;
    REQUIRE(ParsePrefabFile(f.Read("Props/SM_Test.prefab"), data, error));
    CHECK(data.entities[0].name == "SM_Box");
    SceneWorld world;
    SceneDocument document(world);
    const flecs::entity entity = document.SetPrefab(Guid::Generate(), "Props/SM_Test.prefab", data);
    CHECK(entity.get<Name>().value == "SM_Test");
    // After the Explorer's rename, the file's text agrees too; a second call changes nothing.
    REQUIRE(content.NamePrefabAfterFile("Props/SM_Test.prefab", error));
    REQUIRE(ParsePrefabFile(f.Read("Props/SM_Test.prefab"), data, error));
    CHECK(data.entities[0].name == "SM_Test");
    CHECK(data.entities[0].components.size() == 2);   // nothing else changed
    REQUIRE(content.NamePrefabAfterFile("Props/SM_Test.prefab", error));
}

TEST_CASE("Project content: Ctrl+S writes the scene, and the text is recognised as the engine's own")
{
    ProjectFixture f;
    {
        ProjectContent content(*f.project, *f.assets);
        content.CreatePrefabs();
        std::string error;
        REQUIRE(content.CreateScene("Scenes/Test.scene", error));
    }
    f.Refresh();

    SceneWorld world;
    SceneDocument document(world);
    ProjectContent content(*f.project, *f.assets);
    std::string error;
    REQUIRE(content.LoadScene("Scenes/Test.scene", document, error));
    const std::string original = f.Read("Scenes/Test.scene");
    CHECK(content.sceneFileHash == ProjectContent::SceneTextHash(original));

    // Move the instance and save: the file has the new position, and the text written is
    // exactly the file's (so the file watcher's report of it can be told apart).
    flecs::entity instance = document.InstancesInOrder().at(0);
    SceneDocument::Placement placement = document.GetPlacement(instance);
    placement.position = float3(4.f, 0.f, -2.f);
    document.SetPlacement(instance, placement);
    std::string written;
    REQUIRE(content.SaveScene("Scenes/Test.scene", document, written, error));
    CHECK(written == f.Read("Scenes/Test.scene"));
    CHECK(written != original);
    CHECK(written.find("\"position\" : [ 4, 0, -2 ]") != std::string::npos);

    // Loading it again gives the same scene.
    SceneWorld world2;
    SceneDocument document2(world2);
    ProjectContent content2(*f.project, *f.assets);
    REQUIRE(content2.LoadScene("Scenes/Test.scene", document2, error));
    CHECK(FormatSceneFile(document2.SaveScene()) == written);
}

TEST_CASE("Project content: a reload from scratch can use the editor's unsaved scene instead of the file")
{
    ProjectFixture f;
    {
        ProjectContent content(*f.project, *f.assets);
        content.CreatePrefabs();
        std::string error;
        REQUIRE(content.CreateScene("Scenes/Test.scene", error));
    }
    f.Refresh();

    SceneWorld world;
    SceneDocument document(world);
    ProjectContent content(*f.project, *f.assets);
    std::string error;
    REQUIRE(content.LoadScene("Scenes/Test.scene", document, error));
    flecs::entity instance = document.InstancesInOrder().at(0);
    SceneDocument::Placement placement = document.GetPlacement(instance);
    placement.position = float3(7.f, 0.f, 0.f);
    document.SetPlacement(instance, placement);
    const SceneFileData edited = document.SaveScene();

    SceneWorld world2;
    SceneDocument document2(world2);
    ProjectContent content2(*f.project, *f.assets);
    REQUIRE(content2.LoadScene("Scenes/Test.scene", document2, error, &edited));
    CHECK(document2.GetPlacement(document2.InstancesInOrder().at(0)).position.x == 7.f);
    CHECK(content2.sceneFileHash == 0);   // the file wasn't read
}

TEST_CASE("Project content: a new project starts with its materials and a scene of plain objects: Settings, a glass Sphere, the Sun, Water")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Fresh", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateStarterContent(scenePath, error));
    CHECK(scenePath == "Scenes/SampleScene.scene");
    const fs::path root = project->AssetsFolder();
    CHECK(fs::exists(root / "Materials/M_Standard.material"));
    // No models or prefabs (2026-11-13: "no more Models/Prefabs folder"; the cube and sphere are
    // the engine's).
    CHECK_FALSE(fs::exists(root / "Models"));
    CHECK_FALSE(fs::exists(root / "Prefabs"));
    CHECK_FALSE(fs::exists(root / "Materials/M_Water.material"));   // (2026-10-17: the Water holds its settings)
    // Ready-made materials (2026-10-15): a mirror, glass and a white light.
    const AssetRecord* glassRecord = assets.FindByPath("Materials/M_Glass.material");
    REQUIRE(glassRecord);
    {
        MaterialAsset mirror, glass, emissive;
        REQUIRE(ReadMaterialFile(root / "Materials/M_Mirror.material", mirror, error));
        CHECK(mirror.shader == kStandardShader);
        CHECK(mirror.values.at("Roughness").number.x == doctest::Approx(0.f));
        CHECK(mirror.values.at("Metallic").number.x == doctest::Approx(1.f));
        REQUIRE(ReadMaterialFile(root / "Materials/M_Glass.material", glass, error));
        CHECK(glass.shader == kTransparentShader);
        MaterialAsset translucent;
        REQUIRE(ReadMaterialFile(root / "Materials/M_Translucent.material", translucent, error));
        CHECK(translucent.shader == kTranslucentShader);
        MaterialAsset cloth, eye;   // (2026-12-22)
        REQUIRE(ReadMaterialFile(root / "Materials/M_Cloth.material", cloth, error));
        CHECK(cloth.shader == kClothShader);
        CHECK(cloth.values.at("Translucency").number.x == doctest::Approx(0.5f));
        REQUIRE(ReadMaterialFile(root / "Materials/M_Eye.material", eye, error));
        CHECK(eye.shader == kEyeShader);
        MaterialAsset foliage;   // (Deform D4)
        REQUIRE(ReadMaterialFile(root / "Materials/M_Grass.material", foliage, error));
        CHECK(foliage.shader == kGrassShader);
        REQUIRE(ReadMaterialFile(root / "Materials/M_Emissive.material", emissive, error));
        CHECK(emissive.values.at("Emission").number.x == doctest::Approx(1.f));
        CHECK_FALSE(fs::exists(root / "Materials/M_Sky_Atmosphere.material"));   // (decision 0006: the Sky holds its settings)
    }

    // The engine's cube and sphere (they live in the engine): 1 m, the cube's pivot on a corner (the author,
    // 2026-10-15), the sphere's at its bottom; outward faces.
    {
        const AssetRecord* cubeRecord = assets.Find(EngineCubeMesh());
        REQUIRE(cubeRecord);
        MeshData cube;
        std::vector<std::string> warnings;
        REQUIRE(ImportMeshFile(AssetFile(root, *cubeRecord), cube, error, warnings));
        CHECK(cube.TriangleCount() == 12);
        REQUIRE(cube.slots.size() == 1);
        CHECK(cube.slots[0].name == kStarterCubeSlot);
        CHECK(cube.bounds.m_mins.x == doctest::Approx(0.f));
        CHECK(cube.bounds.m_mins.y == doctest::Approx(0.f));
        CHECK(cube.bounds.m_maxs.x == doctest::Approx(1.f));
        CHECK(cube.bounds.m_maxs.y == doctest::Approx(1.f));
        for (uint32_t t = 0; t < cube.TriangleCount(); ++t)
        {
            const float3 a = cube.positions[cube.indices[t * 3]], b = cube.positions[cube.indices[t * 3 + 1]],
                         c = cube.positions[cube.indices[t * 3 + 2]];
            CHECK(dot(cross(b - a, c - a), cube.normals[cube.indices[t * 3]]) > 0.f);
        }
        const AssetRecord* sphereRecord = assets.Find(EngineSphereMesh());
        REQUIRE(sphereRecord);
        MeshData sphere;
        REQUIRE(ImportMeshFile(AssetFile(root, *sphereRecord), sphere, error, warnings));
        REQUIRE(sphere.slots.size() == 1);
        CHECK(sphere.slots[0].name == kSampleSphereSlot);
        // Its pivot at its centre (2026-11-18).
        CHECK(sphere.bounds.m_mins.y == doctest::Approx(-0.5f));
        CHECK(sphere.bounds.m_maxs.y == doctest::Approx(0.5f));
        CHECK(sphere.bounds.m_maxs.x == doctest::Approx(0.5f).epsilon(0.01));
    }

    // Opening the scene: four plain objects (Empties), in the author's order.
    SceneWorld world;
    SceneDocument document(world);
    RenderVariants variants;
    Content result;
    REQUIRE(content.CollectScene(scenePath, world, document, variants, result, error));
    REQUIRE(document.InstanceCount() == 5);
    const std::vector<flecs::entity> lines = document.InstancesInOrder();
    const char* names[] = { "Atmosphere", "Post Processing", "Sphere", "Sun", "Water" };
    REQUIRE(lines.size() >= 5);
    for (size_t i = 0; i < 5; ++i)
    {
        CHECK(SceneDocument::NameOf(lines[i]) == names[i]);
        CHECK(lines[i].get<InstanceInfo>().prefab == BuiltinPrefabGuid(kGroupPrefab));   // (an Empty)
    }
    // (The sphere half a metre up: resting on the water as it did with its pivot at the bottom.)
    CHECK(document.GetPlacement(lines[2]).position.y == doctest::Approx(0.5f));
    CHECK(document.GetPlacement(lines[2]).position.x == 0.f);
    // The environment: the sky first (2026-10-15), its clouds, the fog (the game's quality) and the
    // wind; the post processing apart (2026-11-18): exposure, AgX, a little bloom.
    {
        const PrefabFileData environment = AtmosphereObject();
        // And the Weather surface effect, dry and snowless (2026-11-26): nothing until it's raised.
        REQUIRE(environment.entities.front().components.size() == 5);
        const char* types[] = { "Sky", "Clouds", "HeightFog", "Wind", "SurfaceEffect" };
        for (size_t i = 0; i < 5; ++i)
            CHECK(environment.entities.front().components[i].Type() == types[i]);
        CHECK(environment.entities.front().components[4].fields["shader"].asString() == kWeatherShader.ToString());
        CHECK(environment.entities.front().components[4].fields["enabled"].asBool());
        CHECK_FALSE(environment.entities.front().components[4].fields.isMember("shader.Wetness"));   // (the shader's default: 0)
        CHECK(environment.entities.front().components[0].fields["shader"].asString() == kSkyAtmosphereShader.ToString());
        CHECK(environment.entities.front().components[1].fields["shader"].asString() == kCloudsSimpleShader.ToString());
        const PrefabFileData post = PostProcessingObject();
        REQUIRE(post.entities.front().components.size() == 3);
        const char* postTypes[] = { "Exposure", "ToneMapping", "Bloom" };
        for (size_t i = 0; i < 3; ++i)
            CHECK(post.entities.front().components[i].Type() == postTypes[i]);
    }
    size_t fogs = 0;
    world.World().each([&](flecs::entity, const HeightFog& fog) {
        ++fogs;
        CHECK(fog.quality == HeightFog::Quality::Global);   // (a new project's: the game's, 2026-10-31)
    });
    CHECK(fogs == 1);
    CHECK(SceneSky(world).enabled);
    CHECK(ScenePost(world).toneMapper == TONE_MAPPER_AGX);
    CHECK(ScenePost(world).bloomIntensity == doctest::Approx(0.1f));
    // The sea (2026-10-23): an Ocean on the Water shader.
    size_t seas = 0;
    world.World().each([&](flecs::entity, const Water& water) {
        ++seas;
        CHECK(water.mode == Water::Mode::Ocean);
        CHECK(water.shader.ToString() == kNewWaterShader);
    });
    CHECK(seas == 1);
    // The sun just above the horizon, a sunset (2026-10-16; 1.5 degrees kept, 2026-11-13: "so much
    // cooler"), ahead of the editor's camera (+Z).
    world.UpdateTransforms();
    const shader::SunConstants sun = SceneSun(world);
    REQUIRE(shader::SunEnabled(sun));
    CHECK(sun.direction.y > 0.f);
    CHECK(sun.direction.y < 0.05f);
    CHECK(sun.direction.z == doctest::Approx(0.94f).epsilon(0.01));
    // The sphere: the engine's, drawn with M_Glass (2026-11-13: "it looks so good"), solid while
    // playing (a Sphere Collider). The rest drawn: the sea's tiles.
    size_t glass = 0;
    for (const auto& item : result.items)
        for (const auto& material : item.materials)
            glass += material.material == "Materials/M_Glass.material" ? 1 : 0;
    CHECK(glass == 1);
    const Collider* collider = lines[2].try_get<Collider>();
    REQUIRE(collider);
    CHECK(collider->shape == Collider::Shape::Sphere);
    CHECK(content.warnings.empty());

    // Not made twice.
    CHECK_FALSE(content.CreateStarterContent(scenePath, error));
}

TEST_CASE("Project content: the test scenes build from the engine's cube in a new project (no cube of its own)")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Fresh", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateStarterContent(scenePath, error));
    REQUIRE_MESSAGE(content.CreateFogSample(scenePath, error), error);
    CHECK(fs::exists(project->AssetsFolder() / "Prefabs/Cube.prefab"));   // (made for it, from the engine's cube)
    SceneWorld world;
    SceneDocument document(world);
    RenderVariants variants;
    Content result;
    REQUIRE(content.CollectScene("Scenes/FogTest.scene", world, document, variants, result, error));
    CHECK(document.InstanceCount() > 5);
    CHECK(content.warnings.empty());
    // The room's walls are the engine's cube (12 triangles), drawn.
    bool cube = false;
    for (const ContentItem& item : result.items)
        cube = cube || (item.mesh.TriangleCount() == 12 && !item.materials.empty());
    CHECK(cube);
}

TEST_CASE("Project content: a prefab file from the editor (a Hierarchy row dropped on the Explorer): named, numbered, safe for Windows, with its sidecar")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Fresh", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    ProjectContent content(*project, assets);
    PrefabFileData data;
    PrefabEntityData root;
    root.id = "e1f04c2a";
    root.name = "whatever";
    data.entities.push_back(root);

    std::string path;
    Guid guid;
    REQUIRE(content.CreatePrefabFile("Prefabs", "Shelf", data, path, guid, error));
    CHECK(path == "Prefabs/Shelf.prefab");
    CHECK(data.entities[0].name == "Shelf");   // a prefab's name is its file's
    Guid meta;
    REQUIRE(ReadMetaGuid(MetaPathFor(project->AssetsFolder() / "Prefabs/Shelf.prefab"), meta, error) == MetaReadResult::Ok);
    CHECK(meta == guid);
    std::string text;
    REQUIRE(ReadTextFile(project->AssetsFolder() / "Prefabs/Shelf.prefab", text));
    PrefabFileData parsed;
    REQUIRE(ParsePrefabFile(text, parsed, error));
    CHECK(parsed.entities[0].name == "Shelf");
    CHECK(assets.FindByPath("Prefabs/Shelf.prefab"));   // listed at once

    REQUIRE(content.CreatePrefabFile("Prefabs", "Shelf", data, path, guid, error));
    CHECK(path == "Prefabs/Shelf 1.prefab");
    REQUIRE(content.CreatePrefabFile("", "Wall: left/right?", data, path, guid, error));
    CHECK(path == "Wall_ left_right_.prefab");
}

TEST_CASE("Project content: counting what deleting the Torch's Flame takes away in scene files and other prefabs (prefab edit mode)")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Fresh", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    ProjectContent content(*project, assets);

    // Torch (with a Flame), Wall (nesting the Torch), and a variant of Torch whose flame is scaled.
    PrefabFileData torch;
    PrefabEntityData root;
    root.id = "7b20c4e1";
    torch.entities.push_back(root);
    PrefabEntityData flame;
    flame.id = "c93d0a5f";
    flame.name = "Flame";
    flame.parent = "7b20c4e1";
    torch.entities.push_back(flame);
    std::string torchPath, wallPath, bluePath;
    Guid torchGuid, wallGuid, blueGuid;
    REQUIRE(content.CreatePrefabFile("Props", "Torch", torch, torchPath, torchGuid, error));
    PrefabFileData wall;
    PrefabEntityData wallRoot;
    wallRoot.id = "a3c51e09";
    wall.entities.push_back(wallRoot);
    PrefabEntityData nested;
    nested.id = "5e7a91c0";
    nested.parent = "a3c51e09";
    nested.prefab = torchGuid;
    wall.entities.push_back(nested);
    REQUIRE(content.CreatePrefabFile("Walls", "Wall", wall, wallPath, wallGuid, error));
    PrefabFileData blue;
    PrefabEntityData blueRoot;
    blueRoot.id = "0f6b2d93";
    blueRoot.prefab = torchGuid;
    blueRoot.edits.overrides["c93d0a5f"]["scale"] = 2.0;
    blue.entities.push_back(blueRoot);
    REQUIRE(content.CreatePrefabFile("Props", "Torch Blue", blue, bluePath, blueGuid, error));

    // Two scenes: walls whose torch's flame is switched off (2), and one that doesn't touch it.
    fs::create_directories(project->AssetsFolder() / "Scenes");
    auto writeScene = [&](const std::string& path, const SceneFileData& scene) {
        REQUIRE(WriteMetaGuid(MetaPathFor(project->AssetsFolder() / path), Guid::Generate(), error));
        REQUIRE(WriteTextFile(project->AssetsFolder() / path, FormatSceneFile(scene)));
    };
    SceneFileData a;
    for (const char* id : { "00000001", "00000002" })
    {
        InstanceData line;
        line.id = id;
        line.prefab = wallGuid;
        line.overrides["5e7a91c0/c93d0a5f"]["active"] = false;
        a.instances.push_back(line);
    }
    writeScene("Scenes/A.scene", a);
    SceneFileData b;
    InstanceData plain;
    plain.id = "00000003";
    plain.prefab = wallGuid;
    b.instances.push_back(plain);
    writeScene("Scenes/B.scene", b);
    writeScene("Scenes/Open.scene", a);   // the open one: counted live by the editor, skipped here
    assets.Refresh({ "Scenes/A.scene", "Scenes/B.scene", "Scenes/Open.scene" });   // finished files: listed at once

    // Where prefabs nest each other comes from a document holding them.
    SceneWorld world;
    SceneDocument document(world);
    content.ReloadPrefabs(document);

    PrefabFileData noFlame = torch;
    noFlame.entities.pop_back();
    const PrefabDeletion deletion = DiffPrefabs(torch, noFlame);
    size_t files = 0;
    CHECK(content.CountDeletedReferences(document, torchGuid, deletion, "Scenes/Open.scene", files) == 3);   // A's 2, Torch Blue's 1
    CHECK(files == 2);
}

TEST_CASE("Project content: the fog test scene (--create-fog-sample): a room from the starter cube, a light panel, Height Fog; loads cleanly")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Foggy", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateFogSample(scenePath, error));
    CHECK(scenePath == "Scenes/FogTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    REQUIRE(assets.FindByPath("Prefabs/Fog.prefab"));
    REQUIRE(assets.FindByPath("Prefabs/FogPanel.prefab"));
    REQUIRE(assets.FindByPath("Materials/M_FogPanel.material"));

    // It loads with no warnings: the room, the panel and the fog.
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 11);
    world.UpdateTransforms();
    size_t fogs = 0;
    world.World().each([&](flecs::entity, const HeightFog& fog) {
        ++fogs;
        CHECK(fog.attenuationDistance == doctest::Approx(12.f));
    });
    CHECK(fogs == 1);
    MaterialAsset panel;
    REQUIRE(ReadMaterialFile(project->AssetsFolder() / "Materials/M_FogPanel.material", panel, error));
    CHECK(panel.shader == kStandardShader);
    CHECK(panel.values["EmissionStrength"].number.x > 1.f);

    // The torches scene: the same room plus 30 small torches.
    REQUIRE(assets.FindByPath("Prefabs/FogTorch.prefab"));
    SceneWorld torchWorld;
    SceneDocument torches(torchWorld);
    REQUIRE(loader.LoadScene("Scenes/FogTorches.scene", torches, error));
    CHECK(loader.warnings.empty());
    CHECK(torches.InstanceCount() == 41);
    CHECK_FALSE(content.CreateFogSample(scenePath, error));   // never overwrites

    // A project from before the torches gets them (and FogTest is left alone).
    std::filesystem::remove(project->AssetsFolder() / "Scenes/FogTorches.scene");
    std::filesystem::remove(project->AssetsFolder() / "Scenes/FogTorches.scene.meta");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    REQUIRE(content.CreateFogSample(scenePath, error));
    CHECK(scenePath == "Scenes/FogTorches.scene");
}

TEST_CASE("Project content: the wind test scene (--create-wind-sample): a project shader with Lean; loads cleanly")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Windy", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateWindSample(scenePath, error));
    CHECK(scenePath == "Scenes/WindTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    const AssetRecord* shader = assets.FindByPath("Shaders/WindTest/LeanTest.surface.hlsl");
    REQUIRE(shader);

    // The shader leans; its material uses it.
    std::string text;
    REQUIRE(ReadTextFile(project->AssetsFolder() / "Shaders/WindTest/LeanTest.surface.hlsl", text));
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(text, header, errors));
    CHECK(header.lean);
    MaterialAsset material;
    REQUIRE(ReadMaterialFile(project->AssetsFolder() / "Materials/WindTest/M_LeanTest.material", material, error));
    CHECK(material.shader == shader->guid);

    // It loads with no warnings: the floor, 1,600 stalks, the Settings (with its Wind) and the Sun.
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 1 + 1600 + 3);
    shader::EngineBlock block = Zeroed<shader::EngineBlock>();
    size_t winds = 0;
    SceneWind(world, block, &winds);
    CHECK(winds == 1);   // (the new project's Settings has one, so the sample's own isn't placed)
    CHECK(block.windStrength > 0.f);
    CHECK_FALSE(content.CreateWindSample(scenePath, error));   // never overwrites
}

TEST_CASE("Project content: the deform test scene (--create-deform-sample): grass, a shader that leans and deforms; its own sun when the project has none")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Bendy", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    // The deform scene gets a Sun of its own as a scene object (2026-10-16: the wind scene had no light).
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateDeformSample(scenePath, error));
    CHECK(scenePath == "Scenes/DeformTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    REQUIRE(assets.FindByPath("Models/SM_Grass.fbx"));
    CHECK_FALSE(assets.FindByPath("Prefabs/DeformTest/Sun.prefab"));   // (the Sun is a scene object: 2026-10-17)
    CHECK_FALSE(assets.FindByPath("Prefabs/DeformTest/Wind.prefab"));   // (the project's Settings has a Wind)

    std::string text;
    REQUIRE(ReadTextFile(project->AssetsFolder() / "Shaders/DeformTest/BendTest.surface.hlsl", text));
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(text, header, errors));
    CHECK(header.lean);
    CHECK(header.deform);

    // It loads with no warnings: the floor, 900 clumps, the Settings and the Sun; and the sun shines.
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 1 + 900 + 3);
    world.UpdateTransforms();
    const shader::SunConstants sun = SceneSun(world);
    REQUIRE(shader::SunEnabled(sun));
    CHECK(sun.direction.y > 0.f);   // (the sunset of a new project's scene)

    // The grass through the engine's importer: 24 blades of 8 segments, up to 1 m tall, pivot on the ground.
    MeshData grass;
    std::vector<std::string> warnings;
    REQUIRE(ImportMeshFile(project->AssetsFolder() / "Models/SM_Grass.fbx", grass, error, warnings));
    CHECK(grass.indices.size() == 24 * 8 * 2 * 3);
    CHECK(grass.bounds.m_mins.y == doctest::Approx(0.f).epsilon(1e-4));
    CHECK(grass.bounds.m_maxs.y <= 1.0001f);
    CHECK(grass.bounds.m_maxs.y > 0.6f);
    CHECK_FALSE(content.CreateDeformSample(scenePath, error));   // never overwrites
}

TEST_CASE("Project content: the wave test scene (--create-wave-sample): Per Instance water tiles turned every way, a shader that deforms in the world")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Wavy", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateWaveSample(scenePath, error));
    CHECK(scenePath == "Scenes/WaveTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    REQUIRE(assets.FindByPath("Models/SM_WaterTile.fbx"));

    // The shader deforms (and nothing else); its material is Per Instance.
    std::string text;
    REQUIRE(ReadTextFile(project->AssetsFolder() / "Shaders/WaveTest/WaveTest.surface.hlsl", text));
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(text, header, errors));
    CHECK(header.deform);
    CHECK_FALSE(header.lean);
    CHECK(text.find("MoveInWorld(") != std::string::npos);
    MaterialAsset water;
    REQUIRE(ReadMaterialFile(project->AssetsFolder() / "Materials/WaveTest/M_WaveTest.material", water, error));
    CHECK(water.perInstance);

    // It loads cleanly: 9 tiles, 4 pillars, the Settings and the Sun; the tiles are turned every way.
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 9 + 4 + 3);
    SceneFileData scene;
    REQUIRE(ReadTextFile(project->AssetsFolder() / scenePath, text));
    REQUIRE(ParseSceneFile(text, scene, error));
    std::set<int> turns;
    for (const InstanceData& instance : scene.instances)
        if (instance.name == "WaterTile")
            turns.insert(int(instance.rotation.y));
    CHECK(turns == std::set<int>{ 0, 90, 180, 270 });

    // The tile through the engine's importer: flat, 8 m, centred, one vertex per grid point, so
    // tiles side by side share their edge vertices' places exactly.
    MeshData tile;
    std::vector<std::string> warnings;
    REQUIRE(ImportMeshFile(project->AssetsFolder() / "Models/SM_WaterTile.fbx", tile, error, warnings));
    CHECK(tile.indices.size() == 80 * 80 * 2 * 3);
    CHECK(tile.positions.size() == 81 * 81);
    CHECK(tile.bounds.m_mins.x == doctest::Approx(-4.f));
    CHECK(tile.bounds.m_maxs.z == doctest::Approx(4.f));
    CHECK(tile.bounds.m_maxs.y == doctest::Approx(0.f));
    REQUIRE_FALSE(tile.normals.empty());
    CHECK(tile.normals[0].y == doctest::Approx(1.f));
    CHECK_FALSE(content.CreateWaveSample(scenePath, error));   // never overwrites
}

TEST_CASE("Project content: the field test scene (--create-field-sample): 40,000 Grass clumps and 16 Per Instance water tiles")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Field", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateFieldSample(scenePath, error));
    CHECK(scenePath == "Scenes/FieldTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    // The grass uses the project's own M_Grass (a new project has one); the water, the wave test's.
    const AssetRecord* clump = assets.FindByPath("Prefabs/FieldTest/FieldClump.prefab");
    REQUIRE(clump);
    std::string text;
    REQUIRE(ReadTextFile(project->AssetsFolder() / "Prefabs/FieldTest/FieldClump.prefab", text));
    const AssetRecord* foliage = assets.FindByPath("Materials/M_Grass.material");
    REQUIRE(foliage);
    CHECK(text.find(foliage->guid.ToString()) != std::string::npos);
    CHECK_FALSE(assets.FindByPath("Materials/FieldTest/M_FieldGrass.material"));
    REQUIRE(assets.FindByPath("Prefabs/WaveTest/WaterTile.prefab"));

    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    const size_t clumps = size_t(ProjectContent::kFieldSide) * ProjectContent::kFieldSide;
    CHECK(document.InstanceCount() == 1 + clumps + 16 + 3);
    CHECK_FALSE(content.CreateFieldSample(scenePath, error));   // never overwrites

    // The wave test can still be made beside it, sharing its tiles.
    REQUIRE(content.CreateWaveSample(scenePath, error));
}

TEST_CASE("Project content: the bounce light test scene (--create-bounce-sample): a closed room lit through one window")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Bounce", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateBounceSample(scenePath, error));
    CHECK(scenePath == "Scenes/BounceTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    REQUIRE(assets.FindByPath("Prefabs/BounceTest/BounceWallRed.prefab"));
    REQUIRE(assets.FindByPath("Prefabs/BounceTest/BounceGrass.prefab"));

    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    // Floor, ceiling, three walls and the front wall in four pieces round the window; 8 posts, a
    // sphere, 100 grass clumps; the Settings and the Sun.
    CHECK(document.InstanceCount() == 9 + 8 + 1 + 100 + 3);
    // The sun is 40 degrees up, in front of the room, towards +Z (not the samples' sunset).
    world.UpdateTransforms();
    const shader::SunConstants sun = SceneSun(world);
    CHECK(sun.direction.y == doctest::Approx(std::sin(40.f * 3.14159265f / 180.f)).epsilon(0.01));
    CHECK(sun.direction.z > 0.7f);
    CHECK_FALSE(content.CreateBounceSample(scenePath, error));   // never overwrites
}

TEST_CASE("Project content: the water test scene (--create-water-sample): its own water material (Per Instance) over a sloping sea floor")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Lake", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    // A new project has no M_Water (2026-10-17): the sample makes a material of its own.
    CHECK_FALSE(assets.FindByPath("Materials/M_Water.material"));

    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateWaterSample(scenePath, error));
    CHECK(scenePath == "Scenes/WaterTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    std::string text;
    REQUIRE(ReadTextFile(project->AssetsFolder() / "Prefabs/WaterTest/Water.prefab", text));
    REQUIRE(assets.FindByPath("Materials/WaterTest/M_TestWater.material"));
    CHECK(text.find(assets.FindByPath("Materials/WaterTest/M_TestWater.material")->guid.ToString()) != std::string::npos);
    MaterialAsset water;
    REQUIRE(ReadMaterialFile(project->AssetsFolder() / "Materials/WaterTest/M_TestWater.material", water, error));
    CHECK(water.shader == kWaterSimpleShader);
    CHECK(water.perInstance);

    // It loads cleanly: 9 tiles, the sea floor, 4 rocks, the Settings and the Sun.
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 9 + 1 + 4 + 3);
    CHECK_FALSE(content.CreateWaterSample(scenePath, error));   // never overwrites
}

TEST_CASE("Project content: the beach test scene (--create-beach-sample): the Water shader's sea to the horizon off a sloping sand beach")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Beach", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateBeachSample(scenePath, error));
    CHECK(scenePath == "Scenes/BeachTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    std::string text;
    REQUIRE(ReadTextFile(project->AssetsFolder() / "Prefabs/BeachTest/Sea.prefab", text));
    CHECK(text.find(kWaterRealisticShader.ToString()) != std::string::npos);
    CHECK(text.find("Ocean") != std::string::npos);

    // It loads cleanly: the sea, the beach, 4 rocks, the Settings and the Sun; the sand's top is at
    // the waterline about a metre from the origin (the slab tilted 3 degrees).
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 1 + 1 + 4 + 3);
    const quat tilt = RotationFromEulerDegrees(float3(3.f, 0.f, 0.f));
    const float3 corner(-200.f, 0.5f, -30.f);
    const float3 top = corner + applyQuat(tilt, float3(200.f, 1.f, 28.7f));   // (a point on the slab's top, 28.7 m along it)
    CHECK(top.y == doctest::Approx(0.f).epsilon(0.05));
    CHECK(top.z == doctest::Approx(-1.3f).epsilon(0.1));
    CHECK_FALSE(content.CreateBeachSample(scenePath, error));   // never overwrites
}

TEST_CASE("Project content: Water (water W3): the ocean sample's Ocean follows the camera and its pond is a Plane")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Sea", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    // No Water prefab in a new project since 2026-10-17 (Hierarchy > Create > Water).
    CHECK_FALSE(std::filesystem::exists(project->AssetsFolder() / "Prefabs/Water.prefab"));

    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateOceanSample(scenePath, error));
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    world.UpdateTransforms();
    Content made;
    RenderVariants variants;
    loader.CollectRenderMeshes(world, variants, made);
    CHECK(loader.warnings.empty());
    // The Ocean: its rings and the far ring, following the camera, level at 0; the pond: one 5 m tile
    // at its entity's place. Every water item is on the Water shader, Per Instance.
    size_t following = 0, pond = 0;
    for (const ContentPlacement& placement : made.placements)
    {
        REQUIRE(placement.item < made.items.size());
        const ContentItem& item = made.items[placement.item];
        REQUIRE(item.materials.size() == 1);
        CHECK(item.materials[0].shader == kWaterSimpleShader);
        CHECK(item.materials[0].perInstance);
        if (placement.followsCamera)
        {
            ++following;
            CHECK(placement.position.y == doctest::Approx(0.f));
        }
        else
        {
            ++pond;
            CHECK(placement.position.x == doctest::Approx(14.f + 3.5f + 2.5f));
            CHECK(placement.position.y == doctest::Approx(-3.f + 3.8f + 0.4f));
            CHECK(item.mesh.bounds.diagonal().x == doctest::Approx(5.f));
        }
    }
    CHECK(following == OceanTiles().size() + 1);
    CHECK(pond == 1);

    // A switched-off Water is made all the same, its tiles hidden by the viewer (2026-11-04:
    // switching it on and off made the scene again); it says it isn't drawn.
    world.World().each([&](flecs::entity entity, const Water&) { entity.add<Inactive>(); });
    Content off;
    RenderVariants again;
    loader.CollectRenderMeshes(world, again, off);
    CHECK(off.placements.size() == made.placements.size());
    world.World().each([&](flecs::entity entity, const Water& water) {
        CHECK_FALSE(ProjectContent::Drawn(world, entity, water.enabled, water.present));
    });
    CHECK(ProjectContent::ChosenOcean(world) != 0);   // (the one made, though hidden)
}

TEST_CASE("Project content: files from before decision 0006 are upgraded: a Sky's material becomes its shader and settings")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Older", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    std::string scenePath;
    {
        ProjectContent content(*project, assets);
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    // As a project made before: an M_Sky_Atmosphere with its own Haze, and the Settings' Sky pointing at it.
    const fs::path root = project->AssetsFolder();
    MaterialAsset air;
    air.shader = kSkyAtmosphereShader;
    air.Set("Haze", MaterialValue::MakeFloat(3.f));
    REQUIRE(WriteMaterialFile(root / "Materials/M_Sky_Atmosphere.material", air, error));
    const Guid airGuid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(root / "Materials/M_Sky_Atmosphere.material"), airGuid, error));
    std::string text;
    // (New projects had a Settings prefab until 2026-11-13: one made here, as they had it.)
    PrefabFileData settings = AtmosphereObject();
    const PrefabFileData post = PostProcessingObject();
    for (const ComponentData& component : post.entities[0].components)
        settings.entities[0].components.push_back(component);
    settings.entities[0].name = "Settings";
    settings.entities[0].id = NewEntityId();
    ComponentData& sky = settings.entities[0].components[0];
    REQUIRE(sky.Type() == "Sky");
    sky.fields.removeMember("shader");
    sky.fields["material"] = airGuid.ToString();
    fs::create_directories(root / "Prefabs");
    REQUIRE(WriteTextFile(root / "Prefabs/Settings.prefab", FormatPrefabFile(settings)));
    const Guid settingsGuid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(root / "Prefabs/Settings.prefab"), settingsGuid, error));
    // The Water prefab pointing at a calm M_Water of its own, and the scene's Settings instance
    // overriding its Sky's material with None.
    MaterialAsset calm;
    calm.shader = kWaterSimpleShader;
    calm.Set("WaveHeight", MaterialValue::MakeFloat(0.01f));
    REQUIRE(WriteMaterialFile(root / "Materials/M_Calm.material", calm, error));
    const Guid calmGuid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(root / "Materials/M_Calm.material"), calmGuid, error));
    const std::string waterPath = "Prefabs/Water.prefab";   // (as new projects had one, before 2026-10-17)
    PrefabFileData waterPrefab;
    {
        PrefabEntityData waterRoot;
        waterRoot.id = NewEntityId();
        waterRoot.name = "Water";
        ComponentData waterComponent{ "Water#7a7a" };
        waterComponent.fields = WithDefaults(*FindValueType("Water"), Json::Value(Json::objectValue));
        waterComponent.fields.removeMember("shader");
        waterComponent.fields["material"] = calmGuid.ToString();
        waterRoot.components = { waterComponent };
        waterPrefab.entities.push_back(waterRoot);
    }
    REQUIRE(WriteTextFile(root / waterPath, FormatPrefabFile(waterPrefab)));
    REQUIRE(WriteMetaGuid(MetaPathFor(root / waterPath), Guid::Generate(), error));
    REQUIRE(ReadTextFile(root / scenePath, text));
    SceneFileData scene;
    REQUIRE(ParseSceneFile(text, scene, error));
    std::erase_if(scene.instances, [](const InstanceData& instance) { return instance.name == "Atmosphere" || instance.name == "Post Processing"; });
    InstanceData placed;
    placed.id = NewEntityId();
    placed.prefab = settingsGuid;
    placed.prefabPath = "Prefabs/Settings.prefab";
    placed.overrides[sky.id]["material"] = "";
    scene.instances.push_back(placed);
    REQUIRE(WriteTextFile(root / scenePath, FormatSceneFile(scene)));
    for (int i = 0; i < 3; ++i)
        assets.Refresh();

    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    world.UpdateTransforms();
    const SceneSkySettings found = SceneSky(world);
    REQUIRE(found.enabled);
    CHECK(found.shader.IsNull());   // (the scene's override of None: its own shader, Sky Atmosphere)
    CHECK(found.settings["Haze"].asFloat() == doctest::Approx(3.f));   // (the prefab's, from its old material)

    // Written back in the new form: no file leans on a material any more.
    REQUIRE(ReadTextFile(root / "Prefabs/Settings.prefab", text));
    CHECK(text.find("\"material\"") == std::string::npos);
    CHECK(text.find("shader.Haze") != std::string::npos);
    REQUIRE(ReadTextFile(root / scenePath, text));
    CHECK(text.find("\"material\"") == std::string::npos);
    std::string waterText;
    PrefabFileData upgradedWater;
    REQUIRE(ReadTextFile(root / waterPath, waterText));
    REQUIRE(ParsePrefabFile(waterText, upgradedWater, error));
    const Json::Value& water = upgradedWater.entities[0].components[0].fields;
    CHECK_FALSE(water.isMember("material"));
    CHECK(water["shader"].asString() == kWaterSimpleShader.ToString());
    CHECK(water["shader.WaveHeight"].asFloat() == doctest::Approx(0.01f));
}

TEST_CASE("Project content: the glass test scene (--create-glass-sample): Transparent materials, a sphere and a quad; loads cleanly")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Glassy", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));   // (the cube is the engine's: needed for nothing else)
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateGlassSample(scenePath, error));
    CHECK(scenePath == "Scenes/GlassTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    REQUIRE(assets.FindByPath("Models/SM_Sphere.fbx"));
    REQUIRE(assets.FindByPath("Models/SM_Quad.fbx"));
    REQUIRE(assets.FindByPath("Prefabs/GlassTest/GlassSphere.prefab"));

    // It loads with no warnings: floor, 12 stripes, 7 glass things, the red cube and the light.
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 22);

    // The glass is on the Transparent shader; the water and the thin pane have their own values.
    MaterialAsset glass, water, window;
    const fs::path materials = project->AssetsFolder() / "Materials/GlassTest";
    REQUIRE(ReadMaterialFile(materials / "M_GlassClear.material", glass, error));
    REQUIRE(ReadMaterialFile(materials / "M_Water.material", water, error));
    REQUIRE(ReadMaterialFile(materials / "M_WindowThin.material", window, error));
    CHECK(glass.shader == kTransparentShader);
    CHECK(water.values["IOR"].number.x == doctest::Approx(1.33f));
    CHECK(window.values["Thin"].number.x == doctest::Approx(1.f));
    CHECK_FALSE(content.CreateGlassSample(scenePath, error));   // never overwrites

    // The sphere through the engine's importer: 1 m across, pivot at the bottom, its faces and
    // normals pointing outwards (glass needs to know inside from outside).
    MeshData sphere;
    std::vector<std::string> warnings;
    REQUIRE(ImportMeshFile(project->AssetsFolder() / "Models/SM_Sphere.fbx", sphere, error, warnings));
    REQUIRE(sphere.slots.size() == 1);
    CHECK(sphere.slots[0].name == kSampleSphereSlot);
    CHECK(sphere.bounds.m_mins.y == doctest::Approx(0.f));
    CHECK(sphere.bounds.m_maxs.y == doctest::Approx(1.f));
    CHECK(sphere.bounds.m_maxs.x == doctest::Approx(0.5f));
    CHECK(sphere.TriangleCount() == 32 * 2 + 32 * 14 * 2);
    const float3 centre(0.f, 0.5f, 0.f);
    for (uint32_t t = 0; t < sphere.TriangleCount(); ++t)
    {
        const float3 a = sphere.positions[sphere.indices[t * 3]], b = sphere.positions[sphere.indices[t * 3 + 1]],
                     c = sphere.positions[sphere.indices[t * 3 + 2]];
        CHECK(dot(cross(b - a, c - a), (a + b + c) / 3.f - centre) > 0.f);
        CHECK(dot(sphere.normals[sphere.indices[t * 3]], a - centre) > 0.f);
    }

    // The quad: one upright square facing +Z.
    MeshData quad;
    REQUIRE(ImportMeshFile(project->AssetsFolder() / "Models/SM_Quad.fbx", quad, error, warnings));
    CHECK(quad.TriangleCount() == 2);
    CHECK(quad.bounds.m_maxs.y == doctest::Approx(1.f));
    for (uint32_t t = 0; t < quad.TriangleCount(); ++t)
    {
        const float3 a = quad.positions[quad.indices[t * 3]], b = quad.positions[quad.indices[t * 3 + 1]],
                     c = quad.positions[quad.indices[t * 3 + 2]];
        CHECK(cross(b - a, c - a).z > 0.f);
        CHECK(quad.normals[quad.indices[t * 3]].z == doctest::Approx(1.f));
    }
}

TEST_CASE("Project content: Terrain (terrain T1): the terrain sample's tiles, heights and layers")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Land", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    // No Terrain prefab in a new project since 2026-10-17 (Hierarchy > Create > Terrain).
    CHECK_FALSE(std::filesystem::exists(project->AssetsFolder() / "Prefabs/Terrain.prefab"));

    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreateTerrainSample(scenePath, error));
    CHECK(scenePath == "Scenes/TerrainTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    {
        ProjectContent again(*project, assets);
        std::string second;
        CHECK_FALSE(again.CreateTerrainSample(second, error));   // the scene exists
    }
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    world.UpdateTransforms();
    Content made;
    RenderVariants variants;
    loader.CollectRenderMeshes(world, variants, made);
    for (const std::string& warning : loader.warnings)
        MESSAGE(warning);
    CHECK(loader.warnings.empty());
    // 1025 samples a side (the default since 2026-10-18; the sample's 513-pixel heightmap read between
    // its pixels): 16 x 16 tiles of 64 squares, each on the Terrain shader with the four
    // layers' textures, placed from the terrain's corner (-500, 0, -500), standing for the Terrain.
    flecs::entity terrainEntity;
    world.World().each([&](flecs::entity entity, const Terrain&) { terrainEntity = entity; });
    REQUIRE(terrainEntity);
    size_t tiles = 0;
    float highest = 0.f;
    for (const ContentPlacement& placement : made.placements)
    {
        if (placement.owner != terrainEntity.id())
            continue;
        ++tiles;
        const ContentItem& item = made.items[placement.item];
        REQUIRE(item.materials.size() == 1);
        CHECK(item.materials[0].shader == kTerrainShader);
        CHECK(item.materials[0].material == TerrainMaterialKey(terrainEntity.id()));
        CHECK(item.materials[0].values.at("LayerCount").number.x == doctest::Approx(4.f));
        CHECK_FALSE(item.materials[0].values.at("Layer2ColorMap").texture.IsNull());   // (rock)
        CHECK(item.materials[0].values.at("Layer0WeightMap").texture.IsNull());       // (the first layer covers everything)
        // (Weight Maps reach the shader as textures the engine works out from them and the rules:
        // terrain T4, decision 0008. The material's slot is left empty for the engine to fill.)
        CHECK(item.materials[0].textures.count("Layer3WeightMap") == 0);
        CHECK(placement.position.x >= -500.f - 1e-3f);
        CHECK(placement.position.x < 500.f);
        CHECK(item.mesh.VertexCount() == 65 * 65);
        highest = std::max(highest, item.mesh.bounds.m_maxs.y);
    }
    CHECK(tiles == 256);
    // The heights are the sample's land at the terrain's 600 m.
    float expected = 0.f;
    for (int y = 0; y < 513; ++y)
        for (int x = 0; x < 513; ++x)
            expected = std::max(expected, TerrainSampleHeight(float(x) / 512.f, float(y) / 512.f));
    CHECK(highest == doctest::Approx(expected * 600.f).epsilon(0.01));
    CHECK(made.bounds.m_maxs.x >= 500.f - 1e-3f);

    // Its layers' rules (terrain T4): the first covers all; the others are their Weight Maps, read
    // as they are, so the sample looks as it did in T1. A rule added changes the key.
    {
        const Terrain& terrain = terrainEntity.get<Terrain>();
        loader.warnings.clear();
        const TerrainRuleSet rules = loader.TerrainRules(terrain, "TerrainTest");
        CHECK(loader.warnings.empty());
        REQUIRE(rules.layers.size() == 4);
        CHECK(rules.layers[0].coversAll);
        for (size_t i = 1; i < 4; ++i)
        {
            REQUIRE(rules.layers[i].filters.size() == 1);
            CHECK(rules.layers[i].filters[0].raw);
            CHECK(rules.layers[i].filters[0].map != nullptr);
        }
        CHECK(rules.resolution == 512);
        const TerrainTileSet* set = nullptr;
        for (const auto& [owner, source] : made.terrains)
            set = ProjectContent::FindTerrainTiles(source.stepsKey, source.data);
        REQUIRE(set);
        std::vector<uint8_t> snow;
        EvaluateLayerWeights(rules.layers[3], set->shape, set->heights, 64, { 0, 0, 64, 64 }, snow);
        int covered = 0;
        for (uint8_t w : snow)
            covered += w > 128;
        CHECK(covered > 0);              // (snow on the peaks)
        CHECK(covered < 64 * 64 / 2);    // (not everywhere)
        const uint64_t key = loader.TerrainRulesKey(terrain);
        Terrain changed = terrain;
        Json::Value steep(Json::objectValue);
        steep["input"] = "Slope";
        changed.layers[2]["rules"].append(steep);
        CHECK(loader.TerrainRulesKey(changed) != key);
    }

    // The same inputs make the same tiles again (from the cache); a switched-off Terrain is made all
    // the same (the viewer hides its tiles: switching it on again is at once), and says it isn't drawn.
    CHECK(loader.TerrainGeometryKey(terrainEntity.get<Terrain>()) == loader.TerrainGeometryKey(terrainEntity.get<Terrain>()));
    world.World().each([&](flecs::entity entity, const Terrain&) { entity.add<Inactive>(); });
    Content off;
    RenderVariants other;
    loader.CollectRenderMeshes(world, other, off);
    size_t left = 0;
    for (const ContentPlacement& placement : off.placements)
        left += placement.owner == terrainEntity.id() ? 1 : 0;
    CHECK(left > 0);
    const Terrain& switchedOff = terrainEntity.get<Terrain>();
    CHECK_FALSE(ProjectContent::Drawn(world, terrainEntity, switchedOff.enabled, switchedOff.present));
}

TEST_CASE("Project content: a new project's Sun is a scene object (a Group with a Directional Light), at the sunset")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Dusk", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    std::string scenePath;
    {
        ProjectContent content(*project, assets);
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    CHECK(document.InstanceCount() == 5);   // the cube, Settings, the Sun, the sea
    int suns = 0;
    world.World().each([&](flecs::entity entity, const DirectionalLight& light) {
        ++suns;
        CHECK(light.enabled);
        CHECK(SceneDocument::NameOf(entity) == "Sun");
        CHECK(SceneDocument::AddedComponents(entity).size() == 1);   // (added, as Create > Directional Light makes it)
    });
    CHECK(suns == 1);
}

TEST_CASE("Project content: the physics test scene (--create-physics-sample): crates, balls and a ramp")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Physics", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    {
        ProjectContent content(*project, assets);
        std::string scenePath;
        REQUIRE(content.CreateStarterContent(scenePath, error));
    }
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    ProjectContent content(*project, assets);
    std::string scenePath;
    REQUIRE(content.CreatePhysicsSample(scenePath, error));
    CHECK(scenePath == "Scenes/PhysicsTest.scene");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();
    SceneWorld world;
    SceneDocument document(world);
    ProjectContent loader(*project, assets);
    REQUIRE(loader.LoadScene(scenePath, document, error));
    CHECK(loader.warnings.empty());
    // Floor and ramp, 15 crates in the pyramid and 30 in the wall, 6 balls and a heavy one; the
    // Atmosphere, the Post Processing and the Sun.
    CHECK(document.InstanceCount() == 2 + 15 + 30 + 7 + 3);
    int moving = 0;
    for (const flecs::entity& line : document.InstancesInOrder())
        if (const Rigidbody* body = line.try_get<Rigidbody>(); body && body->present)
            ++moving;
    CHECK(moving == 15 + 30 + 7);

    // Played for five seconds: nothing falls through the floor (a ball rolling off its edge would be
    // fine, but the balls slow down well before) and the heavy ball has rolled down the ramp to the wall.
    world.UpdateTransforms();
    GameRuntime runtime;
    runtime.Begin(document, world, nullptr);
    for (int i = 0; i < 300; ++i)
    {
        runtime.Tick(1.f / 60.f, PlayInput{});
        world.UpdateTransforms();
    }
    CHECK(runtime.Physics().LastStats().bodies == 54);
    for (const flecs::entity& line : document.InstancesInOrder())
    {
        const float3 p = line.get<Transform>().position;
        CHECK_MESSAGE(std::isfinite(p.x + p.y + p.z), SceneDocument::NameOf(line));
        if (!line.has<Rigidbody>())
            continue;   // (the floor, the ramp, the Settings and the Sun stay where they are)
        CHECK_MESSAGE(std::abs(p.x) < 19.f, SceneDocument::NameOf(line));
        CHECK_MESSAGE(std::abs(p.z) < 19.f, SceneDocument::NameOf(line));
        CHECK_MESSAGE(p.y > -0.3f, SceneDocument::NameOf(line));
        if (SceneDocument::NameOf(line) == "PhysicsHeavyBall")
            CHECK(p.z > -7.f);
    }
    runtime.End();
    CHECK_FALSE(content.CreatePhysicsSample(scenePath, error));   // never overwrites
}

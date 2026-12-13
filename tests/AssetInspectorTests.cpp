// RayEngine - the asset Inspector's model (Milestone 1, step 8b): Explorer > Create > Material,
// editing a material's file (a drag is one undo step, undo writes the old version back, the scene
// isn't marked unsaved), and a mesh's material assignments in its sidecar.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "ProjectContent.h"
#include "TestFiles.h"
#include "editor/AssetCommands.h"

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    struct AssetFixture
    {
        TempFolder folder;
        std::optional<Project> project;
        std::unique_ptr<AssetDatabase> assets;
        SceneWorld world;
        SceneDocument document{ world };
        EditorScene scene{ world, document };
        CommandHistory history;
        int writes = 0;

        AssetFixture()
        {
            std::string error;
            project = Project::Create(folder / "Game", error);
            REQUIRE(project);
            fs::create_directories(project->AssetsFolder() / "Props");
            fs::copy_file(fs::path(RAY_SOURCE_DIR) / "tests/data/CornellBox.gltf", project->AssetsFolder() / "Props/SM_Box.gltf");
            assets = std::make_unique<AssetDatabase>(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
            for (int i = 0; i < 3; ++i)
                assets->Refresh();
        }
        fs::path PathOf(const Guid& guid) const { return project->AssetsFolder() / FromUtf8(assets->Find(guid)->path); }

        // What the editor passes: finds the asset's current path, writes the file.
        SetMaterialCommand::Write MaterialWriter()
        {
            return [this](const Guid& guid, const MaterialAsset& data) {
                std::string error;
                ++writes;
                return assets->Find(guid) && WriteMaterialFile(PathOf(guid), data, error);
            };
        }
        SetMeshMaterialsCommand::Write MeshWriter()
        {
            return [this](const Guid& guid, const MetaMaterials& slots) {
                std::string error;
                bool changed = false;
                return assets->Find(guid) && WriteMetaMaterials(MetaPathFor(PathOf(guid)), slots, changed, error);
            };
        }
        MaterialAsset ReadMaterial(const Guid& guid) const
        {
            MaterialAsset material;
            std::string error;
            REQUIRE(ReadMaterialFile(PathOf(guid), material, error));
            return material;
        }
    };
}

TEST_CASE("Asset Inspector: Create > Material makes a standard material (numbered when taken), listed at once")
{
    AssetFixture f;
    ProjectContent content(*f.project, *f.assets);
    std::string path, error;
    Guid guid;
    REQUIRE(content.CreateMaterialFile("Materials", "New Material", path, guid, error));
    CHECK(path == "Materials/New Material.material");
    REQUIRE(f.assets->FindByPath(path));
    CHECK(f.assets->FindByPath(path)->guid == guid);
    CHECK(f.assets->FindByPath(path)->type == AssetType::Material);
    CHECK(SameMaterial(f.ReadMaterial(guid), MaterialAsset()));
    REQUIRE(content.CreateMaterialFile("Materials", "New Material", path, guid, error));
    CHECK(path == "Materials/New Material 1.material");

    // With values (an agent's create_material): written as given.
    MaterialAsset gold;
    gold.Set("Metallic", MaterialValue::MakeFloat(1.f));
    REQUIRE(content.CreateMaterialFile("Materials", "M_Gold", path, guid, error, gold));
    CHECK(SameMaterial(f.ReadMaterial(guid), gold));
}

TEST_CASE("Explorer: Create > Shader makes a shader file (numbered when taken) with its sidecar's GUID, listed as a shader")
{
    AssetFixture f;
    ProjectContent content(*f.project, *f.assets);
    std::string path, error;
    Guid guid;
    const std::string text = "// [Shader] name \"New Shader\" model Standard\n";
    REQUIRE(content.CreateShaderFile("Shaders", "New Shader", text, path, guid, error));
    CHECK(path == "Shaders/New Shader.surface.hlsl");
    REQUIRE(f.assets->FindByPath(path));
    CHECK(f.assets->FindByPath(path)->guid == guid);
    CHECK(f.assets->FindByPath(path)->type == AssetType::Shader);
    REQUIRE(content.CreateShaderFile("Shaders", "New Shader", text, path, guid, error));
    CHECK(path == "Shaders/New Shader 1.surface.hlsl");
}

TEST_CASE("Asset Inspector: editing a material writes its file; a drag is one undo step; undo and redo write the versions back; the scene stays saved")
{
    AssetFixture f;
    ProjectContent content(*f.project, *f.assets);
    std::string path, error;
    Guid rock;
    REQUIRE(content.CreateMaterialFile("Materials", "M_Rock", path, rock, error));

    // Dragging Roughness: three commands with one gesture key.
    MaterialAsset start = f.ReadMaterial(rock);
    MaterialAsset now = start;
    for (float roughness : { 0.6f, 0.7f, 0.8f })
    {
        MaterialAsset next = now;
        next.Set("Roughness", MaterialValue::MakeFloat(roughness));
        REQUIRE(f.history.Execute(std::make_unique<SetMaterialCommand>(rock, "M_Rock", now, next, "Roughness", 7, f.MaterialWriter()), f.scene));
        now = next;
    }
    f.history.EndGesture();
    CHECK(f.history.UndoCount() == 1);
    CHECK(f.history.NextUndo()->Name() == "Edit Roughness of M_Rock");
    CHECK(f.ReadMaterial(rock).values["Roughness"].number.x == doctest::Approx(0.8f));
    CHECK_FALSE(f.history.HasUnsavedChanges());   // a material isn't part of the scene file

    // A texture in a slot: its own step.
    MaterialAsset textured = now;
    textured.Set("BaseColorMap", MaterialValue::MakeTexture(Guid::Generate()));
    REQUIRE(f.history.Execute(std::make_unique<SetMaterialCommand>(rock, "M_Rock", now, textured, "Base Colour Map", 0, f.MaterialWriter()), f.scene));
    CHECK(f.history.UndoCount() == 2);
    CHECK(f.ReadMaterial(rock).values["BaseColorMap"] == textured.values["BaseColorMap"]);

    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.ReadMaterial(rock).values.count("BaseColorMap") == 0);
    REQUIRE(f.history.Undo(f.scene));
    CHECK(SameMaterial(f.ReadMaterial(rock), start));
    REQUIRE(f.history.Redo(f.scene));
    CHECK(f.ReadMaterial(rock).values["Roughness"].number.x == doctest::Approx(0.8f));

    // Another shader: the values stay (Standard's are there for switching back).
    const Guid otherShader = Guid::Generate();
    MaterialAsset emissive = f.ReadMaterial(rock);
    emissive.shader = otherShader;
    REQUIRE(f.history.Execute(std::make_unique<SetMaterialCommand>(rock, "M_Rock", now, emissive, "Shader", 0, f.MaterialWriter()), f.scene));
    CHECK(f.ReadMaterial(rock).shader == otherShader);
    CHECK(f.ReadMaterial(rock).values["Roughness"].number.x == doctest::Approx(0.8f));
    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.ReadMaterial(rock).shader == kStandardShader);

    // Setting what it already is changes nothing: no step, no write.
    const int writes = f.writes;
    CHECK_FALSE(f.history.Execute(std::make_unique<SetMaterialCommand>(rock, "M_Rock", now, now, "Roughness", 0, f.MaterialWriter()), f.scene));
    CHECK(f.writes == writes);
}

TEST_CASE("Asset Inspector: a material step still applies after the file is renamed (named by GUID)")
{
    AssetFixture f;
    ProjectContent content(*f.project, *f.assets);
    std::string path, error;
    Guid rock;
    REQUIRE(content.CreateMaterialFile("", "M_Rock", path, rock, error));
    MaterialAsset before = f.ReadMaterial(rock), after = before;
    after.Set("Metallic", MaterialValue::MakeFloat(1.f));
    REQUIRE(f.history.Execute(std::make_unique<SetMaterialCommand>(rock, "M_Rock", before, after, "Metallic", 0, f.MaterialWriter()), f.scene));

    fs::rename(f.project->AssetsFolder() / "M_Rock.material", f.project->AssetsFolder() / "M_Granite.material");
    fs::rename(f.project->AssetsFolder() / "M_Rock.material.meta", f.project->AssetsFolder() / "M_Granite.material.meta");
    for (int i = 0; i < 3; ++i)
        f.assets->Refresh();
    REQUIRE(f.assets->Find(rock)->path == "M_Granite.material");
    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.ReadMaterial(rock).values.count("Metallic") == 0);
    CHECK_FALSE(fs::exists(f.project->AssetsFolder() / "M_Rock.material"));
}

TEST_CASE("Asset Inspector: colours are picked as they look (sRGB) and stored linear")
{
    const donut::math::float3 grey = DisplayToLinear({ 128.f / 255.f, 128.f / 255.f, 128.f / 255.f });
    CHECK(grey.x == doctest::Approx(0.2159f).epsilon(0.001));
    CHECK(DisplayToLinear({ 1.f, 0.f, 1.f }).x == doctest::Approx(1.f));
    CHECK(DisplayToLinear({ 1.f, 0.f, 1.f }).y == doctest::Approx(0.f));
    for (float v : { 0.f, 0.001f, 0.05f, 0.2f, 0.5f, 0.9f, 1.f })
        CHECK(LinearToDisplay(DisplayToLinear({ v, v, v })).x == doctest::Approx(v).epsilon(0.0001));
    CHECK(LinearToDisplay({ 3.f, -1.f, 0.f }).x == doctest::Approx(1.f));   // out of range: clamped for the picker
}

TEST_CASE("Asset Inspector: a mesh's material slots (from its sidecar) are assigned, written to the sidecar, and undone")
{
    AssetFixture f;
    std::string path, error;
    Guid rock;
    MetaMaterials before;
    Guid mesh = f.assets->FindByPath("Props/SM_Box.gltf")->guid;
    {
        ProjectContent content(*f.project, *f.assets);
        REQUIRE(content.CreateMaterialFile("", "M_Rock", path, rock, error));
        const MeshData* data = content.Mesh(mesh, &before);
        REQUIRE(data);
        CHECK(data->TriangleCount() > 0);
        REQUIRE_FALSE(data->slots.empty());
        CHECK(before.slots.size() == data->slots.size());   // every slot listed (empty)
    }
    const std::string slot = before.slots.begin()->first;
    MetaMaterials after = before;
    after.slots[slot] = rock;
    REQUIRE(f.history.Execute(std::make_unique<SetMeshMaterialsCommand>(mesh, "SM_Box", before, after, "Assign " + slot, f.MeshWriter()), f.scene));
    CHECK_FALSE(f.history.HasUnsavedChanges());
    MetaMaterials read;
    REQUIRE(ReadMetaMaterials(MetaPathFor(f.PathOf(mesh)), read, error));
    CHECK(read.slots[slot] == rock);

    REQUIRE(f.history.Undo(f.scene));
    REQUIRE(ReadMetaMaterials(MetaPathFor(f.PathOf(mesh)), read, error));
    CHECK(read.slots[slot].IsNull());
}

TEST_CASE("Search boxes ignore case (pickers, the Console), as Unity's do")
{
    CHECK(ContainsIgnoringCase("Textures/T_Rock_BC.png", "rock"));
    CHECK(ContainsIgnoringCase("Textures/T_Rock_BC.png", "T_ROCK_bc"));
    CHECK(ContainsIgnoringCase("anything", ""));
    CHECK_FALSE(ContainsIgnoringCase("Textures/T_Rock_BC.png", "moss"));
    CHECK_FALSE(ContainsIgnoringCase("ab", "abc"));
}

// RayEngine - material tests: .material files, material assignments in mesh sidecars, sidecar
// hand edits and slot resolution.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialResolve.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"

#include <algorithm>

using namespace ray;
using namespace ray::test;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    bool Near(const float3& a, const float3& b) { return length(a - b) < 1e-4f; }

    bool LogHas(const std::vector<std::string>& log, const std::string& text)
    {
        return std::any_of(log.begin(), log.end(), [&](const std::string& line) { return line.find(text) != std::string::npos; });
    }
}

// ---- Material files ---------------------------------------------------------------------------

TEST_CASE("Material file: round trip, readable numbers, unknown fields kept")
{
    TempFolder folder;
    MaterialAsset material;
    const Guid texture = Guid::Parse("0123456789abcdef0123456789abcdef").value();
    material.Set("BaseColor", MaterialValue::MakeColor(float3(0.5f, 0.25f, 0.1f)));
    material.Set("Roughness", MaterialValue::MakeFloat(0.7f));
    material.Set("UseMoss", MaterialValue::MakeToggle(true));
    material.Set("BaseColorMap", MaterialValue::MakeTexture(texture));
    material.Set("NormalMap", MaterialValue::MakeTexture(Guid()));

    std::string error;
    REQUIRE(WriteMaterialFile(folder / "M_Rock.material", material, error));
    const std::string text = ReadFile(folder / "M_Rock.material");
    CHECK(text.find("\"Roughness\" : 0.7") != std::string::npos);   // not 0.69999998807907104
    CHECK(text.find("\"NormalMap\" : \"\"") != std::string::npos);
    CHECK(text.find("\"UseMoss\" : true") != std::string::npos);
    CHECK(text.find("\"version\" : 2") != std::string::npos);
    CHECK(text.find("\"shader\" : \"" + kStandardShader.ToString() + "\"") != std::string::npos);

    MaterialAsset loaded;
    REQUIRE(ReadMaterialFile(folder / "M_Rock.material", loaded, error));
    CHECK(loaded.shader == kStandardShader);
    REQUIRE(loaded.values.size() == material.values.size());
    for (const auto& [name, value] : material.values)
    {
        INFO(name);
        CHECK(loaded.values[name].type == value.type);
        CHECK(Near(loaded.values[name].number, value.number));
        CHECK(loaded.values[name].texture == value.texture);
    }

    // Another shader's GUID is kept as it is (one this engine doesn't have draws as Standard).
    const Guid other = Guid::Generate();
    loaded.shader = other;
    REQUIRE(WriteMaterialFile(folder / "M_Rock.material", loaded, error));
    REQUIRE(ReadMaterialFile(folder / "M_Rock.material", loaded, error));
    CHECK(loaded.shader == other);

    // Someone's own note survives the engine rewriting the file.
    WriteFile(folder / "M_Rock.material", R"({ "version": 2, "properties": { "Roughness": 0.2 }, "notes": "wet look" })");
    REQUIRE(ReadMaterialFile(folder / "M_Rock.material", loaded, error));
    CHECK(loaded.shader == kStandardShader);                       // no shader named: Standard
    CHECK(loaded.values["Roughness"].number.x == doctest::Approx(0.2f));
    CHECK(loaded.values.count("BaseColor") == 0);                 // missing: the shader's default
    REQUIRE(WriteMaterialFile(folder / "M_Rock.material", loaded, error));
    CHECK(ReadFile(folder / "M_Rock.material").find("wet look") != std::string::npos);
}

TEST_CASE("Material file: version 1 reads as the Standard shader, nothing lost, and is rewritten as version 2")
{
    TempFolder folder;
    const Guid texture = Guid::Generate();
    WriteFile(folder / "M_Old.material", R"({ "version": 1, "shader": "standard", "baseColor": [0.5, 0.25, 0.1],
        "roughness": 0.7, "metallic": 1, "emissive": [1, 0.5, 0], "emissiveStrength": 3,
        "baseColorTexture": ")" + texture.ToString() + R"(", "normalTexture": "", "emissiveTexture": "",
        "notes": "kept" })");
    MaterialAsset material;
    std::string error;
    REQUIRE(ReadMaterialFile(folder / "M_Old.material", material, error));
    CHECK(material.shader == kStandardShader);
    CHECK(Near(material.values["BaseColor"].number, float3(0.5f, 0.25f, 0.1f)));
    CHECK(material.values["BaseColor"].type == ShaderPropertyType::Color);
    CHECK(material.values["Roughness"].number.x == doctest::Approx(0.7f));
    CHECK(material.values["Metallic"].number.x == doctest::Approx(1.f));
    CHECK(Near(material.values["Emission"].number, float3(1.f, 0.5f, 0.f)));
    CHECK(material.values["EmissionStrength"].number.x == doctest::Approx(3.f));
    CHECK(material.values["BaseColorMap"].texture == texture);

    // Every legacy key names a Standard property of its type.
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    const ShaderHeader& standard = library.Find(kStandardShader)->header;
    for (const LegacyMaterialKey& key : LegacyMaterialKeys())
    {
        INFO(key.key);
        REQUIRE(standard.Find(key.property));
        CHECK(standard.Find(key.property)->type == key.type);
    }

    REQUIRE(WriteMaterialFile(folder / "M_Old.material", material, error));
    const std::string text = ReadFile(folder / "M_Old.material");
    CHECK(text.find("\"version\" : 2") != std::string::npos);
    CHECK(text.find("baseColorTexture") == std::string::npos);   // the old keys are gone
    CHECK(text.find("\"roughness\"") == std::string::npos);
    CHECK(text.find("kept") != std::string::npos);
    MaterialAsset again;
    REQUIRE(ReadMaterialFile(folder / "M_Old.material", again, error));
    CHECK(again.values == material.values);
}

TEST_CASE("Material file: mistakes are named, not guessed at")
{
    TempFolder folder;
    MaterialAsset material;
    std::string error;

    WriteFile(folder / "A.material", R"({ "baseColor": "red" })");
    CHECK_FALSE(ReadMaterialFile(folder / "A.material", material, error));
    CHECK(error.find("baseColor") != std::string::npos);

    WriteFile(folder / "B.material", R"({ "normalTexture": "T_Rock_N.png" })");
    CHECK_FALSE(ReadMaterialFile(folder / "B.material", material, error));
    CHECK(error.find("GUID") != std::string::npos);

    WriteFile(folder / "C.material", R"({ "version": 9 })");
    CHECK_FALSE(ReadMaterialFile(folder / "C.material", material, error));
    CHECK(error.find("newer") != std::string::npos);

    WriteFile(folder / "D.material", "<<<<<<< HEAD");
    CHECK_FALSE(ReadMaterialFile(folder / "D.material", material, error));

    WriteFile(folder / "E.material", R"({ "version": 2, "shader": "rock" })");
    CHECK_FALSE(ReadMaterialFile(folder / "E.material", material, error));
    CHECK(error.find("shader") != std::string::npos);

    WriteFile(folder / "F.material", R"({ "version": 2, "properties": { "Tint": [1, 1] } })");
    CHECK_FALSE(ReadMaterialFile(folder / "F.material", material, error));
    CHECK(error.find("Tint") != std::string::npos);

    WriteFile(folder / "G.material", R"({ "version": 2, "properties": { "Map": "T_Rock.png" } })");
    CHECK_FALSE(ReadMaterialFile(folder / "G.material", material, error));
    CHECK(error.find("GUID") != std::string::npos);
}

// ---- Mesh sidecars ----------------------------------------------------------------------------

TEST_CASE("Mesh sidecar: material assignments, written only when they change")
{
    TempFolder folder;
    const fs::path meta = folder / "SM_Rock.fbx.meta";
    std::string error;
    const Guid guid = Guid::Generate();
    REQUIRE(WriteMetaGuid(meta, guid, error));

    MetaMaterials materials;
    REQUIRE(ReadMetaMaterials(meta, materials, error));
    CHECK(materials.slots.empty());   // nothing assigned yet is fine

    const Guid rock = Guid::Generate();
    materials.slots["Rock"] = rock;
    materials.slots["Moss"] = Guid();
    bool changed = false;
    REQUIRE(WriteMetaMaterials(meta, materials, changed, error));
    CHECK(changed);
    const std::string text = ReadFile(meta);
    CHECK(text.find("\"Moss\" : \"\"") != std::string::npos);
    CHECK(text.find(rock.ToString()) != std::string::npos);

    Guid stillThere;
    REQUIRE(ReadMetaGuid(meta, stillThere, error) == MetaReadResult::Ok);
    CHECK(stillThere == guid);   // the GUID is untouched

    REQUIRE(WriteMetaMaterials(meta, materials, changed, error));
    CHECK_FALSE(changed);        // same content: the file isn't rewritten

    WriteFile(meta, R"({ "version": 1, "guid": ")" + guid.ToString() + R"(", "materials": { "Rock": "M_Rock" } })");
    CHECK_FALSE(ReadMetaMaterials(meta, materials, error));
    CHECK(error.find("Rock") != std::string::npos);
}

TEST_CASE("Asset database: hand edits to a sidecar are reported; the engine's own writes aren't")
{
    TempFolder folder;
    WriteFile(folder / "Assets/SM_Rock.fbx", "mesh");
    AssetDatabase database(folder / "Assets", folder / "Cache/AssetHashes.json");
    database.Refresh();
    for (int i = 0; i < 3; ++i)
        CHECK(database.Refresh().empty());   // the sidecar it just wrote is not an "edit"

    const Guid guid = database.FindByPath("SM_Rock.fbx")->guid;
    WriteFile(folder / "Assets/SM_Rock.fbx.meta",
        R"({ "version": 1, "guid": ")" + guid.ToString() + R"(", "materials": { "Rock": "" } })", 100);
    std::vector<AssetEvent> events = database.Refresh();
    auto more = database.Refresh();
    events.insert(events.end(), more.begin(), more.end());
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::SidecarChanged);
    CHECK(events[0].guid == guid);

    // A write the engine announces first is not reported.
    database.IgnoreNextSidecarChange("SM_Rock.fbx");
    WriteFile(folder / "Assets/SM_Rock.fbx.meta",
        R"({ "version": 1, "guid": ")" + guid.ToString() + R"(", "materials": { "Rock": "", "Moss": "" } })", 200);
    CHECK(database.Refresh().empty());
    CHECK(database.Refresh().empty());
}

// ---- Resolution -------------------------------------------------------------------------------

TEST_CASE("Materials: a slot renders with its assigned material, else the mesh file's colours")
{
    TempFolder folder;
    WriteFile(folder / "Assets/SM_Rock.fbx", "mesh");
    WriteFile(folder / "Assets/M_Rock.material", "{}");
    WriteFile(folder / "Assets/T_Rock_BC.png", "pixels");
    WriteFile(folder / "Assets/notes.txt", "hello");
    AssetDatabase database(folder / "Assets", folder / "Cache/AssetHashes.json");
    database.Refresh();
    const Guid rock = database.FindByPath("M_Rock.material")->guid;
    const Guid texture = database.FindByPath("T_Rock_BC.png")->guid;
    const Guid notes = database.FindByPath("notes.txt")->guid;

    MeshData mesh;
    SlotMaterial fileRock{ "Rock" };
    fileRock.baseColor = float3(0.2f);
    mesh.slots = { fileRock, SlotMaterial{ "Moss" }, SlotMaterial{ "Lichen" }, SlotMaterial{ "Dirt" } };

    std::unordered_map<Guid, MaterialAsset> materials;
    MaterialAsset rockMaterial;
    rockMaterial.Set("BaseColor", MaterialValue::MakeColor(float3(0.9f, 0.8f, 0.7f)));
    rockMaterial.Set("Emission", MaterialValue::MakeColor(float3(1.f)));
    rockMaterial.Set("EmissionStrength", MaterialValue::MakeFloat(2.f));
    rockMaterial.Set("BaseColorMap", MaterialValue::MakeTexture(texture));
    rockMaterial.Set("NormalMap", MaterialValue::MakeTexture(notes));   // wrong kind of asset
    materials[rock] = rockMaterial;

    MetaMaterials assignments;
    assignments.slots["Rock"] = rock;
    assignments.slots["Lichen"] = Guid::Generate();   // nothing has this GUID
    assignments.slots["Dirt"] = texture;              // a texture, not a material

    std::vector<std::string> warnings;
    const auto resolved = ResolveMaterials("SM_Rock.fbx", mesh, assignments, database, materials, warnings);
    REQUIRE(resolved.size() == 4);

    CHECK(resolved[0].material == "M_Rock.material");
    CHECK(resolved[0].shader == kStandardShader);
    CHECK(Near(resolved[0].values.at("BaseColor").number, float3(0.9f, 0.8f, 0.7f)));
    CHECK(resolved[0].values.at("EmissionStrength").number.x == doctest::Approx(2.f));   // (the shader multiplies)
    CHECK(resolved[0].textures.at("BaseColorMap") == "T_Rock_BC.png");
    CHECK(resolved[0].textures.count("NormalMap") == 0);
    CHECK(resolved[0].values.at("NormalMap").texture.IsNull());   // a broken reference is left empty

    CHECK(resolved[1].material.empty());                       // unassigned: the file's colours
    CHECK(resolved[2].material.empty());                       // broken assignments fall back too
    CHECK(resolved[3].material.empty());
    CHECK(resolved[1].shader == kStandardShader);               // as the Standard shader's values
    CHECK(Near(resolved[1].values.at("BaseColor").number, float3(0.8f)));
    CHECK(Near(resolved[0].values.at("BaseColor").number, float3(0.9f, 0.8f, 0.7f)));
    CHECK(Near(resolved[3].values.at("BaseColor").number, float3(0.8f)));
    CHECK(Near(FromSlotMaterial(fileRock).values.at("BaseColor").number, float3(0.2f)));

    CHECK(LogHas(warnings, "\"Lichen\": no asset has that GUID"));
    CHECK(LogHas(warnings, "\"Dirt\": T_Rock_BC.png is not a material"));
    CHECK(LogHas(warnings, "NormalMap notes.txt is not a texture"));
}

TEST_CASE("Material file: Surface (Opaque or Cutout) and Alpha Clip, read back; mistakes named")
{
    TempFolder folder;
    MaterialAsset material;
    CHECK(material.surface == SurfaceType::Opaque);
    material.surface = SurfaceType::Cutout;
    material.alphaClip = 0.3f;
    std::string error;
    REQUIRE(WriteMaterialFile(folder / "M_Leaf.material", material, error));
    CHECK(ReadFile(folder / "M_Leaf.material").find("\"surface\" : \"Cutout\"") != std::string::npos);
    MaterialAsset loaded;
    REQUIRE(ReadMaterialFile(folder / "M_Leaf.material", loaded, error));
    CHECK(loaded.surface == SurfaceType::Cutout);
    CHECK(loaded.alphaClip == doctest::Approx(0.3f));

    WriteFile(folder / "Old.material", R"({ "version": 2 })");   // before S4a: opaque
    REQUIRE(ReadMaterialFile(folder / "Old.material", loaded, error));
    CHECK(loaded.surface == SurfaceType::Opaque);
    WriteFile(folder / "Bad.material", R"({ "version": 2, "surface": "Glass" })");
    CHECK_FALSE(ReadMaterialFile(folder / "Bad.material", loaded, error));
    CHECK(error.find("surface") != std::string::npos);
}

TEST_CASE("Material file: Copies (Deform D3), 8 by default, read back and kept in range; mistakes named")
{
    TempFolder folder;
    MaterialAsset material;
    CHECK(material.copies == kDefaultDeformCopies);
    material.copies = 3;
    std::string error;
    REQUIRE(WriteMaterialFile(folder / "M_Grass.material", material, error));
    MaterialAsset loaded;
    REQUIRE(ReadMaterialFile(folder / "M_Grass.material", loaded, error));
    CHECK(loaded.copies == 3);

    WriteFile(folder / "Old.material", R"({ "version": 2 })");   // before D3: the default
    REQUIRE(ReadMaterialFile(folder / "Old.material", loaded, error));
    CHECK(loaded.copies == kDefaultDeformCopies);
    WriteFile(folder / "Many.material", R"({ "version": 2, "copies": 1000 })");
    REQUIRE(ReadMaterialFile(folder / "Many.material", loaded, error));
    CHECK(loaded.copies == kMaxDeformCopies);
    WriteFile(folder / "None.material", R"({ "version": 2, "copies": 0 })");
    REQUIRE(ReadMaterialFile(folder / "None.material", loaded, error));
    CHECK(loaded.copies == 1);
    WriteFile(folder / "Bad.material", R"({ "version": 2, "copies": "lots" })");
    CHECK_FALSE(ReadMaterialFile(folder / "Bad.material", loaded, error));
    CHECK(error.find("copies") != std::string::npos);
}

TEST_CASE("Material file: Per Instance (Deform D5), off by default, read back; written only when on; mistakes named")
{
    TempFolder folder;
    MaterialAsset material;
    CHECK_FALSE(material.perInstance);
    std::string error;
    REQUIRE(WriteMaterialFile(folder / "M_Water.material", material, error));
    std::string text;
    REQUIRE(ReadTextFile(folder / "M_Water.material", text));
    CHECK(text.find("perInstance") == std::string::npos);   // (files stay as they were until it's used)
    material.perInstance = true;
    REQUIRE(WriteMaterialFile(folder / "M_Water.material", material, error));
    MaterialAsset loaded;
    REQUIRE(ReadMaterialFile(folder / "M_Water.material", loaded, error));
    CHECK(loaded.perInstance);
    material.perInstance = false;   // (switched off again: the key goes)
    REQUIRE(WriteMaterialFile(folder / "M_Water.material", material, error));
    REQUIRE(ReadTextFile(folder / "M_Water.material", text));
    CHECK(text.find("perInstance") == std::string::npos);
    WriteFile(folder / "Bad.material", R"({ "version": 2, "perInstance": 1 })");
    CHECK_FALSE(ReadMaterialFile(folder / "Bad.material", loaded, error));
    CHECK(error.find("perInstance") != std::string::npos);
}

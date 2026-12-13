// RayEngine - tests: reading a pack's own material files (PackFiles), the asset database setting
// another engine's sidecars aside, and the Import Assistant's guesses taken from them.
// The files are shaped like the ones in a real pack (BK_AlchemistHouse, 2026-11-19).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "TestFiles.h"
#include "ImportMake.h"
#include "assets/ImportGuess.h"
#include "assets/PackFiles.h"
#include "assets/SurfaceShaders.h"
#include "project/AssetDatabase.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"

#include <algorithm>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    const char* kGuidAlbedo = "41785ef0e470fdc4b8fbc03640ab7f0f";
    const char* kGuidNormal = "073dd4376ae550442a3c384502f118a1";
    const char* kGuidMask = "8bb8e869f9b8b924eaf44db3bc20010c";
    const char* kGuidSpare = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const char* kGuidMaterial = "5910adade18035d4481ceec7c84944c8";
    const char* kGuidUnused = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    const char* kGuidMesh = "c16addfd294c3ab469a2b11587c7e604";

    std::string Sidecar(const std::string& guid, const std::string& extra = "")
    {
        return "fileFormatVersion: 2\nguid: " + guid + "\ntimeCreated: 1518769214\nlicenseType: Store\n" + extra;
    }

    std::string Material(const std::string& name, const std::string& albedo, const std::string& normal, const std::string& mask,
        const std::string& more = "")
    {
        auto tex = [](const char* key, const std::string& guid) {
            return std::string("    - ") + key + ":\n        m_Texture: "
                + (guid.empty() ? std::string("{fileID: 0}") : "{fileID: 2800000, guid: " + guid + ", type: 3}")
                + "\n        m_Scale: {x: 1, y: 1}\n        m_Offset: {x: 0, y: 0}\n";
        };
        return "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!21 &2100000\nMaterial:\n  serializedVersion: 6\n"
               "  m_Name: " + name + "\n  m_Shader: {fileID: 4800000, guid: 6e4ae4064600d784cac1e41a9e6f2e59, type: 3}\n"
               "  m_SavedProperties:\n    serializedVersion: 3\n    m_TexEnvs:\n"
            + tex("_AnisotropyMap", "") + tex("_BaseColorMap", albedo) + tex("_BumpMap", normal) + tex("_EmissiveColorMap", "")
            + tex("_MainTex", albedo) + tex("_MaskMap", mask) + tex("_NormalMap", normal)
            + "    m_Floats:\n    - _AlphaCutoff: 0.5\n    - _AlphaCutoffEnable: 0\n    - _Metallic: 1\n    - _NormalScale: 1\n"
              "    - _Smoothness: 0.5\n    - _SurfaceType: 0\n" + more
            + "    m_Colors:\n    - _BaseColor: {r: 1, g: 1, b: 1, a: 1}\n    - _Color: {r: 1, g: 1, b: 1, a: 1}\n";
    }

    std::string Prefab(const std::string& mesh, const std::vector<std::string>& materials)
    {
        std::string list;
        for (const std::string& m : materials)
            list += "  - {fileID: 2100000, guid: " + m + ", type: 2}\n";
        return "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!1 &1001\nGameObject:\n  m_Name: Door\n"
               "--- !u!33 &3301\nMeshFilter:\n  m_GameObject: {fileID: 1001}\n  m_Mesh: {fileID: 4300000, guid: " + mesh + ", type: 3}\n"
               "--- !u!23 &2301\nMeshRenderer:\n  m_GameObject: {fileID: 1001}\n  m_Enabled: 1\n  m_Materials:\n" + list
            + "  m_StaticBatchInfo:\n    firstSubMesh: 0\n";
    }
}

TEST_CASE("Pack files: a material file's textures, numbers and colours")
{
    const PackMaterialText m = ParsePackMaterial(Material("Alambic02", kGuidAlbedo, kGuidNormal, kGuidMask));
    CHECK(m.name == "Alambic02");
    const auto has = [&](const char* key, const char* guid) {
        return std::find(m.textures.begin(), m.textures.end(), std::make_pair(std::string(key), std::string(guid))) != m.textures.end();
    };
    CHECK(has("_BaseColorMap", kGuidAlbedo));
    CHECK(has("_MaskMap", kGuidMask));
    CHECK(has("_NormalMap", kGuidNormal));
    CHECK(m.textures.size() == 5);   // empty slots ({fileID: 0}) left out
    CHECK(m.floats.at("_Metallic") == 1.f);
    CHECK(m.colors.at("_BaseColor").x == 1.f);
}

TEST_CASE("Pack files: a prefab's meshes and their materials; built-in materials and nesting")
{
    PackPrefabText p = ParsePackPrefab(Prefab(kGuidMesh, { kGuidMaterial, "0000000000000000f000000000000000" }));
    REQUIRE(p.renderers.size() == 1);
    CHECK(p.renderers[0].meshGuid == kGuidMesh);
    REQUIRE(p.renderers[0].materialGuids.size() == 2);
    CHECK(p.renderers[0].materialGuids[0] == kGuidMaterial);
    CHECK(p.renderers[0].materialGuids[1].empty());   // the engine's own default material
    CHECK_FALSE(p.nested);

    p = ParsePackPrefab("%YAML 1.1\n--- !u!1001 &100\nPrefabInstance:\n  m_ObjectHideFlags: 0\n");
    CHECK(p.nested);
    CHECK(p.renderers.empty());
}

TEST_CASE("Pack files: a sidecar's guid and material remaps")
{
    PackSidecarText s = ParsePackSidecar(Sidecar(kGuidMesh,
        "ModelImporter:\n  serializedVersion: 19\n  fileIDToRecycleName:\n    100000: //RootNode\n    2300000: //RootNode\n"
        "    4300000: Object008\n  materials:\n    importMaterials: 0\n"));
    CHECK(s.guid == kGuidMesh);
    CHECK(s.materialRemaps.empty());

    s = ParsePackSidecar(Sidecar(kGuidMesh,
        "ModelImporter:\n  serializedVersion: 21\n  internalIDToNameTable:\n  - first:\n      43: 1\n    second: A\n  - first:\n"
        "      43: 2\n    second: B\n  externalObjects:\n  - first:\n      type: UnityEngine:Material\n      assembly: UnityEngine.CoreModule\n"
        "      name: Material #27\n    second: {fileID: 2100000, guid: " + std::string(kGuidMaterial) + ", type: 2}\n  materials:\n"));
    REQUIRE(s.materialRemaps.size() == 1);
    CHECK(s.materialRemaps[0].first == "Material #27");
    CHECK(s.materialRemaps[0].second == kGuidMaterial);
}

TEST_CASE("Import guesses: a pack's own materials and prefabs decide, marked sure")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    // Two sidecar states: already set aside (.meta~) and not yet (.meta).
    auto file = [&](const std::string& path, const std::string& content, const std::string& guid, bool aside) {
        WriteFile(assets / path, content);
        WriteFile(assets / (path + (aside ? ".meta~" : ".meta")), Sidecar(guid));
    };
    file("P/Textures/Alambic02_d.png", "x", kGuidAlbedo, true);
    file("P/Textures/Alambic02_n.png", "x", kGuidNormal, true);
    file("P/Textures/Alambic02_MaskMap 1.png", "x", kGuidMask, false);
    file("P/Textures/Lightmap-0_comp_light.exr", "x", kGuidSpare, true);
    file("P/Materials/Alambic02.mat", Material("Alambic02", kGuidAlbedo, kGuidNormal, kGuidMask,
                                          "    - _Mode: 0\n"), kGuidMaterial, true);
    file("P/Materials/Spare.mat", Material("Spare", kGuidSpare, "", "", "    - _AlphaCutoffEnable: 1\n"), kGuidUnused, true);
    file("P/Models/Alambic.FBX", "x", kGuidMesh, true);
    WriteFile(assets / "P/Prefabs/Alambic.prefab", Prefab(kGuidMesh, { kGuidMaterial }));

    const PackFiles pack = ReadPackFiles(assets, "P");
    REQUIRE(pack.materials.size() == 2);
    REQUIRE(pack.meshes.size() == 1);
    CHECK(pack.meshes[0].mesh == "P/Models/Alambic.FBX");
    CHECK(pack.meshes[0].materials == std::vector<std::string>{ "P/Materials/Alambic02.mat" });
    CHECK(pack.sidecars.size() == 7);

    std::vector<TextureInput> textures;
    for (const char* t : { "P/Textures/Alambic02_d.png", "P/Textures/Alambic02_n.png", "P/Textures/Alambic02_MaskMap 1.png",
             "P/Textures/Lightmap-0_comp_light.exr" })
        textures.push_back({ t, 1024, 1024, {} });
    MeshFacts mesh;
    mesh.path = "P/Models/Alambic.FBX";
    mesh.slots = { "Material #27" };   // a name that matches nothing
    const ImportGuesses guesses = GuessImport(textures, { mesh }, pack);

    REQUIRE(guesses.materials.size() == 2);
    const MaterialGuess& m = guesses.materials[0];
    CHECK(m.name == "Alambic02");
    CHECK(m.make);
    CHECK(m.source == "P/Materials/Alambic02.mat");
    auto slot = [&](const MaterialGuess& material, const char* property) -> const SlotGuess* {
        for (const SlotGuess& s : material.slots)
            if (s.property == property)
                return &s;
        return nullptr;
    };
    REQUIRE(slot(m, "BaseColorMap"));
    CHECK(slot(m, "BaseColorMap")->texture == "P/Textures/Alambic02_d.png");
    CHECK(slot(m, "BaseColorMap")->confidence == ImportConfidence::Sure);
    REQUIRE(slot(m, "RoughnessMap"));
    CHECK(slot(m, "RoughnessMap")->texture == "P/Textures/Alambic02_MaskMap 1.png");
    CHECK(slot(m, "RoughnessMap")->channel == 3);   // a Mask Map's smoothness, in alpha, inverted
    CHECK(slot(m, "RoughnessMap")->invert);
    CHECK(slot(m, "MetallicMap")->channel == 0);
    CHECK(slot(m, "NormalMap")->texture == "P/Textures/Alambic02_n.png");
    CHECK_FALSE(m.values.count("Metallic"));   // the map gives it

    const MaterialGuess& spare = guesses.materials[1];
    CHECK(spare.make);          // made though no prefab uses it (a variant)
    CHECK(spare.cutout);
    CHECK(spare.values.at("Metallic").number.x == 1.f);
    CHECK(spare.values.at("Roughness").number.x == doctest::Approx(0.5f));

    REQUIRE(guesses.prefabs.size() == 1);
    REQUIRE(guesses.prefabs[0].materials.size() == 1);
    CHECK(guesses.prefabs[0].materials[0].material == m.key);
    CHECK(guesses.prefabs[0].materials[0].confidence == ImportConfidence::Sure);

    // A texture a material file uses isn't offered to Tidy.
    const auto unused = std::find_if(guesses.unused.begin(), guesses.unused.end(),
        [](const UnusedTexture& u) { return u.path == "P/Textures/Alambic02_d.png"; });
    CHECK(unused == guesses.unused.end());

    // Tidy: the pack's material files, prefabs and sidecars, ticked.
    const std::vector<std::string> files = ListPackFiles(assets, "P");
    CHECK(std::none_of(files.begin(), files.end(), [](const std::string& f) { return f.back() == '~'; }));
    const std::vector<TidyItem> items = TidyItems(files, guesses.unused, {}, pack.sidecars);
    auto offered = [&](const std::string& path) {
        return std::any_of(items.begin(), items.end(), [&](const TidyItem& i) {
            return i.path == path && i.group == TidyGroup::OtherEngines && i.ticked;
        });
    };
    CHECK(offered("P/Materials/Alambic02.mat"));
    CHECK(offered("P/Prefabs/Alambic.prefab"));
    CHECK(offered("P/Textures/Alambic02_d.png.meta~"));
    CHECK(offered("P/Textures/Alambic02_MaskMap 1.png.meta"));
}

TEST_CASE("Import guesses: a pack material's tint is made linear; see-through ones go Transparent")
{
    PackFiles pack;
    PackMaterial pm;
    pm.path = "P/Glass.mat";
    pm.name = "Glass";
    pm.colors["_BaseColor"] = donut::math::float4(0.5f, 1.f, 1.f, 1.f);
    pm.floats["_SurfaceType"] = 1.f;
    pack.materials.push_back(pm);
    const ImportGuesses guesses = GuessImport({}, {}, pack);
    REQUIRE(guesses.materials.size() == 1);
    const MaterialGuess& m = guesses.materials[0];
    CHECK(m.values.at("BaseColor").number.x == doctest::Approx(0.214f).epsilon(0.01));
    CHECK(m.shader == kTransparentShader);
    CHECK(m.make);   // no meshes: a material pack, all made
}

TEST_CASE("Import guesses: a prefab list that doesn't fit is a guess; a slot name the pack always fills the same way helps the rest")
{
    PackFiles pack;
    for (const char* name : { "Plaster", "Wood" })
    {
        PackMaterial pm;
        pm.path = std::string("P/") + name + ".mat";
        pm.name = name;
        pack.materials.push_back(pm);
    }
    PackMeshSlots wall;   // fits: sure, and teaches "Material #27" = Wood
    wall.mesh = "P/Wall.fbx";
    wall.prefab = "P/Wall.prefab";
    wall.materials = { "P/Plaster.mat", "P/Wood.mat" };
    PackMeshSlots beam;   // one material short: a guess
    beam.mesh = "P/Beam.fbx";
    beam.prefab = "P/Beam.prefab";
    beam.materials = { "P/Wood.mat" };
    pack.meshes = { wall, beam };

    MeshFacts wallMesh, beamMesh, pillarMesh;
    wallMesh.path = "P/Wall.fbx";
    wallMesh.slots = { "Material #26", "Material #27" };
    beamMesh.path = "P/Beam.fbx";
    beamMesh.slots = { "Material #27", "Material #99" };
    pillarMesh.path = "P/Pillar.fbx";   // no prefab uses it
    pillarMesh.slots = { "Material #27" };
    const ImportGuesses g = GuessImport({}, { wallMesh, beamMesh, pillarMesh }, pack);
    REQUIRE(g.prefabs.size() == 3);
    CHECK(g.prefabs[0].materials[1].material == "Wood");
    CHECK(g.prefabs[0].materials[1].confidence == ImportConfidence::Sure);
    CHECK(g.prefabs[1].materials[0].material == "Wood");
    CHECK(g.prefabs[1].materials[0].confidence == ImportConfidence::Guess);
    CHECK(g.prefabs[2].materials[0].material == "Wood");
    CHECK(g.prefabs[2].materials[0].confidence == ImportConfidence::Guess);
    CHECK(g.prefabs[2].materials[0].why.find("everywhere else") != std::string::npos);
}

TEST_CASE("Import guesses: a pack material whose file names a missing texture gets the one named for it")
{
    // The pack's Door.mat names a Mask Map that was deleted; "Door_MaskMap 1.png" (a copy, renumbered) is there.
    PackFiles pack;
    PackMaterial pm;
    pm.path = "P/Door.mat";
    pm.name = "Door";
    pm.textures = { { "_BaseColorMap", "P/Door_d.png" } };
    pm.missing = { "_MaskMap", "_MetallicGlossMap" };
    pm.floats["_Metallic"] = 1.f;
    pack.materials.push_back(pm);
    std::vector<TextureInput> textures = { { "P/Door_d.png", 512, 512, {} }, { "P/Door_MaskMap 1.png", 512, 512, {} },
        { "P/Window_MaskMap.png", 512, 512, {} } };
    const ImportGuesses g = GuessImport(textures, {}, pack);
    REQUIRE(g.materials.size() == 1);
    const MaterialGuess& m = g.materials[0];
    const auto slot = std::find_if(m.slots.begin(), m.slots.end(), [](const SlotGuess& s) { return s.property == "RoughnessMap"; });
    REQUIRE(slot != m.slots.end());
    CHECK(slot->texture == "P/Door_MaskMap 1.png");
    CHECK(slot->channel == 3);
    CHECK(slot->invert);
    CHECK(slot->confidence == ImportConfidence::Guess);
    CHECK_FALSE(m.values.count("Metallic"));   // the map stands in for the number
    CHECK(std::none_of(m.slots.begin(), m.slots.end(), [](const SlotGuess& s) { return s.texture == "P/Window_MaskMap.png"; }));
}

TEST_CASE("Import guesses: a texture named for the pack material, unused, beats the shared one its file names")
{
    // The pack's WoodRough03.mat uses Wood01.png (shared, tinted); WoodRough03.png and _n sit unused.
    PackFiles pack;
    PackMaterial pm;
    pm.path = "P/WoodRough03.mat";
    pm.name = "WoodRough03";
    pm.textures = { { "_BaseColorMap", "P/Wood01.png" }, { "_NormalMap", "P/Wood01_n.png" }, { "_MaskMap", "P/WoodRough03_MaskMap.png" } };
    pm.colors["_BaseColor"] = donut::math::float4(0.66f, 0.52f, 0.45f, 1.f);
    PackMaterial shared;   // another wood that really does use Wood01
    shared.path = "P/WoodOrn01.mat";
    shared.name = "WoodOrn01";
    shared.textures = { { "_BaseColorMap", "P/Wood01.png" } };
    pack.materials = { pm, shared };
    std::vector<TextureInput> textures;
    for (const char* t : { "P/Wood01.png", "P/Wood01_n.png", "P/WoodRough03_MaskMap.png", "P/WoodRough03_n.png" })
        textures.push_back({ t, 512, 512, {} });
    TextureInput own{ "P/WoodRough03.png", 512, 512, {} };
    own.look.known = true;   // coloured: a base colour by its look
    textures.push_back(own);
    const ImportGuesses g = GuessImport(textures, {}, pack);
    REQUIRE(g.materials.size() == 2);
    auto texture = [](const MaterialGuess& m, const char* property) {
        for (const SlotGuess& s : m.slots)
            if (s.property == property)
                return s;
        return SlotGuess{};
    };
    CHECK(texture(g.materials[0], "BaseColorMap").texture == "P/WoodRough03.png");
    CHECK(texture(g.materials[0], "BaseColorMap").confidence == ImportConfidence::Guess);
    CHECK(texture(g.materials[0], "BaseColorMap").why.find("Wood01.png") != std::string::npos);
    CHECK(texture(g.materials[0], "NormalMap").texture == "P/WoodRough03_n.png");
    CHECK_FALSE(g.materials[0].values.count("BaseColor"));   // the tint was for Wood01
    CHECK(texture(g.materials[1], "BaseColorMap").texture == "P/Wood01.png");   // no texture of its own: unchanged
}

TEST_CASE("Import guesses: a cut-out pack material named for glass stays Standard (a label, not glass)")
{
    PackFiles pack;
    PackMaterial sticker;
    sticker.path = "P/BottleSticker01.mat";
    sticker.name = "BottleSticker01";
    sticker.floats["_AlphaCutoffEnable"] = 1.f;
    pack.materials.push_back(sticker);
    const ImportGuesses g = GuessImport({}, {}, pack);
    REQUIRE(g.materials.size() == 1);
    CHECK(g.materials[0].cutout);
    CHECK(g.materials[0].shader == kStandardShader);
}

TEST_CASE("Import guesses: clipping left on with an opaque picture is opaque; with clear pixels, cut out")
{
    // (2026-11-20: an opaque horse skull came in as Cutout, "sure".)
    PackFiles pack;
    PackMaterial skull;
    skull.path = "P/M_HorseSkull.mat";
    skull.name = "M_HorseSkull";
    skull.textures = { { "_BaseColorMap", "P/T_HorseSkull_BC.png" } };
    skull.floats["_AlphaCutoffEnable"] = 1.f;
    skull.floats["_AlphaCutoff"] = 0.5f;
    pack.materials.push_back(skull);
    CHECK(PackMaterialAsksCutout(skull));
    CHECK(PackBaseColorTexture(skull) == "P/T_HorseSkull_BC.png");

    TextureInput picture;
    picture.path = "P/T_HorseSkull_BC.png";
    picture.look.known = true;
    picture.look.lowestAlpha = 255;
    ImportGuesses g = GuessImport({ picture }, {}, pack);
    REQUIRE(g.materials.size() == 1);
    CHECK_FALSE(g.materials[0].cutout);
    CHECK(g.materials[0].shaderWhy.find("nothing see-through") != std::string::npos);

    picture.look.lowestAlpha = 0;   // a leaf's gaps
    g = GuessImport({ picture }, {}, pack);
    CHECK(g.materials[0].cutout);
    CHECK(g.materials[0].alphaClip == doctest::Approx(0.5f));

    picture.look.lowestAlpha = 200;   // faintly see-through, above the clip: nothing removed
    g = GuessImport({ picture }, {}, pack);
    CHECK_FALSE(g.materials[0].cutout);
}

TEST_CASE("Pack files: which object of a mesh file a prefab draws, named by the file's sidecar")
{
    // Newer sidecars' table, and the older one.
    const PackSidecarText newer = ParsePackSidecar(R"(fileFormatVersion: 2
guid: 6f1d
ModelImporter:
  internalIDToNameTable:
  - first:
      43: -2934017718237123
    second: SM_ArchHalf_01a
  - first:
      43: 5521380011
    second: SM_Pillar_02
  externalObjects: {}
)");
    CHECK(newer.meshNames.at("-2934017718237123") == "SM_ArchHalf_01a");
    CHECK(newer.meshNames.at("5521380011") == "SM_Pillar_02");
    const PackSidecarText older = ParsePackSidecar(R"(guid: 77aa
ModelImporter:
  fileIDToRecycleName:
    100000: //RootNode
    4300000: SM_Rock_A
    4300002: SM_Rock_B
)");
    CHECK(older.meshNames.size() == 2);
    CHECK(older.meshNames.at("4300002") == "SM_Rock_B");

    const PackPrefabText prefab = ParsePackPrefab(R"(--- !u!33 &331
MeshFilter:
  m_GameObject: {fileID: 11}
  m_Mesh: {fileID: -2934017718237123, guid: 6f1d0000000000000000000000000001, type: 3}
--- !u!23 &231
MeshRenderer:
  m_GameObject: {fileID: 11}
  m_Materials:
  - {fileID: 2100000, guid: 6f1d0000000000000000000000000002, type: 2}
)");
    REQUIRE(prefab.renderers.size() == 1);
    CHECK(prefab.renderers[0].meshFileId == "-2934017718237123");

    // Two prefabs drawing two objects of one file: split; their materials line up with each object.
    PackFiles pack;
    pack.objects.push_back({ "P/Blockout.fbx", "P/SM_ArchHalf_01a.prefab", "1", "SM_ArchHalf_01a", { "P/M_Stone.mat" } });
    CHECK_FALSE(PackSplitsMesh(pack, "P/Blockout.fbx"));
    pack.objects.push_back({ "P/Blockout.fbx", "P/SM_Pillar_02.prefab", "2", "", { "P/M_Moss.mat" } });   // (no table: by its name)
    CHECK(PackSplitsMesh(pack, "P/Blockout.fbx"));
    PackMaterial stone;
    stone.path = "P/M_Stone.mat";
    stone.name = "M_Stone";
    PackMaterial moss;
    moss.path = "P/M_Moss.mat";
    moss.name = "M_Moss";
    pack.materials = { stone, moss };
    MeshFacts file;
    file.path = "P/Blockout.fbx";
    file.split = true;
    MeshFacts arch;
    arch.path = "P/Blockout.fbx>SM_ArchHalf_01a";
    arch.slots = { "Stone" };
    MeshFacts pillar;
    pillar.path = "P/Blockout.fbx>SM_Pillar_02";
    pillar.slots = { "Lambert1" };
    const ImportGuesses guesses = GuessImport({}, { file, arch, pillar }, pack);
    REQUIRE(guesses.prefabs.size() == 2);
    CHECK(guesses.prefabs[0].name == "ArchHalf_01a");   // (the usual SM_ dropped, as for any mesh)
    REQUIRE(guesses.prefabs[0].materials.size() == 1);
    CHECK(guesses.prefabs[0].materials[0].confidence == ImportConfidence::Sure);
    CHECK(guesses.prefabs[1].materials[0].why.find("SM_Pillar_02") != std::string::npos);
}

TEST_CASE("Import guesses: objects sharing one slot name get each its own prefab's material, not the file's remap (the author's desk)")
{
    // A desk and its knob, one file, both with the slot "Material 001"; the file's sidecar remaps that name to
    // wood, the knob's prefab draws it in metal.
    PackFiles pack;
    pack.objects.push_back({ "P/Desk.fbx", "P/Desk.prefab", "1", "Desk", { "P/M_Wood.mat" } });
    pack.objects.push_back({ "P/Desk.fbx", "P/Knob.prefab", "2", "Knob", { "P/M_Metal.mat" } });
    PackMaterial wood, metal;
    wood.path = "P/M_Wood.mat";
    wood.name = "M_Wood";
    metal.path = "P/M_Metal.mat";
    metal.name = "M_Metal";
    pack.materials = { wood, metal };
    PackMeshSlots remap;
    remap.mesh = "P/Desk.fbx>Knob";
    remap.bySlotName["Material 001"] = "P/M_Wood.mat";
    pack.meshes.push_back(remap);
    MeshFacts file;
    file.path = "P/Desk.fbx";
    file.split = true;
    MeshFacts desk, knob;
    desk.path = "P/Desk.fbx>Desk";
    desk.slots = { "Material 001" };
    knob.path = "P/Desk.fbx>Knob";
    knob.slots = { "Material 001" };
    const ImportGuesses guesses = GuessImport({}, { file, desk, knob }, pack);
    REQUIRE(guesses.prefabs.size() == 2);
    for (const PrefabGuess& p : guesses.prefabs)
    {
        REQUIRE(p.materials.size() == 1);
        CHECK(p.materials[0].material == (p.name == "Knob" ? std::string("M_Metal") : std::string("M_Wood")));
    }
}

// RayEngine - tests: files from packs made for another engine (their sidecars set aside, their
// prefabs kept as plain files) and a mesh's Pivot import setting.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "TestFiles.h"
#include "assets/MeshData.h"
#include "project/AssetDatabase.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"
#include "project/Guid.h"

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    std::string OtherEngineSidecar(const std::string& guid)
    {
        return "fileFormatVersion: 2\nguid: " + guid + "\ntimeCreated: 1518769214\nlicenseType: Store\n";
    }
    const char* kGuidA = "41785ef0e470fdc4b8fbc03640ab7f0f";
    const char* kGuidB = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const char* kGuidC = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
}

TEST_CASE("Assets: another engine's sidecars are set aside, its prefabs registered as plain files")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "Pack/T_Rock.png", "pixels");
    WriteFile(assets / "Pack/T_Rock.png.meta", OtherEngineSidecar(kGuidA));
    WriteFile(assets / "Pack/Rock.prefab", "%YAML 1.1\n--- !u!1 &1\nGameObject:\n  m_Name: Rock\n");
    WriteFile(assets / "Pack/Rock.prefab.meta", OtherEngineSidecar(kGuidB));
    WriteFile(assets / "Pack.meta", OtherEngineSidecar(kGuidC));   // a folder's sidecar

    AssetDatabase database(assets, folder / "Cache/AssetHashes.json");
    database.Refresh();
    database.Refresh();
    CHECK(database.TakeWarnings().empty());   // (every asset of such a pack used to be skipped)
    REQUIRE(database.FindByPath("Pack/T_Rock.png"));
    REQUIRE(database.FindByPath("Pack/Rock.prefab"));
    CHECK(database.FindByPath("Pack/Rock.prefab")->type == AssetType::Other);
    CHECK(fs::exists(assets / "Pack/T_Rock.png.meta~"));
    Guid guid;
    std::string error;
    CHECK(ReadMetaGuid(assets / "Pack/T_Rock.png.meta", guid, error) == MetaReadResult::Ok);
    CHECK(IsOtherEngineSidecar(assets / "Pack/T_Rock.png.meta~"));
}

TEST_CASE("Assets: copying a pack in sets aside its own sidecars, folder ones too, never rewriting them")
{
    TempFolder folder;
    const fs::path outside = folder / "Download/Kit";
    WriteFile(outside / "Textures/T_Rock.png", "pixels");
    WriteFile(outside / "Textures/T_Rock.png.meta", OtherEngineSidecar(kGuidA));
    WriteFile(outside / "Textures.meta", OtherEngineSidecar(kGuidC));
    const fs::path assets = folder / "Assets";
    fs::create_directories(assets / "Packages");
    std::string copy, error;
    REQUIRE(CopyIntoAssets(assets, outside, "Packages", copy, error));
    CHECK(copy == "Packages/Kit");
    CHECK_FALSE(fs::exists(assets / "Packages/Kit/Textures/T_Rock.png.meta"));
    std::string text;
    REQUIRE(ReadTextFile(assets / "Packages/Kit/Textures/T_Rock.png.meta~", text));
    CHECK(text.find(kGuidA) != std::string::npos);   // kept as it was
    CHECK(fs::exists(assets / "Packages/Kit/Textures.meta~"));
}

TEST_CASE("Mesh import: Pivot at the bottom centre, in the sidecar and on the mesh")
{
    TempFolder folder;
    const fs::path mesh = folder / "Assets/Environment/SM_Statue.fbx";
    WriteFile(mesh, "mesh");
    std::string error;
    REQUIRE(WriteMetaGuid(MetaPathFor(mesh), Guid::Generate(), error));
    MeshImportSettings settings;
    REQUIRE(ReadMetaMeshImport(MetaPathFor(mesh), settings, error));
    CHECK(settings.IsDefault());
    settings.pivotBottomCentre = true;
    bool changed = false;
    REQUIRE(WriteMetaMeshImport(MetaPathFor(mesh), settings, changed, error));
    CHECK(changed);
    MeshImportSettings back;
    REQUIRE(ReadMetaMeshImport(MetaPathFor(mesh), back, error));
    CHECK(back.pivotBottomCentre);
    Guid guid;
    CHECK(ReadMetaGuid(MetaPathFor(mesh), guid, error) == MetaReadResult::Ok);   // its other fields kept

    // A statue modelled around its middle, 2 m tall, off to one side.
    MeshData statue;
    statue.positions = { { 3.f, -1.f, 1.f }, { 5.f, 1.f, 3.f }, { 4.f, 0.f, 2.f } };
    statue.indices = { 0, 1, 2 };
    statue.bounds = donut::math::box3(donut::math::float3(3.f, -1.f, 1.f), donut::math::float3(5.f, 1.f, 3.f));
    CHECK(MovePivotToBottomCentre(statue));
    CHECK(statue.bounds.m_mins.y == 0.f);
    CHECK(statue.bounds.center().x == 0.f);
    CHECK(statue.bounds.center().z == 0.f);
    CHECK(statue.positions[0].y == 0.f);
    CHECK_FALSE(MovePivotToBottomCentre(statue));   // already there
}

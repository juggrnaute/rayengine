// RayEngine - an Import Assistant run left half way (ImportState.h): written, read back, found.

#include <doctest/doctest.h>
#include "ImportState.h"
#include "project/AssetMeta.h"

#include <filesystem>

using namespace ray;
namespace fs = std::filesystem;

TEST_CASE("Import state: written in the pack's folder, read back as it was, found, removed")
{
    const fs::path root = fs::temp_directory_path() / ("rayengine-importstate-" + Guid::Generate().ToString());
    fs::create_directories(root / "Packages" / "Ruins Kit");
    fs::create_directories(root / "Packages" / "Other");

    ImportState state;
    state.source.assetName = "Ruins Kit";
    state.source.author = "Moss & Stone";
    state.copiedIn = true;
    state.materialPrefix = "M_";
    state.layout = false;
    state.drafts.push_back({ DraftKind::Material, "M_Wood", "Packages/Ruins Kit/Materials/M_Wood.material", Guid::Generate() });
    state.drafts.push_back({ DraftKind::Prefab, "Crate", "Packages/Ruins Kit/Prefabs/Crate.prefab", Guid::Generate() });
    state.sidecarsBefore["Packages/Ruins Kit/crate.fbx.meta"] = "{ \"guid\": \"x\" }\n";
    state.showroom = "Packages/Ruins Kit/Import Preview.scene";
    state.previousScene = "Scenes/Main.scene";
    state.reviewed = { state.drafts[0].guid.ToString() };
    state.leftOut = { state.drafts[1].guid.ToString() };
    state.pivots["Crate"] = true;
    state.tidy["Packages/Ruins Kit/crate.mat"] = false;
    state.setTexelDensity = true;
    state.texelTarget = 512.f;
    state.resizeFiles = true;
    state.splitChosen = { "Packages/Ruins Kit/Blockout.fbx" };
    state.partsChosen = { "Packages/Ruins Kit/Desk.fbx" };
    state.textureSizes["Packages/Ruins Kit/T_Crate.png"] = 1024;

    std::string error;
    REQUIRE(WriteImportState(root, "Packages/Ruins Kit", state, error));
    ImportState back;
    REQUIRE(ReadImportState(root, "Packages/Ruins Kit", back, error));
    CHECK(back == state);

    // Found where it is (and only there); `~` keeps it out of the pack's files.
    CHECK(FindImportStates(root) == std::vector<std::string>{ "Packages/Ruins Kit" });
    CHECK_FALSE(ReadImportState(root, "Packages/Other", back, error));

    RemoveImportState(root, "Packages/Ruins Kit");
    CHECK(FindImportStates(root).empty());
    std::error_code ec;
    fs::remove_all(root, ec);
}

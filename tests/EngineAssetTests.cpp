// RayEngine - tests: the engine's own assets (the cube and sphere meshes in assets/meshes, every
// project's database listing them under "Engine:/", read-only).

#include "assets/StarterCube.h"
#include "project/AssetDatabase.h"
#include "TestFiles.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace ray;
using ray::test::TempFolder;

TEST_CASE("Engine assets: the committed cube and sphere are what the engine makes (RAY_UPDATE_GENERATED=1 rewrites them)")
{
    const std::pair<const char*, std::string> files[] = {
        { "meshes/Cube.fbx", StarterCubeFbx() },
        { "meshes/Sphere.fbx", SampleSphereFbx(true) },
        { "meshes/Plane.fbx", PlaneFbx() },
    };
    REQUIRE(EngineAssets().size() == 3);
    for (const auto& [name, made] : files)
    {
        CAPTURE(name);
        const std::filesystem::path path = std::filesystem::path(RAY_SOURCE_DIR) / "assets" / name;
        const char* update = std::getenv("RAY_UPDATE_GENERATED");
        if (update && std::string(update) == "1")
        {
            std::ofstream out(path, std::ios::binary);
            out << made;
        }
        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        INFO("assets/" << name << " is out of date: run the tests with RAY_UPDATE_GENERATED=1");
        CHECK(text.str() == made);
    }
}

TEST_CASE("Engine assets: every project's database lists them, by their fixed GUIDs, files in the engine's folder")
{
    TempFolder project;
    std::filesystem::create_directories(project.Path() / "Assets");
    AssetDatabase database(project.Path() / "Assets", project.Path() / "hashes.json");
    database.Refresh();
    for (const Guid& guid : { EngineCubeMesh(), EngineSphereMesh(), EnginePlaneMesh() })
    {
        const AssetRecord* record = database.Find(guid);
        REQUIRE(record);
        CHECK(record->type == AssetType::Mesh);
        CHECK(IsEngineAssetPath(record->path));
        CHECK(record->contentHash != 0);
        CHECK(std::filesystem::exists(AssetFile(project.Path() / "Assets", *record)));
        CHECK(AssetFile(project.Path() / "Assets", *record).parent_path() == EngineAssetsFolder() / "meshes");
        CHECK(database.FindByPath(record->path) == record);
    }
    CHECK(database.FindByPath("Engine:/Sphere.fbx"));
    // Nothing written beside them (no sidecars: they're the engine's).
    CHECK_FALSE(std::filesystem::exists(EngineAssetsFolder() / "meshes" / "Cube.fbx.meta"));
    // A project's own asset is under Assets/, as always.
    AssetRecord own;
    own.path = "Models/Rock.fbx";
    CHECK(AssetFile(project.Path() / "Assets", own) == project.Path() / "Assets" / "Models" / "Rock.fbx");
}

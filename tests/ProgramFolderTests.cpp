// RayEngine - where the program is, whatever folder it was started from.
// Copyright (c) 2026 RayEngine contributors.

#include "BuildPaths.h"
#include "ProgramFolder.h"
#include "TestFiles.h"

#include <doctest/doctest.h>

using namespace ray;
namespace fs = std::filesystem;

TEST_CASE("Program folder: the program's own file, whatever the working folder is")
{
    const fs::path program = ProgramPath();
    CHECK(program.is_absolute());
    CHECK(fs::is_regular_file(program));
    CHECK(program.stem() == "RayEngineTests");
    CHECK(ProgramFolder() == program.parent_path());

    const fs::path before = fs::current_path();
    fs::current_path(fs::temp_directory_path());
    const fs::path elsewhere = ProgramPath();
    fs::current_path(before);
    CHECK(elsewhere == program);
}

TEST_CASE("Program folder: what comes with the program, beside it, or in a Mac app's Resources")
{
    CHECK(ResourceFolderOf("/Games/Forest/Forest") == fs::path("/Games/Forest"));
    CHECK(AppBundleOf("/Games/Forest/Forest").empty());
    CHECK(ResourceFolderOf("/Applications/RayEngine.app/Contents/MacOS/RayEngine") == fs::path("/Applications/RayEngine.app/Contents/Resources"));
    CHECK(AppBundleOf("/Applications/RayEngine.app/Contents/MacOS/RayEngine") == fs::path("/Applications/RayEngine.app"));
    CHECK(AppBundleOf("/build/Contents/MacOS/RayEngine").empty());   // (not an app: its folder isn't one)
    CHECK(ResourceFolder() == ProgramFolder());                      // (the tests aren't in one)
}

TEST_CASE("Build paths: a development build knows its repository and tools; a package, with no file of them, knows none")
{
    CHECK(fs::exists(ThisBuild().source / "CMakeLists.txt"));
    CHECK(fs::equivalent(ThisBuild().source, RAY_SOURCE_DIR));
    CHECK_FALSE(ThisBuild().shaderMake.empty());
    CHECK_FALSE(ThisBuild().compiler.empty());

    ray::test::TempFolder folder;
    ray::test::WriteFile(folder / "build-paths.txt", "/a b/engine\n/tools/ShaderMake\n/tools/dxc\n");
    const BuildPaths paths = ReadBuildPaths(folder / "build-paths.txt");
    CHECK(paths.source == fs::path("/a b/engine"));
    CHECK(paths.shaderMake == fs::path("/tools/ShaderMake"));
    CHECK(paths.compiler == fs::path("/tools/dxc"));
    CHECK(ReadBuildPaths(folder / "nothing.txt").source.empty());
}

// RayEngine - tests for GUIDs, sidecars, project folders and the file watcher.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "project/AgentGuide.h"
#include "project/AssetDatabase.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"
#include "project/FileWatcher.h"
#include "project/GameScenes.h"
#include "play/PlayerQuality.h"
#include "project/Guid.h"
#include "project/Project.h"
#include "project/RecentProjects.h"

#include <fstream>
#include <set>
#include <sstream>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

TEST_CASE("Guid: random, unique, and round-trips through text")
{
    std::set<Guid> seen;
    for (int i = 0; i < 1000; ++i)
    {
        const Guid guid = Guid::Generate();
        CHECK_FALSE(guid.IsNull());
        CHECK(seen.insert(guid).second);
        const std::string text = guid.ToString();
        CHECK(text.size() == 32);
        CHECK(Guid::Parse(text) == guid);
    }
    CHECK(Guid::Parse("0123456789ABCDEFfedcba9876543210")->ToString() == "0123456789abcdeffedcba9876543210");
    CHECK_FALSE(Guid::Parse("0123"));
    CHECK_FALSE(Guid::Parse("0123456789abcdeffedcba987654321g"));
    CHECK_FALSE(Guid::Parse("0123456789abcdef-fedcba9876543210"));
}

TEST_CASE("Sidecar: written next to the asset, read back, other fields kept")
{
    TempFolder folder;
    const fs::path meta = MetaPathFor(folder / "SM_Rock.fbx");
    CHECK(meta.filename() == "SM_Rock.fbx.meta");

    Guid guid;
    std::string error;
    CHECK(ReadMetaGuid(meta, guid, error) == MetaReadResult::Missing);

    const Guid written = Guid::Generate();
    REQUIRE(WriteMetaGuid(meta, written, error));
    REQUIRE(ReadMetaGuid(meta, guid, error) == MetaReadResult::Ok);
    CHECK(guid == written);
    CHECK(ReadFile(meta).find("\"version\" : 1") != std::string::npos);

    // Fields the engine doesn't know (provenance, say) survive a GUID change.
    WriteFile(meta, "{ \"version\": 1, \"guid\": \"" + written.ToString() + "\", \"provenance\": { \"author\": \"the author\" } }");
    REQUIRE(WriteMetaGuid(meta, Guid::Generate(), error));
    CHECK(ReadFile(meta).find("the author") != std::string::npos);
}

TEST_CASE("Sidecar: unreadable ones are reported, never guessed at")
{
    TempFolder folder;
    const fs::path meta = folder / "T_Rock_BC.png.meta";
    Guid guid;
    std::string error;

    WriteFile(meta, "<<<<<<< HEAD\n{ \"guid\": \"0123456789abcdef0123456789abcdef\" }\n=======\n");
    CHECK(ReadMetaGuid(meta, guid, error) == MetaReadResult::Invalid);
    CHECK(error.find("merge conflict") != std::string::npos);

    WriteFile(meta, "{ \"version\": 1, \"guid\": \"not a guid\" }");
    CHECK(ReadMetaGuid(meta, guid, error) == MetaReadResult::Invalid);

    WriteFile(meta, "{ \"version\": 99, \"guid\": \"0123456789abcdef0123456789abcdef\" }");
    CHECK(ReadMetaGuid(meta, guid, error) == MetaReadResult::Invalid);
    CHECK(error.find("newer") != std::string::npos);
}

TEST_CASE("Project: a new project has Assets, Cache, settings and a .gitignore for the cache")
{
    TempFolder folder;
    std::string error;
    const auto project = Project::Create(folder / "MyGame", error);
    REQUIRE_MESSAGE(project, error);

    CHECK(project->Name() == "MyGame");
    CHECK(fs::is_directory(folder / "MyGame/Assets"));
    CHECK(fs::is_directory(folder / "MyGame/Cache"));
    CHECK(ReadFile(folder / "MyGame/.gitignore").find("/Cache/") != std::string::npos);
    CHECK(ReadFile(folder / "MyGame/.gitignore").find("/UserSettings/") != std::string::npos);   // the editor's layout

    const std::string json = ReadFile(folder / "MyGame/Project.json");
    CHECK(json.find("\"version\" : 1") != std::string::npos);
}

TEST_CASE("Project: open reads the name; a fresh clone without Cache/ still opens")
{
    TempFolder folder;
    // Settings this engine doesn't know (an older project's "import" section) are ignored.
    WriteFile(folder / "Game/Project.json", R"({ "version": 1, "name": "Beach", "import": { "autoMaterialSetup": true } })");
    fs::create_directories(folder / "Game/Assets");

    std::string error;
    const auto project = Project::Open(folder / "Game", error);
    REQUIRE_MESSAGE(project, error);
    CHECK(project->Name() == "Beach");
    CHECK(fs::is_directory(folder / "Game/Cache"));   // recreated
}

TEST_CASE("Project: helpful errors for folders that aren't projects")
{
    TempFolder folder;
    std::string error;

    CHECK_FALSE(Project::Open(folder / "Nothing", error));
    CHECK(error.find("--new-project") != std::string::npos);

    WriteFile(folder / "Busy/notes.txt", "hello");
    CHECK_FALSE(Project::Create(folder / "Busy", error));
    CHECK(error.find("already has files") != std::string::npos);

    REQUIRE(Project::Create(folder / "Game", error));
    CHECK_FALSE(Project::Create(folder / "Game", error));
    CHECK(error.find("--project") != std::string::npos);

    WriteFile(folder / "Future/Project.json", R"({ "version": 7 })");
    fs::create_directories(folder / "Future/Assets");
    CHECK_FALSE(Project::Open(folder / "Future", error));
    CHECK(error.find("version 7") != std::string::npos);
}

TEST_CASE("FileWatcher: ignores sidecars, hidden and temporary files")
{
    CHECK(IsIgnoredName("SM_Rock.fbx.meta"));
    CHECK(IsIgnoredName(".DS_Store"));
    CHECK(IsIgnoredName("SM_Rock.fbx~"));
    CHECK(IsIgnoredName("export.tmp"));
    CHECK_FALSE(IsIgnoredName("SM_Rock.fbx"));
    CHECK_FALSE(IsIgnoredName("T_Rock_BC.png"));

    TempFolder folder;
    WriteFile(folder / "SM_Rock.fbx", "mesh");
    WriteFile(folder / "SM_Rock.fbx.meta", "{}");
    WriteFile(folder / ".hidden/inside.png", "x");
    WriteFile(folder / "Excluded~/inside.png", "x");
    WriteFile(folder / "Textures/T_Rock_BC.png", "pixels");

    FileWatcher watcher(folder.Path());
    const auto changes = watcher.Poll();
    REQUIRE(changes.size() == 2);
    CHECK(changes[0].path == "SM_Rock.fbx");
    CHECK(changes[1].path == "Textures/T_Rock_BC.png");
    CHECK(changes[1].kind == FileChange::Kind::Added);
}

TEST_CASE("FileWatcher: changes are reported once the file has settled")
{
    TempFolder folder;
    WriteFile(folder / "SM_Rock.fbx", "v1", 0);
    FileWatcher watcher(folder.Path());
    CHECK(watcher.Poll().size() == 1);   // startup: everything at once
    CHECK(watcher.Poll().empty());

    // New file: seen, then reported on the next poll if it hasn't changed.
    WriteFile(folder / "SM_Tree.fbx", "half", 1);
    CHECK(watcher.Poll().empty());
    WriteFile(folder / "SM_Tree.fbx", "half written, still going", 2);   // exporter still writing
    CHECK(watcher.Poll().empty());
    auto changes = watcher.Poll();
    REQUIRE(changes.size() == 1);
    CHECK(changes[0].kind == FileChange::Kind::Added);
    CHECK(changes[0].path == "SM_Tree.fbx");
    CHECK(watcher.Poll().empty());

    // Re-export.
    WriteFile(folder / "SM_Rock.fbx", "v2", 3);
    CHECK(watcher.Poll().empty());
    changes = watcher.Poll();
    REQUIRE(changes.size() == 1);
    CHECK(changes[0].kind == FileChange::Kind::Modified);

    // Removal takes the same two polls as an addition, so renames arrive as a pair.
    fs::rename(folder / "SM_Tree.fbx", folder / "SM_Oak.fbx");
    CHECK(watcher.Poll().empty());
    changes = watcher.Poll();
    REQUIRE(changes.size() == 2);
    CHECK(changes[0].path == "SM_Oak.fbx");
    CHECK(changes[0].kind == FileChange::Kind::Added);
    CHECK(changes[1].path == "SM_Tree.fbx");
    CHECK(changes[1].kind == FileChange::Kind::Removed);
}

TEST_CASE("Explorer delete: the asset goes with its sidecar; a folder with everything in it")
{
    TempFolder folder;
#ifndef _WIN32
    setenv("XDG_DATA_HOME", (folder / "Data").c_str(), 1);   // (the tests' own Trash, not the user's)
#endif
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "Props/SM_Box.gltf", "{}");
    WriteFile(assets / "Props/SM_Box.gltf.meta", "{}");
    WriteFile(assets / "Props/M_Box.material", "{}");
    WriteFile(assets / "Props/M_Box.material.meta", "{}");
    WriteFile(assets / "Notes.txt", "hello");

    std::string error;
    REQUIRE(DeleteAssetFiles(assets, "Props/SM_Box.gltf", error));
    CHECK_FALSE(fs::exists(assets / "Props/SM_Box.gltf"));
    CHECK_FALSE(fs::exists(assets / "Props/SM_Box.gltf.meta"));
    CHECK(fs::exists(assets / "Props/M_Box.material"));

    REQUIRE(DeleteAssetFiles(assets, "Notes.txt", error));   // no sidecar: fine
    CHECK_FALSE(fs::exists(assets / "Notes.txt"));

    REQUIRE(DeleteAssetFiles(assets, "Props", error));
    CHECK_FALSE(fs::exists(assets / "Props"));
    CHECK(fs::exists(assets));

    // Nothing outside Assets/, nothing that isn't there.
    CHECK_FALSE(DeleteAssetFiles(assets, "../Project.json", error));
    CHECK_FALSE(DeleteAssetFiles(assets, "", error));
    CHECK_FALSE(DeleteAssetFiles(assets, "Missing.fbx", error));
    CHECK(error.find("doesn't exist") != std::string::npos);
}

TEST_CASE("Explorer rename: the sidecar follows, so the GUID stays; the extension is kept")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "Props/SM_Box.gltf", "{}");
    std::string error;
    const Guid guid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(assets / "Props/SM_Box.gltf"), guid, error));
    WriteFile(assets / "Props/SM_Crate.gltf", "{}");

    std::string newPath;
    REQUIRE(RenameAsset(assets, "Props/SM_Box.gltf", "SM_Barrel", newPath, error));
    CHECK(newPath == "Props/SM_Barrel.gltf");
    CHECK(fs::exists(assets / "Props/SM_Barrel.gltf"));
    CHECK_FALSE(fs::exists(assets / "Props/SM_Box.gltf"));
    Guid read;
    REQUIRE(ReadMetaGuid(MetaPathFor(assets / "Props/SM_Barrel.gltf"), read, error) == MetaReadResult::Ok);
    CHECK(read == guid);

    CHECK_FALSE(RenameAsset(assets, "Props/SM_Barrel.gltf", "SM_Crate", newPath, error));   // taken
    CHECK(error.find("already exists") != std::string::npos);
    CHECK_FALSE(RenameAsset(assets, "Props/SM_Barrel.gltf", "a/b", newPath, error));
    CHECK_FALSE(RenameAsset(assets, "Props/SM_Barrel.gltf", "  ", newPath, error));

    REQUIRE(RenameAsset(assets, "Props", "Kit", newPath, error));   // folders: the whole name
    CHECK(newPath == "Kit");
    CHECK(fs::exists(assets / "Kit/SM_Barrel.gltf"));
}

TEST_CASE("Explorer: a shader's \".surface.hlsl\" is one extension (rename keeps it, a copy counts before it)")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "Shaders/Rock.surface.hlsl", "// [Shader] name \"Rock\" model Standard\n");
    CHECK(AssetExtension("Shaders/Rock.surface.hlsl") == ".surface.hlsl");
    CHECK(AssetStem("Shaders/Rock.surface.hlsl") == "Rock");
    CHECK(AssetExtension("T_Rock.png") == ".png");
    CHECK(AssetStem("Notes.hlsl") == "Notes");
    CHECK(AssetTypeFromPath("Shaders/Rock.surface.hlsl") == AssetType::Shader);
    CHECK(AssetTypeFromPath("Shaders/Rock.SURFACE.HLSL") == AssetType::Shader);
    CHECK(AssetTypeFromPath("Shaders/Common.hlsl") == AssetType::Other);

    std::string newPath, error;
    REQUIRE(RenameAsset(assets, "Shaders/Rock.surface.hlsl", "Wet Rock", newPath, error));
    CHECK(newPath == "Shaders/Wet Rock.surface.hlsl");
    REQUIRE(DuplicateAsset(assets, newPath, newPath, error));
    CHECK(newPath == "Shaders/Wet Rock 1.surface.hlsl");
}

TEST_CASE("Explorer duplicate: Unity's names, sidecar settings kept, new GUIDs")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "M_Rock.material", "{ \"baseColor\" : [ 1, 0, 0 ] }");
    std::string error;
    const Guid guid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(assets / "M_Rock.material"), guid, error));

    std::string copy;
    REQUIRE(DuplicateAsset(assets, "M_Rock.material", copy, error));
    CHECK(copy == "M_Rock 1.material");
    CHECK(ReadFile(assets / copy) == ReadFile(assets / "M_Rock.material"));
    Guid copyGuid;
    REQUIRE(ReadMetaGuid(MetaPathFor(assets / copy), copyGuid, error) == MetaReadResult::Ok);
    CHECK(copyGuid != guid);
    CHECK_FALSE(copyGuid.IsNull());

    REQUIRE(DuplicateAsset(assets, "M_Rock.material", copy, error));
    CHECK(copy == "M_Rock 2.material");
    REQUIRE(DuplicateAsset(assets, "M_Rock 2.material", copy, error));
    CHECK(copy == "M_Rock 3.material");

    // A folder, with the sidecars inside it renewed.
    WriteFile(assets / "Kit/Wall.prefab", "{}");
    REQUIRE(WriteMetaGuid(MetaPathFor(assets / "Kit/Wall.prefab"), guid, error));
    REQUIRE(DuplicateAsset(assets, "Kit", copy, error));
    CHECK(copy == "Kit 1");
    Guid inner;
    REQUIRE(ReadMetaGuid(MetaPathFor(assets / "Kit 1/Wall.prefab"), inner, error) == MetaReadResult::Ok);
    CHECK(inner != guid);
}

TEST_CASE("Explorer move: dragging onto a folder moves the asset with its sidecar, so its GUID stays")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "Models/SM_Rock.fbx", "mesh");
    WriteFile(assets / "Prefabs/Keep.txt", "");
    std::string error;
    const Guid guid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(assets / "Models/SM_Rock.fbx"), guid, error));

    std::string moved;
    REQUIRE(MoveAsset(assets, "Models/SM_Rock.fbx", "Prefabs", moved, error));
    CHECK(moved == "Prefabs/SM_Rock.fbx");
    CHECK_FALSE(fs::exists(assets / "Models/SM_Rock.fbx"));
    CHECK_FALSE(fs::exists(MetaPathFor(assets / "Models/SM_Rock.fbx")));
    Guid after;
    REQUIRE(ReadMetaGuid(MetaPathFor(assets / moved), after, error) == MetaReadResult::Ok);
    CHECK(after == guid);

    // To Assets itself; already there is fine.
    REQUIRE(MoveAsset(assets, "Prefabs/SM_Rock.fbx", "", moved, error));
    CHECK(moved == "SM_Rock.fbx");
    REQUIRE(MoveAsset(assets, "SM_Rock.fbx", "", moved, error));
    CHECK(moved == "SM_Rock.fbx");

    // Refused: a name taken there, a folder into itself or its own subfolder.
    WriteFile(assets / "Models/SM_Rock.fbx", "another");
    CHECK_FALSE(MoveAsset(assets, "SM_Rock.fbx", "Models", moved, error));
    CHECK(error.find("already exists") != std::string::npos);
    WriteFile(assets / "Models/Old/a.txt", "");
    CHECK_FALSE(MoveAsset(assets, "Models", "Models/Old", moved, error));
    CHECK(error.find("into itself") != std::string::npos);
    // A whole folder moves with what's in it.
    REQUIRE(MoveAsset(assets, "Models", "Prefabs", moved, error));
    CHECK(fs::exists(assets / "Prefabs/Models/Old/a.txt"));
}

TEST_CASE("Explorer drop: files from outside are copied into the folder, numbered when the name is taken")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    const fs::path outside = folder / "Downloads";
    WriteFile(outside / "T_Bark_BC.png", "png");
    WriteFile(assets / "Textures/Keep.txt", "");
    std::string copied, error;
    REQUIRE(CopyIntoAssets(assets, outside / "T_Bark_BC.png", "Textures", copied, error));
    CHECK(copied == "Textures/T_Bark_BC.png");
    CHECK(ReadFile(assets / copied) == "png");
    CHECK(fs::exists(outside / "T_Bark_BC.png"));   // copied, not moved
    REQUIRE(CopyIntoAssets(assets, outside / "T_Bark_BC.png", "Textures", copied, error));
    CHECK(copied == "Textures/T_Bark_BC 1.png");

    // A folder with a sidecar from another project: copied, the sidecar with a new GUID.
    WriteFile(outside / "Kit/Wall.fbx", "mesh");
    const Guid foreign = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(outside / "Kit/Wall.fbx"), foreign, error));
    REQUIRE(CopyIntoAssets(assets, outside / "Kit", "", copied, error));
    CHECK(copied == "Kit");
    Guid renewed;
    REQUIRE(ReadMetaGuid(MetaPathFor(assets / "Kit/Wall.fbx"), renewed, error) == MetaReadResult::Ok);
    CHECK(renewed != foreign);

    // Refused: something already inside Assets, and a lone .meta.
    CHECK_FALSE(CopyIntoAssets(assets, assets / "Textures/Keep.txt", "", copied, error));
    CHECK(error.find("already in the project") != std::string::npos);
    CHECK_FALSE(CopyIntoAssets(assets, MetaPathFor(outside / "Kit/Wall.fbx"), "", copied, error));
}

TEST_CASE("Explorer: Create > Folder makes \"New Folder\", numbered when taken; empty folders are listed")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "Models/SM_Rock.fbx", "mesh");
    fs::create_directories(assets / ".git/objects");
    fs::create_directories(assets / "Old~/Stuff");
    std::string made, error;
    REQUIRE(CreateAssetFolder(assets, "Models", made, error));
    CHECK(made == "Models/New Folder");
    CHECK(fs::is_directory(assets / made));
    REQUIRE(CreateAssetFolder(assets, "Models", made, error));
    CHECK(made == "Models/New Folder 1");
    REQUIRE(CreateAssetFolder(assets, "", made, error));
    CHECK(made == "New Folder");
    CHECK_FALSE(CreateAssetFolder(assets, "Nowhere", made, error));
    // Empty folders show; ignored ones (hidden, "~") and what's inside them don't.
    CHECK(ListAssetFolders(assets) == std::vector<std::string>{ "Models", "Models/New Folder", "Models/New Folder 1", "New Folder" });
}

TEST_CASE("File watcher: changes the editor made itself are reported at once, not after settling")
{
    TempFolder folder;
    WriteFile(folder / "a.txt", "1");
    FileWatcher watcher(folder.Path());
    watcher.Poll();
    WriteFile(folder / "b.txt", "2");
    CHECK(watcher.Poll().empty());                         // someone else's file: wait a poll
    WriteFile(folder / "Kit/c.txt", "3");
    fs::remove(folder / "a.txt");
    const std::vector<FileChange> now = watcher.Poll({ "Kit", "a.txt" });
    // b.txt settled meanwhile; Kit/c.txt and the removal of a.txt are trusted: all reported now.
    REQUIRE(now.size() == 3);
    CHECK(now[0].path == "Kit/c.txt");
    CHECK(now[1].path == "a.txt");
    CHECK(now[1].kind == FileChange::Kind::Removed);
    CHECK(now[2].path == "b.txt");
}

TEST_CASE("Explorer paste: into another folder under its own name, into its own folder as a numbered copy")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    WriteFile(assets / "Materials/M_Rock.material", "{}");
    fs::create_directories(assets / "Props");
    std::string error;
    const Guid guid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(assets / "Materials/M_Rock.material"), guid, error));
    std::string pasted;
    REQUIRE(CopyAsset(assets, "Materials/M_Rock.material", "Props", pasted, error));
    CHECK(pasted == "Props/M_Rock.material");
    Guid copyGuid;
    REQUIRE(ReadMetaGuid(MetaPathFor(assets / pasted), copyGuid, error) == MetaReadResult::Ok);
    CHECK(copyGuid != guid);
    REQUIRE(CopyAsset(assets, "Materials/M_Rock.material", "Props", pasted, error));
    CHECK(pasted == "Props/M_Rock 1.material");
    REQUIRE(CopyAsset(assets, "Materials/M_Rock.material", "Materials", pasted, error));
    CHECK(pasted == "Materials/M_Rock 1.material");
    CHECK_FALSE(CopyAsset(assets, "Materials", "Materials", pasted, error));   // a folder never into itself
    CHECK(error.find("into itself") != std::string::npos);
}

TEST_CASE("Recent projects: newest first, each once, at most ten, kept in a file")
{
    TempFolder folder;
    const fs::path file = folder / "Settings/RecentProjects.txt";
    RecentProjects recent;
    recent.Load(file);   // no file yet: empty
    CHECK(recent.List().empty());
    recent.Add(folder / "A");
    recent.Add(folder / "B");
    recent.Add(folder / "A");   // again: to the top, not twice
    REQUIRE(recent.List().size() == 2);
    CHECK(recent.List()[0] == (folder / "A").lexically_normal());
    for (int i = 0; i < 12; ++i)
        recent.Add(folder / ("P" + std::to_string(i)));
    CHECK(recent.List().size() == RecentProjects::kMaxEntries);
    CHECK(recent.List()[0] == (folder / "P11").lexically_normal());
    REQUIRE(recent.Save(file));
    RecentProjects again;
    again.Load(file);
    CHECK(again.List() == recent.List());
    again.Remove(folder / "P11");
    CHECK(again.List()[0] == (folder / "P10").lexically_normal());
}

TEST_CASE("AGENTS.md: written into a project, its machine section kept current, the rest left as the user has it (agents A1)")
{
    const std::filesystem::path project = std::filesystem::temp_directory_path() / "RayEngineTests" / "AgentGuide";
    std::error_code ec;
    std::filesystem::remove_all(project, ec);
    std::filesystem::create_directories(project, ec);
    std::string error;
    // Not asked to make one: none made.
    REQUIRE(WriteAgentGuide(project, "/engine", "/engine/build/RayEngine", false, error));
    CHECK_FALSE(std::filesystem::exists(project / kAgentGuideFile));
    REQUIRE(WriteAgentGuide(project, "/engine", "/engine/build/RayEngine", true, error));
    auto read = [&] {
        std::ifstream in(project / kAgentGuideFile, std::ios::binary);
        std::stringstream s;
        s << in.rdbuf();
        return s.str();
    };
    const std::string made = read();
    CHECK(made.find("# Working on this project") == 0);
    CHECK(made.find("--build-code --project") != std::string::npos);
    CHECK(made.find("/engine/docs") != std::string::npos);
    CHECK(made.find("RAY_COMPONENT") != std::string::npos);
    // The user adds a note; the engine moves: the note stays, the paths follow.
    {
        std::string edited = made;
        edited.insert(edited.find("## The project"), "## Our conventions\n\nPrefix our components with Fx.\n\n");
        std::ofstream out(project / kAgentGuideFile, std::ios::binary);
        out << edited;
    }
    // A packaged engine: its headers are in source/, its guides in one page.
    const std::filesystem::path packaged = project / "Engine";
    std::filesystem::create_directories(packaged / "source/include/rayengine");
    const std::string text = AgentGuideText(project, packaged, packaged / "RayEngine");
    CHECK(text.find(ToUtf8(packaged / "source" / "include" / "rayengine") + "`") != std::string::npos);
    CHECK(text.find("are parts of it") != std::string::npos);

    REQUIRE(WriteAgentGuide(project, "/moved/engine", "/moved/engine/build/RayEngine", false, error));
    const std::string after = read();
    CHECK(after.find("Prefix our components with Fx.") != std::string::npos);
    CHECK(after.find("/moved/engine/docs") != std::string::npos);
    CHECK(after.find("`/engine/docs") == std::string::npos);
    CHECK(after.find(kAgentGuideMachineHeading) == after.rfind(kAgentGuideMachineHeading));   // (one)
    // A guide of the user's own (no "This machine"): left alone.
    {
        std::ofstream out(project / kAgentGuideFile, std::ios::binary);
        out << "# Our notes\n\nBe nice.\n";
    }
    REQUIRE(WriteAgentGuide(project, "/engine", "/engine/build/RayEngine", false, error));
    CHECK(read() == "# Our notes\n\nBe nice.\n");
    std::filesystem::remove_all(project, ec);
}

TEST_CASE("Project: the game's scenes, listed in Project.json and found by name (game builds GB1)")
{
    TempFolder folder;
    WriteFile(folder / "Game/Project.json", R"({ "version": 1, "name": "Beach", "import": { "autoMaterialSetup": true } })");
    fs::create_directories(folder / "Game/Assets");
    std::string error;
    auto project = Project::Open(folder / "Game", error);
    REQUIRE_MESSAGE(project, error);
    CHECK(project->GameScenes().empty());   // (none listed yet)

    const Guid forest = Guid::Generate(), cave = Guid::Generate(), menu = Guid::Generate(), other = Guid::Generate();
    project->SetGameScenes({ forest, cave });
    REQUIRE_MESSAGE(project->Save(error), error);
    // Written as GUIDs, in order; the settings this engine doesn't know kept.
    const std::string json = ReadFile(folder / "Game/Project.json");
    CHECK(json.find(forest.ToString()) < json.find(cave.ToString()));
    CHECK(json.find("autoMaterialSetup") != std::string::npos);
    const auto reopened = Project::Open(folder / "Game", error);
    REQUIRE(reopened);
    CHECK(reopened->GameScenes() == std::vector<Guid>{ forest, cave });
    CHECK(reopened->Name() == "Beach");

    // Found by name, or by the path in Assets with or without ".scene"; capitals don't matter.
    const std::vector<SceneFile> all = { { forest, "Scenes/Forest.scene" }, { cave, "Levels/Cave.scene" },
        { menu, "Menu.scene" }, { other, "Old/Cave.scene" } };
    const std::vector<Guid> listed = { forest, cave };
    CHECK(SceneNameOf("Levels/Cave.scene") == "Cave");
    CHECK(FindGameScene("Cave", listed, all, error) == "Levels/Cave.scene");
    CHECK(FindGameScene("cave", listed, all, error) == "Levels/Cave.scene");
    CHECK(FindGameScene("Levels/Cave", listed, all, error) == "Levels/Cave.scene");
    CHECK(FindGameScene("Scenes/Forest.scene", listed, all, error) == "Scenes/Forest.scene");
    // In the project but not the game's: says so, and where to add it.
    CHECK(FindGameScene("Menu", listed, all, error).empty());
    CHECK(error.find("File > Build Settings") != std::string::npos);
    CHECK(FindGameScene("Moon", listed, all, error).empty());
    CHECK(error.find("no scene called") != std::string::npos);
    // None listed: every scene of the project counts (playing in the editor before any are set).
    CHECK(FindGameScene("Menu", {}, all, error) == "Menu.scene");
    // Two of the game's with one name: the first listed, and Build Settings warns.
    CHECK(FindGameScene("Cave", { other, cave }, all, error) == "Old/Cave.scene");
    CHECK(SharedSceneNames({ other, cave }, all) == std::vector<std::string>{ "Cave" });
    CHECK(SharedSceneNames(listed, all).empty());
    // The scene the game opens on (the player, game builds GB2): the first listed that's still there.
    CHECK(FirstGameScene(listed, all) == "Scenes/Forest.scene");
    CHECK(FirstGameScene({ Guid::Generate(), cave }, all) == "Levels/Cave.scene");
    CHECK(FirstGameScene({}, all).empty());
}

TEST_CASE("The player is built without the editor: only the editor's files include its code (game builds GB2)")
{
    // RayPlayer (src/CMakeLists.txt) links everything but the editor's panels, commands and MCP server.
    // A file in that shared part including one of them would stop RayPlayer building: kept apart here.
    const fs::path src = fs::path(RAY_SOURCE_DIR) / "src";
    auto editorOnly = [](const std::string& path) {
        return path.rfind("editor/", 0) == 0 || path == "main.cpp" || path.rfind("Benchmark.", 0) == 0
            || path.rfind("agents/McpServer", 0) == 0 || path.rfind("agents/McpHttp", 0) == 0
            || path.rfind("agents/EditTools", 0) == 0 || path.rfind("agents/SceneTools", 0) == 0;
    };
    auto allowed = [&](const std::string& included) {
        return !editorOnly(included) || included.rfind("editor/EditorCamera", 0) == 0 || included.rfind("editor/EditorTheme", 0) == 0;
    };
    std::vector<std::string> problems;
    int files = 0;
    for (const auto& entry : fs::recursive_directory_iterator(src))
    {
        const std::string ext = entry.path().extension().string();
        if (ext != ".cpp" && ext != ".h")
            continue;
        std::string relative = fs::relative(entry.path(), src).generic_string();
        if (editorOnly(relative) && relative.rfind("editor/EditorCamera", 0) != 0 && relative.rfind("editor/EditorTheme", 0) != 0)
            continue;
        ++files;
        std::istringstream text(ReadFile(entry.path()));
        std::string line;
        while (std::getline(text, line))
            if (line.rfind("#include \"", 0) == 0)
            {
                const std::string included = line.substr(10, line.find('"', 10) - 10);
                if (!allowed(included))
                    problems.push_back(relative + " includes " + included);
            }
    }
    CHECK(files > 50);
    std::string list;
    for (const std::string& p : problems)
        list += p + "\n";
    CHECK_MESSAGE(problems.empty(), "The player's code mustn't include the editor's:\n" << list);
}

TEST_CASE("The player's --quality names a rendering resolution")
{
    QualityResolution mode = QualityResolution::Balanced;
    CHECK(ParseQualityResolution("native", mode));
    CHECK(mode == QualityResolution::Native);
    CHECK(ParseQualityResolution("performance", mode));
    CHECK(mode == QualityResolution::Performance);
    CHECK_FALSE(ParseQualityResolution("ultra", mode));
}

TEST_CASE("Project: navigation's agent types: Humanoid when none are listed; read back as saved")
{
    TempFolder folder;
    std::string error;
    auto project = Project::Create(folder / "MyGame", error);
    REQUIRE_MESSAGE(project, error);
    REQUIRE(project->NavAgentTypes().size() == 1);
    CHECK(project->NavAgentTypes()[0].name == "Humanoid");
    CHECK(ReadFile(folder / "MyGame/Project.json").find("navigationAgents") == std::string::npos);

    NavAgentType wolf;
    wolf.name = "Wolf";
    wolf.radius = 0.4f;
    wolf.height = 0.9f;
    wolf.maxSlope = 60.f;
    wolf.maxWaterDepth = 0.4f;
    project->SetNavAgentTypes({ NavAgentType{}, wolf });
    REQUIRE(project->Save(error));
    const auto reopened = Project::Open(folder / "MyGame", error);
    REQUIRE_MESSAGE(reopened, error);
    REQUIRE(reopened->NavAgentTypes().size() == 2);
    CHECK(reopened->NavAgentTypes()[1] == wolf);
}

TEST_CASE("Project: navigation is off until a project turns it on; read back as saved")
{
    TempFolder folder;
    std::string error;
    auto project = Project::Create(folder / "MyGame", error);
    REQUIRE_MESSAGE(project, error);
    CHECK_FALSE(project->NavigationEnabled());
    CHECK(ReadFile(folder / "MyGame/Project.json").find("\"navigation\"") == std::string::npos);
    project->SetNavigationEnabled(true);
    REQUIRE(project->Save(error));
    auto reopened = Project::Open(folder / "MyGame", error);
    REQUIRE_MESSAGE(reopened, error);
    CHECK(reopened->NavigationEnabled());
    reopened->SetNavigationEnabled(false);
    REQUIRE(reopened->Save(error));
    CHECK(ReadFile(folder / "MyGame/Project.json").find("\"navigation\"") == std::string::npos);
}

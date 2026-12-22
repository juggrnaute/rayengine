// RayEngine - asset database tests: GUID sidecars, renames, copies, removals, bad sidecars.
// Each scenario is something an artist does in Explorer or git; see docs/assets.md.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include <fstream>
#include "TestFiles.h"
#include "project/AssetDatabase.h"
#include "project/AssetRefresh.h"
#include "project/AssetMeta.h"

#include <algorithm>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    // A project-like layout: Assets/ plus the hash cache in Cache/.
    struct Fixture
    {
        TempFolder folder;
        fs::path Assets() const { return folder / "Assets"; }
        fs::path HashCache() const { return folder / "Cache/AssetHashes.json"; }
        AssetDatabase Open() const { return AssetDatabase(Assets(), HashCache()); }
        void Write(const std::string& path, const std::string& content, int time = 0) const { WriteFile(Assets() / path, content, time); }
    };

    // Changes settle over two polls (see FileWatcher); this runs both.
    std::vector<AssetEvent> Settle(AssetDatabase& database)
    {
        std::vector<AssetEvent> events = database.Refresh();
        std::vector<AssetEvent> more = database.Refresh();
        events.insert(events.end(), more.begin(), more.end());
        return events;
    }

    Guid SidecarGuid(const fs::path& assetPath)
    {
        Guid guid;
        std::string error;
        REQUIRE(ReadMetaGuid(MetaPathFor(assetPath), guid, error) == MetaReadResult::Ok);
        return guid;
    }

    bool HasWarning(AssetDatabase& database, const std::string& text)
    {
        const auto warnings = database.TakeWarnings();
        return std::any_of(warnings.begin(), warnings.end(), [&](const std::string& w) { return w.find(text) != std::string::npos; });
    }
}

TEST_CASE("Assets: every file gets a sidecar with a GUID; sidecars aren't assets")
{
    Fixture f;
    f.Write("Meshes/SM_Rock.fbx", "mesh");
    f.Write("Textures/T_Rock_BC.png", "pixels");
    f.Write("Meshes/SM_Tree.gltf", "{}");
    f.Write("Meshes/SM_Tree.bin", "buffers");

    AssetDatabase database = f.Open();
    const auto events = database.Refresh();
    CHECK(events.size() == 4);
    CHECK(database.Count() == 4);

    const AssetRecord* rock = database.FindByPath("Meshes/SM_Rock.fbx");
    REQUIRE(rock);
    CHECK(rock->type == AssetType::Mesh);
    CHECK(rock->guid == SidecarGuid(f.Assets() / "Meshes/SM_Rock.fbx"));
    CHECK(database.Find(rock->guid) == rock);
    CHECK(database.FindByPath("Textures/T_Rock_BC.png")->type == AssetType::Texture);
    CHECK(database.FindByPath("Meshes/SM_Tree.bin")->type == AssetType::Other);
    CHECK(database.FindByPath("Meshes/SM_Rock.fbx.meta") == nullptr);
    CHECK(Settle(database).empty());   // writing sidecars doesn't trigger anything
}

TEST_CASE("Assets: GUIDs are stable across runs")
{
    Fixture f;
    f.Write("SM_Rock.fbx", "mesh");
    Guid first;
    {
        AssetDatabase database = f.Open();
        database.Refresh();
        first = database.FindByPath("SM_Rock.fbx")->guid;
    }
    AssetDatabase reopened = f.Open();
    reopened.Refresh();
    CHECK(reopened.FindByPath("SM_Rock.fbx")->guid == first);
}

TEST_CASE("Assets: rename in Explorer (sidecar left behind) keeps the GUID")
{
    Fixture f;
    f.Write("SM_Rock.fbx", "mesh bytes");
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid guid = database.FindByPath("SM_Rock.fbx")->guid;

    fs::rename(f.Assets() / "SM_Rock.fbx", f.Assets() / "SM_Boulder.fbx");
    const auto events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Renamed);
    CHECK(events[0].oldPath == "SM_Rock.fbx");
    CHECK(events[0].path == "SM_Boulder.fbx");
    CHECK(events[0].guid == guid);
    CHECK(database.FindByPath("SM_Boulder.fbx")->guid == guid);
    CHECK(database.FindByPath("SM_Rock.fbx") == nullptr);
    // The sidecar moved with it.
    CHECK(SidecarGuid(f.Assets() / "SM_Boulder.fbx") == guid);
    CHECK_FALSE(fs::exists(f.Assets() / "SM_Rock.fbx.meta"));
}

TEST_CASE("Assets: move into another folder with its sidecar (git mv) keeps the GUID")
{
    Fixture f;
    f.Write("SM_Rock.fbx", "mesh bytes");
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid guid = database.FindByPath("SM_Rock.fbx")->guid;

    fs::create_directories(f.Assets() / "Rocks");
    fs::rename(f.Assets() / "SM_Rock.fbx", f.Assets() / "Rocks/SM_Rock.fbx");
    fs::rename(f.Assets() / "SM_Rock.fbx.meta", f.Assets() / "Rocks/SM_Rock.fbx.meta");
    const auto events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Renamed);
    CHECK(events[0].path == "Rocks/SM_Rock.fbx");
    CHECK(events[0].guid == guid);
}

TEST_CASE("Assets: a file moved with its sidecar, its size and time unchanged, keeps its content hash without being read again")
{
    // (Moving a folder of big meshes and textures held the editor while each was read and hashed again;
    // 2026-10-27.)
    Fixture f;
    f.Write("SM_Rock.fbx", "mesh bytes");
    AssetDatabase database = f.Open();
    database.Refresh();
    const uint64_t hash = database.FindByPath("SM_Rock.fbx")->contentHash;
    REQUIRE(hash != 0);

    fs::create_directories(f.Assets() / "Rocks");
    fs::rename(f.Assets() / "SM_Rock.fbx", f.Assets() / "Rocks/SM_Rock.fbx");
    fs::rename(f.Assets() / "SM_Rock.fbx.meta", f.Assets() / "Rocks/SM_Rock.fbx.meta");
    // Its bytes changed behind the engine's back, the size and time kept: the hash shows it wasn't read.
    const auto time = fs::last_write_time(f.Assets() / "Rocks/SM_Rock.fbx");
    {
        std::ofstream file(f.Assets() / "Rocks/SM_Rock.fbx", std::ios::binary | std::ios::trunc);
        file << "MESH BYTES";
    }
    fs::last_write_time(f.Assets() / "Rocks/SM_Rock.fbx", time);
    const auto events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Renamed);
    CHECK(database.FindByPath("Rocks/SM_Rock.fbx")->contentHash == hash);
}

TEST_CASE("Assets: rename while the engine is closed keeps the GUID")
{
    Fixture f;
    f.Write("T_Rock_BC.png", "pixels");
    Guid guid;
    {
        AssetDatabase database = f.Open();
        database.Refresh();
        guid = database.FindByPath("T_Rock_BC.png")->guid;
    }
    fs::rename(f.Assets() / "T_Rock_BC.png", f.Assets() / "T_Boulder_BC.png");

    AssetDatabase database = f.Open();
    database.Refresh();
    CHECK(database.FindByPath("T_Boulder_BC.png")->guid == guid);
    CHECK(SidecarGuid(f.Assets() / "T_Boulder_BC.png") == guid);
    CHECK(database.TakeWarnings().empty());   // the leftover sidecar was used, not reported
}

TEST_CASE("Assets: a copy pasted with its sidecar gets a new GUID; the original keeps its own")
{
    Fixture f;
    f.Write("SM_Rock.fbx", "mesh");
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid original = database.FindByPath("SM_Rock.fbx")->guid;

    fs::copy_file(f.Assets() / "SM_Rock.fbx", f.Assets() / "SM_Rock_Copy.fbx");
    fs::copy_file(f.Assets() / "SM_Rock.fbx.meta", f.Assets() / "SM_Rock_Copy.fbx.meta");
    const auto events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Added);
    CHECK(database.FindByPath("SM_Rock.fbx")->guid == original);
    const Guid copy = database.FindByPath("SM_Rock_Copy.fbx")->guid;
    CHECK(copy != original);
    CHECK(SidecarGuid(f.Assets() / "SM_Rock_Copy.fbx") == copy);
    CHECK(HasWarning(database, "same GUID"));
}

TEST_CASE("Assets: a copy pasted without its sidecar is a new asset, not a rename")
{
    Fixture f;
    f.Write("SM_Rock.fbx", "mesh");
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid original = database.FindByPath("SM_Rock.fbx")->guid;

    fs::copy_file(f.Assets() / "SM_Rock.fbx", f.Assets() / "SM_Rock_Copy.fbx");
    const auto events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Added);
    CHECK(database.FindByPath("SM_Rock.fbx")->guid == original);
    CHECK(database.FindByPath("SM_Rock_Copy.fbx")->guid != original);
}

TEST_CASE("Assets: a deleted file's sidecar is kept, and restoring the file brings its GUID back")
{
    Fixture f;
    f.Write("SM_Rock.fbx", "mesh");
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid guid = database.FindByPath("SM_Rock.fbx")->guid;

    fs::remove(f.Assets() / "SM_Rock.fbx");
    auto events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Removed);
    CHECK(events[0].guid == guid);
    CHECK(database.Count() == 0);
    CHECK(fs::exists(f.Assets() / "SM_Rock.fbx.meta"));
    CHECK(HasWarning(database, "sidecar is kept"));

    f.Write("SM_Rock.fbx", "mesh");   // git checkout, or undo in Explorer
    events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Added);
    CHECK(events[0].guid == guid);
}

TEST_CASE("Assets: a leftover sidecar at startup is reported")
{
    Fixture f;
    f.Write("SM_Gone.fbx.meta", "{ \"version\": 1, \"guid\": \"0123456789abcdef0123456789abcdef\" }");
    AssetDatabase database = f.Open();
    database.Refresh();
    CHECK(database.Count() == 0);
    CHECK(HasWarning(database, "SM_Gone.fbx.meta has no asset"));
}

TEST_CASE("Assets: re-exporting a file keeps its GUID and reports a change")
{
    Fixture f;
    f.Write("SM_Rock.fbx", "v1", 0);
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid guid = database.FindByPath("SM_Rock.fbx")->guid;

    f.Write("SM_Rock.fbx", "version two", 5);
    const auto events = Settle(database);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == AssetEvent::Kind::Changed);
    CHECK(events[0].guid == guid);
    CHECK(database.FindByPath("SM_Rock.fbx")->state.size == 11);
}

TEST_CASE("Assets: a file deleted and written again with a new sidecar between polls is a new asset under its new GUID")
{
    // (The Import Assistant making a prefab draft again under the same name: the scene it writes names the new GUID.)
    Fixture f;
    f.Write("Bed.prefab", "v1", 0);
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid old = database.FindByPath("Bed.prefab")->guid;

    const Guid fresh = Guid::Generate();
    std::string error;
    f.Write("Bed.prefab", "version two", 5);
    REQUIRE(WriteMetaGuid(MetaPathFor(f.Assets() / "Bed.prefab"), fresh, error));
    Settle(database);
    REQUIRE(database.FindByPath("Bed.prefab"));
    CHECK(database.FindByPath("Bed.prefab")->guid == fresh);
    CHECK(database.Find(fresh));
    CHECK_FALSE(database.Find(old));
}

TEST_CASE("Assets: an unreadable sidecar is never overwritten; the asset waits until it's fixed")
{
    Fixture f;
    const std::string conflicted = "<<<<<<< HEAD\n{ \"guid\": \"0123456789abcdef0123456789abcdef\" }\n>>>>>>> branch\n";
    f.Write("SM_Rock.fbx", "mesh");
    f.Write("SM_Rock.fbx.meta", conflicted);

    AssetDatabase database = f.Open();
    database.Refresh();
    CHECK(database.FindByPath("SM_Rock.fbx") == nullptr);
    CHECK(HasWarning(database, "Skipped SM_Rock.fbx"));
    CHECK(ReadFile(f.Assets() / "SM_Rock.fbx.meta") == conflicted);   // untouched

    // Still broken: no repeated warning every poll.
    database.Refresh();
    CHECK(database.TakeWarnings().empty());

    // Fixed by hand: picked up on the next poll, with the GUID from the fixed file.
    f.Write("SM_Rock.fbx.meta", "{ \"version\": 1, \"guid\": \"0123456789abcdef0123456789abcdef\" }");
    const auto events = database.Refresh();
    REQUIRE(events.size() == 1);
    CHECK(events[0].guid.ToString() == "0123456789abcdef0123456789abcdef");
}

TEST_CASE("Assets: non-ASCII file names work")
{
    Fixture f;
    const std::string name = "T_Caf\xC3\xA9_BC.png";   // "T_Café_BC.png" in UTF-8
    WriteFile(f.Assets() / FromUtf8(name), "pixels");
    AssetDatabase database = f.Open();
    database.Refresh();
    REQUIRE(database.FindByPath(name));
    CHECK(fs::exists(MetaPathFor(f.Assets() / FromUtf8(name))));
}

TEST_CASE("Assets: what a change means for the view; moving, renaming and deleting unused assets redo nothing")
{
    // (Each held the editor for a second or two while every mesh and texture was uploaded again; 2026-10-27.)
    using Kind = AssetEvent::Kind;
    auto need = [](Kind kind, AssetType type, bool drawn, bool prefabMode = false, bool unread = false) {
        AssetEvent event;
        event.kind = kind;
        event.path = "Textures/T_Rock.png";
        return RefreshForAssetEvent(event, type, drawn, prefabMode, unread);
    };
    // Moved or renamed: nothing, drawn or not.
    CHECK(need(Kind::Renamed, AssetType::Texture, true).refresh == AssetRefresh::None);
    CHECK_FALSE(need(Kind::Renamed, AssetType::Texture, true).texturesStale);
    CHECK(need(Kind::Renamed, AssetType::Mesh, true).refresh == AssetRefresh::None);
    CHECK(need(Kind::Renamed, AssetType::Prefab, false).refresh == AssetRefresh::None);
    CHECK(need(Kind::Renamed, AssetType::Prefab, false, true).refresh == AssetRefresh::Prefabs);   // (prefab edit mode follows it)
    // One the scene couldn't read at its old path (the Bistro's, after the Import Assistant's Finish; 2026-12-21).
    CHECK(need(Kind::Renamed, AssetType::Prefab, false, false, true).refresh == AssetRefresh::Prefabs);
    // Deleted: only if drawn.
    CHECK(need(Kind::Removed, AssetType::Texture, false).refresh == AssetRefresh::None);
    CHECK_FALSE(need(Kind::Removed, AssetType::Texture, false).texturesStale);
    CHECK(need(Kind::Removed, AssetType::Texture, true).refresh == AssetRefresh::RenderMeshes);
    CHECK(need(Kind::Removed, AssetType::Mesh, false).refresh == AssetRefresh::None);
    CHECK(need(Kind::Removed, AssetType::Prefab, false).refresh == AssetRefresh::Everything);
    // Changed: only if drawn; a texture's cached copy is read again at the next rebuild either way.
    CHECK(need(Kind::Changed, AssetType::Material, false).refresh == AssetRefresh::None);
    CHECK(need(Kind::Changed, AssetType::Material, true).refresh == AssetRefresh::RenderMeshes);
    CHECK(need(Kind::Changed, AssetType::Texture, false).texturesStale);
    // Added: may be one a scene was missing (a deletion undone).
    CHECK(need(Kind::Added, AssetType::Mesh, false).refresh == AssetRefresh::RenderMeshes);
    // Not the view's: scenes are the viewer's to judge; notes, nothing.
    CHECK(need(Kind::Changed, AssetType::Other, true).refresh == AssetRefresh::None);
}

TEST_CASE("Assets: the folder listed on another thread finds what changed; a listing overtaken, or another folder's, is dropped")
{
    // (2026-11-09: "Asset watch" 33 to 37 ms every half second, all of it listing the folder:
    // the editor lists it on another thread, ScanForRefresh, and hands the result to Refresh.)
    Fixture f;
    f.Write("Meshes/SM_Rock.fbx", "mesh");
    AssetDatabase database = f.Open();
    Settle(database);

    f.Write("Meshes/SM_Tree.fbx", "tree");
    std::vector<AssetEvent> events;
    for (int i = 0; i < 2; ++i)   // (changes settle over two polls)
    {
        const auto scan = database.ScanForRefresh();
        std::optional<std::vector<AssetEvent>> found = database.Refresh(scan());
        REQUIRE(found);
        events.insert(events.end(), found->begin(), found->end());
    }
    CHECK(std::any_of(events.begin(), events.end(),
        [](const AssetEvent& e) { return e.kind == AssetEvent::Kind::Added && e.path == "Meshes/SM_Tree.fbx"; }));

    // A poll on this thread came between the listing and its use: it's stale, dropped.
    AssetDatabase::Listing stale = database.ScanForRefresh()();
    database.Refresh();
    CHECK_FALSE(database.Refresh(std::move(stale)));

    // Another project's folder (opened while it was listed): dropped.
    Fixture other;
    other.Write("Textures/T_Sand.png", "pixels");
    AssetDatabase otherDatabase = other.Open();
    Settle(otherDatabase);
    AssetDatabase::Listing elsewhere = otherDatabase.ScanForRefresh()();
    elsewhere.polls = database.ScanForRefresh()().polls;   // (even with a matching count)
    CHECK_FALSE(database.Refresh(std::move(elsewhere)));
}

TEST_CASE("Assets: a split mesh file's objects are mesh assets of their own, following the file")
{
    Fixture f;
    f.Write("Meshes/Props.fbx", "mesh bytes");
    AssetDatabase database = f.Open();
    database.Refresh();
    const Guid file = database.FindByPath("Meshes/Props.fbx")->guid;
    const fs::path meta = MetaPathFor(f.Assets() / "Meshes/Props.fbx");

    // Listed, but Split objects off: no records.
    MetaObjects objects;
    objects.objects["Barrel"] = Guid::Generate();
    objects.objects["Crate"] = Guid::Generate();
    bool changed = false;
    std::string error;
    REQUIRE(WriteMetaObjects(meta, objects, changed, error));
    database.SyncObjects(file);
    CHECK(database.FindByPath("Meshes/Props.fbx>Barrel") == nullptr);

    // On: each object a mesh, its file the file's.
    MeshImportSettings settings;
    settings.splitObjects = true;
    REQUIRE(WriteMetaMeshImport(meta, settings, changed, error));
    database.SyncObjects(file);
    const AssetRecord* barrel = database.FindByPath("Meshes/Props.fbx>Barrel");
    REQUIRE(barrel);
    CHECK(barrel->guid == objects.objects["Barrel"]);
    CHECK(barrel->type == AssetType::Mesh);
    CHECK(barrel->parent == file);
    CHECK(barrel->object == "Barrel");
    CHECK(AssetFile(f.Assets(), *barrel) == f.Assets() / "Meshes/Props.fbx");
    CHECK(AssetTypeFromPath("Meshes/Props.fbx>Barrel") == AssetType::Mesh);

    // The file renamed: its objects follow, the same GUIDs.
    fs::rename(f.Assets() / "Meshes/Props.fbx", f.Assets() / "Meshes/Sheet.fbx");
    fs::rename(meta, MetaPathFor(f.Assets() / "Meshes/Sheet.fbx"));
    Settle(database);
    CHECK(database.FindByPath("Meshes/Props.fbx>Barrel") == nullptr);
    REQUIRE(database.FindByPath("Meshes/Sheet.fbx>Barrel"));
    CHECK(database.FindByPath("Meshes/Sheet.fbx>Barrel")->guid == objects.objects["Barrel"]);

    // In a game's asset table: back with their file.
    std::vector<AssetRecord> table;
    REQUIRE(ParseAssetTable(FormatAssetTable(database.Records()), table, error));
    const auto crate = std::find_if(table.begin(), table.end(), [](const AssetRecord& r) { return r.object == "Crate"; });
    REQUIRE(crate != table.end());
    CHECK(crate->parent == file);

    // Off again: gone (the sidecar keeps their GUIDs for next time).
    settings.splitObjects = false;
    REQUIRE(WriteMetaMeshImport(MetaPathFor(f.Assets() / "Meshes/Sheet.fbx"), settings, changed, error));
    database.SyncObjects(file);
    CHECK(database.FindByPath("Meshes/Sheet.fbx>Barrel") == nullptr);

    // Deleted: its objects with it.
    settings.splitObjects = true;
    REQUIRE(WriteMetaMeshImport(MetaPathFor(f.Assets() / "Meshes/Sheet.fbx"), settings, changed, error));
    database.SyncObjects(file);
    REQUIRE(database.FindByPath("Meshes/Sheet.fbx>Crate"));
    fs::remove(f.Assets() / "Meshes/Sheet.fbx");
    Settle(database);
    CHECK(database.FindByPath("Meshes/Sheet.fbx>Crate") == nullptr);
}

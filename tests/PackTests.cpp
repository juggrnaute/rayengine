// RayEngine - pack files and reading a built game from one (game builds GB4): the format, a damaged
// or edited file refused, a pack mounted in place of a project folder, and a project written into a
// pack and read back as the player reads it.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "GamePack.h"
#include "TestFiles.h"
#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "assets/StarterCube.h"
#include "assets/MaterialAsset.h"
#include "assets/ShaderHeader.h"
#include "assets/TextureCompress.h"
#include "assets/TexturePack.h"
#include "project/AssetDatabase.h"
#include "project/GameAssets.h"
#include "project/AssetMeta.h"
#include "project/ContentFiles.h"
#include "project/PackFile.h"
#include "project/Project.h"

#include <donut/core/vfs/VFS.h>

#include <algorithm>
#include <map>
#include <sstream>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    // Unmounts whatever a test mounted, however it ends.
    struct MountGuard
    {
        ~MountGuard() { ContentFiles::Unmount(); }
    };
}

TEST_CASE("Packs: files written and read back exactly, listed by folder; an edited file is refused")
{
    TempFolder folder;
    const fs::path file = folder / "Game.raypack";
    std::string error;
    {
        PackWriter writer;
        REQUIRE(writer.Open(file, error));
        const std::string scene = "{ \"scene\": 1 }", empty;
        REQUIRE(writer.Add("Assets/Scenes/Forest.scene", scene.data(), scene.size(), error));
        REQUIRE(writer.Add("Assets/Scenes/Cave.scene", "cave", 4, error));
        REQUIRE(writer.Add("Assets/Empty.txt", empty.data(), 0, error));
        REQUIRE(writer.Add("Project.json", "{}", 2, error));
        REQUIRE(writer.Add("Project.json", "twice", 5, error));   // (the first kept)
        CHECK(writer.Count() == 4);
        REQUIRE(writer.Finish(error));
    }
    PackReader reader;
    REQUIRE_MESSAGE(reader.Open(file, error), error);
    CHECK(reader.Count() == 4);
    std::vector<uint8_t> bytes;
    REQUIRE(reader.Read("Assets/Scenes/Forest.scene", bytes));
    CHECK(std::string(bytes.begin(), bytes.end()) == "{ \"scene\": 1 }");
    REQUIRE(reader.Read("Project.json", bytes));
    CHECK(std::string(bytes.begin(), bytes.end()) == "{}");
    REQUIRE(reader.Read("Assets/Empty.txt", bytes));
    CHECK(bytes.empty());
    CHECK_FALSE(reader.Read("Assets/Nothing.scene", bytes));
    CHECK(reader.HasFolder("Assets/Scenes"));
    CHECK(reader.HasFolder("Assets"));
    CHECK_FALSE(reader.HasFolder("Assets/Scene"));   // (a folder, not a prefix)
    std::vector<std::string> scenes = reader.List("Assets/Scenes");
    std::sort(scenes.begin(), scenes.end());
    CHECK(scenes == std::vector<std::string>{ "Cave.scene", "Forest.scene" });

    // Edited by hand: the file's bytes no longer match their hash.
    {
        std::fstream edit(file, std::ios::binary | std::ios::in | std::ios::out);
        edit.seekp(24 + 3);   // (inside the first file's bytes, after the header)
        edit.put('X');
    }
    CHECK_FALSE(reader.Read("Assets/Scenes/Forest.scene", bytes, &error));
    CHECK(error.find("changed or damaged") != std::string::npos);
    CHECK(reader.Read("Assets/Scenes/Cave.scene", bytes));   // (the others are fine)

    // Not a pack.
    WriteFile(folder / "Other.raypack", "hello");
    PackReader other;
    CHECK_FALSE(other.Open(folder / "Other.raypack", error));
}

TEST_CASE("Packs: files compressed where that makes them smaller, read back exactly; an edited byte refused")
{
    TempFolder folder;
    const fs::path file = folder / "Game.raypack";
    std::string repeats, noise;
    for (int i = 0; i < 2000; ++i)
        repeats += "{ \"tree\": " + std::to_string(i % 7) + " }\n";
    uint32_t seed = 3;
    for (int i = 0; i < 4000; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        noise += char(seed >> 24);
    }
    std::string error;
    {
        PackWriter writer;
        REQUIRE(writer.Open(file, error));
        REQUIRE(writer.Add("Assets/Forest.scene", repeats.data(), repeats.size(), error));
        REQUIRE(writer.Add("Assets/Noise.bin", noise.data(), noise.size(), error));   // (no smaller: kept as it is)
        REQUIRE(writer.Add("Assets/Tiny.txt", "tiny", 4, error));
        REQUIRE(writer.Finish(error));
        CHECK(writer.BytesBefore() == repeats.size() + noise.size() + 4);
        CHECK(writer.Bytes() < noise.size() + repeats.size() / 10);
    }
    CHECK(fs::file_size(file) < repeats.size() / 2 + noise.size());
    PackReader reader;
    REQUIRE_MESSAGE(reader.Open(file, error), error);
    std::vector<uint8_t> bytes;
    REQUIRE(reader.Read("Assets/Forest.scene", bytes));
    CHECK(std::string(bytes.begin(), bytes.end()) == repeats);
    REQUIRE(reader.Read("Assets/Noise.bin", bytes));
    CHECK(std::string(bytes.begin(), bytes.end()) == noise);
    REQUIRE(reader.Read("Assets/Tiny.txt", bytes));
    CHECK(std::string(bytes.begin(), bytes.end()) == "tiny");

    // A byte of the compressed scene changed: it no longer decompresses to what was hashed.
    {
        std::fstream edit(file, std::ios::binary | std::ios::in | std::ios::out);
        edit.seekp(24 + 40);
        const int old = edit.peek();
        edit.seekp(24 + 40);
        edit.put(char(old ^ 0x5a));
    }
    CHECK_FALSE(reader.Read("Assets/Forest.scene", bytes, &error));
    CHECK(error.find("changed or damaged") != std::string::npos);
    CHECK(reader.Read("Assets/Noise.bin", bytes));
}

TEST_CASE("Packs: one made before compression (version 1) still read")
{
    TempFolder folder;
    const fs::path file = folder / "Old.raypack";
    {
        std::ofstream out(file, std::ios::binary);
        auto put = [&](auto value) { out.write(reinterpret_cast<const char*>(&value), sizeof value); };
        out.write("RAYPACK\0", 8);
        put(uint32_t(1));
        put(uint32_t(1));
        put(uint64_t(24 + 5));   // (the table, after the header and the one file's bytes)
        out.write("hello", 5);
        const std::string path = "Project.json";
        put(uint32_t(path.size()));
        out.write(path.data(), std::streamsize(path.size()));
        put(uint64_t(24));
        put(uint64_t(5));
        put(PackHash("hello", 5));
    }
    PackReader reader;
    std::string error;
    REQUIRE_MESSAGE(reader.Open(file, error), error);
    std::vector<uint8_t> bytes;
    REQUIRE(reader.Read("Project.json", bytes, &error));
    CHECK(std::string(bytes.begin(), bytes.end()) == "hello");
}

TEST_CASE("Packs: mounted in place of a folder, reads come from the pack and writes are refused")
{
    MountGuard guard;
    TempFolder folder;
    const fs::path file = folder / "Game.raypack";
    std::string error;
    {
        PackWriter writer;
        REQUIRE(writer.Open(file, error));
        REQUIRE(writer.Add("Assets/Textures/Rock.png", "png!", 4, error));
        REQUIRE(writer.Add("Assets/Scenes/Forest.scene", "forest", 6, error));
        REQUIRE(writer.Finish(error));
    }
    auto pack = std::make_shared<PackReader>();
    REQUIRE(pack->Open(file, error));
    const fs::path root = folder / "GameData";   // (not on disk)
    WriteFile(folder / "Outside.txt", "on disk");
    ContentFiles::Mount(root, pack);

    std::string text;
    CHECK(ReadTextFile(root / "Assets/Scenes/Forest.scene", text));
    CHECK(text == "forest");
    CHECK(ContentFiles::Exists(root / "Assets/Textures/Rock.png"));
    CHECK(ContentFiles::IsFolder(root / "Assets"));
    CHECK_FALSE(ContentFiles::Exists(root / "Assets/Missing.png"));
    CHECK(ContentFiles::InPack(root / "Cache/Anything"));
    CHECK_FALSE(WriteTextFile(root / "Assets/Scenes/New.scene", "nope"));   // (a built game is read-only)
    // Outside the root: the disk as usual.
    CHECK(ReadTextFile(folder / "Outside.txt", text));
    CHECK(text == "on disk");
    CHECK_FALSE(ContentFiles::InPack(folder / "Outside.txt"));
    std::vector<std::string> files = ContentFiles::ListFiles(root / "Assets");
    std::sort(files.begin(), files.end());
    CHECK(files == std::vector<std::string>{ "Scenes/Forest.scene", "Textures/Rock.png" });

    // Donut's file system over a folder of it (textures, compiled shaders).
    const std::shared_ptr<donut::vfs::IFileSystem> assets = ContentFiles::PackFileSystem(root / "Assets");
    REQUIRE(assets);
    CHECK(assets->fileExists("/Textures/Rock.png"));
    CHECK(assets->folderExists("/Scenes"));
    const std::shared_ptr<donut::vfs::IBlob> blob = assets->readFile("/Textures/Rock.png");
    REQUIRE(blob);
    CHECK(std::string(static_cast<const char*>(blob->data()), blob->size()) == "png!");
    int found = assets->enumerateFiles("/Scenes", { ".scene" }, [](std::string_view) {});
    CHECK(found == 1);
    CHECK_FALSE(assets->writeFile("/Textures/New.png", "x", 1));
    CHECK_FALSE(ContentFiles::PackFileSystem(folder / "Elsewhere"));

    ContentFiles::Unmount();
    CHECK_FALSE(ContentFiles::Exists(root / "Assets/Scenes/Forest.scene"));
}

TEST_CASE("Packs: a project written into one and opened from it as the player does, its meshes imported, not their sources")
{
    MountGuard guard;
    TempFolder folder;
    std::string error;
    REQUIRE(Project::Create(folder / "Game", error));
    const fs::path project = folder / "Game";
    WriteFile(project / "Assets/Models/SM_Cube.fbx", StarterCubeFbx());
    WriteFile(project / "Assets/Scenes/Forest.scene", "{ \"version\": 1, \"instances\": [] }");
    WriteFile(project / "Assets/Scenes/Forest.scene.terrain/1a2b3c4d5e6f.bin", "sculpted");
    WriteFile(project / "Assets/Materials/M_Rock.material", "{ \"version\": 1 }");
    WriteFile(project / "UserSettings/EditorLayout.ini", "personal");
    WriteFile(project / "Assets/Code/Coins.cpp", "// code");

    std::ostringstream log;
    const fs::path file = folder / "Out" / "Game.raypack";
    fs::create_directories(file.parent_path());
    GamePackOptions everything;
    everything.usedOnly = false;   // (nothing in the scene uses the cube: see the next test for what a game takes)
    REQUIRE_MESSAGE(WriteGamePack(project, file, log, error, everything), error);
    INFO(log.str());
    CHECK(log.str().find("1 meshes (1 imported now)") != std::string::npos);

    auto pack = std::make_shared<PackReader>();
    REQUIRE(pack->Open(file, error));
    CHECK(pack->Has("Project.json"));
    CHECK(pack->Has("Assets/Scenes/Forest.scene"));
    CHECK(pack->Has("Assets/Scenes/Forest.scene.meta"));
    CHECK(pack->Has("Assets/Scenes/Forest.scene.terrain/1a2b3c4d5e6f.bin"));   // (not an asset, but the scene's)
    CHECK(pack->Has("Assets/Models/SM_Cube.fbx.meta"));
    CHECK_FALSE(pack->Has("Assets/Models/SM_Cube.fbx"));     // (the source: its imported form instead)
    CHECK_FALSE(pack->HasFolder("UserSettings"));
    CHECK_FALSE(pack->HasFolder("Assets/Code"));   // (its library goes beside the pack, its source nowhere)
    CHECK(pack->Has("Cache/AssetTable.json"));

    // Opened as the player does: the pack in place of a folder that isn't on disk.
    // (Its full path, as the player mounts it: a Mac's temporary folder is reached through a link.)
    const fs::path root = fs::weakly_canonical(folder / "Out" / "GameData");
    ContentFiles::Mount(root, pack);
    const std::optional<Project> opened = Project::Open(root, error);
    REQUIRE_MESSAGE(opened, error);
    CHECK(opened->Name() == "Game");
    CHECK_FALSE(fs::exists(root));   // (nothing made on disk)
    std::string table;
    REQUIRE(ReadTextFile(opened->CacheFolder() / "AssetTable.json", table));
    std::vector<AssetRecord> records;
    REQUIRE(ParseAssetTable(table, records, error));
    AssetDatabase assets(opened->AssetsFolder(), opened->CacheFolder() / "AssetHashes.json");
    assets.SetFrozen(records);
    CHECK(assets.Refresh().empty());
    const AssetRecord* cube = assets.FindByPath("Models/SM_Cube.fbx");
    REQUIRE(cube);
    CHECK(cube->type == AssetType::Mesh);
    // Its mesh as the cache has it, without the source.
    MeshData mesh;
    CHECK(ReadMeshCache(MeshCachePath(opened->CacheFolder(), cube->guid), { cube->contentHash, cube->state.size, kMeshImporterVersion }, mesh));
    CHECK(mesh.TriangleCount() == 12);
    std::string scene;
    CHECK(ReadTextFile(opened->AssetsFolder() / "Scenes/Forest.scene", scene));
    CHECK(scene.find("instances") != std::string::npos);
}

namespace
{
    // A small TGA picture (a texture asset stb reads): `size` x `size`, one colour.
    std::string SmallTga(int size, uint8_t r, uint8_t g, uint8_t b)
    {
        std::string tga(18, '\0');
        tga[2] = 2;   // (uncompressed true colour)
        tga[12] = char(size & 0xff);
        tga[13] = char(size >> 8);
        tga[14] = char(size & 0xff);
        tga[15] = char(size >> 8);
        tga[16] = 32;
        tga[17] = 0x28;   // (rows from the top, 8 bits of alpha)
        for (int i = 0; i < size * size; ++i)
            tga += std::string{ char(b), char(g), char(r), char(255) };
        return tga;
    }
}

TEST_CASE("Packs: a game takes only what its scenes use, its pictures as compressed textures")
{
    MountGuard guard;
    TempFolder folder;
    std::string error;
    std::optional<Project> created = Project::Create(folder / "Game", error);
    REQUIRE(created);
    const fs::path project = folder / "Game";
    // A scene placing a prefab whose material has a colour texture; beside them, things nothing uses.
    const Guid scene = Guid::Generate(), prefab = Guid::Generate(), material = Guid::Generate(), color = Guid::Generate(),
               normal = Guid::Generate(), unusedTexture = Guid::Generate(), unusedMaterial = Guid::Generate();
    auto withMeta = [&](const std::string& path, const Guid& guid, const std::string& content) {
        WriteFile(project / "Assets" / path, content);
        WriteFile(project / "Assets" / (path + ".meta"), "{ \"guid\": \"" + guid.ToString() + "\" }");
    };
    withMeta("Textures/T_Rock_BaseColor.tga", color, SmallTga(8, 200, 100, 50));
    withMeta("Textures/T_Rock_Normal.tga", normal, SmallTga(8, 128, 128, 255));
    withMeta("Textures/T_Unused.tga", unusedTexture, SmallTga(8, 0, 0, 0));
    withMeta("Materials/M_Rock.material", material, "{ \"version\": 1, \"shader\": \"standard\", \"properties\": { \"BaseColorMap\": \""
        + color.ToString() + "\", \"NormalMap\": \"" + normal.ToString() + "\" } }");
    withMeta("Materials/M_Unused.material", unusedMaterial, "{ \"version\": 1, \"properties\": { \"BaseColorMap\": \""
        + unusedTexture.ToString() + "\" } }");
    withMeta("Prefabs/Rock.prefab", prefab, "{ \"version\": 1, \"parts\": [ { \"material\": \"" + material.ToString() + "\" } ] }");
    const Guid heightmap = Guid::Generate();
    withMeta("Textures/T_Heights.tga", heightmap, SmallTga(8, 90, 90, 90));
    // Animation files: a character's clip named by the scene's Animator (by the clip's GUID, which its
    // sidecar lists), a file of animations whose clip the game's code plays by name, and a file of
    // animations and another character's file that nothing uses.
    const Guid hero = Guid::Generate(), wave = Guid::Generate(), moves = Guid::Generate(), other = Guid::Generate(),
               dances = Guid::Generate();
    WriteFile(project / "Assets" / "Code" / "Player.cpp", "void Walk(ray::Animator& animator) { animator.Play(\"Run\"); }\n");
    auto meshFile = [&](const std::string& path, const Guid& guid, const std::string& clip, const Guid& clipGuid, bool slots) {
        WriteFile(project / "Assets" / path, "not a real mesh");
        WriteFile(project / "Assets" / (path + ".meta"), "{ \"guid\": \"" + guid.ToString() + "\", \"clips\": { \"" + clip + "\": \""
            + clipGuid.ToString() + "\" }" + (slots ? ", \"materials\": { \"Body\": \"\" }" : "") + " }");
    };
    meshFile("Characters/Hero.fbx", hero, "Wave", wave, true);
    meshFile("Animations/Moves.fbx", moves, "Run", Guid::Generate(), false);
    meshFile("Characters/Other.fbx", other, "Idle", Guid::Generate(), true);
    meshFile("Animations/Dances.fbx", dances, "Dance", Guid::Generate(), false);
    withMeta("Scenes/Main.scene", scene, "{ \"version\": 1, \"instances\": [ { \"prefab\": \"" + prefab.ToString()
        + "\", \"added\": { \"Animator\": { \"clip\": \"" + wave.ToString() + "\" } } } ], \"terrain\": { \"steps\": [ { \"type\": \"heightmap\", \"texture\": \""
        + heightmap.ToString() + "\" } ] } }");
    created->SetGameScenes({ scene });
    REQUIRE(created->Save(error));

    // What the game uses, and which textures are colour.
    {
        std::optional<Project> opened = Project::Open(project, error);
        REQUIRE(opened);
        AssetDatabase assets(opened->AssetsFolder(), opened->CacheFolder() / "AssetHashes.json");
        assets.Refresh();
        const GameAssetUse use = FindGameAssets(*opened, assets, [](const std::string& name) -> std::optional<TextureUse> {
            if (name == "BaseColorMap")
                return TextureUse::Color;
            if (name == "NormalMap")
                return TextureUse::Normal;
            return std::nullopt;
        });
        CHECK(use.assets.count(scene));
        CHECK(use.assets.count(prefab));
        CHECK(use.assets.count(material));
        CHECK(use.assets.count(color));
        CHECK(use.assets.count(normal));
        CHECK_FALSE(use.assets.count(unusedTexture));
        CHECK_FALSE(use.assets.count(unusedMaterial));
        CHECK(use.textureUse.at(color) == TextureUse::Color);
        CHECK(use.textureUse.at(normal) == TextureUse::Normal);
        CHECK(use.pictures.count(heightmap));      // (a scene's own: read on the CPU)
        CHECK(use.assets.count(hero));             // (its clip named by an Animator)
        CHECK(use.assets.count(moves));            // (its clip named in the code)
        CHECK_FALSE(use.assets.count(other));
        CHECK_FALSE(use.assets.count(dances));
        CHECK_FALSE(use.pictures.count(color));    // (a material's: the GPU's alone)

        // One scene's (the editor reads them before opening it): the same, but not what only code names.
        const GameAssetUse one = FindSceneAssets(*opened, assets, scene, [](const std::string& name) -> std::optional<TextureUse> {
            return name == "BaseColorMap" ? std::optional<TextureUse>(TextureUse::Color) : std::nullopt;
        });
        CHECK(one.assets.count(prefab));
        CHECK(one.assets.count(color));
        CHECK(one.textureUse.at(color) == TextureUse::Color);
        CHECK(one.assets.count(hero));             // (named by the scene's Animator)
        CHECK_FALSE(one.assets.count(moves));      // (named only in code: not read)
        CHECK_FALSE(one.assets.count(unusedTexture));
    }

    std::ostringstream log;
    const fs::path file = folder / "Out" / "Game.raypack";
    REQUIRE_MESSAGE(WriteGamePack(project, file, log, error), error);
    INFO(log.str());
    CHECK(log.str().find("Compressing 3 textures") != std::string::npos);
    CHECK(log.str().find("3 textures compressed") != std::string::npos);
    CHECK(log.str().find("Of it: textures ") != std::string::npos);   // (where the size goes)
    auto pack = std::make_shared<PackReader>();
    REQUIRE(pack->Open(file, error));
    CHECK(pack->Has("Assets/Textures/T_Heights.tga"));   // (the terrain reads its grey levels)
    CHECK(pack->Has("Assets/Scenes/Main.scene"));
    CHECK(pack->Has("Assets/Materials/M_Rock.material"));
    CHECK(pack->Has("Assets/Textures/T_Rock_BaseColor.tga.meta"));
    CHECK_FALSE(pack->Has("Assets/Textures/T_Rock_BaseColor.tga"));   // (its compressed copy instead)
    CHECK_FALSE(pack->Has("Assets/Materials/M_Unused.material"));
    CHECK_FALSE(pack->Has("Assets/Textures/T_Unused.tga.meta"));
    std::vector<std::string> compressed = pack->List("Cache/Textures");
    REQUIRE(compressed.size() == 3);
    // The colour texture's copy is made for colour, the normal map's for data.
    for (const std::string& name : compressed)
    {
        std::vector<uint8_t> bytes;
        REQUIRE(pack->Read("Cache/Textures/" + name, bytes));
        DdsInfo info;
        REQUIRE(ReadDdsInfo(bytes, info));
        if (name.rfind(heightmap.ToString(), 0) != 0)
            CHECK(info.srgb == (name.rfind(color.ToString(), 0) == 0));
    }
    // The table lists what's packed; the copies were kept in the project's Cache for the next time.
    std::vector<uint8_t> table;
    REQUIRE(pack->Read("Cache/AssetTable.json", table));
    CHECK(std::string(table.begin(), table.end()).find("M_Unused") == std::string::npos);
    CHECK(fs::exists(project / "Cache" / "Textures"));
    std::ostringstream again;
    REQUIRE(WriteGamePack(project, file, again, error));
    CHECK(again.str().find("Compressing") == std::string::npos);
}

TEST_CASE("Packs: a game holds its materials' and terrain layers' packed maps, not textures used only in them")
{
    MountGuard guard;
    TempFolder folder;
    std::string error;
    std::optional<Project> created = Project::Create(folder / "Game", error);
    REQUIRE(created);
    const fs::path project = folder / "Game";
    auto withMeta = [&](const std::string& path, const Guid& guid, const std::string& content) {
        WriteFile(project / "Assets" / path, content);
        WriteFile(project / "Assets" / (path + ".meta"), "{ \"guid\": \"" + guid.ToString() + "\" }");
    };
    // A material: an ORM (roughness green, metallic blue) and a height map, two textures: packed. A
    // terrain layer: a roughness map and a height map, packed. The terrain's height map is also another
    // material's colour map: kept.
    const Guid scene = Guid::Generate(), prefab = Guid::Generate(), rock = Guid::Generate(), sand = Guid::Generate(),
               orm = Guid::Generate(), height = Guid::Generate(), groundRough = Guid::Generate(), groundHeight = Guid::Generate();
    withMeta("Textures/Rock_ORM.tga", orm, SmallTga(8, 255, 120, 0));
    withMeta("Textures/Rock_Height.tga", height, SmallTga(8, 90, 90, 90));
    withMeta("Textures/Ground_Rough.tga", groundRough, SmallTga(8, 200, 200, 200));
    withMeta("Textures/Ground_Height.tga", groundHeight, SmallTga(8, 60, 60, 60));
    withMeta("Materials/M_Rock.material", rock, "{ \"version\": 2, \"properties\": { \"RoughnessMap\": { \"texture\": \"" + orm.ToString()
        + "\", \"channel\": \"G\" }, \"MetallicMap\": { \"texture\": \"" + orm.ToString() + "\", \"channel\": \"B\" }, \"HeightMap\": \""
        + height.ToString() + "\" } }");
    withMeta("Materials/M_Sand.material", sand, "{ \"version\": 2, \"properties\": { \"BaseColorMap\": \"" + groundHeight.ToString() + "\" } }");
    withMeta("Prefabs/Rock.prefab", prefab, "{ \"version\": 1, \"parts\": [ { \"material\": \"" + rock.ToString() + "\" }, { \"material\": \""
        + sand.ToString() + "\" } ] }");
    withMeta("Scenes/Main.scene", scene, "{ \"version\": 1, \"instances\": [ { \"prefab\": \"" + prefab.ToString()
        + "\", \"added\": { \"Terrain\": { \"layers\": [ { \"name\": \"Ground\", \"tiling\": 4, \"roughness\": \"" + groundRough.ToString()
        + "\", \"height\": \"" + groundHeight.ToString() + "\", \"heightChannel\": \"Red\" } ] } } } ] }");
    created->SetGameScenes({ scene });
    REQUIRE(created->Save(error));

    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"S\" model Standard\n"
                              "// [Property] texture BaseColorMap \"Base Color Map\" srgb white\n"
                              "// [Property] texture RoughnessMap \"Roughness Map\" white channel\n"
                              "// [Property] texture MetallicMap \"Metallic Map\" white channel\n"
                              "// [Property] texture HeightMap \"Height Map\" white channel\n", header, errors));
    GamePackOptions options;
    options.packsOf = [&](const fs::path& file, const AssetDatabase& assets) {
        MaterialAsset material;
        std::string why;
        if (!ReadMaterialFile(file, material, why))
            return std::vector<TexturePack>();
        return PlanTexturePacks(header, material.values, [&](const Guid& guid) { return assets.Find(guid); });
    };
    std::ostringstream log;
    const fs::path file = folder / "Out" / "Game.raypack";
    REQUIRE_MESSAGE(WriteGamePack(project, file, log, error, options), error);
    INFO(log.str());
    CHECK(log.str().find("Packed 2 textures of roughness, metallic and height maps") != std::string::npos);
    CHECK(log.str().find("3 textures used only in them left out") != std::string::npos);
    auto pack = std::make_shared<PackReader>();
    REQUIRE(pack->Open(file, error));
    std::vector<std::string> textures = pack->List("Cache/Textures");
    size_t packedFiles = 0;
    for (const std::string& name : textures)
    {
        packedFiles += name.rfind("packed-", 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".dds") == 0;
        if (name.rfind("packed-", 0) == 0 && name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0)
            CHECK(std::find(textures.begin(), textures.end(), name.substr(0, name.size() - 5) + ".dds") != textures.end());
        // Left out: the ORM, the rock's height map and the ground's roughness map, used only packed.
        CHECK_MESSAGE(name.rfind(orm.ToString(), 0) != 0, name);
        CHECK_MESSAGE(name.rfind(height.ToString(), 0) != 0, name);
        CHECK_MESSAGE(name.rfind(groundRough.ToString(), 0) != 0, name);
    }
    CHECK(packedFiles == 2);
    // Kept: the ground's height map (the sand's colour too), its compressed copy.
    CHECK(std::any_of(textures.begin(), textures.end(), [&](const std::string& name) { return name.rfind(groundHeight.ToString(), 0) == 0; }));
    // The left-out textures stay in the asset table (the game works the packed files' names out from it).
    std::vector<uint8_t> table;
    REQUIRE(pack->Read("Cache/AssetTable.json", table));
    CHECK(std::string(table.begin(), table.end()).find("Rock_ORM.tga") != std::string::npos);
    CHECK_FALSE(pack->Has("Assets/Textures/Rock_ORM.tga"));

    // The terrain layer's pack from its saved fields is the one the editor makes from the shader's.
    std::optional<Project> opened = Project::Open(project, error);
    REQUIRE(opened);
    AssetDatabase assets(opened->AssetsFolder(), opened->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    Json::Value layer(Json::objectValue);
    layer["tiling"] = 4;
    layer["roughness"] = groundRough.ToString();
    layer["height"] = groundHeight.ToString();
    TexturePack fromLayer;
    REQUIRE(PlanTerrainLayerPack(layer, [&](const Guid& guid) { return assets.Find(guid); }, fromLayer));
    CHECK(std::find(textures.begin(), textures.end(), fromLayer.FileName()) != textures.end());
}

TEST_CASE("Packs: a game holds the sounds its scenes play, stored as they are so they can stream")
{
    MountGuard guard;
    TempFolder folder;
    std::string error;
    std::optional<Project> created = Project::Create(folder / "Game", error);
    REQUIRE(created);
    const fs::path project = folder / "Game";
    const Guid scene = Guid::Generate(), music = Guid::Generate(), unused = Guid::Generate();
    // (A WAV's header and silence: enough for the pack, which doesn't read it.)
    std::string wav = "RIFF....WAVEfmt ";
    wav += std::string(20000, '\0');
    WriteFile(project / "Assets/Sounds/Music.wav", wav);
    WriteFile(project / "Assets/Sounds/Music.wav.meta", "{ \"guid\": \"" + music.ToString() + "\" }");
    WriteFile(project / "Assets/Sounds/Unused.wav", wav);
    WriteFile(project / "Assets/Sounds/Unused.wav.meta", "{ \"guid\": \"" + unused.ToString() + "\" }");
    WriteFile(project / "Assets/Scenes/Main.scene", "{ \"version\": 1, \"instances\": [ { \"added\": { \"SoundSource\": { \"sound\": \""
        + music.ToString() + "\", \"playOnStart\": true } } } ] }");
    WriteFile(project / "Assets/Scenes/Main.scene.meta", "{ \"guid\": \"" + scene.ToString() + "\" }");
    created->SetGameScenes({ scene });
    REQUIRE(created->Save(error));
    std::ostringstream log;
    const fs::path file = folder / "Out" / "Game.raypack";
    REQUIRE_MESSAGE(WriteGamePack(project, file, log, error), error);
    auto pack = std::make_shared<PackReader>();
    REQUIRE(pack->Open(file, error));
    CHECK(pack->Has("Assets/Sounds/Music.wav"));
    CHECK_FALSE(pack->Has("Assets/Sounds/Unused.wav"));   // (nothing plays it)
    uint64_t offset = 0, size = 0;
    CHECK(pack->Span("Assets/Sounds/Music.wav", offset, size));   // (uncompressed, though it would shrink)
    CHECK(size == wav.size());
    // Found where the game looks for it, a part of the pack to stream.
    ContentFiles::Mount(project, pack);
    fs::path where;
    REQUIRE(ContentFiles::Locate(project / "Assets/Sounds/Music.wav", where, offset, size));
    CHECK(where == pack->File());
    CHECK(size == wav.size());
}

TEST_CASE("Packs: the build summary says where a pack's size goes, biggest kinds first")
{
    std::map<std::string, std::pair<uint64_t, uint64_t>> sizes;
    sizes["the rest"] = { 3 * 1024 * 1024, 3 * 1024 * 1024 };
    sizes["textures"] = { 380ull * 1024 * 1024, 590ull * 1024 * 1024 };
    sizes["shaders"] = { 1024 * 1024 / 2, 2 * 1024 * 1024 };
    sizes["micromaps"] = { 0, 0 };
    CHECK(PackBreakdown(sizes) == "textures 380 MB (590 MB before), shaders 0.5 MB (2.0 MB before), the rest 3.0 MB");
    CHECK(PackBreakdown({}) == "nothing");
}

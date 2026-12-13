// RayEngine - a terrain's hand edits (terrain T2, decision 0007): the data file, the store that
// holds them, the brushes and the ray that finds the ground under the cursor.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TerrainEdits.h"
#include "TestFiles.h"
#include "editor/Commands.h"
#include "ProjectContent.h"
#include "project/AssetDatabase.h"
#include "project/Project.h"
#include "scene/Components.h"

#include <cmath>
#include <fstream>
#include <iterator>

using namespace ray;
using namespace donut::math;

namespace
{
    std::vector<uint8_t> ReadBytes(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }
}

TEST_CASE("Terrain data file: only the squares with changes, read back exactly; a newer chunk kind kept")
{
    TerrainEdits edits;
    edits.resolution = 129;   // 3 squares a side (64, 64, 1)
    edits.sculpt.assign(129 * 129, 0.f);
    edits.sculpt[10 * 129 + 20] = 1.5f;      // square (0, 0)
    edits.sculpt[128 * 129 + 128] = -2.f;    // square (2, 2): the far corner's lone sample
    TerrainRawChunk future;
    future.kind = 99;
    future.chunkX = 1;
    future.payload = { 1, 2, 3 };
    edits.unknown.push_back(future);
    const std::vector<uint8_t> bytes = WriteTerrainData(edits);
    // Header 20 bytes; two sculpt chunks (64x64 and 1x1 floats) and the kept one, each 20 bytes of heading.
    CHECK(bytes.size() == 20 + (20 + 64 * 64 * 4) + (20 + 4) + (20 + 3));

    TerrainEdits back;
    std::string error;
    REQUIRE(ReadTerrainData(bytes, back, error));
    CHECK(back.resolution == 129);
    REQUIRE(back.sculpt.size() == 129 * 129);
    CHECK(back.sculpt[10 * 129 + 20] == doctest::Approx(1.5f));
    CHECK(back.sculpt[128 * 129 + 128] == doctest::Approx(-2.f));
    CHECK(back.sculpt[5] == 0.f);
    REQUIRE(back.unknown.size() == 1);
    CHECK(back.unknown[0].kind == 99u);
    CHECK(back.unknown[0].payload == std::vector<uint8_t>{ 1, 2, 3 });
    CHECK(WriteTerrainData(back) == bytes);   // (and written again the same)

    // Not one, newer, or cut short: refused, saying why.
    CHECK_FALSE(ReadTerrainData({ 1, 2, 3 }, back, error));
    std::vector<uint8_t> newer = bytes;
    newer[4] = 9;
    CHECK_FALSE(ReadTerrainData(newer, back, error));
    CHECK(error.find("newer") != std::string::npos);
    std::vector<uint8_t> cut(bytes.begin(), bytes.begin() + 60);
    CHECK_FALSE(ReadTerrainData(cut, back, error));
    CHECK(error.find("cut short") != std::string::npos);
    // No edits at all: just the header.
    CHECK(WriteTerrainData(TerrainEdits()).size() == 20);
}

TEST_CASE("Terrain edit store: loaded from the scene's folder, saved there, unused files cleaned up, unsaved changes forgotten")
{
    const test::TempFolder temp;
    const std::filesystem::path folder = TerrainDataFolder(temp.Path() / "Island.scene");
    CHECK(folder.filename() == "Island.scene.terrain");
    TerrainEditStore store;
    // Nothing yet: empty edits, no file.
    std::string warning;
    TerrainEdits* edits = store.Get("aaaaaaaaaaaa", folder, &warning);
    REQUIRE(edits);
    CHECK(edits->Empty());
    CHECK(warning.find("missing") != std::string::npos);
    CHECK(store.Get("", folder) == nullptr);

    // A change in a square: noted, counted.
    const uint64_t before = store.Revision("aaaaaaaaaaaa");
    store.SetSculpt("aaaaaaaaaaaa", 65, { 10, 10, 12, 11 }, { 3.f, 4.f });
    CHECK(store.Revision("aaaaaaaaaaaa") > before);
    const auto changes = store.TakeChanges();
    REQUIRE(changes.count("aaaaaaaaaaaa"));
    CHECK(changes.at("aaaaaaaaaaaa").x0 == 10);
    CHECK(changes.at("aaaaaaaaaaaa").x1 == 12);
    CHECK(store.TakeChanges().empty());
    CHECK(store.Sculpt("aaaaaaaaaaaa", 65, { 10, 10, 12, 11 }) == std::vector<float>{ 3.f, 4.f });

    // A copy under another name (copy on write); an unused file beside them.
    store.Clone("aaaaaaaaaaaa", "bbbbbbbbbbbb");
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "cccccccccccc.bin") << "old";
    std::string error;
    REQUIRE(store.Save(folder, { "aaaaaaaaaaaa", "bbbbbbbbbbbb" }, error));
    CHECK(std::filesystem::exists(folder / "aaaaaaaaaaaa.bin"));
    CHECK(std::filesystem::exists(folder / "bbbbbbbbbbbb.bin"));
    CHECK_FALSE(std::filesystem::exists(folder / "cccccccccccc.bin"));   // (nothing names it)
    CHECK_FALSE(std::filesystem::exists(folder / "aaaaaaaaaaaa.bin.tmp"));
    TerrainEdits read;
    REQUIRE(ReadTerrainData(ReadBytes(folder / "bbbbbbbbbbbb.bin"), read, error));
    CHECK(read.sculpt[10 * 65 + 11] == doctest::Approx(4.f));

    // Another store (the editor opened again) reads it back.
    TerrainEditStore again;
    const TerrainEdits* loaded = again.Get("aaaaaaaaaaaa", folder);
    REQUIRE(loaded);
    CHECK(loaded->sculpt[10 * 65 + 10] == doctest::Approx(3.f));

    // A change never saved is forgotten: the next read is the file's.
    again.SetSculpt("aaaaaaaaaaaa", 65, { 0, 0, 1, 1 }, { 9.f });
    again.TakeChanges();
    again.DiscardUnsaved();
    CHECK(again.TakeChanges().count("aaaaaaaaaaaa"));   // (its tiles made again)
    loaded = again.Get("aaaaaaaaaaaa", folder);
    CHECK(loaded->sculpt[0] == 0.f);
    CHECK(loaded->sculpt[10 * 65 + 10] == doctest::Approx(3.f));

    // Nothing named any more: the files go, and the empty folder with them.
    REQUIRE(store.Save(folder, {}, error));
    CHECK_FALSE(std::filesystem::exists(folder));
}

TEST_CASE("Terrain edits: read at another resolution between samples")
{
    TerrainEdits edits;
    edits.resolution = 3;
    edits.sculpt = { 0.f, 0.f, 0.f, 0.f, 4.f, 0.f, 0.f, 0.f, 0.f };
    const std::vector<float> finer = edits.SculptAt(5);
    REQUIRE(finer.size() == 25);
    CHECK(finer[2 * 5 + 2] == doctest::Approx(4.f));    // the middle stays the middle
    CHECK(finer[2 * 5 + 1] == doctest::Approx(2.f));    // halfway to the edge
    CHECK(finer[0] == doctest::Approx(0.f));
    CHECK(edits.SculptAt(3) == edits.sculpt);
}

TEST_CASE("Brushes: Raise most in the middle and nothing past the radius; Shift lowers; Smooth, Flatten, Set Height; kept within Height")
{
    TerrainGrid grid;
    grid.width = grid.length = 64.f;
    grid.height = 100.f;
    grid.resolution = 65;   // a sample a metre
    std::vector<float> base(65 * 65, 10.f);
    std::vector<float> sculpt;
    SculptBrush brush;
    brush.radius = 8.f;
    brush.strength = 1.f;
    brush.falloff = 0.5f;
    CHECK(BrushWeight(brush, 0.f) == doctest::Approx(1.f));
    CHECK(BrushWeight(brush, 4.f) == doctest::Approx(1.f));   // (inside the hard part)
    CHECK(BrushWeight(brush, 6.f) > 0.f);
    CHECK(BrushWeight(brush, 6.f) < 1.f);
    CHECK(BrushWeight(brush, 8.f) == doctest::Approx(0.f));

    const float2 centre(32.f, 32.f);
    const SampleRect rect = grid.Around(centre, brush.radius);
    CHECK(rect.x0 <= 24);
    CHECK(rect.x1 >= 41);
    auto at = [&](const std::vector<float>& values, int x, int z) {
        return values[size_t(z - rect.z0) * size_t(rect.x1 - rect.x0) + size_t(x - rect.x0)];
    };
    const std::vector<float> raised = ApplyBrush(brush, grid, base, sculpt, centre, 0.5f, 0.f, rect);
    CHECK(at(raised, 32, 32) == doctest::Approx(1.f));   // a quarter of the radius a second, half a second
    CHECK(at(raised, 32 + 9, 32) == doctest::Approx(0.f));   // past the radius
    CHECK(at(raised, 32 + 6, 32) < at(raised, 32, 32));
    brush.invert = true;
    const std::vector<float> lowered = ApplyBrush(brush, grid, base, sculpt, centre, 0.5f, 0.f, rect);
    CHECK(at(lowered, 32, 32) == doctest::Approx(-1.f));
    brush.invert = false;

    // Smooth: a spike comes down towards its neighbours.
    sculpt.assign(65 * 65, 0.f);
    sculpt[32 * 65 + 32] = 9.f;
    brush.tool = SculptTool::Smooth;
    const std::vector<float> smoothed = ApplyBrush(brush, grid, base, sculpt, centre, 1.f, 0.f, rect);
    CHECK(at(smoothed, 32, 32) < 9.f);
    CHECK(at(smoothed, 31, 32) > 0.f);

    // Flatten towards the stroke's height; Set Height towards the brush's; both kept within 0 and Height.
    sculpt.assign(65 * 65, 0.f);
    brush.tool = SculptTool::Flatten;
    const std::vector<float> flattened = ApplyBrush(brush, grid, base, sculpt, centre, 10.f, 4.f, rect);
    CHECK(at(flattened, 32, 32) == doctest::Approx(-6.f));   // (to 4 m from 10)
    brush.tool = SculptTool::SetHeight;
    brush.height = 250.f;
    const std::vector<float> capped = ApplyBrush(brush, grid, base, sculpt, centre, 10.f, 0.f, rect);
    CHECK(at(capped, 32, 32) == doctest::Approx(90.f));   // (100 m at most)
}

TEST_CASE("The ground under the cursor: a ray meets the heightfield where it rises, or misses it")
{
    TerrainGrid grid;
    grid.width = grid.length = 100.f;
    grid.height = 50.f;
    grid.resolution = 101;
    std::vector<float> heights(101 * 101, 5.f);
    for (int z = 0; z < 101; ++z)
        for (int x = 60; x < 101; ++x)
            heights[size_t(z) * 101 + size_t(x)] = 20.f;   // a step up past x = 60
    const float3 origin(-50.f, 0.f, -50.f);   // the terrain's corner

    // Straight down at (0, 0) in the world: terrain (50, 50), 5 m high.
    auto hit = RayHitTerrain(grid, heights, origin, float3(0.f, 100.f, 0.f), float3(0.f, -1.f, 0.f));
    REQUIRE(hit);
    CHECK(hit->y == doctest::Approx(5.f).epsilon(0.01));
    CHECK(hit->x == doctest::Approx(0.f).epsilon(0.01));
    // Level along +X at 10 m: meets the step's face near x = 59..60 in the terrain.
    hit = RayHitTerrain(grid, heights, origin, float3(-50.f, 10.f, 0.f), float3(1.f, 0.f, 0.f));
    REQUIRE(hit);
    CHECK(hit->x - origin.x > 59.f);
    CHECK(hit->x - origin.x < 61.f);
    // Away from it, or past its edge: nothing.
    CHECK_FALSE(RayHitTerrain(grid, heights, origin, float3(0.f, 100.f, 0.f), float3(0.f, 1.f, 0.f)));
    CHECK_FALSE(RayHitTerrain(grid, heights, origin, float3(200.f, 100.f, 0.f), float3(0.f, -1.f, 0.f)));
    CHECK(HeightAt(grid, heights, float2(80.f, 10.f)) == doctest::Approx(20.f));
}

TEST_CASE("Sculpting: a stroke is one undo step; the first stroke gives the terrain its own data (copy on write)")
{
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    TerrainEditStore store;
    auto create = std::make_unique<CreateObjectCommand>(BuiltinPrefabGuid(kGroupPrefab), "Terrain", "Terrain");
    const CreateObjectCommand* created = create.get();
    REQUIRE(history.Execute(std::move(create), scene));
    const std::string id = created->PlacedId();
    flecs::entity terrain = document.FindInstance(id);
    REQUIRE(terrain);
    const auto added = SceneDocument::AddedComponents(terrain);
    REQUIRE(added.size() == 1);
    const std::string componentId = added.begin()->first;
    CHECK(terrain.get<Terrain>().data.empty());

    const int res = 9;
    auto dab = [&](const SampleRect& rect, float before, float after, bool makesData, const std::string& data) {
        SculptCommand::Dab d;
        d.instance = id;
        d.componentId = componentId;
        d.data = data;
        d.resolution = res;
        d.rect = rect;
        const size_t n = size_t(rect.x1 - rect.x0) * size_t(rect.z1 - rect.z0);
        d.before = store.Find(data) ? store.Sculpt(data, res, rect) : std::vector<float>(n, before);   // (as the brush reads it)
        d.after.assign(n, after);
        d.makesData = makesData;
        return std::make_unique<SculptCommand>(std::move(d), 77, store);
    };
    // The first dab makes data "abc", the second (same stroke) carries on in it, partly overlapping.
    REQUIRE(history.Execute(dab({ 0, 0, 3, 3 }, 0.f, 1.f, true, "abc"), scene));
    CHECK(document.FindInstance(id).get<Terrain>().data == "abc");
    REQUIRE(history.Execute(dab({ 2, 2, 5, 5 }, 1.f, 2.f, false, "abc"), scene));   // (2,2) was 1 from the first dab
    auto at = [&](int x, int z) { return store.Sculpt("abc", res, { x, z, x + 1, z + 1 })[0]; };
    CHECK(at(0, 0) == 1.f);
    CHECK(at(2, 2) == 2.f);
    CHECK(at(4, 4) == 2.f);
    CHECK(at(4, 0) == 0.f);    // in the merged square but in neither dab: untouched

    // One undo takes back the whole stroke and the data field.
    REQUIRE(history.Undo(scene));
    CHECK(at(0, 0) == 0.f);
    CHECK(at(2, 2) == 0.f);
    CHECK(at(4, 4) == 0.f);
    CHECK(document.FindInstance(id).get<Terrain>().data.empty());
    REQUIRE(history.Redo(scene));
    CHECK(at(2, 2) == 2.f);
    CHECK(at(0, 0) == 1.f);
    CHECK(document.FindInstance(id).get<Terrain>().data == "abc");

    // A second stroke (another gesture) is its own undo step.
    {
        SculptCommand::Dab d;
        d.instance = id;
        d.componentId = componentId;
        d.data = "abc";
        d.resolution = res;
        d.rect = { 6, 6, 7, 7 };
        d.before = { 0.f };
        d.after = { 5.f };
        REQUIRE(history.Execute(std::make_unique<SculptCommand>(std::move(d), 78, store), scene));
    }
    CHECK(at(6, 6) == 5.f);
    REQUIRE(history.Undo(scene));
    CHECK(at(6, 6) == 0.f);
    CHECK(at(2, 2) == 2.f);
}

TEST_CASE("Sculpting a copied terrain: its new data starts as a copy, the original is left alone")
{
    TerrainEditStore store;
    store.SetSculpt("orig", 5, { 0, 0, 5, 5 }, std::vector<float>(25, 3.f));
    TerrainEdits& copy = store.Clone("orig", "mine");
    REQUIRE(copy.sculpt.size() == 25);
    store.SetSculpt("mine", 5, { 1, 1, 2, 2 }, { 9.f });
    CHECK(store.Sculpt("mine", 5, { 1, 1, 2, 2 })[0] == 9.f);
    CHECK(store.Sculpt("mine", 5, { 0, 0, 1, 1 })[0] == 3.f);
    CHECK(store.Sculpt("orig", 5, { 1, 1, 2, 2 })[0] == 3.f);
}

TEST_CASE("Terrain data that can't be read is left alone; a damaged size is refused, not read past its end")
{
    const test::TempFolder temp;
    const std::filesystem::path folder = temp.Path() / "Island.scene.terrain";
    std::filesystem::create_directories(folder);
    // A newer engine's file: its bytes must survive a save.
    TerrainEdits edits;
    edits.resolution = 65;
    edits.sculpt.assign(65 * 65, 1.f);
    std::vector<uint8_t> bytes = WriteTerrainData(edits);
    bytes[4] = 99;   // (the version)
    {
        std::ofstream out(folder / "dddddddddddd.bin", std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    }
    TerrainEditStore store;
    std::string warning, error;
    REQUIRE(store.Get("dddddddddddd", folder, &warning));
    CHECK(warning.find("newer") != std::string::npos);
    CHECK(store.Unreadable("dddddddddddd"));
    store.SetSculpt("dddddddddddd", 65, { 0, 0, 1, 1 }, { 5.f });
    REQUIRE(store.Save(folder, { "dddddddddddd" }, error));
    CHECK(ReadBytes(folder / "dddddddddddd.bin") == bytes);

    // A resolution of 1 is no terrain; edits whose size doesn't match aren't resampled.
    TerrainEdits one;
    one.resolution = 65;
    std::vector<uint8_t> tiny = WriteTerrainData(one);
    tiny[8] = 1;   // (the resolution)
    TerrainEdits read;
    CHECK_FALSE(ReadTerrainData(tiny, read, error));
    TerrainEdits wrong;
    wrong.resolution = 65;
    wrong.sculpt.assign(10, 1.f);
    CHECK(wrong.SculptAt(129).empty());
    CHECK(wrong.SculptAt(65).empty());

    // Clear forgets everything, read again from the files next time.
    store.Clear();
    CHECK(store.Find("dddddddddddd") == nullptr);
}

TEST_CASE("Sculpting: a long stroke holds only the squares it crossed")
{
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    TerrainEditStore store;
    store.SetSculpt("eeeeeeeeeeee", 513, { 0, 0, 1, 1 }, { 0.f });
    const SculptCommand* first = nullptr;
    // Dabs from one corner to the other along the diagonal: 8 squares of 64, not the 64 the box around them covers.
    for (int i = 0; i < 8; ++i)
    {
        SculptCommand::Dab dab;
        dab.instance = "x";
        dab.data = "eeeeeeeeeeee";
        dab.resolution = 513;
        dab.rect = { i * 64 + 10, i * 64 + 10, i * 64 + 20, i * 64 + 20 };
        dab.before.assign(100, 0.f);
        dab.after.assign(100, 1.f);
        auto command = std::make_unique<SculptCommand>(std::move(dab), 5, store);
        if (!first)
            first = command.get();
        REQUIRE(history.Execute(std::move(command), scene));
    }
    REQUIRE(first);
    CHECK(first->Describe()["squares"].asUInt() == 8);
    CHECK(store.Sculpt("eeeeeeeeeeee", 513, { 7 * 64 + 15, 7 * 64 + 15, 7 * 64 + 16, 7 * 64 + 16 })[0] == 1.f);
    REQUIRE(history.Undo(scene));
    CHECK(store.Sculpt("eeeeeeeeeeee", 513, { 7 * 64 + 15, 7 * 64 + 15, 7 * 64 + 16, 7 * 64 + 16 })[0] == 0.f);
    CHECK(store.Sculpt("eeeeeeeeeeee", 513, { 15, 15, 16, 16 })[0] == 0.f);
}

TEST_CASE("Terrain tiles: every set a drawn Terrain uses is kept, however many terrains there are")
{
    const test::TempFolder temp;
    std::string error;
    std::optional<Project> project = Project::Create(temp.Path() / "Tiles", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    ProjectContent::ClearTerrainTiles();
    Terrains().Clear();
    SceneWorld world;
    // Twelve small terrains, each with data of its own (more than the cache's spare sets).
    for (int i = 0; i < 12; ++i)
    {
        flecs::entity entity = world.CreateEntity("T" + std::to_string(i), Transform{});
        Terrain terrain;
        terrain.width = terrain.length = 64.f;
        terrain.heightResolution = 33;
        terrain.data = "fff" + std::to_string(100000000 + i);
        entity.set<Terrain>(terrain);
    }
    world.UpdateTransforms();
    ProjectContent content(*project, assets);
    Content made;
    RenderVariants variants;
    content.CollectRenderMeshes(world, variants, made);
    REQUIRE(made.terrains.size() == 12);
    for (const auto& [owner, source] : made.terrains)
        CHECK(ProjectContent::FindTerrainTiles(source.stepsKey, source.data) != nullptr);
    // Again (a refresh): still all there, made from the cache.
    Content again;
    RenderVariants variants2;
    content.CollectRenderMeshes(world, variants2, again);
    for (const auto& [owner, source] : again.terrains)
        CHECK(ProjectContent::FindTerrainTiles(source.stepsKey, source.data) != nullptr);
    ProjectContent::ClearTerrainTiles();
    Terrains().Clear();
}

TEST_CASE("Deleting a sculpted terrain: its file goes on save; undoing the delete and saving writes it back")
{
    const test::TempFolder temp;
    const std::filesystem::path folder = temp.Path() / "Island.scene.terrain";
    TerrainEditStore store;
    std::string error;
    store.SetSculpt("gggggggggggg", 65, { 3, 3, 4, 4 }, { 7.f });
    REQUIRE(store.Save(folder, { "gggggggggggg" }, error));
    REQUIRE(std::filesystem::exists(folder / "gggggggggggg.bin"));
    // Deleted, saved: nothing names it, so the file goes (the edits stay in memory, for undo).
    REQUIRE(store.Save(folder, {}, error));
    CHECK_FALSE(std::filesystem::exists(folder / "gggggggggggg.bin"));
    // The delete undone, saved again: the file is written back, though nothing changed since.
    REQUIRE(store.Save(folder, { "gggggggggggg" }, error));
    REQUIRE(std::filesystem::exists(folder / "gggggggggggg.bin"));
    TerrainEditStore reopened;
    const TerrainEdits* edits = reopened.Get("gggggggggggg", folder);
    REQUIRE(edits);
    CHECK(edits->sculpt[3 * 65 + 3] == doctest::Approx(7.f));
    // A clean entry whose file is there isn't written again.
    const auto written = std::filesystem::last_write_time(folder / "gggggggggggg.bin");
    REQUIRE(store.Save(folder, { "gggggggggggg" }, error));
    CHECK(std::filesystem::last_write_time(folder / "gggggggggggg.bin") == written);
}

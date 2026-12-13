// RayEngine - painting a terrain's layers by hand (terrain T4b, decision 0008): the paint chunks
// in the data file, the store, the brush, how a dab spreads over the layers, and the undo step.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TerrainEdits.h"
#include "TerrainRules.h"
#include "TestFiles.h"
#include "editor/Commands.h"
#include "scene/Components.h"
#include "scene/ValueComponents.h"

#include <cmath>
#include <fstream>

using namespace ray;
using namespace donut::math;

TEST_CASE("Terrain data file: layer painting, by layer id, only the squares painted, beside the sculpting")
{
    TerrainEdits edits;
    edits.resolution = 65;
    edits.sculpt.assign(65 * 65, 0.f);
    edits.sculpt[0] = 2.f;
    TerrainLayerPaint& rock = edits.paint["rock01"];
    rock.resolution = 128;   // 2 squares a side
    rock.values.assign(128 * 128, 0.f);
    rock.values[5 * 128 + 70] = 1.f;     // square (1, 0)
    rock.values[5 * 128 + 71] = -0.5f;
    edits.paint["snow"].resolution = 128;
    edits.paint["snow"].values.assign(128 * 128, 0.001f);   // (rounds to nothing in the file: no chunk)
    const std::vector<uint8_t> bytes = WriteTerrainData(edits);
    // Header; one sculpt square (64x64 floats); one paint square: resolution, id length, "rock01", 64x64 bytes.
    const size_t sculpt = (20 + 64 * 64 * 4);
    CHECK(bytes.size() == 20 + sculpt + (20 + 8 + 6 + 64 * 64));

    TerrainEdits back;
    std::string error;
    REQUIRE(ReadTerrainData(bytes, back, error));
    CHECK(back.sculpt[0] == doctest::Approx(2.f));
    REQUIRE(back.paint.count("rock01"));
    CHECK_FALSE(back.paint.count("snow"));
    const TerrainLayerPaint& read = back.paint.at("rock01");
    CHECK(read.resolution == 128);
    REQUIRE(read.values.size() == 128 * 128);
    CHECK(read.values[5 * 128 + 70] == doctest::Approx(1.f));
    CHECK(read.values[5 * 128 + 71] == doctest::Approx(-0.5f).epsilon(0.01));   // (1/127 steps)
    CHECK(read.values[0] == 0.f);
    CHECK(WriteTerrainData(back) == bytes);

    // Painting alone (nothing sculpted) is a file too.
    TerrainEdits paintOnly;
    paintOnly.paint["a"] = rock;
    REQUIRE(ReadTerrainData(WriteTerrainData(paintOnly), back, error));
    CHECK(back.sculpt.empty());
    CHECK(back.paint.count("a"));

    // A paint chunk whose size doesn't fit is refused, not read past its end.
    std::vector<uint8_t> damaged = bytes;
    const size_t chunk = 20 + sculpt;
    damaged[chunk + 16] = uint8_t(damaged[chunk + 16] + 1);   // (its size, one more)
    damaged.push_back(0);
    CHECK_FALSE(ReadTerrainData(damaged, back, error));
    CHECK(error.find("painting") != std::string::npos);

    // A square past the far edge (or "before the start", read as negative) is refused, for both
    // kinds, never written outside the edits.
    for (const size_t at : { size_t(20), chunk })
        for (const uint32_t column : { 2u, 0xFFFFFFFFu, 0x02000000u })
        {
            std::vector<uint8_t> outside = bytes;
            for (int b = 0; b < 4; ++b)
                outside[at + 8 + size_t(b)] = uint8_t(column >> (8 * b));
            CHECK_FALSE(ReadTerrainData(outside, back, error));
        }

    // An id too long for the reader is left out by the writer (the rest of the file stays readable).
    TerrainEdits longId;
    longId.paint[std::string(300, 'x')] = rock;
    longId.paint["ok"] = rock;
    REQUIRE(ReadTerrainData(WriteTerrainData(longId), back, error));
    CHECK(back.paint.size() == 1);
    CHECK(back.paint.count("ok"));
}

TEST_CASE("Terrain edit store: painting set and read by layer, changes noted by layer, resampled to a new Splat Resolution")
{
    TerrainEditStore store;
    store.SetPaint("dddd", "rock", 16, { 2, 3, 4, 4 }, { 0.5f, 2.f });
    CHECK(store.Paint("dddd", "rock", 16, { 2, 3, 4, 4 }) == std::vector<float>{ 0.5f, 1.f });   // (kept within -1 to 1)
    CHECK(store.Paint("dddd", "grass", 16, { 2, 3, 4, 4 }) == std::vector<float>{ 0.f, 0.f });
    CHECK(store.Paint("none", "rock", 16, { 0, 0, 1, 1 }) == std::vector<float>{ 0.f });
    auto changes = store.TakePaintChanges();
    REQUIRE(changes.count("dddd"));
    CHECK(changes.at("dddd").layers == std::set<std::string>{ "rock" });
    CHECK(changes.at("dddd").texels.x0 == 2);
    CHECK(changes.at("dddd").texels.x1 == 4);
    CHECK(changes.at("dddd").resolution == 16);
    // (The heights' revision stays: painting doesn't make the tiles again.)
    const uint64_t revision = store.Revision("dddd");
    store.SetPaint("dddd", "rock", 16, { 0, 0, 1, 1 }, { 0.1f });
    CHECK(store.Revision("dddd") == revision);
    store.TakePaintChanges();
    CHECK_FALSE(changes.at("dddd").all);
    CHECK(store.TakePaintChanges().empty());
    CHECK(store.TakeChanges().empty());   // (painting isn't sculpting: the tiles stay)

    // Read at twice the size: each texel becomes two, painting staying where it was.
    std::vector<float> all(16 * 16, 0.f);
    all[5 * 16 + 5] = 1.f;
    store.SetPaint("eeee", "rock", 16, { 0, 0, 16, 16 }, all);
    const std::vector<float> big = store.Paint("eeee", "rock", 32, { 0, 0, 32, 32 });
    CHECK(big[10 * 32 + 10] > 0.4f);
    CHECK(big[11 * 32 + 11] > 0.4f);
    CHECK(big[0] == 0.f);
    // Painted at the new size: the old painting resampled into it first.
    store.SetPaint("eeee", "rock", 32, { 0, 0, 1, 1 }, { -1.f });
    CHECK(store.Find("eeee")->paint.at("rock").resolution == 32);
    CHECK(store.Paint("eeee", "rock", 32, { 10, 10, 11, 11 })[0] == doctest::Approx(big[10 * 32 + 10]));

    // A copy (copy on write) carries the painting, every layer noted as changed.
    store.TakePaintChanges();
    store.Clone("eeee", "ffff");
    changes = store.TakePaintChanges();
    REQUIRE(changes.count("ffff"));
    CHECK(changes.at("ffff").all);
    CHECK(store.Paint("ffff", "rock", 32, { 0, 0, 1, 1 })[0] == -1.f);

    // Saved and read back.
    const test::TempFolder temp;
    std::string error;
    REQUIRE(store.Save(temp.Path(), { "ffff" }, error));
    TerrainEditStore again;
    REQUIRE(again.Get("ffff", temp.Path()));
    CHECK(again.Paint("ffff", "rock", 32, { 0, 0, 1, 1 })[0] == -1.f);
    // Unsaved painting forgotten: every layer noted, so the textures go back.
    again.SetPaint("ffff", "rock", 32, { 0, 0, 1, 1 }, { 1.f });
    again.TakePaintChanges();
    again.DiscardUnsaved();
    changes = again.TakePaintChanges();
    CHECK(changes.count("ffff"));
    CHECK(changes.at("ffff").all);
}

TEST_CASE("Paint brush: more of a layer raises it and lowers the layers above; Shift lowers it alone; Ctrl back to the rules")
{
    // Painting layer 1 of 4: it up, 2 and 3 down (so it shows); never the first (it has no weight).
    using P = std::pair<int, PaintDirection>;
    CHECK(PaintPlan(1, 4, false, false) == std::vector<P>{ { 1, PaintDirection::More }, { 2, PaintDirection::Less }, { 3, PaintDirection::Less } });
    CHECK(PaintPlan(1, 4, true, false) == std::vector<P>{ { 1, PaintDirection::Less } });
    CHECK(PaintPlan(0, 3, false, false) == std::vector<P>{ { 1, PaintDirection::Less }, { 2, PaintDirection::Less } });
    CHECK(PaintPlan(0, 3, true, false).empty());   // (the first layer can't be painted away: nothing under it)
    CHECK(PaintPlan(2, 3, false, false) == std::vector<P>{ { 2, PaintDirection::More } });
    CHECK(PaintPlan(2, 3, false, true) == std::vector<P>{ { 1, PaintDirection::Clear }, { 2, PaintDirection::Clear } });
    CHECK(PaintPlan(5, 3, false, false).empty());
    CHECK(PaintPlan(-1, 3, false, false).empty());

    // A dab on a 100 m terrain painted at 100 texels a side: a texel a metre.
    SculptBrush brush;
    brush.radius = 10.f;
    brush.strength = 1.f;
    brush.falloff = 0.5f;
    const SampleRect texels = PaintTexels(100.f, 100.f, 100, float2(50.f, 50.f), brush.radius);
    CHECK(texels.x0 <= 40);
    CHECK(texels.x1 >= 60);
    CHECK(texels.x1 <= 63);
    const int w = texels.x1 - texels.x0;
    auto at = [&](const std::vector<float>& v, int x, int z) { return v[size_t(z - texels.z0) * size_t(w) + size_t(x - texels.x0)]; };
    const std::vector<float> none(size_t(w) * size_t(texels.z1 - texels.z0), 0.f);
    // A quarter of a second at full strength: half way in the middle, nothing past the radius.
    std::vector<float> more = ApplyPaint(brush, 100.f, 100.f, 100, none, float2(50.f, 50.f), 0.25f, texels, PaintDirection::More);
    CHECK(at(more, 50, 50) == doctest::Approx(0.5f));
    CHECK(at(more, 50 + 12, 50) == 0.f);
    CHECK(at(more, 50 + 7, 50) < at(more, 50 + 2, 50));   // (softer towards the edge)
    // Held: kept within 1.
    for (int i = 0; i < 10; ++i)
        more = ApplyPaint(brush, 100.f, 100.f, 100, more, float2(50.f, 50.f), 0.25f, texels, PaintDirection::More);
    CHECK(at(more, 50, 50) == 1.f);
    const std::vector<float> less = ApplyPaint(brush, 100.f, 100.f, 100, none, float2(50.f, 50.f), 0.25f, texels, PaintDirection::Less);
    CHECK(at(less, 50, 50) == doctest::Approx(-0.5f));
    // Clear: towards 0 from either side, never past it.
    const std::vector<float> cleared = ApplyPaint(brush, 100.f, 100.f, 100, more, float2(50.f, 50.f), 0.25f, texels, PaintDirection::Clear);
    CHECK(at(cleared, 50, 50) == doctest::Approx(0.5f));
    const std::vector<float> gone = ApplyPaint(brush, 100.f, 100.f, 100, cleared, float2(50.f, 50.f), 1.f, texels, PaintDirection::Clear);
    CHECK(at(gone, 50, 50) == 0.f);
    // No strength or time: nothing.
    brush.strength = 0.f;
    CHECK(ApplyPaint(brush, 100.f, 100.f, 100, none, float2(50.f, 50.f), 1.f, texels, PaintDirection::More) == none);
    // Painting never changes the height (it's a tool beside the sculpting ones).
    brush.tool = SculptTool::Paint;
    brush.strength = 1.f;
    TerrainGrid grid{ 100.f, 100.f, 50.f, 11 };
    const std::vector<float> base(121, 5.f), sculpt(121, 1.f);
    const std::vector<float> after = ApplyBrush(brush, grid, base, sculpt, float2(50.f, 50.f), 1.f, 0.f, { 0, 0, 11, 11 });
    CHECK(after == sculpt);
}

TEST_CASE("Painted weight: the rules' weight with the painting added, kept within 0 to 255; the weight texture size")
{
    CHECK(PaintedWeight(100, 0.f) == 100);
    CHECK(PaintedWeight(0, 1.f) == 255);
    CHECK(PaintedWeight(255, -1.f) == 0);
    CHECK(PaintedWeight(200, 0.5f) == 255);
    CHECK(PaintedWeight(100, -0.2f) == 49);
    CHECK(TerrainWeightResolution(512) == 512);
    CHECK(TerrainWeightResolution(600) == 1024);
    CHECK(TerrainWeightResolution(1) == 16);
    CHECK(TerrainWeightResolution(100000) == 8192);
}

TEST_CASE("Painting: a stroke over several layers is one undo step; the first stroke gives the terrain its own data")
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
    REQUIRE(document.FindInstance(id));
    const std::string componentId = SceneDocument::AddedComponents(document.FindInstance(id)).begin()->first;

    const int res = 128;
    auto dab = [&](const std::string& layer, const SampleRect& rect, float after, bool makesData) {
        SculptCommand::Dab d;
        d.instance = id;
        d.componentId = componentId;
        d.data = "pppp";
        d.layer = layer;
        d.resolution = res;
        d.rect = rect;
        const size_t n = size_t(rect.x1 - rect.x0) * size_t(rect.z1 - rect.z0);
        d.before = store.Find("pppp") ? store.Paint("pppp", layer, res, rect) : std::vector<float>(n, 0.f);
        d.after.assign(n, after);
        d.makesData = makesData;
        return std::make_unique<SculptCommand>(std::move(d), 9, store);
    };
    // A dab painting "rock" (raised) and "snow" above it (lowered), then a second dab carrying on.
    auto first = dab("rock", { 60, 60, 70, 70 }, 0.5f, true);
    CHECK(first->Name() == "Paint Terrain");
    CHECK(first->Describe()["command"].asString() == "PaintTerrain");
    REQUIRE(history.Execute(std::move(first), scene));
    CHECK(document.FindInstance(id).get<Terrain>().data == "pppp");
    REQUIRE(history.Execute(dab("snow", { 60, 60, 70, 70 }, -0.5f, false), scene));
    REQUIRE(history.Execute(dab("rock", { 65, 65, 75, 75 }, 1.f, false), scene));
    auto at = [&](const std::string& layer, int x, int z) { return store.Paint("pppp", layer, res, { x, z, x + 1, z + 1 })[0]; };
    CHECK(at("rock", 61, 61) == 0.5f);
    CHECK(at("rock", 74, 74) == 1.f);
    CHECK(at("snow", 61, 61) == -0.5f);
    CHECK(store.Sculpt("pppp", 1025, { 0, 0, 1, 1 })[0] == 0.f);   // (the height untouched)

    // One undo takes back every layer's painting and the data field.
    REQUIRE(history.Undo(scene));
    CHECK(at("rock", 61, 61) == 0.f);
    CHECK(at("rock", 74, 74) == 0.f);
    CHECK(at("snow", 61, 61) == 0.f);
    CHECK(document.FindInstance(id).get<Terrain>().data.empty());
    REQUIRE(history.Redo(scene));
    CHECK(at("rock", 74, 74) == 1.f);
    CHECK(at("snow", 61, 61) == -0.5f);

    // A sculpting stroke isn't merged into a painting one, even with the same gesture.
    SculptCommand::Dab sculpt;
    sculpt.instance = id;
    sculpt.data = "pppp";
    sculpt.resolution = 1025;
    sculpt.rect = { 0, 0, 1, 1 };
    sculpt.before = { 0.f };
    sculpt.after = { 3.f };
    const auto painting = dab("rock", { 0, 0, 1, 1 }, 1.f, false);
    CHECK_FALSE(painting->Absorb(SculptCommand(sculpt, 9, store)));
}

TEST_CASE("Layers written without ids: the Inspector's first edit gives them the ids their painting is kept by")
{
    const ValueType* type = FindValueType("Terrain");
    REQUIRE(type);
    const ValueField* layers = FindValueField(*type, "layers");
    REQUIRE(layers);
    // Three layers from an older file: none, one hand-written "entry3", none.
    Json::Value written(Json::arrayValue);
    written.append(Json::Value(Json::objectValue));
    Json::Value named(Json::objectValue);
    named["id"] = "entry3";
    written.append(named);
    written.append(Json::Value(Json::objectValue));
    Json::Value fields(Json::objectValue);
    fields["layers"] = written;
    const Json::Value read = ListField(*type, fields, "layers");   // (what painting is keyed by)
    Json::Value given = written;
    GiveListIds(*layers, given);
    CHECK(given[0]["id"].asString() == "entry1");
    CHECK(given[0]["id"] == read[0]["id"]);
    CHECK(given[1]["id"].asString() == "entry3");
    // The third's place is taken by the second's id: a fresh one rather than two the same.
    CHECK(given[2]["id"].asString() != "entry3");
    CHECK_FALSE(given[2]["id"].asString().empty());
}

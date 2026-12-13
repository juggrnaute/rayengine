// RayEngine tests - a terrain's grass (terrain T7, decision 0009).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TerrainGrass.h"
#include "scene/ValueComponents.h"

#include <cmath>
#include <set>

using namespace ray;
using namespace donut::math;

namespace
{
    TerrainShape Shape(float size = 200.f, int resolution = 101)
    {
        TerrainShape shape;
        shape.width = shape.length = size;
        shape.height = 200.f;
        shape.resolution = resolution;
        return shape;
    }

    // Flat for x below half the terrain, then rising at 45 degrees.
    std::vector<float> HalfSlope(const TerrainShape& shape)
    {
        std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution));
        for (int z = 0; z < shape.resolution; ++z)
            for (int x = 0; x < shape.resolution; ++x)
            {
                const float metres = float(x) * shape.width / float(shape.resolution - 1);
                heights[size_t(z) * size_t(shape.resolution) + size_t(x)] = std::max(metres - shape.width * 0.5f, 0.f);
            }
        return heights;
    }

    Json::Value Entry(const char* id, double density)
    {
        Json::Value entry;
        entry["id"] = id;
        entry["density"] = density;
        return entry;
    }

    GrassKind Kind(const Json::Value& entry, const HeightImage* layer = nullptr)
    {
        return ReadGrassKind(entry, [](const std::string&) -> const HeightImage* { return nullptr; },
            [&](const std::string& id) -> const HeightImage* { return id == "grass" ? layer : nullptr; });
    }

    GrassReach Reach(float distance, float thinFrom = 0.f, float maxWiden = 1.f)
    {
        GrassReach reach;
        reach.distance = distance;
        reach.thinFrom = thinFrom;
        reach.maxWiden = maxWiden;
        return reach;
    }

    // Applies changes to a pool: what each slot shows now.
    struct Pool
    {
        std::vector<std::vector<int>> shown;   // per kind, per slot: 1 shown
        void Apply(const std::vector<GrassChange>& changes)
        {
            for (const GrassChange& change : changes)
            {
                if (shown.size() <= change.kind)
                    shown.resize(change.kind + 1);
                if (shown[change.kind].size() <= change.slot)
                    shown[change.kind].resize(change.slot + 1, 0);
                shown[change.kind][change.slot] = change.show ? 1 : 0;
            }
        }
        size_t Count() const
        {
            size_t n = 0;
            for (const auto& kind : shown)
                for (int s : kind)
                    n += size_t(s);
            return n;
        }
    };
}

TEST_CASE("A grass type with no rules grows everywhere at its density; the same spot always grows the same clump")
{
    const TerrainShape shape = Shape();
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 5.f);
    const GrassKind kind = Kind(Entry("g1", 2.0));
    CHECK(kind.rule.coversAll);
    std::vector<GrassClump> a, b;
    MakeGrassClumps(kind, shape, heights, 3, 4, a);
    MakeGrassClumps(kind, shape, heights, 3, 4, b);
    CHECK(a.size() == 512);   // 2 per square metre, 16 by 16 m
    REQUIRE(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i)
    {
        CHECK(a[i].position.x == b[i].position.x);
        CHECK(a[i].position.z == b[i].position.z);
        CHECK(a[i].position.y == doctest::Approx(5.f));
        CHECK(a[i].position.x >= 48.f);
        CHECK(a[i].position.x < 64.f);
        CHECK(a[i].scale >= 0.8f);
        CHECK(a[i].scale <= 1.2f);
    }
    // Another type in the same tile grows in other spots.
    std::vector<GrassClump> other;
    MakeGrassClumps(Kind(Entry("g2", 2.0)), shape, heights, 3, 4, other);
    CHECK(other[0].position.x != a[0].position.x);
}

TEST_CASE("Raising a grass type's density adds clumps without moving the others")
{
    const TerrainShape shape = Shape();
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    std::vector<GrassClump> sparse, dense;
    MakeGrassClumps(Kind(Entry("g1", 1.0)), shape, heights, 0, 0, sparse);
    MakeGrassClumps(Kind(Entry("g1", 3.0)), shape, heights, 0, 0, dense);
    REQUIRE(dense.size() > sparse.size());
    for (size_t i = 0; i < sparse.size(); ++i)
    {
        CHECK(dense[i].spot == sparse[i].spot);
        CHECK(dense[i].position.x == sparse[i].position.x);
    }
}

TEST_CASE("Grass rules: a Slope rule keeps grass off the steep half; Follow Slope leans clumps with the ground")
{
    const TerrainShape shape = Shape();
    const std::vector<float> heights = HalfSlope(shape);
    Json::Value entry = Entry("g1", 1.0);
    Json::Value rule;
    rule["input"] = "Slope";
    rule["min"] = 0.0;
    rule["max"] = 20.0;
    rule["fade"] = 0.0;
    entry["rules"].append(rule);
    entry["followSlope"] = 1.0;
    const GrassKind kind = Kind(entry);
    CHECK_FALSE(kind.rule.coversAll);
    size_t flat = 0, steep = 0;
    for (int tx = 0; tx < 12; ++tx)
    {
        std::vector<GrassClump> clumps;
        MakeGrassClumps(kind, shape, heights, tx, 2, clumps);
        for (const GrassClump& c : clumps)
            (c.position.x < 103.f ? flat : steep) += 1;   // (the slope is read a sample either side of the kink at 100 m)
    }
    CHECK(flat > 1000);
    CHECK(steep == 0);

    // Without the rule, on the slope a fully following clump's up is the ground's normal (45 degrees, facing -X).
    Json::Value leaning = Entry("g1", 1.0);
    leaning["followSlope"] = 1.0;
    std::vector<GrassClump> clumps;
    MakeGrassClumps(Kind(leaning), shape, heights, 9, 2, clumps);
    REQUIRE(!clumps.empty());
    const float3 up = applyQuat(clumps[0].rotation, float3(0.f, 1.f, 0.f));
    CHECK(up.y == doctest::Approx(std::sqrt(0.5f)).epsilon(0.02));
    CHECK(up.x == doctest::Approx(-std::sqrt(0.5f)).epsilon(0.02));
    leaning["followSlope"] = 0.0;
    MakeGrassClumps(Kind(leaning), shape, heights, 9, 2, clumps);
    CHECK(applyQuat(clumps[0].rotation, float3(0.f, 1.f, 0.f)).y == doctest::Approx(1.f));
}

TEST_CASE("Grass Layer rules read how much of a layer shows; a layer that's gone reads as none")
{
    const TerrainShape shape = Shape();
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    // The layer shows on the left half (u < 0.5) only.
    HeightImage layer;
    layer.width = layer.height = 64;
    layer.values.resize(64 * 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            layer.values[size_t(y) * 64 + size_t(x)] = x < 32 ? 1.f : 0.f;
    Json::Value entry = Entry("g1", 1.0);
    Json::Value rule;
    rule["input"] = "Layer";
    rule["layer"] = "grass";
    rule["min"] = 0.5;
    rule["max"] = 1.0;
    rule["fade"] = 0.0;
    entry["rules"].append(rule);
    size_t left = 0, right = 0;
    const GrassKind kind = Kind(entry, &layer);
    for (int tx = 0; tx < 12; ++tx)
    {
        std::vector<GrassClump> clumps;
        MakeGrassClumps(kind, shape, heights, tx, 5, clumps);
        for (const GrassClump& c : clumps)
            (c.position.x < 104.f ? left : right) += 1;   // (the image is read between its texels, 3 m apart)
    }
    CHECK(left > 1000);
    CHECK(right == 0);
    entry["rules"][0]["layer"] = "rock";   // (not a layer this terrain has)
    std::vector<GrassClump> none;
    MakeGrassClumps(Kind(entry, &layer), shape, heights, 1, 5, none);
    CHECK(none.empty());
}

TEST_CASE("Grass thins over the last 30% of the Detail Distance")
{
    CHECK(GrassThinning(0.f, 80.f) == 1.f);
    CHECK(GrassThinning(56.f, 80.f) == 1.f);
    CHECK(GrassThinning(68.f, 80.f) == doctest::Approx(0.5f));
    CHECK(GrassThinning(80.f, 80.f) == 0.f);
    CHECK(GrassThinning(100.f, 80.f) == 0.f);
}

TEST_CASE("The grass field shows clumps near the camera in reused slots, and only changes what moves")
{
    const TerrainShape shape = Shape(400.f, 201);
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    std::vector<GrassKind> kinds = { Kind(Entry("g1", 0.5)) };
    GrassField field;
    std::vector<GrassChange> changes;
    field.Set(kinds, shape, &heights, changes);
    CHECK(changes.empty());
    const float3 camera(200.f, 2.f, 200.f);
    while (field.Update(camera, Reach(40.f), 1000.0, changes)) {}
    Pool pool;
    pool.Apply(changes);
    // About pi x 40^2 x 0.5 x (thinning keeps a bit over 0.8 of it).
    const double disc = 3.14159 * 40.0 * 40.0 * 0.5;
    CHECK(double(field.ShownCount()) > disc * 0.7);
    CHECK(double(field.ShownCount()) < disc * 0.95);
    CHECK(pool.Count() == field.ShownCount());
    CHECK(field.SlotCount(0) == field.ShownCount());

    // Still: nothing changes.
    changes.clear();
    field.Update(camera, Reach(40.f), 1000.0, changes);
    CHECK(changes.empty());

    // A step: only clumps near the edge change; slots are reused, so the pool barely grows.
    changes.clear();
    field.Update(camera + float3(3.f, 0.f, 0.f), Reach(40.f), 1000.0, changes);
    pool.Apply(changes);
    CHECK(!changes.empty());
    CHECK(changes.size() < field.ShownCount() / 4);
    CHECK(pool.Count() == field.ShownCount());
    CHECK(field.SlotCount(0) < field.ShownCount() * 11 / 10);

    // Far away (off the terrain): everything is hidden.
    changes.clear();
    field.Update(float3(5000.f, 0.f, 5000.f), Reach(40.f), 1000.0, changes);
    pool.Apply(changes);
    CHECK(field.ShownCount() == 0);
    CHECK(pool.Count() == 0);
    CHECK(field.TileCount() == 0);
}

TEST_CASE("Grass tiles under a change are made again, with their clumps on the new ground")
{
    const TerrainShape shape = Shape(200.f, 101);
    std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    GrassField field;
    std::vector<GrassChange> changes;
    field.Set({ Kind(Entry("g1", 0.5)) }, shape, &heights, changes);
    const float3 camera(100.f, 0.f, 100.f);
    while (field.Update(camera, Reach(30.f), 1000.0, changes)) {}
    Pool pool;
    pool.Apply(changes);
    const size_t shown = field.ShownCount();
    std::fill(heights.begin(), heights.end(), 10.f);
    field.Invalidate(96.f, 96.f, 104.f, 104.f);   // (one tile's worth: those around the camera's corner)
    changes.clear();
    while (field.Update(camera, Reach(30.f), 1000.0, changes)) {}
    pool.Apply(changes);
    CHECK(field.ShownCount() == shown);
    CHECK(pool.Count() == shown);
    bool raised = false, kept = false;
    for (const GrassChange& change : changes)
        if (change.show)
        {
            raised = raised || change.clump.position.y == doctest::Approx(10.f);
            kept = kept || change.clump.position.y == 0.f;
        }
    CHECK(raised);
    CHECK_FALSE(kept);   // (only the remade tiles changed)
}

TEST_CASE("The Terrain's grass fields: a list of types and a Detail Distance, with a prefab and a Layer rule input")
{
    const ValueType* terrain = FindValueType("Terrain");
    REQUIRE(terrain);
    const ValueField* grass = FindValueField(*terrain, "grass");
    REQUIRE(grass);
    CHECK(grass->kind == ValueKind::List);
    REQUIRE(FindValueField(*terrain, "detailDistance"));
    CHECK(DefaultValue(*FindValueField(*terrain, "detailDistance")).asFloat() == 300.f);
    bool prefab = false, layerInput = false;
    for (const ValueField& field : *grass->entries)
    {
        prefab = prefab || (std::string(field.name) == "prefab" && field.kind == ValueKind::Prefab);
        if (std::string(field.name) == "rules")
            for (const ValueField& rule : *field.entries)
                layerInput = layerInput || (std::string(rule.name) == "input" && std::string(rule.choices).find("Layer") != std::string::npos);
    }
    CHECK(prefab);
    CHECK(layerInput);
    std::string error;
    CHECK(CheckFieldValue(*FindValueField(*terrain, "grass"), Json::Value(Json::arrayValue), error));
}

TEST_CASE("Far grass thins as the square of the distance and widens to cover, up to Widen Up To")
{
    float widen = 0.f;
    const GrassReach reach = Reach(300.f, 50.f, 3.f);
    CHECK(GrassKeep(40.f, reach, &widen) == 1.f);
    CHECK(widen == 1.f);
    CHECK(GrassKeep(100.f, reach, &widen) == doctest::Approx(0.25f));
    CHECK(widen == doctest::Approx(2.f));
    CHECK(GrassKeep(200.f, reach, &widen) == doctest::Approx(1.f / 9.f));
    CHECK(widen == doctest::Approx(3.f));
    CHECK(GrassKeep(300.f, reach) == 0.f);
    CHECK(GrassKeep(100.f, Reach(300.f)) == 1.f);   // (off: only the edge thins)

    // Far fewer clumps to 300 m; the far ones shown wider.
    const TerrainShape shape = Shape(800.f, 101);
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    std::vector<GrassChange> changes;
    GrassField plain, thinned;
    plain.Set({ Kind(Entry("g1", 0.2)) }, shape, &heights, changes);
    thinned.Set({ Kind(Entry("g1", 0.2)) }, shape, &heights, changes);
    const float3 camera(400.f, 2.f, 400.f);
    while (plain.Update(camera, Reach(300.f), 1000.0, changes)) {}
    changes.clear();
    while (thinned.Update(camera, reach, 1000.0, changes)) {}
    CHECK(thinned.ShownCount() * 4 < plain.ShownCount());
    bool wide = false;
    for (const GrassChange& change : changes)
        if (change.show && length(change.clump.position - camera) > 200.f)
            wide = wide || change.clump.widen > 2.5f;
    CHECK(wide);

    // Walking forward re-widens the clumps that came nearer (steps of a tenth), keeping their slots.
    changes.clear();
    thinned.Update(camera + float3(20.f, 0.f, 0.f), reach, 1000.0, changes);
    size_t moved = 0;
    for (const GrassChange& change : changes)
        moved += change.show ? 1 : 0;
    CHECK(moved > 0);
    CHECK(thinned.SlotCount(0) <= thinned.ShownCount() * 11 / 10 + 64);
}

TEST_CASE("The grass pool stays near what shows while walking, and shrinks back after a long Detail Distance")
{
    const TerrainShape shape = Shape(800.f, 101);
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    GrassField field;
    std::vector<GrassChange> changes;
    field.Set({ Kind(Entry("g1", 0.3)) }, shape, &heights, changes);
    Pool pool;
    float3 camera(300.f, 2.f, 300.f);
    for (int step = 0; step < 40; ++step)
    {
        camera += float3(3.f, 0.f, 1.f);
        changes.clear();
        while (field.Update(camera, Reach(60.f), 1000.0, changes)) {}
        pool.Apply(changes);
    }
    CHECK(field.SlotCount(0) <= field.ShownCount(0) * 21 / 20 + 16);   // (hides come before shows)

    // Out to 200 m and back to 60: the pool is far too big until shrunk; then it fits, still showing the same.
    changes.clear();
    while (field.Update(camera, Reach(200.f), 1000.0, changes)) {}
    pool.Apply(changes);
    const uint32_t big = field.SlotCount(0);
    changes.clear();
    while (field.Update(camera, Reach(60.f), 1000.0, changes)) {}
    pool.Apply(changes);
    CHECK(field.SlotCount(0) == big);
    const size_t shown = field.ShownCount(0);
    changes.clear();
    field.Shrink(0, changes);
    pool.Apply(changes);
    CHECK(field.SlotCount(0) == shown);
    CHECK(field.ShownCount(0) == shown);
    CHECK(pool.Count() == shown);
    for (size_t slot = shown; slot < pool.shown[0].size(); ++slot)
        CHECK(pool.shown[0][slot] == 0);   // (nothing shows above the new size)
    // And it keeps working: walking on takes slots below the new size first.
    changes.clear();
    field.Update(camera + float3(5.f, 0.f, 0.f), Reach(60.f), 1000.0, changes);
    pool.Apply(changes);
    CHECK(pool.Count() == field.ShownCount());
}


TEST_CASE("A grass type switched off grows nothing, its settings kept")
{
    const TerrainShape shape = Shape();
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    Json::Value entry = Entry("g1", 2.0);
    entry["enabled"] = false;
    std::vector<GrassClump> clumps;
    MakeGrassClumps(Kind(entry), shape, heights, 1, 1, clumps);
    CHECK(clumps.empty());
    entry["enabled"] = true;
    MakeGrassClumps(Kind(entry), shape, heights, 1, 1, clumps);
    CHECK(clumps.size() == 512);
}

TEST_CASE("Grass painting adds to (or takes from) the rules' result, as a layer's painting does (T7b)")
{
    const TerrainShape shape = Shape();   // 200 m
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    // Painted fully on the left half (more), fully away on the right half (less).
    TerrainLayerPaint paint;
    paint.resolution = 64;
    paint.values.resize(64 * 64);
    for (int z = 0; z < 64; ++z)
        for (int x = 0; x < 64; ++x)
            paint.values[size_t(z) * 64 + size_t(x)] = x < 32 ? 1.f : -1.f;
    CHECK(SamplePaint(paint, 0.1f, 0.5f) == doctest::Approx(1.f));
    CHECK(SamplePaint(paint, 0.9f, 0.5f) == doctest::Approx(-1.f));

    // Rules that say nowhere (Height above 500 m): painting more grows it anyway.
    Json::Value entry = Entry("g1", 1.0);
    Json::Value rule;
    rule["input"] = "Height";
    rule["min"] = 500.0;
    rule["max"] = 600.0;
    rule["fade"] = 0.0;
    entry["rules"].append(rule);
    GrassKind kind = Kind(entry);
    std::vector<GrassClump> clumps;
    MakeGrassClumps(kind, shape, heights, 1, 5, clumps);
    CHECK(clumps.empty());
    kind.paint = &paint;
    MakeGrassClumps(kind, shape, heights, 1, 5, clumps);   // (x 16 to 32 m: left half)
    CHECK(clumps.size() == 256);
    // Everywhere by its rules, painted away on the right half: none there.
    GrassKind everywhere = Kind(Entry("g2", 1.0));
    everywhere.paint = &paint;
    MakeGrassClumps(everywhere, shape, heights, 10, 5, clumps);   // (x 160 to 176 m)
    CHECK(clumps.empty());
    MakeGrassClumps(everywhere, shape, heights, 1, 5, clumps);
    CHECK(clumps.size() == 256);
    CHECK(GrassPaintKey("g1") == "grass:g1");
}

TEST_CASE("Trees (T6b): one spot in each Spacing cell, the same whatever the rules or tiles; rules only decide whether it stands")
{
    const TerrainShape shape = Shape(200.f, 101);
    std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    Json::Value entry = Entry("t1", 0.0);
    entry.removeMember("density");
    entry["spacing"] = 10.0;
    const GrassKind trees = Kind(entry);
    CHECK(trees.spacing == 10.f);
    // Over the whole terrain: one tree per 10 m cell, each inside its own cell, never at its edge.
    std::set<std::pair<int, int>> cells;
    size_t count = 0;
    for (int tz = 0; tz < 13; ++tz)
        for (int tx = 0; tx < 13; ++tx)
        {
            std::vector<GrassClump> clumps;
            MakeGrassClumps(trees, shape, heights, tx, tz, clumps);
            for (const GrassClump& c : clumps)
            {
                const int cx = int(c.position.x / 10.f), cz = int(c.position.z / 10.f);
                CHECK(c.position.x - float(cx) * 10.f >= 0.99f);
                CHECK(c.position.x - float(cx) * 10.f <= 9.01f);
                cells.insert({ cx, cz });
                ++count;
                CHECK(applyQuat(c.rotation, float3(0.f, 1.f, 0.f)).y == doctest::Approx(1.f));   // (upright by default)
            }
        }
    CHECK(count == 400);          // (20 x 20 cells)
    CHECK(cells.size() == 400);   // (one each)

    // A rule keeps trees off the right half; the ones that stay don't move. Sculpting moves them only up or down.
    Json::Value ruled = entry;
    Json::Value rule;
    rule["input"] = "Height";
    rule["min"] = -1.0;
    rule["max"] = 1.0;
    rule["fade"] = 0.0;
    ruled["rules"].append(rule);
    for (int z = 0; z < shape.resolution; ++z)
        for (int x = shape.resolution / 2; x < shape.resolution; ++x)
            heights[size_t(z) * size_t(shape.resolution) + size_t(x)] = 50.f;
    std::vector<GrassClump> before, after;
    MakeGrassClumps(trees, shape, std::vector<float>(heights.size(), 0.f), 2, 2, before);
    MakeGrassClumps(Kind(ruled), shape, heights, 2, 2, after);   // (x 32 to 48 m: the low half)
    REQUIRE(before.size() == after.size());
    for (size_t i = 0; i < before.size(); ++i)
    {
        CHECK(after[i].position.x == before[i].position.x);
        CHECK(after[i].position.z == before[i].position.z);
    }
    std::vector<GrassClump> high;
    MakeGrassClumps(Kind(ruled), shape, heights, 10, 2, high);   // (x 160 to 176 m: raised, outside the rule)
    CHECK(high.empty());
}

TEST_CASE("A terrain's every tree, wherever the camera is (physics PH3b: each tree's collider)")
{
    const TerrainShape shape = Shape(200.f, 101);
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    Json::Value entry = Entry("t1", 0.0);
    entry.removeMember("density");
    entry["spacing"] = 10.0;
    GrassField field;
    std::vector<GrassChange> changes;
    field.Set({ Kind(entry) }, shape, &heights, changes);
    // The camera near one corner, the trees drawn only around it: all 400 there for physics all the same.
    field.Update(float3(0.f), Reach(30.f), 1000.0, changes);
    CHECK(field.ShownCount() < 400);
    std::vector<GrassClump> all;
    field.AllClumps(0, all);
    CHECK(all.size() == 400);
    std::set<std::pair<int, int>> cells;
    for (const GrassClump& c : all)
        cells.insert({ int(c.position.x / 10.f), int(c.position.z / 10.f) });
    CHECK(cells.size() == 400);
    all.clear();
    field.AllClumps(1, all);   // (no such type)
    CHECK(all.empty());
}

TEST_CASE("Tree brushes (T6c): erase takes the rules' trees away for good, place adds trees apart, restore undoes both")
{
    const TerrainShape shape = Shape(200.f, 101);
    const std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution), 0.f);
    Json::Value entry = Entry("t1", 0.0);
    entry.removeMember("density");
    entry["spacing"] = 10.0;
    GrassKind kind = Kind(entry);
    auto standing = [&](const TerrainTreeEdits& edits) {
        GrassKind k = kind;
        k.treeEdits = &edits;
        std::vector<float2> trees;
        for (int tz = 0; tz < 13; ++tz)
            for (int tx = 0; tx < 13; ++tx)
            {
                std::vector<GrassClump> clumps;
                MakeGrassClumps(k, shape, heights, tx, tz, clumps);
                for (const GrassClump& c : clumps)
                    trees.push_back(float2(c.position.x, c.position.z));
            }
        return trees;
    };
    auto within = [](const std::vector<float2>& trees, float2 centre, float radius) {
        size_t n = 0;
        for (const float2& t : trees)
            n += lengthSquared(t - centre) <= radius * radius ? 1 : 0;
        return n;
    };
    const float2 centre(100.f, 100.f);
    const TerrainTreeEdits none;
    const size_t all = standing(none).size();
    CHECK(all == 400);
    CHECK(within(standing(none), centre, 30.f) > 20);

    // Erase: none left in the circle; the rest untouched.
    const TerrainTreeEdits erased = ApplyTreeBrush(kind, shape, heights, none, centre, 30.f, TreeBrush::Erase, 0, 1);
    CHECK(!erased.erased.empty());
    CHECK(within(standing(erased), centre, 30.f) == 0);
    CHECK(standing(erased).size() == all - within(standing(none), centre, 30.f));

    // Place: trees come back, each at least 0.7 Spacing from every other.
    TerrainTreeEdits placed = erased;
    for (int dab = 0; dab < 20; ++dab)
        placed = ApplyTreeBrush(kind, shape, heights, placed, centre, 30.f, TreeBrush::Place, 8, uint64_t(dab) + 7);
    CHECK(!placed.placed.empty());
    const std::vector<float2> now = standing(placed);
    CHECK(within(now, centre, 30.f) == placed.placed.size());
    for (const TerrainTreeEdits::Placed& tree : placed.placed)   // (the rules' own spots may sit closer: a square's spot is anywhere inside it)
        for (const float2& other : now)
            if (other.x != tree.x || other.y != tree.z)
                CHECK(lengthSquared(float2(tree.x, tree.z) - other) >= 49.f - 1e-3f);

    // Restore: the rules alone again in the circle.
    const TerrainTreeEdits restored = ApplyTreeBrush(kind, shape, heights, placed, centre, 30.f, TreeBrush::Restore, 0, 1);
    CHECK(restored.Empty());
    CHECK(standing(restored).size() == all);
}

TEST_CASE("The terrain data file keeps each tree type's hand edits (T6c)")
{
    TerrainEdits edits;
    edits.resolution = 65;
    TerrainTreeEdits& trees = edits.trees["oaks"];
    trees.placed.push_back({ 12.5f, 40.25f, 1.1f, 2.f });
    trees.placed.push_back({ 3.f, 4.f, 0.9f, 0.5f });
    trees.erased.insert(TreeSquareKey(3, 7));
    trees.erased.insert(TreeSquareKey(10, 0));
    edits.trees["pines"].erased.insert(TreeSquareKey(1, 1));
    TerrainEdits back;
    std::string error;
    REQUIRE(ReadTerrainData(WriteTerrainData(edits), back, error));
    REQUIRE(back.trees.size() == 2);
    CHECK(back.trees["oaks"] == trees);
    CHECK(back.trees["pines"].erased.count(TreeSquareKey(1, 1)) == 1);
    CHECK(back.unknown.empty());

    // The store: set, read, and the change noted where the brush was.
    TerrainEditStore store;
    store.SetTrees("d1", "oaks", trees, 0.f, 0.f, 50.f, 50.f);
    CHECK(store.Trees("d1", "oaks") == trees);
    const auto changes = store.TakeTreeChanges();
    REQUIRE(changes.count("d1"));
    CHECK(changes.at("d1").x1 == 50.f);
    store.SetTrees("d1", "oaks", TerrainTreeEdits(), 0.f, 0.f, 1.f, 1.f);
    CHECK(store.Find("d1")->trees.empty());
}

TEST_CASE("Grass streams a few times a second while the camera travels, at once otherwise")
{
    // Travelling: only once kGrassStreamEvery has passed.
    CHECK_FALSE(GrassStreamsNow(0.5f, 0.05, false, false, false));
    CHECK(GrassStreamsNow(0.5f, kGrassStreamEvery, false, false, false));
    // Still since the last update (painting, sculpting, a rule changed): every frame.
    CHECK(GrassStreamsNow(0.f, 0.01, false, false, false));
    // Something else changed it, it's still being placed, the camera jumped, or the switch.
    CHECK(GrassStreamsNow(0.5f, 0.01, true, false, false));
    CHECK(GrassStreamsNow(0.5f, 0.01, false, true, false));
    CHECK(GrassStreamsNow(kGrassStreamJump, 0.01, false, false, false));
    CHECK(GrassStreamsNow(0.5f, 0.01, false, false, true));
}

TEST_CASE("Grass pool: grows with room to spare, and doesn't shrink back into growing")
{
    // Flying into denser grass: the field uses more slots than the pool has.
    const size_t grown = GrassPoolGrowTo(20000, 12000);
    CHECK(grown >= 40000);                               // twice what's used: a few growths, then none (each one rebuilds the GPU scene's list)
    CHECK_FALSE(GrassPoolTooBig(grown, 20000));           // and not straight away too big
    // Back from far grass: shrinks only well past what shows, to half again what's used.
    CHECK(GrassPoolTooBig(60000, 10000));
    const size_t kept = GrassPoolKeep(10000);
    CHECK(kept >= 20000);
    CHECK_FALSE(GrassPoolTooBig(kept, 10000));
    CHECK(GrassPoolGrowTo(10000, kept) > kept);          // (only grows when used past what it holds)
    // Not in the middle of a flight (2026-11-22: a 25 ms hitch flying fast): only once the camera has stood still.
    CHECK_FALSE(GrassPoolMayShrink(false, 10.0, 0.5));
    CHECK(GrassPoolMayShrink(false, 10.0, 3.0));
    CHECK_FALSE(GrassPoolMayShrink(false, 1.0, 10.0));
    CHECK(GrassPoolMayShrink(true, 0.0, 0.0));           // a type switched off: at once
}

// RayEngine - tests: the decals' grid (scene/DecalGrid, decision 0019): a point finds the decals
// whose boxes hold it, and only those, from one cell's list; large decals from the list every point
// reads; the table's layout is the one shaders/DecalParameters.h describes.

#include "scene/DecalGrid.h"

#include "../shaders/DecalParameters.h"

#include <chrono>
#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <random>

using namespace ray;
using namespace donut::math;

namespace
{
    // A box `size` metres, turned `yaw` radians about the up axis, centred at `at`.
    DecalInput Box(const float3& at, const float3& size, float yaw = 0.f, uint32_t material = 0)
    {
        DecalInput decal;
        decal.boxToWorld = scaling(size) * rotation(float3(0.f, 1.f, 0.f), yaw) * translation(at);
        decal.material = material;
        return decal;
    }

    bool Holds(const DecalInput& decal, const float3& point)
    {
        const float3 local = inverse(decal.boxToWorld).transformPoint(point);
        return std::abs(local.x) <= 0.5f && std::abs(local.y) <= 0.5f && std::abs(local.z) <= 0.5f;
    }
}

TEST_CASE("Decal grid: no decals, no table; a point finds nothing")
{
    const DecalGridData grid = BuildDecalGrid({});
    CHECK(grid.table.empty());
    CHECK(grid.indices.empty());
    CHECK(DecalsAt(grid, float3(1.f, 2.f, 3.f)).empty());
}

TEST_CASE("Decal grid: a point inside a decal's box finds it; outside, or in another cell, not")
{
    const std::vector<DecalInput> decals = { Box(float3(10.f, 1.f, -4.f), float3(1.f, 1.f, 0.5f), 0.f, 7) };
    const DecalGridData grid = BuildDecalGrid(decals);
    CHECK(grid.decals == 1);
    CHECK(grid.largeCount == 0);
    REQUIRE(grid.records.size() == DECAL_RECORD_FLOATS);
    CHECK(grid.records[12] == 7.f);   // (its material)
    CHECK(grid.records[13] == 1.f);   // (its opacity)
    CHECK(DecalsAt(grid, float3(10.f, 1.f, -4.f)) == std::vector<uint32_t>{ 0 });
    CHECK(DecalsAt(grid, float3(10.4f, 1.4f, -3.8f)) == std::vector<uint32_t>{ 0 });
    CHECK(DecalsAt(grid, float3(10.6f, 1.f, -4.f)).empty());    // (beside it, the same cell)
    CHECK(DecalsAt(grid, float3(10.f, 1.f, -3.7f)).empty());    // (past its depth)
    CHECK(DecalsAt(grid, float3(30.f, 1.f, -4.f)).empty());     // (a cell with no decals)
    // Where the point is in the box: -0.5 to 0.5 each way (what the decal's shader projects with).
    const float3 local = DecalBoxPoint(grid, 0, float3(10.25f, 0.75f, -4.f));
    CHECK(local.x == doctest::Approx(0.25f));
    CHECK(local.y == doctest::Approx(-0.25f));
    CHECK(local.z == doctest::Approx(0.f).epsilon(1e-4));
}

TEST_CASE("Decal grid: many turned boxes, every point finds exactly the boxes that hold it")
{
    std::mt19937 rng(1234);
    std::uniform_real_distribution<float> place(-40.f, 40.f), height(-3.f, 6.f), size(0.2f, 3.f), turn(0.f, 6.28f);
    std::vector<DecalInput> decals;
    for (int i = 0; i < 600; ++i)
        decals.push_back(Box(float3(place(rng), height(rng), place(rng)), float3(size(rng), size(rng), size(rng)), turn(rng)));
    const DecalGridData grid = BuildDecalGrid(decals);
    CHECK(grid.largeCount == 0);
    CHECK((grid.tableMask & (grid.tableMask + 1)) == 0);   // (a power of two of slots)
    CHECK(grid.table.size() == size_t(grid.tableMask + 1) * DECAL_SLOT_UINTS);
    int some = 0;
    for (int i = 0; i < 4000; ++i)
    {
        const float3 point(place(rng), height(rng), place(rng));
        std::vector<uint32_t> expected;
        for (uint32_t d = 0; d < decals.size(); ++d)
            if (Holds(decals[d], point))
                expected.push_back(d);
        if (expected.size() > size_t(DECAL_MAX_AT_POINT))
            continue;   // (more than are drawn: the first eight of the cell's list, checked below)
        std::vector<uint32_t> found = DecalsAt(grid, point);
        std::sort(found.begin(), found.end());
        CHECK(found == expected);
        some += expected.empty() ? 0 : 1;
    }
    CHECK(some > 100);   // (the test does look inside boxes)
}

TEST_CASE("Decal grid: a decal over many cells is large, read from everywhere; more than eight large are left out and counted")
{
    std::vector<DecalInput> decals = { Box(float3(0.f, 0.f, 0.f), float3(200.f, 0.5f, 4.f)),   // (a road stripe)
        Box(float3(3.f, 0.f, 0.f), float3(1.f, 1.f, 1.f)) };
    DecalGridData grid = BuildDecalGrid(decals);
    CHECK(grid.largeCount == 1);
    CHECK(grid.indices.front() == 0);
    CHECK(DecalsAt(grid, float3(-90.f, 0.f, 1.f)) == std::vector<uint32_t>{ 0 });
    CHECK(DecalsAt(grid, float3(3.f, 0.1f, 0.f)) == std::vector<uint32_t>{ 0, 1 });   // (the large first)
    CHECK(DecalsAt(grid, float3(-90.f, 3.f, 1.f)).empty());

    decals.clear();
    for (int i = 0; i < DECAL_MAX_LARGE + 3; ++i)
        decals.push_back(Box(float3(0.f, float(i), 0.f), float3(300.f, 0.5f, 300.f)));
    grid = BuildDecalGrid(decals);
    CHECK(grid.largeCount == DECAL_MAX_LARGE);
    CHECK(grid.largeLeftOut == 3);
}

TEST_CASE("Decal grid: at most eight decals at a point; the longest list is reported; a box of no size holds nothing")
{
    std::vector<DecalInput> decals;
    for (int i = 0; i < 12; ++i)
        decals.push_back(Box(float3(5.f, 5.f, 5.f), float3(1.f, 1.f, 1.f)));
    decals.push_back(Box(float3(5.f, 5.f, 5.f), float3(1.f, 0.f, 1.f)));
    const DecalGridData grid = BuildDecalGrid(decals);
    CHECK(grid.mostInCell == 12);
    const std::vector<uint32_t> found = DecalsAt(grid, float3(5.f, 5.f, 5.f));
    REQUIRE(found.size() == size_t(DECAL_MAX_AT_POINT));
    for (uint32_t i = 0; i < found.size(); ++i)
        CHECK(found[i] == 4 + i);   // (the eight on top, the later given, drawn from the bottom up: 4 to 11)
    CHECK(grid.records.size() == decals.size() * DECAL_RECORD_FLOATS);   // (its record stays: numbers keep their order)
}

TEST_CASE("Decal grid: negative places and cell edges")
{
    const std::vector<DecalInput> decals = { Box(float3(-0.5f, -0.5f, -0.5f), float3(3.f, 3.f, 3.f)) };   // (over eight cells round the origin)
    const DecalGridData grid = BuildDecalGrid(decals);
    for (const float3 point : { float3(-1.9f, -1.9f, -1.9f), float3(0.9f, 0.9f, 0.9f), float3(-0.01f, 0.01f, -0.01f), float3(0.f, 0.f, 0.f) })
        CHECK(DecalsAt(grid, point).size() == 1);
    CHECK(DecalsAt(grid, float3(1.1f, 0.f, 0.f)).empty());
}

TEST_CASE("Decal grid: packed for the shaders, the header says where each part starts")
{
    const std::vector<DecalInput> decals = { Box(float3(1.f, 1.f, 1.f), float3(1.f, 1.f, 1.f), 0.f, 5),
        Box(float3(0.f, 0.f, 0.f), float3(300.f, 0.5f, 300.f), 0.f, 6) };
    const DecalGridData grid = BuildDecalGrid(decals);
    const std::vector<uint32_t> words = PackDecalGrid(grid);
    REQUIRE(words.size() == DECAL_HEADER_UINTS + grid.records.size() + grid.table.size() + grid.indices.size());
    CHECK(words[0] == DECAL_HEADER_UINTS * 4);
    CHECK(words[1] == words[0] + grid.records.size() * 4);
    CHECK(words[2] == grid.tableMask);
    CHECK(words[3] == words[1] + grid.table.size() * 4);
    CHECK(words[4] == 1);   // (the large one)
    CHECK(words[5] == 1);   // (a table)
    CHECK(words[6] == 2);
    // The first record's material, as the float the shader reads at its 13th number.
    float material;
    std::memcpy(&material, &words[words[0] / 4 + 12], sizeof(material));
    CHECK(material == 5.f);
    CHECK(words[words[3] / 4] == 1);   // (the indices start with the large decal's number)
    CHECK(PackDecalGrid(BuildDecalGrid({}))[5] == 0);   // (no decals: no table)
}

TEST_CASE("Decal grid: where decals overlap the higher Priority is drawn last (on top); the same Priority, the later given; the Angle Fade's cosine is in the record")
{
    std::vector<DecalInput> decals;
    for (int i = 0; i < 4; ++i)
        decals.push_back(Box(float3(5.f, 5.f, 5.f), float3(1.f, 1.f, 1.f)));
    decals[0].priority = 5;    // (the first given, but on top of all)
    decals[2].priority = -1;   // (under all)
    decals[1].angleFadeDegrees = 60.f;
    const DecalGridData grid = BuildDecalGrid(decals);
    CHECK(DecalsAt(grid, float3(5.f, 5.f, 5.f)) == std::vector<uint32_t>{ 2, 1, 3, 0 });
    CHECK(grid.records[1 * DECAL_RECORD_FLOATS + 14] == doctest::Approx(0.5f));
    CHECK(grid.records[0 * DECAL_RECORD_FLOATS + 14] == doctest::Approx(0.f).epsilon(1e-5));   // (90 degrees: no fade)

    // More than eight at a point: the eight on top are the ones kept.
    decals.clear();
    for (int i = 0; i < 10; ++i)
        decals.push_back(Box(float3(5.f, 5.f, 5.f), float3(1.f, 1.f, 1.f)));
    decals[0].priority = 9;
    const std::vector<uint32_t> kept = DecalsAt(BuildDecalGrid(decals), float3(5.f, 5.f, 5.f));
    REQUIRE(kept.size() == size_t(DECAL_MAX_AT_POINT));
    CHECK(kept.back() == 0);    // (on top)
    CHECK(kept.front() == 3);   // (1 and 2, the lowest, left out)
}

TEST_CASE("A decal's directions on a surface: into it, its top to the sky, turned about the way it faces")
{
    const float3x3 wall = DecalAxesOn(float3(0.f, 0.f, 1.f), 0.f);   // a wall facing +Z
    CHECK(wall.row2.z == doctest::Approx(-1.f));
    CHECK(wall.row1.y == doctest::Approx(1.f));
    CHECK(dot(cross(wall.row0, wall.row1), wall.row2) == doctest::Approx(1.f));   // (right-handed, unit)
    const float3x3 floor = DecalAxesOn(float3(0.f, 2.f, 0.f), 0.f);   // (any length)
    CHECK(floor.row2.y == doctest::Approx(-1.f));
    CHECK(length(floor.row0) == doctest::Approx(1.f));
    const float3x3 turned = DecalAxesOn(float3(0.f, 0.f, 1.f), 90.f);
    CHECK(turned.row2.z == doctest::Approx(-1.f));                    // still into the wall
    CHECK(std::abs(turned.row0.y) == doctest::Approx(1.f));           // its width now up the wall
    CHECK(DecalAxesOn(float3(0.f), 0.f).row2.y == doctest::Approx(-1.f));   // (no normal: as on a floor)
}

TEST_CASE("Listing 500 decals again (as each frame one a game placed fades) takes well under a millisecond" * doctest::may_fail())
{
    std::vector<DecalInput> decals;
    uint32_t seed = 7u;
    const auto next = [&]() { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.f; };
    for (int i = 0; i < 500; ++i)
    {
        DecalInput decal;
        decal.boxToWorld = scaling(float3(0.5f + next(), 0.5f + next(), 0.5f)) * translation(float3(next() * 60.f, next() * 4.f, next() * 60.f));
        decals.push_back(decal);
    }
    const auto started = std::chrono::steady_clock::now();
    size_t words = 0;
    for (int i = 0; i < 20; ++i)
        words += PackDecalGrid(BuildDecalGrid(decals)).size();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() / 20.0;
    MESSAGE("500 decals listed and packed in " << ms << " ms (" << words / 20 * 4 / 1024 << " KB)");
    CHECK(ms < 1.0);
}

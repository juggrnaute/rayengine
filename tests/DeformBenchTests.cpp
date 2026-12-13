// RayEngine - Deform's measurement (D0): the stand-in meshes are the sizes they claim, and their
// poses bend the way grass and water do.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/DeformBenchMeshes.h"

#include <cmath>

using namespace ray;
using namespace donut::math;

TEST_CASE("Deform bench: the meshes are about the sizes measured, with valid triangles")
{
    const std::vector<BenchMesh> meshes = DeformBenchMeshes();
    REQUIRE(meshes.size() == 4);
    const uint32_t expected[] = { 500, 2000, 20000, 32768 };
    for (size_t i = 0; i < meshes.size(); ++i)
    {
        CAPTURE(meshes[i].name);
        const uint32_t triangles = meshes[i].TriangleCount();
        CHECK(triangles <= expected[i]);
        CHECK(triangles + 64 > expected[i]);   // (clumps are whole cards of 64 triangles)
        for (uint32_t index : meshes[i].indices)
            CHECK(index < meshes[i].positions.size());
    }
    CHECK(meshes[3].water);
}

TEST_CASE("Deform bench: a clump bends at the top, not at the base; same seed, same clump")
{
    const BenchMesh clump = MakeBenchClump("test", 640, 0.3f, 1.f, 7);
    const std::vector<float3> bent = BendBenchMesh(clump, 0.4f, 1.5707963f);
    REQUIRE(bent.size() == clump.positions.size());
    float topMove = 0.f;
    for (size_t i = 0; i < bent.size(); ++i)
    {
        const float moved = length(bent[i] - clump.positions[i]);
        if (clump.positions[i].y == 0.f)
            CHECK(moved == doctest::Approx(0.f));
        topMove = std::max(topMove, moved);
    }
    CHECK(topMove > 0.2f);
    CHECK(topMove < 0.6f);
    const BenchMesh again = MakeBenchClump("test", 640, 0.3f, 1.f, 7);
    REQUIRE(again.positions.size() == clump.positions.size());
    bool same = true;
    for (size_t i = 0; i < again.positions.size(); ++i)
        same = same && all(again.positions[i] == clump.positions[i]);
    CHECK(same);
}

TEST_CASE("Deform bench: water rises and falls within its amplitude")
{
    const BenchMesh tile = MakeBenchTile("tile", 16, 8.f);
    CHECK(tile.TriangleCount() == 16 * 16 * 2);
    const std::vector<float3> bent = BendBenchMesh(tile, 0.5f, 0.7f);
    float highest = -1.f, lowest = 1.f;
    for (size_t i = 0; i < bent.size(); ++i)
    {
        CHECK(bent[i].x == tile.positions[i].x);
        CHECK(bent[i].z == tile.positions[i].z);
        highest = std::max(highest, bent[i].y);
        lowest = std::min(lowest, bent[i].y);
    }
    CHECK(highest <= 0.5f + 1e-5f);
    CHECK(lowest >= -0.5f - 1e-5f);
    CHECK(highest - lowest > 0.3f);
}

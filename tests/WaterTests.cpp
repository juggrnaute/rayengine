// RayEngine - the water the engine makes for a Water component (water plan W3): tile meshes, the
// Ocean's rings, a Plane's tiling, the Ocean following the camera.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "WaterContent.h"

#include <cmath>

using namespace ray;
using namespace donut::math;

namespace
{
    // The area a mesh's triangles cover seen from above (each counted with its winding's sign).
    float FlatArea(const MeshData& mesh)
    {
        float area = 0.f;
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            const float3 a = mesh.positions[mesh.indices[i]], b = mesh.positions[mesh.indices[i + 1]], c = mesh.positions[mesh.indices[i + 2]];
            area += 0.5f * std::abs((b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z));
        }
        return area;
    }
}

TEST_CASE("Water: a tile is flat, centred, facing up, with the squares asked for")
{
    const MeshData tile = MakeWaterTile(float2(8.f, 4.f), 80, 40);
    CHECK(ValidateMesh(tile).empty());
    CHECK(tile.positions.size() == 81 * 41);
    CHECK(tile.TriangleCount() == 80 * 40 * 2);
    CHECK(tile.bounds.m_mins.x == doctest::Approx(-4.f));
    CHECK(tile.bounds.m_maxs.z == doctest::Approx(2.f));
    CHECK(tile.bounds.m_maxs.y == doctest::Approx(0.f));
    CHECK(tile.normals[0].y == doctest::Approx(1.f));
    CHECK(tile.tangents.size() == tile.positions.size());
    CHECK(FlatArea(tile) == doctest::Approx(32.f).epsilon(1e-3));
}

TEST_CASE("Water: the Ocean's rings cover the square around its centre once, and the far ring the rest to the horizon")
{
    const std::vector<OceanTile> tiles = OceanTiles();
    CHECK(tiles.size() == size_t(16 + 12 * (kOceanLevels - 1)));
    const float extent = OceanExtent();
    CHECK(extent == doctest::Approx(128.f));
    float area = 0.f;
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        const float half = OceanTileSize(tiles[i].level) * 0.5f;
        area += 4.f * half * half;
        CHECK(std::abs(tiles[i].offset.x) + half <= extent + 1e-3f);
        CHECK(std::abs(tiles[i].offset.y) + half <= extent + 1e-3f);
        for (size_t j = 0; j < i; ++j)   // (no two overlap)
        {
            const float other = OceanTileSize(tiles[j].level) * 0.5f;
            const bool apartX = std::abs(tiles[i].offset.x - tiles[j].offset.x) >= half + other - 1e-3f;
            const bool apartZ = std::abs(tiles[i].offset.y - tiles[j].offset.y) >= half + other - 1e-3f;
            CHECK((apartX || apartZ));
        }
    }
    CHECK(area == doctest::Approx(4.f * extent * extent));   // (no gaps either)

    const MeshData far = MakeOceanFar();
    CHECK(ValidateMesh(far).empty());
    CHECK(far.TriangleCount() == uint32_t(kOceanFarLevels * 12 * 16 * 16 * 2));
    const float farExtent = OceanFarExtent();
    CHECK(farExtent == doctest::Approx(16384.f));
    CHECK(far.bounds.m_maxs.x == doctest::Approx(farExtent));
    CHECK(FlatArea(far) == doctest::Approx(4.f * (farExtent * farExtent - extent * extent)).epsilon(1e-4));
    // Square triangles (no long slivers): every edge at most a tile's 16th, times the diagonal.
    for (size_t i = 0; i + 2 < far.indices.size(); i += 3)
    {
        const float3 a = far.positions[far.indices[i]], b = far.positions[far.indices[i + 1]];
        const float side = std::max(std::abs(b.x - a.x), std::abs(b.z - a.z));
        REQUIRE(side <= OceanTileSize(kOceanLevels + kOceanFarLevels - 1) / 16.f + 1e-2f);
    }
}

TEST_CASE("Water: the Ocean steps with the camera a tile at a time, so every ring's vertices stay on their lattice")
{
    CHECK(all(OceanCentre(float3(0.f, 2.f, 0.f)) == float2(0.f)));
    CHECK(all(OceanCentre(float3(3.9f, 50.f, -4.1f)) == float2(0.f, -8.f)));
    CHECK(all(OceanCentre(float3(1001.f, 0.f, 13.f)) == float2(1000.f, 16.f)));
    // Resting near a grid line, it doesn't step back and forth; past 6 m it steps.
    CHECK(all(OceanCentreFrom(float2(0.f), float3(4.5f, 0.f, -3.9f)) == float2(0.f)));
    CHECK(all(OceanCentreFrom(float2(8.f, 0.f), float3(3.9f, 0.f, 0.f)) == float2(8.f, 0.f)));
    CHECK(all(OceanCentreFrom(float2(0.f), float3(6.5f, 0.f, 0.f)) == float2(8.f, 0.f)));
    CHECK(all(OceanCentreFrom(float2(0.f), float3(30.f, 0.f, -1.f)) == float2(32.f, 0.f)));
    for (int level = 0; level < kOceanLevels; ++level)
    {
        const float spacing = OceanTileSize(level) / 80.f;
        const float steps = kWaterTileSize / spacing;
        CHECK(steps == doctest::Approx(std::round(steps)));
    }
}

TEST_CASE("Water: a Plane is covered exactly, with squares of about 10 cm and few enough tiles")
{
    PlaneTiling tiling = TilePlane(float2(20.f, 20.f));
    CHECK(tiling.countX == 3);
    CHECK(tiling.countZ == 3);
    CHECK(tiling.tileSize.x * tiling.countX == doctest::Approx(20.f));
    CHECK(tiling.tileSize.x / tiling.quadsX == doctest::Approx(0.1f).epsilon(0.05));
    CHECK(tiling.Offset(0, 0).x == doctest::Approx(-20.f / 3.f));
    CHECK(tiling.Offset(1, 1).x == doctest::Approx(0.f));

    tiling = TilePlane(float2(5.f, 3.f));
    CHECK(tiling.countX * tiling.countZ == 1);
    CHECK(tiling.tileSize.y == doctest::Approx(3.f));

    tiling = TilePlane(float2(1000.f, 1000.f));   // (a lake: bigger tiles, coarser squares)
    CHECK(tiling.countX * tiling.countZ <= kMaxPlaneTiles);
    CHECK(tiling.tileSize.x * tiling.countX == doctest::Approx(1000.f));
    CHECK(tiling.quadsX <= 128);
    CHECK(tiling.quadsX * tiling.quadsZ * tiling.countX * tiling.countZ <= kMaxPlaneQuads * 11 / 10);   // (memory and refits capped)

    tiling = TilePlane(float2(2000.f, 4.f));   // (a long canal)
    CHECK(tiling.countX * tiling.countZ <= kMaxPlaneTiles);
    CHECK(tiling.tileSize.x * tiling.countX == doctest::Approx(2000.f));
}

// RayEngine - the water the engine makes for a Water component (water plan W3,
// docs/plans/water.md): flat tile meshes, how a Plane is covered with them, how an Ocean's rings
// are laid out around the camera, and where they stand as the camera moves. Plain data, no GPU,
// so the tests cover it; ProjectContent turns it into meshes to upload and placements to draw,
// never saved in the scene.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

#include <donut/core/math/math.h>
#include <vector>

namespace ray
{
    // The water's own grid: about 10 cm between vertices near the camera (the waves move them),
    // in tiles of 8 m; the Ocean's centre moves in steps of a tile, so every ring's vertices stay on
    // their own lattice (the waves are the world's, so a step never shows).
    inline constexpr float kWaterSpacing = 0.1f;
    inline constexpr float kWaterTileSize = 8.f;
    inline constexpr int kOceanLevels = 4;              // 8, 16, 32 and 64 m tiles: real waves to 128 m out
    inline constexpr int kOceanQuads = 80;              // squares across a near tile
    inline constexpr int kOceanFarQuads = 16;           // squares across a far tile
    inline constexpr int kOceanFarLevels = 7;           // the far water's rings: 128 m tiles to 8 km ones, out to 16 km
    inline constexpr int kMaxPlaneTiles = 64;           // past this a Plane's tiles grow (Per Instance copies)
    inline constexpr int kMaxPlaneQuads = 160000;       // past this a Plane's squares grow (memory, refits)

    // A flat tile `size` metres across (x by z), `quads` squares each way, facing up, centred on its
    // pivot; UVs are its position over 8 m (no shader needs them yet).
    MeshData MakeWaterTile(donut::math::float2 size, int quadsX, int quadsZ);

    // The Ocean's far water, one mesh: more rings of tiles beyond the near ones (kOceanFarLevels of
    // them, each twice the size, 12 tiles of 16 by 16 squares), out to OceanFarExtent(), centred on
    // its pivot. Square-ish triangles, not long slivers: rays near the water test few of them.
    MeshData MakeOceanFar();
    float OceanFarExtent();

    // One tile of an Ocean: which ring (0: the finest, 8 m) and where its centre is from the
    // Ocean's centre.
    struct OceanTile
    {
        int level = 0;
        donut::math::float2 offset = { 0.f, 0.f };
    };
    // Every tile: ring 0 is 4 by 4 tiles of 8 m; each ring after it is twice the size, 12 tiles
    // around the one before.
    std::vector<OceanTile> OceanTiles();
    // A ring's tile size (metres) and how far its outer edge is from the centre.
    float OceanTileSize(int level);
    float OceanExtent();

    // Where the Ocean stands for a camera at `camera`: the nearest point of the 8 m grid below it.
    donut::math::float2 OceanCentre(const donut::math::float3& camera);
    // The same, moving from `current` only once the camera is more than 6 m from it along an axis
    // (a camera resting near a grid line doesn't make the Ocean step back and forth).
    donut::math::float2 OceanCentreFrom(const donut::math::float2& current, const donut::math::float3& camera);

    // A Plane `size` metres across (Width and Length times the entity's scale), covered with
    // tiles: how many each way and how big, and their squares (about 10 cm, at most 128 a tile).
    struct PlaneTiling
    {
        int countX = 1, countZ = 1;
        donut::math::float2 tileSize = { kWaterTileSize, kWaterTileSize };
        int quadsX = 80, quadsZ = 80;
        // The centre of tile (x, z), from the Plane's centre, in its own (unturned) axes.
        [[nodiscard]] donut::math::float2 Offset(int x, int z) const;
    };
    PlaneTiling TilePlane(donut::math::float2 size);
}

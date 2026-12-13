// RayEngine - decals: the grid a hit finds its decals from (decision 0019, docs/plans/decals.md).
// A decal is a box in the world; the scene's boxes are sorted into cells of DECAL_CELL_SIZE metres,
// found by a hash of the cell's place, so a hit reads one cell's short list. Made on the CPU when
// decals change; the shaders read the same three arrays (shaders/DecalParameters.h has the layout).
// No GPU: built and looked up here, the lookup as the shaders do it, so tests can check both.
#pragma once

#include <donut/core/math/math.h>

#include <cstdint>
#include <vector>

namespace ray
{
    // One decal for the builder: its box (a unit cube, -0.5 to 0.5 each way, taken to the world by
    // `boxToWorld`, which holds its size, turn and place), and what the record carries.
    struct DecalInput
    {
        donut::math::affine3 boxToWorld = donut::math::affine3::identity();
        uint32_t material = 0;   // its material's index for the shaders
        float opacity = 1.f;
        float angleFadeDegrees = 90.f;   // surfaces turned further than this from facing the decal take none of it (90: every face towards it)
        int priority = 0;                // where decals overlap, the higher is on top (the same: the later given)
    };

    struct DecalGridData
    {
        std::vector<float> records;      // DECAL_RECORD_FLOATS a decal, in the order given
        std::vector<uint32_t> table;     // DECAL_SLOT_UINTS a slot; a power of two of slots (empty: no decals)
        std::vector<uint32_t> indices;   // decals' numbers: the large ones first, then each cell's list
        uint32_t tableMask = 0;          // slots - 1
        uint32_t largeCount = 0;         // how many of `indices`' first are the large decals
        uint32_t decals = 0;
        uint32_t mostInCell = 0;         // the longest list a cell has (more than DECAL_MAX_AT_POINT: some can go undrawn there)
        uint32_t largeLeftOut = 0;       // large decals past DECAL_MAX_LARGE (not drawn)
    };

    // The grid of `decals`. Decals with a box of no size are left out of every list (their record
    // stays, so numbers match the order given).
    DecalGridData BuildDecalGrid(const std::vector<DecalInput>& decals);

    // The decals whose boxes hold `point`, as a shader's hit finds them, in the order they're drawn
    // (the last on top): the large ones under its cell's, each by Priority, then by the order given.
    // At most DECAL_MAX_AT_POINT: where more hold it, the ones on top are kept (large ones first).
    std::vector<uint32_t> DecalsAt(const DecalGridData& grid, const donut::math::float3& point);

    // Where `point` is in decal `index`'s box: each axis -0.5 to 0.5 inside it.
    donut::math::float3 DecalBoxPoint(const DecalGridData& grid, uint32_t index, const donut::math::float3& point);

    // The grid as it sits in the surface properties' buffer, after the materials' blocks: the header
    // (DECAL_HEADER_UINTS, shaders/DecalParameters.h), the records, the table, the indices.
    std::vector<uint32_t> PackDecalGrid(const DecalGridData& grid);

    // A decal's directions on a surface (rows: its +X, +Y, +Z in the world): +Z into the surface,
    // against `normal` (the surface's, pointing away from it); +Y as near the sky as that allows (on
    // a floor or a ceiling, where it can't be, away from the world's +Z); turned `turnDegrees` about
    // the way it projects. What a decal dropped in the editor and one placed by a game both get.
    donut::math::float3x3 DecalAxesOn(const donut::math::float3& normal, float turnDegrees);

    // The hash of a cell's place (the shaders' is the same: DecalCellHash).
    uint32_t DecalCellHash(int x, int y, int z);
}

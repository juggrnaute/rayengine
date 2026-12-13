// RayEngine - what the engine makes for a Terrain component (terrain T1, docs/plans/terrain.md,
// decision 0007): its heights from its height steps (an imported heightmap in T1), the tile meshes
// they make, and its layers as the Terrain shader's engine-filled properties. Plain data, no GPU,
// so the tests cover it; ProjectContent turns it into meshes to upload and placements to draw,
// never saved in the scene.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"
#include "TerrainNoise.h"

#include <donut/core/math/math.h>
#include <json/json.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ray
{
    // A heightmap image's grey levels, 0 (black) to 1 (white), row 0 the image's top.
    struct HeightImage
    {
        int width = 0;
        int height = 0;
        std::vector<float> values;      // width x height, row by row
    };

    // Reads a heightmap: a PNG (8 or 16 bits a channel; the first channel when it has colour), TGA,
    // JPG, BMP or EXR (32 or 16-bit float; values outside 0 to 1 brought into it by its lowest and highest), or a .raw or .r16 file (16-bit little-endian, square, as Unity and Gaea export).
    // False, with the reason, when it can't.
    bool ReadHeightImage(const std::filesystem::path& file, HeightImage& image, std::string& error);
    // A .raw/.r16 file's bytes: 16-bit little-endian samples, as many rows as columns.
    bool DecodeRawHeights(const std::vector<uint8_t>& bytes, HeightImage& image, std::string& error);
    // The image at (u, v), 0 to 1 across it (v = 0 at its top), read between its samples.
    float SampleHeightImage(const HeightImage& image, float u, float v);
    // Where across an imported image (a heightmap, a Map rule's image) a point of the terrain at (u, v)
    // (0 to 1 from its corner along +X and +Z) reads: the image as seen in the Top view, +Z up.
    inline void TerrainImageUv(float u, float v, float& imageU, float& imageV)
    {
        imageU = 1.f - u;
        imageV = 1.f - v;
    }

    // Writes an 8-bit PNG (1 channel grey, 3 RGB or 4 RGBA), rows from the image's top: test and
    // sample content (weight maps, the sample's textures). False when it can't be written.
    bool WritePng(const std::filesystem::path& file, int width, int height, int channels, const std::vector<uint8_t>& pixels);
    // Writes a .r16 heightmap: 16-bit little-endian samples, rows from the image's top (as Unity).
    bool WriteRawHeights(const std::filesystem::path& file, int side, const std::vector<uint16_t>& samples);

    // A terrain's size and how finely its heights are sampled.
    struct TerrainShape
    {
        float width = 1000.f;           // metres along X
        float length = 1000.f;          // metres along Z
        float height = 600.f;           // metres: a heightmap's white at Strength 1
        int resolution = 513;           // samples along each side
    };

    // One step of the height stack (decision 0007; T1 heightmaps, T3 noise and terraces).
    enum class HeightStepKind
    {
        Heightmap,  // an imported image: its white reaches `strength` x the terrain's Height, plus `offset` metres
        Noise,      // generated: noise from 0 to `strength` x Height, plus `offset` metres
        Terraces,   // reshapes the height so far into steps `spacing` metres apart
    };
    // How a Heightmap or Noise step meets the height so far.
    enum class HeightBlend
    {
        Add,        // raises it (the usual)
        Subtract,   // lowers it (carving valleys)
        Max,        // the higher of the two (peaks rising out of plains)
        Min,        // the lower of the two (cutting tops off)
    };
    struct HeightStep
    {
        HeightStepKind kind = HeightStepKind::Heightmap;
        HeightBlend blend = HeightBlend::Add;
        float strength = 1.f;
        float offset = 0.f;
        const HeightImage* image = nullptr;     // Heightmap (none: only its offset)
        NoiseSettings noise;                    // Noise
        float spacing = 20.f;                   // Terraces: metres from one step to the next
        float sharpness = 0.7f;                 // Terraces: 0 gentle rounded steps, 1 sheer edges
        float amount = 1.f;                     // Terraces: 0 none, 1 fully stepped
    };

    // The terrain's heights in metres above its entity, resolution x resolution samples, row by row
    // from z = 0 (the entity's edge) to z = Length, each row from x = 0: the steps in order, bottom
    // first, each meeting the height so far by its blend (Terraces reshaping it), and the result
    // kept between 0 and the terrain's height (as Unity's). A heightmap is stretched over the whole
    // terrain as a map seen from above in the editor's Top view, +Z up the screen (the engine is
    // right-handed: seen so, +X runs to the left): its top row along z = Length, its left column along
    // x = Width, so it lies exactly as the image does there (TerrainImageUv; until 2026-11-03 its top
    // was along z = 0, as the Top view then had -Z up). Noise is laid out in metres from the terrain's
    // corner, so it keeps its shape when the resolution changes. Rows are worked out on the
    // computer's cores (up to 64; a 513 terrain with a 6-octave noise step: a few tens of milliseconds).
    std::vector<float> BuildTerrainHeights(const TerrainShape& shape, const std::vector<HeightStep>& steps);
    // Runs rows(first, last) over 0..count on the computer's cores (up to 64), in bands of rows; on
    // the calling thread alone for small counts. Each row must touch only its own results.
    void ParallelRows(int count, const std::function<void(int, int)>& rows);
    // A height `h` after a Terraces step.
    float TerraceHeight(float h, float spacing, float sharpness, float amount);

    // How many squares along each side of a tile: 64 (Unity's terrains use patches of the same
    // order), more for very fine terrains so the tile count stays in hand (at most 32 x 32 tiles).
    int TerrainTileQuads(int resolution);

    // One tile: its mesh, placed with its corner at `corner` (metres from the terrain's origin, x
    // and z). Each its own mesh and so its own BLAS: a sculpt (step T2) rebuilds only the tiles it
    // touches. Neighbours share their edge vertices exactly (positions and normals), so there are no
    // cracks; every tile is at full detail (decision 0007: no levels of detail at these sizes).
    struct TerrainTile
    {
        MeshData mesh;
        donut::math::float2 corner = { 0.f, 0.f };
        int firstX = 0, firstZ = 0;     // its first height sample along X and Z
        int quadsX = 0, quadsZ = 0;     // its squares (one sample fewer than its vertices) each way
    };
    // How a terrain is cut into tiles: squares along each side, per tile, and tiles per side.
    struct TerrainTileLayout
    {
        int quads = 0, perTile = 0, perSide = 0;
    };
    TerrainTileLayout TerrainTiling(int resolution);
    // The tiles of a terrain with these heights (BuildTerrainHeights). Texture coordinates run over
    // the whole terrain, 0 to 1 (u along +X, v along +Z from the entity's edge), so a weight map lies
    // as the heightmap does; tangents follow +U on the surface.
    std::vector<TerrainTile> MakeTerrainTiles(const TerrainShape& shape, const std::vector<float>& heights);
    // The tiles brought up to date with `heights` where samples x0..x1, z0..z1 (exclusive) changed
    // (sculpting, terrain T2): positions, normals and tangents there and one sample around. Returns
    // the tiles it changed, by index.
    std::vector<int> UpdateTerrainTiles(const TerrainShape& shape, const std::vector<float>& heights, std::vector<TerrainTile>& tiles,
        int x0, int z0, int x1, int z1);

    // A Terrain's Layers (the component's list) and size as its shader's engine-filled properties
    // (ShaderHeader.h, kTerrainLayers): "LayerCount", "TerrainWidth", "TerrainLength",
    // "Layer0ColorMap": "<guid>", "Layer0Tiling": 4, ... Layers past the eighth are left out
    // (`dropped` says how many).
    Json::Value TerrainLayerSettings(const Json::Value& layers, float width, float length, int* dropped = nullptr);
}

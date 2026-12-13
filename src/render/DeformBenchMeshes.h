// RayEngine - Deform's measurement (D0, docs/plans/deform.md): the stand-in meshes it bends and
// their poses. Grass and bushes are clumps of narrow vertical cards (as grass assets are made),
// pivot at the base; water is a flat square tile. No GPU: tested in tests/DeformBenchTests.cpp.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    struct BenchMesh
    {
        std::string name;
        bool water = false;
        float height = 1.f;                         // the clump's tallest possible card (each 0.6 to 1 of it), or the tile's size
        std::vector<donut::math::float3> positions; // at rest; y is up, the pivot at the origin
        std::vector<uint32_t> indices;
        uint32_t TriangleCount() const { return uint32_t(indices.size() / 3); }
    };

    // A clump of cards (each 2 by 16 quads: 64 triangles), as many as reach `triangles`, scattered
    // in a disc of `radius` metres, `height` tall, each turned its own way. Same seed, same clump.
    BenchMesh MakeBenchClump(const std::string& name, uint32_t triangles, float radius, float height, uint32_t seed = 1);

    // A flat tile on the ground, `quads` by `quads`, `size` metres across, centred on the pivot.
    BenchMesh MakeBenchTile(const std::string& name, uint32_t quads, float size);

    // The mesh bent at `phase` (radians): a clump's cards sway along x by up to `amount` metres at
    // their tops (more the higher up, nothing at the base); a tile rises and falls by up to
    // `amount` metres in a wave across it.
    std::vector<donut::math::float3> BendBenchMesh(const BenchMesh& mesh, float amount, float phase);

    // The meshes D0 measures: grass clumps of about 500 and 2,000 triangles, a bush of about
    // 20,000, a water tile of 32,768.
    std::vector<BenchMesh> DeformBenchMeshes();
}

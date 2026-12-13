// RayEngine - the water the engine makes for a Water component.
// Copyright (c) 2026 RayEngine contributors.

#include "WaterContent.h"
#include "water/OceanSpectrum.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    // (The shaders meet the waves across the Ocean's rings from the same layout: water/OceanSpectrum.h.)
    static_assert(kWaterTileSize == OCEAN_RING_TILE && kOceanLevels == OCEAN_RING_LEVELS && float(kOceanQuads) == OCEAN_RING_QUADS
            && float(kOceanFarQuads) == OCEAN_FAR_QUADS, "the Ocean's rings as the shaders see them");

    namespace
    {
        SlotMaterial WaterSlot()
        {
            SlotMaterial slot;
            slot.name = "Water";
            return slot;
        }

        void Finish(MeshData& mesh)
        {
            mesh.normals.assign(mesh.positions.size(), float3(0.f, 1.f, 0.f));
            mesh.uvs.clear();
            for (const float3& p : mesh.positions)
                mesh.uvs.push_back(float2(p.x, p.z) / kWaterTileSize);
            // +U runs along +X and +V along +Z on a level surface, so every tangent is the same (and
            // the vertices keep their order, which MikkTSpace might change). The bitangent points to
            // the image's top, V's low end (-Z): w x cross(up, +X) = w x -Z, so w is +1.
            mesh.tangents.assign(mesh.positions.size(), float4(1.f, 0.f, 0.f, 1.f));
            mesh.parts = { { 0, uint32_t(mesh.indices.size()), 0 } };
            mesh.slots = { WaterSlot() };
            ComputeBounds(mesh);
        }
    }

    MeshData MakeWaterTile(float2 size, int quadsX, int quadsZ)
    {
        quadsX = std::max(quadsX, 1);
        quadsZ = std::max(quadsZ, 1);
        MeshData mesh;
        for (int z = 0; z <= quadsZ; ++z)
            for (int x = 0; x <= quadsX; ++x)
                mesh.positions.push_back(float3((float(x) / quadsX - 0.5f) * size.x, 0.f, (float(z) / quadsZ - 0.5f) * size.y));
        for (int z = 0; z < quadsZ; ++z)
            for (int x = 0; x < quadsX; ++x)
            {
                const uint32_t a = uint32_t(z * (quadsX + 1) + x), b = a + 1, c = a + uint32_t(quadsX) + 2, d = a + uint32_t(quadsX) + 1;
                mesh.indices.insert(mesh.indices.end(), { a, c, b, a, d, c });   // (as the preview stage's floor)
            }
        Finish(mesh);
        return mesh;
    }

    MeshData MakeOceanFar()
    {
        MeshData mesh;
        constexpr int kQuads = kOceanFarQuads;
        for (int level = kOceanLevels; level < kOceanLevels + kOceanFarLevels; ++level)
        {
            const float size = OceanTileSize(level);
            for (int tz = 0; tz < 4; ++tz)
                for (int tx = 0; tx < 4; ++tx)
                {
                    if ((tx == 1 || tx == 2) && (tz == 1 || tz == 2))
                        continue;   // (the ring before covers it)
                    const float2 centre((float(tx) - 1.5f) * size, (float(tz) - 1.5f) * size);
                    const uint32_t first = uint32_t(mesh.positions.size());
                    for (int z = 0; z <= kQuads; ++z)
                        for (int x = 0; x <= kQuads; ++x)
                            mesh.positions.push_back(float3(centre.x + (float(x) / kQuads - 0.5f) * size, 0.f,
                                centre.y + (float(z) / kQuads - 0.5f) * size));
                    for (int z = 0; z < kQuads; ++z)
                        for (int x = 0; x < kQuads; ++x)
                        {
                            const uint32_t a = first + uint32_t(z * (kQuads + 1) + x), b = a + 1, c = a + kQuads + 2, d = a + kQuads + 1;
                            mesh.indices.insert(mesh.indices.end(), { a, c, b, a, d, c });
                        }
                }
        }
        Finish(mesh);
        return mesh;
    }

    float OceanFarExtent()
    {
        return 2.f * OceanTileSize(kOceanLevels + kOceanFarLevels - 1);
    }

    float OceanTileSize(int level)
    {
        return kWaterTileSize * float(1 << std::clamp(level, 0, 16));
    }

    float OceanExtent()
    {
        return 2.f * OceanTileSize(kOceanLevels - 1);
    }

    std::vector<OceanTile> OceanTiles()
    {
        std::vector<OceanTile> tiles;
        for (int level = 0; level < kOceanLevels; ++level)
        {
            const float size = OceanTileSize(level);
            for (int z = 0; z < 4; ++z)
                for (int x = 0; x < 4; ++x)
                {
                    const bool inside = (x == 1 || x == 2) && (z == 1 || z == 2);
                    if (level > 0 && inside)
                        continue;   // (the ring before covers it)
                    tiles.push_back({ level, float2((float(x) - 1.5f) * size, (float(z) - 1.5f) * size) });
                }
        }
        return tiles;
    }

    float2 OceanCentre(const float3& camera)
    {
        return float2(std::round(camera.x / kWaterTileSize), std::round(camera.z / kWaterTileSize)) * kWaterTileSize;
    }

    float2 OceanCentreFrom(const float2& current, const float3& camera)
    {
        const float margin = 0.75f * kWaterTileSize;
        if (std::abs(camera.x - current.x) <= margin && std::abs(camera.z - current.y) <= margin)
            return current;
        return OceanCentre(camera);
    }

    float2 PlaneTiling::Offset(int x, int z) const
    {
        return float2((float(x) + 0.5f - 0.5f * float(countX)) * tileSize.x, (float(z) + 0.5f - 0.5f * float(countZ)) * tileSize.y);
    }

    PlaneTiling TilePlane(float2 size)
    {
        PlaneTiling tiling;
        size = max(size, float2(0.1f));
        // Tiles of about 8 m; a big Plane gets bigger ones, so it needs at most kMaxPlaneTiles copies.
        const float tile = std::max(kWaterTileSize, std::sqrt(size.x * size.y / float(kMaxPlaneTiles)));
        tiling.countX = std::max(1, int(std::ceil(size.x / tile - 1e-3f)));
        tiling.countZ = std::max(1, int(std::ceil(size.y / tile - 1e-3f)));
        while (tiling.countX * tiling.countZ > kMaxPlaneTiles)   // (a long thin Plane)
        {
            if (tiling.countX >= tiling.countZ)
                tiling.countX = (tiling.countX + 1) / 2;
            else
                tiling.countZ = (tiling.countZ + 1) / 2;
        }
        tiling.tileSize = float2(size.x / float(tiling.countX), size.y / float(tiling.countZ));
        // Squares of about 10 cm, at most 128 a tile, and at most kMaxPlaneQuads in all (a lake's
        // squares are coarser: about the cost of 25 of the Ocean's nearest tiles).
        const float spacing = std::max(kWaterSpacing, std::sqrt(size.x * size.y / float(kMaxPlaneQuads)));
        tiling.quadsX = std::clamp(int(std::round(tiling.tileSize.x / spacing)), 1, 128);
        tiling.quadsZ = std::clamp(int(std::round(tiling.tileSize.y / spacing)), 1, 128);
        return tiling;
    }
}

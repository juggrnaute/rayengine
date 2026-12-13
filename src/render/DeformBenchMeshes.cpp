// RayEngine - Deform's measurement: stand-in meshes and their poses.
// Copyright (c) 2026 RayEngine contributors.

#include "render/DeformBenchMeshes.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // A small, fixed random sequence (the same clump on every machine).
        struct Random
        {
            uint32_t state;
            float Next()
            {
                state = state * 1664525u + 1013904223u;
                return float(state >> 8) / float(1u << 24);
            }
        };

        constexpr uint32_t kCardColumns = 2;
        constexpr uint32_t kCardRows = 16;
        constexpr uint32_t kTrianglesPerCard = kCardColumns * kCardRows * 2;
    }

    BenchMesh MakeBenchClump(const std::string& name, uint32_t triangles, float radius, float height, uint32_t seed)
    {
        BenchMesh mesh;
        mesh.name = name;
        mesh.height = height;
        Random random{ seed };
        const uint32_t cards = std::max(1u, triangles / kTrianglesPerCard);
        const float width = 0.08f * height;
        for (uint32_t c = 0; c < cards; ++c)
        {
            const float angle = random.Next() * 6.2831853f;
            const float distance = std::sqrt(random.Next()) * radius;
            const float3 base(std::cos(angle) * distance, 0.f, std::sin(angle) * distance);
            const float yaw = random.Next() * 6.2831853f;
            const float3 across(std::cos(yaw) * width, 0.f, std::sin(yaw) * width);
            const float cardHeight = height * (0.6f + 0.4f * random.Next());
            const uint32_t first = uint32_t(mesh.positions.size());
            for (uint32_t row = 0; row <= kCardRows; ++row)
                for (uint32_t column = 0; column <= kCardColumns; ++column)
                {
                    const float u = float(column) / kCardColumns - 0.5f;
                    const float v = float(row) / kCardRows;
                    mesh.positions.push_back(base + across * u + float3(0.f, v * cardHeight, 0.f));
                }
            for (uint32_t row = 0; row < kCardRows; ++row)
                for (uint32_t column = 0; column < kCardColumns; ++column)
                {
                    const uint32_t a = first + row * (kCardColumns + 1) + column;
                    const uint32_t b = a + 1;
                    const uint32_t d = a + kCardColumns + 1;
                    const uint32_t e = d + 1;
                    mesh.indices.insert(mesh.indices.end(), { a, b, e, a, e, d });
                }
        }
        return mesh;
    }

    BenchMesh MakeBenchTile(const std::string& name, uint32_t quads, float size)
    {
        BenchMesh mesh;
        mesh.name = name;
        mesh.water = true;
        mesh.height = size;
        quads = std::max(1u, quads);
        for (uint32_t z = 0; z <= quads; ++z)
            for (uint32_t x = 0; x <= quads; ++x)
                mesh.positions.push_back(float3((float(x) / quads - 0.5f) * size, 0.f, (float(z) / quads - 0.5f) * size));
        for (uint32_t z = 0; z < quads; ++z)
            for (uint32_t x = 0; x < quads; ++x)
            {
                const uint32_t a = z * (quads + 1) + x;
                const uint32_t b = a + 1;
                const uint32_t d = a + quads + 1;
                const uint32_t e = d + 1;
                mesh.indices.insert(mesh.indices.end(), { a, d, e, a, e, b });
            }
        return mesh;
    }

    std::vector<float3> BendBenchMesh(const BenchMesh& mesh, float amount, float phase)
    {
        std::vector<float3> bent = mesh.positions;
        if (mesh.water)
        {
            // Two crossing waves, about a quarter of the tile long.
            const float k = 4.f * 6.2831853f / std::max(mesh.height, 1e-3f);
            for (float3& p : bent)
                p.y = amount * 0.5f * (std::sin(k * p.x + phase) + std::sin(0.7f * k * p.z - 1.3f * phase));
            return bent;
        }
        // Sway: the top moves furthest (a curve, as a blade bends), plus a little flutter that
        // differs along the clump.
        for (float3& p : bent)
        {
            const float h = std::clamp(p.y / std::max(mesh.height, 1e-3f), 0.f, 1.f);
            const float sway = std::sin(phase) * h * h;
            const float flutter = 0.15f * std::sin(3.f * phase + 7.f * p.x + 5.f * p.z) * h;
            p.x += amount * (sway + flutter);
            p.z += amount * 0.3f * flutter;
            p.y -= amount * 0.3f * std::abs(sway) * h;   // (a bent blade is a little shorter)
        }
        return bent;
    }

    std::vector<BenchMesh> DeformBenchMeshes()
    {
        return {
            MakeBenchClump("grass-500", 500, 0.25f, 0.6f),
            MakeBenchClump("grass-2000", 2000, 0.35f, 0.7f, 2),
            MakeBenchClump("bush-20000", 20000, 0.8f, 1.2f, 3),
            MakeBenchTile("water-32768", 128, 16.f),
        };
    }
}

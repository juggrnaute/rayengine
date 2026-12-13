// RayEngine - tests: an invisible mesh collider's silhouette (editor/ColliderSilhouette.h).

#include <doctest/doctest.h>
#include "editor/ColliderSilhouette.h"

using namespace ray;
using namespace donut::math;

namespace
{
    // A 1 m cube from 0 to 1, each face its own four corners (as a mesh with flat normals is), two
    // triangles a face, outward.
    void Cube(std::vector<float3>& positions, std::vector<uint32_t>& indices)
    {
        const float3 c[8] = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 0, 1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 1, 1, 0 }, { 1, 1, 1 }, { 0, 1, 1 } };
        const int faces[6][4] = { { 3, 2, 6, 7 }, { 1, 0, 4, 5 }, { 2, 1, 5, 6 }, { 0, 3, 7, 4 }, { 7, 6, 5, 4 }, { 0, 1, 2, 3 } };
        for (const auto& f : faces)
        {
            const uint32_t base = uint32_t(positions.size());
            for (int i = 0; i < 4; ++i)
                positions.push_back(c[f[i]]);
            indices.insert(indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
        }
    }
}

TEST_CASE("Collider silhouette: a cube's split corners are welded, every edge found with the triangles either side")
{
    std::vector<float3> positions;
    std::vector<uint32_t> indices;
    Cube(positions, indices);
    const SilhouetteMesh mesh = BuildSilhouetteMesh(positions, indices);
    CHECK(mesh.positions.size() == 8);
    CHECK(mesh.triangles.size() == 36);
    CHECK(mesh.edges.size() == 18);   // 12 sides and 6 diagonals
    for (const SilhouetteMesh::Edge& edge : mesh.edges)
        CHECK(edge.right != UINT32_MAX);   // (closed: none open)
}

TEST_CASE("Collider silhouette: seen face on, a cube's outline is that face's four sides; flat diagonals never show")
{
    std::vector<float3> positions;
    std::vector<uint32_t> indices;
    Cube(positions, indices);
    const SilhouetteMesh mesh = BuildSilhouetteMesh(positions, indices);
    std::vector<std::pair<float3, float3>> lines;
    SilhouetteEdges(mesh, float3(0.f), float3(1.f), float3(0.5f, 0.5f, 10.f), lines);
    CHECK(lines.size() == 4);
    for (const auto& [a, b] : lines)
    {
        CHECK(a.z == doctest::Approx(1.f));   // (the near face's)
        CHECK(b.z == doctest::Approx(1.f));
    }
    // From a corner, three faces seen: six sides outline it.
    SilhouetteEdges(mesh, float3(0.f), float3(1.f), float3(5.f, 5.f, 5.f), lines);
    CHECK(lines.size() == 6);
    // Scaled and moved: the same edges, in the collider's space.
    SilhouetteEdges(mesh, float3(10.f, 0.f, 0.f), float3(2.f), float3(11.f, 1.f, 30.f), lines);
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].first.z == doctest::Approx(2.f));
}

TEST_CASE("Collider silhouette: an open sheet's edges always show")
{
    const std::vector<float3> positions = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 0, 1 }, { 0, 0, 1 } };
    const std::vector<uint32_t> indices = { 0, 1, 2, 0, 2, 3 };
    const SilhouetteMesh mesh = BuildSilhouetteMesh(positions, indices);
    std::vector<std::pair<float3, float3>> lines;
    SilhouetteEdges(mesh, float3(0.f), float3(1.f), float3(0.5f, 5.f, 0.5f), lines);
    CHECK(lines.size() == 4);   // (the diagonal: flat, not shown)
    SilhouetteEdges(mesh, float3(0.f), float3(1.f), float3(0.5f, -5.f, 0.5f), lines);
    CHECK(lines.size() == 4);   // (from below too)
}

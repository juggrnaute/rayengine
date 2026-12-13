// RayEngine - a mesh collider's outline as lines (editor/ColliderSilhouette.h).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/ColliderSilhouette.h"

#include <cmath>
#include <unordered_map>

using namespace donut::math;

namespace ray
{
    SilhouetteMesh BuildSilhouetteMesh(const std::vector<float3>& positions, const std::vector<uint32_t>& indices)
    {
        SilhouetteMesh mesh;
        // Welded by place (to a hundredth of a millimetre).
        std::unordered_map<uint64_t, uint32_t> byPlace;
        std::vector<uint32_t> welded(positions.size());
        for (size_t i = 0; i < positions.size(); ++i)
        {
            const float3& p = positions[i];
            auto q = [](float v) { return uint64_t(int64_t(std::llround(double(v) * 1.0e5)) & 0x1FFFFF); };
            const uint64_t key = q(p.x) | (q(p.y) << 21) | (q(p.z) << 42);
            const auto [it, added] = byPlace.try_emplace(key, uint32_t(mesh.positions.size()));
            if (added)
                mesh.positions.push_back(p);
            welded[i] = it->second;
        }
        // Each edge once, with the triangles either side.
        std::unordered_map<uint64_t, uint32_t> byCorners;
        for (size_t t = 0; t + 2 < indices.size(); t += 3)
        {
            const uint32_t triangle = uint32_t(mesh.triangles.size() / 3);
            const uint32_t v[3] = { welded[indices[t]], welded[indices[t + 1]], welded[indices[t + 2]] };
            if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0])
                continue;   // (no area: no side)
            mesh.triangles.insert(mesh.triangles.end(), { v[0], v[1], v[2] });
            for (int e = 0; e < 3; ++e)
            {
                const uint32_t a = std::min(v[e], v[(e + 1) % 3]), b = std::max(v[e], v[(e + 1) % 3]);
                const uint64_t key = (uint64_t(a) << 32) | b;
                const auto [it, added] = byCorners.try_emplace(key, uint32_t(mesh.edges.size()));
                if (added)
                    mesh.edges.push_back({ a, b, triangle, UINT32_MAX });
                else if (mesh.edges[it->second].right == UINT32_MAX)
                    mesh.edges[it->second].right = triangle;
            }
        }
        return mesh;
    }

    void SilhouetteEdges(const SilhouetteMesh& mesh, const float3& centre, const float3& scale, const float3& eye,
        std::vector<std::pair<float3, float3>>& out)
    {
        out.clear();
        const size_t count = mesh.triangles.size() / 3;
        std::vector<float> facing(count);
        std::vector<float3> normals(count);
        auto at = [&](uint32_t i) { return centre + mesh.positions[i] * scale; };
        for (size_t t = 0; t < count; ++t)
        {
            const float3 a = at(mesh.triangles[t * 3]), b = at(mesh.triangles[t * 3 + 1]), c = at(mesh.triangles[t * 3 + 2]);
            const float3 n = cross(b - a, c - a);
            normals[t] = n;
            facing[t] = dot(n, eye - a);
        }
        for (const SilhouetteMesh::Edge& edge : mesh.edges)
        {
            bool shown = edge.right == UINT32_MAX;
            if (!shown && (facing[edge.left] > 0.f) != (facing[edge.right] > 0.f))
            {
                // (Two triangles meeting flat: no corner to show, whichever way they're seen.)
                const float3& l = normals[edge.left];
                const float3& r = normals[edge.right];
                const float lengths = length(l) * length(r);
                shown = lengths > 0.f && std::abs(dot(l, r)) < 0.9999f * lengths;
            }
            if (shown)
                out.push_back({ at(edge.a), at(edge.b) });
        }
    }
}

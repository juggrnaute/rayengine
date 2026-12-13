// RayEngine - a mesh collider's outline drawn as lines, for one too dense to draw every edge of and
// on an object the renderer doesn't draw (a Static Mesh with no Materials: invisible collision), so
// the selection outline's pass, which outlines what the renderer draws, can't (2026-11-16:
// "is it possible to show the collider green gizmo outlines when no Materials component exists?").
// Its silhouette: the edges between a triangle facing the camera and one facing away, and the open
// edges. GPU-free (tested).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

#include <cstdint>
#include <utility>
#include <vector>

namespace ray
{
    struct SilhouetteMesh
    {
        std::vector<donut::math::float3> positions;   // welded: corners at the same place are one (seams split for textures aren't edges)
        std::vector<uint32_t> triangles;               // three a triangle, into positions
        struct Edge
        {
            uint32_t a, b;          // its corners
            uint32_t left, right;   // the triangles either side (right UINT32_MAX: an open edge)
        };
        std::vector<Edge> edges;
    };

    // Made once a mesh (its triangles' edges found and shared): about a second for a million triangles.
    SilhouetteMesh BuildSilhouetteMesh(const std::vector<donut::math::float3>& positions, const std::vector<uint32_t>& indices);

    // The edges to draw, seen from `eye`, every point `centre + position * scale` (the collider's own
    // space, as ColliderShape's), as pairs of points in that space. An edge between two triangles
    // facing the same way isn't one; an open edge always is; one between triangles that meet flat
    // isn't, whichever way they face.
    void SilhouetteEdges(const SilhouetteMesh& mesh, const donut::math::float3& centre, const donut::math::float3& scale,
        const donut::math::float3& eye, std::vector<std::pair<donut::math::float3, donut::math::float3>>& out);
}

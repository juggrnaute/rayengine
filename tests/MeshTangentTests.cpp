// RayEngine - tangents for normal maps (MeshTangents.h): MikkTSpace's frame on a mesh, the
// bitangent towards the image's top (OpenGL-style maps), vertices split where triangles disagree.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "assets/MeshTangents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    // A 2 x 2 m quad facing +Z: the image's top-left at (-1, 1), its bottom-right at (1, -1)
    // (UVs from the top-left, the engine's convention), so +U is +X and the image's top is +Y.
    MeshData Quad()
    {
        MeshData mesh;
        mesh.positions = { float3(-1.f, 1.f, 0.f), float3(1.f, 1.f, 0.f), float3(1.f, -1.f, 0.f), float3(-1.f, -1.f, 0.f) };
        mesh.normals = std::vector<float3>(4, float3(0.f, 0.f, 1.f));
        mesh.uvs = { float2(0.f, 0.f), float2(1.f, 0.f), float2(1.f, 1.f), float2(0.f, 1.f) };
        mesh.indices = { 0, 3, 2, 0, 2, 1 };   // counter-clockwise seen from +Z
        mesh.slots.resize(1);
        mesh.parts = { { 0, 6, 0 } };
        ComputeBounds(mesh);
        return mesh;
    }
}

TEST_CASE("Tangents: along +U, the bitangent towards the image's top, one per vertex")
{
    MeshData mesh = Quad();
    ComputeTangents(mesh);
    CHECK(ValidateMesh(mesh).empty());
    REQUIRE(mesh.tangents.size() == mesh.positions.size());
    CHECK(mesh.positions.size() == 4);   // (nothing to split)
    for (size_t i = 0; i < mesh.tangents.size(); ++i)
    {
        const float4 t = mesh.tangents[i];
        CHECK(t.x == doctest::Approx(1.f).epsilon(1e-4));
        CHECK(t.y == doctest::Approx(0.f).scale(1.0).epsilon(1e-4));
        // The bitangent, w x cross(normal, tangent), points to the image's top: +Y here.
        const float3 b = t.w * cross(mesh.normals[i], float3(t.x, t.y, t.z));
        CHECK(b.y == doctest::Approx(1.f).epsilon(1e-4));
    }
}

TEST_CASE("Tangents: a mirrored half (its UVs flipped) gets the other sign, and shared vertices split")
{
    // Two quads side by side sharing an edge; the right one's UVs mirror the left's in U (as a
    // symmetrical model's halves share one texture).
    MeshData mesh;
    mesh.positions = { float3(-1.f, 1.f, 0.f), float3(0.f, 1.f, 0.f), float3(0.f, -1.f, 0.f), float3(-1.f, -1.f, 0.f),
                       float3(1.f, 1.f, 0.f), float3(1.f, -1.f, 0.f) };
    mesh.normals = std::vector<float3>(6, float3(0.f, 0.f, 1.f));
    mesh.uvs = { float2(0.f, 0.f), float2(1.f, 0.f), float2(1.f, 1.f), float2(0.f, 1.f), float2(0.f, 0.f), float2(0.f, 1.f) };
    mesh.indices = { 0, 3, 2, 0, 2, 1, 1, 2, 5, 1, 5, 4 };
    mesh.slots.resize(1);
    mesh.parts = { { 0, 12, 0 } };
    const size_t before = mesh.positions.size();
    ComputeTangents(mesh);
    CHECK(ValidateMesh(mesh).empty());
    CHECK(mesh.positions.size() > before);   // the shared edge's two vertices, one each side
    // Every triangle's corners agree within it; left +X, right -X (U runs the other way there).
    for (size_t c = 0; c < mesh.indices.size(); ++c)
    {
        const float4 t = mesh.tangents[mesh.indices[c]];
        CHECK(t.x == doctest::Approx(c < 6 ? 1.f : -1.f).epsilon(1e-4));
        const float3 b = t.w * cross(float3(0.f, 0.f, 1.f), float3(t.x, t.y, t.z));
        CHECK(b.y == doctest::Approx(1.f).epsilon(1e-4));   // (the image's top is +Y on both halves)
    }
    // The positions the triangles reach are unchanged.
    CHECK(mesh.positions[mesh.indices[11]].x == doctest::Approx(1.f));
}

TEST_CASE("Tangents: no UVs, no tangents")
{
    MeshData mesh = Quad();
    mesh.uvs.clear();
    ComputeTangents(mesh);
    CHECK(mesh.tangents.empty());
    CHECK(mesh.positions.size() == 4);
}

TEST_CASE("A deforming mesh moves only the vertices of its deforming parts (a trunk under swaying leaves stays put)")
{
    // Two parts: a trunk (slot 0, Standard) on vertices 0 to 2 and leaves (slot 1, Tree Leaves) on 3 to 5.
    ray::MeshData mesh;
    mesh.positions.resize(40);
    mesh.indices = { 0, 1, 2, 3, 4, 5, 33, 34, 35 };
    mesh.parts = { { 0, 3, 0 }, { 3, 6, 1 } };
    const std::vector<uint32_t> mask = ray::DeformVertexMask(mesh, { false, true });
    REQUIRE(mask.size() == 2);
    CHECK(mask[0] == 0b111000u);
    CHECK(mask[1] == 0b1110u);   // (vertices 33 to 35)
    // Every part deforms: no mask, every vertex moves.
    CHECK(ray::DeformVertexMask(mesh, { true, true }).empty());
}

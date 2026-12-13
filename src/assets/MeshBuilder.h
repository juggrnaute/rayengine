// RayEngine - assembles a MeshData from triangles, for the importers: shares identical vertices,
// groups triangles by material slot, and bakes node transforms (flipping the winding when a
// transform mirrors, so front faces stay front faces).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

#include <array>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace ray
{
    class MeshBuilder
    {
    public:
        struct Vertex
        {
            donut::math::float3 position;
            donut::math::float3 normal;
            donut::math::float2 uv = { 0.f, 0.f };
            // A skinned mesh's (animation A1): up to four bones and their weights (summing to 1).
            donut::math::uint4 bones = { 0, 0, 0, 0 };
            donut::math::float4 weights = { 0.f, 0.f, 0.f, 0.f };
        };

        uint32_t AddSlot(const SlotMaterial& material);
        [[nodiscard]] uint32_t SlotCount() const { return uint32_t(m_slots.size()); }

        // Sets the transform applied to the following triangles (a node's object-to-file matrix).
        void SetTransform(const donut::math::affine3& transform);
        // The following triangles belong to this object (a node: its name, made unique, and its origin in
        // the file), for Split objects.
        void BeginObject(const std::string& name, const donut::math::float3& origin);

        // Adds one triangle, corners in counter-clockwise order before the transform. A zero
        // normal means "unknown": the triangle's own face normal is used.
        void AddTriangle(uint32_t slot, const Vertex& a, const Vertex& b, const Vertex& c);

        // Records that the file has texture coordinates (otherwise MeshData::uvs stays empty).
        void SetHasUvs() { m_hasUvs = true; }
        // Records that the vertices carry bones and weights (otherwise MeshData::boneWeights stays empty).
        void SetHasSkin() { m_hasSkin = true; }

        [[nodiscard]] uint32_t TriangleCount() const;

        // Produces the mesh: vertices shared, parts ordered by slot. The builder is left empty.
        MeshData Finish();

    private:
        uint32_t AddVertex(const Vertex& vertex);

        // Vertices are shared when all their values are bit-identical.
        struct VertexKey
        {
            std::array<uint32_t, 16> bits;
            bool operator==(const VertexKey&) const = default;
        };
        struct VertexKeyHash
        {
            size_t operator()(const VertexKey& key) const noexcept
            {
                uint64_t hash = 0xcbf29ce484222325ull;
                for (uint32_t b : key.bits)
                    hash = (hash ^ b) * 0x100000001b3ull;
                return size_t(hash);
            }
        };

        donut::math::affine3 m_transform = donut::math::affine3::identity();
        donut::math::float3x3 m_normalTransform = donut::math::float3x3::identity();
        bool m_mirrored = false;
        bool m_hasUvs = false;
        bool m_hasSkin = false;
        std::vector<SlotMaterial> m_slots;
        std::vector<std::vector<uint32_t>> m_slotIndices;
        std::vector<std::vector<uint32_t>> m_slotObjects;   // per slot, each triangle's object
        std::vector<MeshData::Object> m_objects;
        uint32_t m_object = 0;
        std::vector<Vertex> m_vertices;
        std::unordered_map<VertexKey, uint32_t, VertexKeyHash> m_vertexLookup;
    };
}

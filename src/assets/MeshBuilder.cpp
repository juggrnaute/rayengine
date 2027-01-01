// RayEngine - mesh assembly for the importers.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshBuilder.h"

#include <algorithm>

#include <cmath>
#include <cstring>
#include <utility>

using namespace donut::math;

namespace ray
{
    uint32_t MeshBuilder::AddSlot(const SlotMaterial& material)
    {
        m_slots.push_back(material);
        m_slotIndices.emplace_back();
        return uint32_t(m_slots.size() - 1);
    }

    void MeshBuilder::SetTransform(const affine3& transform)
    {
        m_transform = transform;
        // Normals transform by the inverse transpose (row vectors: n * transpose(inverse(L))).
        const float det = determinant(transform.m_linear);
        m_mirrored = det < 0.f;
        m_normalTransform = std::abs(det) > 1e-20f ? transpose(inverse(transform.m_linear)) : float3x3::identity();
    }

    uint32_t MeshBuilder::AddVertex(const Vertex& vertex)
    {
        VertexKey key;
        const float values[8] = { vertex.position.x, vertex.position.y, vertex.position.z, vertex.normal.x, vertex.normal.y,
            vertex.normal.z, vertex.uv.x, vertex.uv.y };
        for (int i = 0; i < 8; ++i)
        {
            const float v = values[i] == 0.f ? 0.f : values[i];   // -0 and +0 are the same vertex
            std::memcpy(&key.bits[size_t(i)], &v, sizeof(float));
        }
        const float weights[4] = { vertex.weights.x, vertex.weights.y, vertex.weights.z, vertex.weights.w };
        for (int i = 0; i < 4; ++i)
            std::memcpy(&key.bits[size_t(8 + i)], &weights[i], sizeof(float));
        key.bits[12] = vertex.bones.x;
        key.bits[13] = vertex.bones.y;
        key.bits[14] = vertex.bones.z;
        key.bits[15] = vertex.bones.w;
        key.bits[16] = vertex.point;
        auto [it, inserted] = m_vertexLookup.try_emplace(key, uint32_t(m_vertices.size()));
        if (inserted)
            m_vertices.push_back(vertex);
        return it->second;
    }

    void MeshBuilder::AddTriangle(uint32_t slot, const Vertex& a, const Vertex& b, const Vertex& c)
    {
        Vertex corners[3] = { a, b, c };
        for (Vertex& v : corners)
            v.position = m_transform.transformPoint(v.position);

        const float3 faceNormal = cross(corners[1].position - corners[0].position, corners[2].position - corners[0].position);
        if (lengthSquared(faceNormal) <= 0.f || !std::isfinite(lengthSquared(faceNormal)))
            return;   // degenerate: nothing to hit, and it would give NaN normals

        for (Vertex& v : corners)
        {
            float3 n = v.normal * m_normalTransform;
            // Unknown or broken normals fall back to the face's (flipped below if mirrored).
            n = lengthSquared(n) > 1e-20f ? normalize(n) : normalize(faceNormal) * (m_mirrored ? -1.f : 1.f);
            v.normal = n;
        }

        // A mirroring transform turns counter-clockwise into clockwise; swap two corners back.
        if (m_mirrored)
            std::swap(corners[1], corners[2]);

        std::vector<uint32_t>& indices = m_slotIndices[slot];
        for (const Vertex& v : corners)
            indices.push_back(AddVertex(v));
        if (m_slotObjects.size() < m_slotIndices.size())
            m_slotObjects.resize(m_slotIndices.size());
        m_slotObjects[slot].push_back(m_object);
    }

    uint32_t MeshBuilder::AddPoints(uint32_t count)
    {
        const uint32_t first = m_points;
        m_points += count;
        return first;
    }

    void MeshBuilder::AddShapeOffset(const std::string& name, uint32_t point, const float3& position, const float3* normal)
    {
        const auto [found, added] = m_shapeNamed.try_emplace(name, m_shapes.size());
        if (added)
            m_shapes.push_back({ name });
        Shape& shape = m_shapes[found->second];
        PointOffset offset;
        offset.point = point;
        offset.position = m_transform.transformVector(position);
        offset.normal = float3(0.f);
        if (normal)
        {
            // (A normal's change turns as the normal does; the transform's scale taken out.)
            const float size = std::cbrt(std::abs(determinant(m_transform.m_linear)));
            offset.normal = *normal * m_normalTransform * size;
        }
        else
            shape.normals = false;
        shape.offsets.push_back(offset);
    }

    void MeshBuilder::FinishShapes(MeshData& mesh)
    {
        if (m_shapes.empty() || m_points == 0)
            return;
        mesh.shapePoints.reserve(m_vertices.size());
        for (const Vertex& v : m_vertices)
            mesh.shapePoints.push_back(v.point);

        // For shapes whose file has no normals: each point's triangles.
        std::vector<uint32_t> triangleStart, trianglesOf;
        if (std::any_of(m_shapes.begin(), m_shapes.end(), [](const Shape& s) { return !s.normals; }))
        {
            triangleStart.assign(size_t(m_points) + 1, 0);
            for (uint32_t i : mesh.indices)
                if (m_vertices[i].point < m_points)
                    ++triangleStart[m_vertices[i].point + 1];
            for (size_t p = 0; p < m_points; ++p)
                triangleStart[p + 1] += triangleStart[p];
            trianglesOf.resize(triangleStart.back());
            std::vector<uint32_t> at(triangleStart.begin(), triangleStart.end() - 1);
            for (size_t i = 0; i < mesh.indices.size(); ++i)
                if (const uint32_t p = m_vertices[mesh.indices[i]].point; p < m_points)
                    trianglesOf[at[p]++] = uint32_t(i / 3);
        }

        // Files list every vertex for every shape, most of them moved by nothing worth seeing: those that
        // move less than a five-millionth of the mesh's size (a hundredth of a millimetre on a person)
        // and turn less than half a degree are left out.
        box3 bounds = box3::empty();
        for (const Vertex& v : m_vertices)
            bounds |= v.position;
        const float least = m_vertices.empty() ? 0.f : length(bounds.diagonal()) * 5e-6f;
        std::vector<float3> moved(m_points, float3(0.f));   // this shape's, by point (cleared after each)
        for (Shape& shape : m_shapes)
        {
            if (!shape.normals)
            {
                for (const PointOffset& o : shape.offsets)
                    moved[o.point] = o.position;
                for (PointOffset& o : shape.offsets)
                {
                    float3 before(0.f), after(0.f);
                    for (uint32_t k = triangleStart[o.point]; k < triangleStart[o.point + 1]; ++k)
                    {
                        float3 a[3], b[3];
                        for (uint32_t c = 0; c < 3; ++c)
                        {
                            const Vertex& v = m_vertices[mesh.indices[size_t(trianglesOf[k]) * 3 + c]];
                            a[c] = v.position;
                            b[c] = v.position + (v.point < m_points ? moved[v.point] : float3(0.f));
                        }
                        before += cross(a[1] - a[0], a[2] - a[0]);
                        after += cross(b[1] - b[0], b[2] - b[0]);
                    }
                    if (lengthSquared(before) > 0.f && lengthSquared(after) > 0.f)
                        o.normal = normalize(after) - normalize(before);
                }
                for (const PointOffset& o : shape.offsets)
                    moved[o.point] = float3(0.f);
            }
            BlendShape out;
            out.name = shape.name;
            auto kept = [&](const PointOffset& o) {
                const float d = lengthSquared(o.position) + lengthSquared(o.normal);
                return std::isfinite(d) && (length(o.position) > least || length(o.normal) > 0.01f);
            };
            for (const PointOffset& o : shape.offsets)
                if (o.point < m_points && kept(o))
                    out.scale = std::max({ out.scale, std::abs(o.position.x), std::abs(o.position.y), std::abs(o.position.z) });
            for (const PointOffset& o : shape.offsets)
            {
                if (o.point >= m_points || !kept(o))
                    continue;
                BlendShape::Offset packed;
                for (int c = 0; c < 3; ++c)
                {
                    packed.position[c] = out.scale > 0.f ? int16_t(std::lround(o.position[c] / out.scale * 32767.f)) : int16_t(0);
                    packed.normal[c] = int16_t(std::lround(std::clamp(o.normal[c] * 0.5f, -1.f, 1.f) * 32767.f));
                }
                packed.point = o.point;
                out.offsets.push_back(packed);
            }
            std::sort(out.offsets.begin(), out.offsets.end(), [](const auto& a, const auto& b) { return a.point < b.point; });
            // (Kept even when it moves nothing here: a clip or game code may name it.)
            mesh.shapes.push_back(std::move(out));
        }
    }

    uint32_t MeshBuilder::TriangleCount() const
    {
        size_t count = 0;
        for (const auto& indices : m_slotIndices)
            count += indices.size() / 3;
        return uint32_t(count);
    }

    void MeshBuilder::BeginObject(const std::string& name, const float3& origin)
    {
        // An object with no triangles yet (a node without faces) is reused rather than listed.
        std::string unique = name.empty() ? "Object" : name;
        for (int n = 2; std::any_of(m_objects.begin(), m_objects.end(), [&](const MeshData::Object& o) { return o.name == unique; }); ++n)
            unique = (name.empty() ? "Object" : name) + " " + std::to_string(n);
        bool used = false;
        for (const std::vector<uint32_t>& objects : m_slotObjects)
            used = used || std::find(objects.begin(), objects.end(), m_object) != objects.end();
        if (!m_objects.empty() && !used)
            m_objects.back() = { unique, origin };
        else
        {
            m_objects.push_back({ unique, origin });
            m_object = uint32_t(m_objects.size() - 1);
        }
    }

    MeshData MeshBuilder::Finish()
    {
        MeshData mesh;
        mesh.slots = std::move(m_slots);
        mesh.positions.reserve(m_vertices.size());
        mesh.normals.reserve(m_vertices.size());
        for (const Vertex& v : m_vertices)
        {
            mesh.positions.push_back(v.position);
            mesh.normals.push_back(v.normal);
            if (m_hasUvs)
                mesh.uvs.push_back(v.uv);
            if (m_hasSkin)
            {
                mesh.boneIndices.push_back(v.bones);
                mesh.boneWeights.push_back(v.weights);
            }
        }
        for (uint32_t slot = 0; slot < m_slotIndices.size(); ++slot)
        {
            const auto& indices = m_slotIndices[slot];
            if (indices.empty())
                continue;
            mesh.parts.push_back({ uint32_t(mesh.indices.size()), uint32_t(indices.size()), slot });
            mesh.indices.insert(mesh.indices.end(), indices.begin(), indices.end());
            if (slot < m_slotObjects.size())
                mesh.triangleObjects.insert(mesh.triangleObjects.end(), m_slotObjects[slot].begin(), m_slotObjects[slot].end());
        }
        // (One object, or none named: no split to offer.)
        if (m_objects.size() > 1)
            mesh.objects = std::move(m_objects);
        else
            mesh.triangleObjects.clear();
        if (m_hasSkin)
            FinishShapes(mesh);
        ComputeBounds(mesh);

        *this = MeshBuilder();
        return mesh;
    }
}

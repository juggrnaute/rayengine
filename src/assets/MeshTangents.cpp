// RayEngine - tangents for normal maps.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshTangents.h"

#include <mikktspace.h>

#include <algorithm>
#include <cstring>
#include <unordered_map>

using namespace donut::math;

namespace ray
{
    namespace
    {
        struct Job
        {
            const MeshData* mesh;
            std::vector<float4> cornerTangents;   // one per index
        };

        const Job& JobOf(const SMikkTSpaceContext* context) { return *static_cast<const Job*>(context->m_pUserData); }
        uint32_t Corner(const SMikkTSpaceContext* context, int face, int vertex)
        {
            return JobOf(context).mesh->indices[size_t(face) * 3 + size_t(vertex)];
        }

        int NumFaces(const SMikkTSpaceContext* context) { return int(JobOf(context).mesh->indices.size() / 3); }
        int NumVerticesOfFace(const SMikkTSpaceContext*, const int) { return 3; }
        void GetPosition(const SMikkTSpaceContext* context, float out[], const int face, const int vertex)
        {
            const float3 p = JobOf(context).mesh->positions[Corner(context, face, vertex)];
            out[0] = p.x; out[1] = p.y; out[2] = p.z;
        }
        void GetNormal(const SMikkTSpaceContext* context, float out[], const int face, const int vertex)
        {
            const float3 n = JobOf(context).mesh->normals[Corner(context, face, vertex)];
            out[0] = n.x; out[1] = n.y; out[2] = n.z;
        }
        void GetTexCoord(const SMikkTSpaceContext* context, float out[], const int face, const int vertex)
        {
            // Our UVs start at the image's top-left (glTF's way); MikkTSpace is given them from the
            // bottom-left, as the tools that bake normal maps see them (OpenGL's way), so the
            // bitangent points to the image's top, where an OpenGL-style map's green points.
            const float2 uv = JobOf(context).mesh->uvs[Corner(context, face, vertex)];
            out[0] = uv.x;
            out[1] = 1.f - uv.y;
        }
        void SetTSpaceBasic(const SMikkTSpaceContext* context, const float tangent[], const float sign, const int face, const int vertex)
        {
            Job& job = *static_cast<Job*>(context->m_pUserData);
            job.cornerTangents[size_t(face) * 3 + size_t(vertex)] = float4(tangent[0], tangent[1], tangent[2], sign < 0.f ? -1.f : 1.f);
        }

        // A vertex and the tangent one of its corners got: two corners share a vertex only if both match.
        struct Key
        {
            uint32_t vertex;
            float4 tangent;
            bool operator==(const Key& o) const
            {
                return vertex == o.vertex && std::memcmp(&tangent, &o.tangent, sizeof(tangent)) == 0;
            }
        };
        struct KeyHash
        {
            size_t operator()(const Key& k) const
            {
                uint32_t bits[4];
                std::memcpy(bits, &k.tangent, sizeof(bits));
                size_t h = k.vertex;
                for (uint32_t b : bits)
                    h = h * 1000003u ^ b;
                return h;
            }
        };
    }

    void ComputeTangents(MeshData& mesh)
    {
        mesh.tangents.clear();
        if (mesh.uvs.empty() || mesh.indices.empty())
            return;

        Job job{ &mesh, std::vector<float4>(mesh.indices.size(), float4(1.f, 0.f, 0.f, 1.f)) };
        SMikkTSpaceInterface callbacks = {};
        callbacks.m_getNumFaces = &NumFaces;
        callbacks.m_getNumVerticesOfFace = &NumVerticesOfFace;
        callbacks.m_getPosition = &GetPosition;
        callbacks.m_getNormal = &GetNormal;
        callbacks.m_getTexCoord = &GetTexCoord;
        callbacks.m_setTSpaceBasic = &SetTSpaceBasic;
        SMikkTSpaceContext context = {};
        context.m_pInterface = &callbacks;
        context.m_pUserData = &job;
        if (!genTangSpaceDefault(&context))
            return;   // (out of memory: no normal maps on this mesh, rather than no mesh)

        // One vertex per (vertex, tangent): most corners agree and keep their vertex.
        std::unordered_map<Key, uint32_t, KeyHash> made;
        made.reserve(mesh.positions.size() + mesh.positions.size() / 8);
        std::vector<float3> positions, normals;
        std::vector<float2> uvs;
        std::vector<float4> tangents;
        std::vector<uint4> boneIndices;
        std::vector<float4> boneWeights;
        std::vector<uint32_t> shapePoints;
        const bool skinned = mesh.boneWeights.size() == mesh.positions.size() && mesh.boneIndices.size() == mesh.positions.size();
        positions.reserve(mesh.positions.size());
        normals.reserve(mesh.positions.size());
        uvs.reserve(mesh.positions.size());
        tangents.reserve(mesh.positions.size());
        for (size_t c = 0; c < mesh.indices.size(); ++c)
        {
            const uint32_t v = mesh.indices[c];
            const Key key{ v, job.cornerTangents[c] };
            auto found = made.find(key);
            uint32_t index;
            if (found != made.end())
                index = found->second;
            else
            {
                index = uint32_t(positions.size());
                positions.push_back(mesh.positions[v]);
                normals.push_back(mesh.normals[v]);
                uvs.push_back(mesh.uvs[v]);
                tangents.push_back(job.cornerTangents[c]);
                if (!mesh.shapePoints.empty())
                    shapePoints.push_back(mesh.shapePoints[v]);
                if (skinned)
                {
                    boneIndices.push_back(mesh.boneIndices[v]);
                    boneWeights.push_back(mesh.boneWeights[v]);
                }
                made.emplace(key, index);
            }
            mesh.indices[c] = index;
        }
        mesh.positions = std::move(positions);
        mesh.normals = std::move(normals);
        mesh.uvs = std::move(uvs);
        mesh.tangents = std::move(tangents);
        if (skinned)
        {
            mesh.boneIndices = std::move(boneIndices);
            mesh.boneWeights = std::move(boneWeights);
        }
        if (!mesh.shapePoints.empty())
            mesh.shapePoints = std::move(shapePoints);
    }
}

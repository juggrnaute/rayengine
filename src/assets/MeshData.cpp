// RayEngine - mesh data checks.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshData.h"

#include <cmath>

using namespace donut::math;

namespace ray
{
    static bool Finite(const float3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

    static std::string ValidateAnimation(const MeshData& mesh)
    {
        for (size_t b = 0; b < mesh.bones.size(); ++b)
            if (mesh.bones[b].parent >= int32_t(b) || mesh.bones[b].parent < -1)
                return "a bone's parent comes after it";
        if (!mesh.boneWeights.empty() || !mesh.boneIndices.empty())
        {
            if (mesh.boneWeights.size() != mesh.positions.size() || mesh.boneIndices.size() != mesh.positions.size())
                return "bone weight count doesn't match vertex count";
            for (const uint4& i : mesh.boneIndices)
                if (i.x >= mesh.bones.size() || i.y >= mesh.bones.size() || i.z >= mesh.bones.size() || i.w >= mesh.bones.size())
                    return "a vertex follows a bone that doesn't exist";
            for (const float4& w : mesh.boneWeights)
                if (!std::isfinite(w.x + w.y + w.z + w.w))
                    return "a bone weight is not a finite number";
        }
        for (const AnimationClip& clip : mesh.clips)
        {
            if (clip.frameCount == 0 || !(clip.frameRate > 0.f))
                return "animation " + clip.name + " has no frames";
            if (clip.frames.size() != size_t(clip.frameCount) * mesh.bones.size())
                return "animation " + clip.name + " doesn't have every bone's every frame";
            if (clip.shapeFrames.size() != size_t(clip.frameCount) * clip.shapes.size())
                return "animation " + clip.name + " doesn't have every blend shape's every frame";
        }
        if (mesh.shapePoints.size() != (mesh.shapes.empty() ? 0 : mesh.positions.size()))
            return "blend shape point count doesn't match vertex count";
        for (const BlendShape& shape : mesh.shapes)
        {
            if (!std::isfinite(shape.scale))
                return "blend shape " + shape.name + " isn't a finite size";
            for (size_t o = 1; o < shape.offsets.size(); ++o)
                if (shape.offsets[o].point <= shape.offsets[o - 1].point)
                    return "blend shape " + shape.name + "'s points aren't in order";
        }
        return {};
    }

    std::string ValidateMesh(const MeshData& mesh)
    {
        if (std::string problem = ValidateAnimation(mesh); !problem.empty())
            return problem;
        if (mesh.positions.empty() && mesh.indices.empty() && !mesh.clips.empty())
            return {};   // (animations only)
        if (mesh.positions.empty() || mesh.indices.empty())
            return "it has no triangles";
        if (mesh.normals.size() != mesh.positions.size())
            return "normal count doesn't match vertex count";
        if (!mesh.uvs.empty() && mesh.uvs.size() != mesh.positions.size())
            return "texture coordinate count doesn't match vertex count";
        if (!mesh.tangents.empty() && mesh.tangents.size() != mesh.positions.size())
            return "tangent count doesn't match vertex count";
        if (mesh.indices.size() % 3 != 0)
            return "index count isn't a multiple of 3";
        for (uint32_t index : mesh.indices)
            if (index >= mesh.positions.size())
                return "an index points past the last vertex";
        for (const float3& p : mesh.positions)
            if (!Finite(p))
                return "a vertex position is not a finite number";
        for (const float3& n : mesh.normals)
            if (!Finite(n))
                return "a normal is not a finite number";
        if (!mesh.triangleObjects.empty())
        {
            if (mesh.triangleObjects.size() != mesh.TriangleCount())
                return "the objects' triangle count doesn't match the mesh's";
            for (uint32_t object : mesh.triangleObjects)
                if (object >= mesh.objects.size())
                    return "a triangle names an object past the last";
        }

        uint32_t expectedFirst = 0;
        for (const MeshPart& part : mesh.parts)
        {
            if (part.firstIndex != expectedFirst || part.indexCount == 0 || part.indexCount % 3 != 0)
                return "material parts don't cover the triangles in order";
            if (part.slot >= mesh.slots.size())
                return "a part uses a material slot that doesn't exist";
            expectedFirst += part.indexCount;
        }
        if (expectedFirst != mesh.indices.size())
            return "material parts don't cover every triangle";
        return {};
    }

    void ComputeBounds(MeshData& mesh)
    {
        mesh.bounds = box3::empty();
        for (const float3& p : mesh.positions)
            mesh.bounds = mesh.bounds | p;
    }

    std::vector<uint32_t> DeformVertexMask(const MeshData& mesh, const std::vector<bool>& slotDeforms)
    {
        bool still = false;
        for (const MeshPart& part : mesh.parts)
            still = still || !(part.slot < slotDeforms.size() && slotDeforms[part.slot]);
        if (!still)
            return {};
        std::vector<uint32_t> mask((mesh.positions.size() + 31) / 32, 0u);
        for (const MeshPart& part : mesh.parts)
            if (part.slot < slotDeforms.size() && slotDeforms[part.slot])
                for (uint32_t i = part.firstIndex; i < part.firstIndex + part.indexCount && i < mesh.indices.size(); ++i)
                {
                    const uint32_t v = mesh.indices[i];
                    if (v / 32 < mask.size())
                        mask[v / 32] |= 1u << (v % 32);
                }
        return mask;
    }

    bool MovePivotToBottomCentre(MeshData& mesh)
    {
        if (mesh.Skinned() || mesh.positions.empty() || mesh.bounds.isempty())
            return false;
        const donut::math::float3 centre = mesh.bounds.center();
        const donut::math::float3 shift(-centre.x, -mesh.bounds.m_mins.y, -centre.z);
        if (shift.x == 0.f && shift.y == 0.f && shift.z == 0.f)
            return false;
        for (donut::math::float3& p : mesh.positions)
            p += shift;
        mesh.bounds = mesh.bounds.translate(shift);
        return true;
    }

    MeshData ExtractObject(const MeshData& mesh, uint32_t object)
    {
        MeshData out;
        if (object >= mesh.objects.size() || mesh.triangleObjects.size() != mesh.TriangleCount())
            return out;
        // Only the slots it uses, in the file's order (2026-11-21: "in the actual blender file, each mesh
        // actually only has 1 material"); materials are assigned by slot name, so the numbers can change.
        std::vector<uint32_t> slotOf(mesh.slots.size(), UINT32_MAX);
        for (const MeshPart& part : mesh.parts)
            for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount; i += 3)
                if (mesh.triangleObjects[i / 3] == object && part.slot < slotOf.size())
                    slotOf[part.slot] = 0;
        for (uint32_t s = 0; s < slotOf.size(); ++s)
            if (slotOf[s] == 0)
            {
                slotOf[s] = uint32_t(out.slots.size());
                out.slots.push_back(mesh.slots[s]);
            }
        const float3 origin = mesh.objects[object].origin;
        std::vector<uint32_t> remap(mesh.positions.size(), UINT32_MAX);
        auto vertex = [&](uint32_t v) {
            if (remap[v] == UINT32_MAX)
            {
                remap[v] = uint32_t(out.positions.size());
                out.positions.push_back(mesh.positions[v] - origin);
                out.normals.push_back(mesh.normals[v]);
                if (!mesh.uvs.empty())
                    out.uvs.push_back(mesh.uvs[v]);
                if (!mesh.tangents.empty())
                    out.tangents.push_back(mesh.tangents[v]);
            }
            return remap[v];
        };
        for (const MeshPart& part : mesh.parts)
        {
            const uint32_t first = uint32_t(out.indices.size());
            for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount; i += 3)
            {
                if (mesh.triangleObjects[i / 3] != object)
                    continue;
                for (uint32_t k = 0; k < 3; ++k)
                    out.indices.push_back(vertex(mesh.indices[i + k]));
            }
            if (out.indices.size() > first)
                out.parts.push_back({ first, uint32_t(out.indices.size()) - first, slotOf[part.slot] });
        }
        ComputeBounds(out);
        return out;
    }
}

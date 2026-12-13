// RayEngine - skeletons and clips.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/Skeleton.h"

#include <algorithm>
#include <cctype>
#include <cmath>

using namespace donut::math;

namespace ray
{
    affine3 BoneMatrix(const BoneTransform& t)
    {
        const quat q(t.rotation.w, t.rotation.x, t.rotation.y, t.rotation.z);
        affine3 m;
        const float3x3 r = q.toMatrix();
        // (Row vectors: a point is scaled, then rotated, then moved.)
        m.m_linear = float3x3(r.row0 * t.scale.x, r.row1 * t.scale.y, r.row2 * t.scale.z);
        m.m_translation = t.translation;
        return m;
    }

    BoneTransform MatrixToBone(const affine3& m)
    {
        BoneTransform t;
        t.translation = m.m_translation;
        t.scale = float3(length(m.m_linear.row0), length(m.m_linear.row1), length(m.m_linear.row2));
        const float3 r0 = t.scale.x > 1e-12f ? m.m_linear.row0 / t.scale.x : float3(1.f, 0.f, 0.f);
        const float3 r1 = t.scale.y > 1e-12f ? m.m_linear.row1 / t.scale.y : float3(0.f, 1.f, 0.f);
        const float3 r2 = t.scale.z > 1e-12f ? m.m_linear.row2 / t.scale.z : float3(0.f, 0.f, 1.f);
        // (Rows are the rotated axes; the usual formula reads the column-vector matrix, their transpose.)
        const float m00 = r0.x, m01 = r1.x, m02 = r2.x;
        const float m10 = r0.y, m11 = r1.y, m12 = r2.y;
        const float m20 = r0.z, m21 = r1.z, m22 = r2.z;
        float4 q;
        const float trace = m00 + m11 + m22;
        if (trace > 0.f)
        {
            const float s = std::sqrt(trace + 1.f) * 2.f;
            q = float4((m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s);
        }
        else if (m00 > m11 && m00 > m22)
        {
            const float s = std::sqrt(1.f + m00 - m11 - m22) * 2.f;
            q = float4(0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s);
        }
        else if (m11 > m22)
        {
            const float s = std::sqrt(1.f + m11 - m00 - m22) * 2.f;
            q = float4((m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s);
        }
        else
        {
            const float s = std::sqrt(1.f + m22 - m00 - m11) * 2.f;
            q = float4((m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s);
        }
        const float len = length(q);
        t.rotation = len > 1e-8f ? q / len : float4(0.f, 0.f, 0.f, 1.f);
        return t;
    }

    BoneTransform BlendBones(const BoneTransform& a, const BoneTransform& b, float t)
    {
        BoneTransform out;
        out.translation = a.translation + (b.translation - a.translation) * t;
        out.scale = a.scale + (b.scale - a.scale) * t;
        float4 qb = b.rotation;
        if (dot(a.rotation, qb) < 0.f)
            qb = -qb;   // (the shorter way round)
        const float4 q = a.rotation + (qb - a.rotation) * t;
        const float len = length(q);
        out.rotation = len > 1e-8f ? q / len : float4(0.f, 0.f, 0.f, 1.f);
        return out;
    }

    void SampleClip(const AnimationClip& clip, size_t boneCount, float time, bool loop, std::vector<BoneTransform>& pose)
    {
        pose.resize(boneCount);
        if (clip.frameCount == 0 || clip.frames.size() < size_t(clip.frameCount) * boneCount)
            return;
        const float duration = clip.Duration();
        if (duration <= 0.f)
        {
            std::copy(clip.frames.begin(), clip.frames.begin() + std::ptrdiff_t(boneCount), pose.begin());
            return;
        }
        float t = time;
        if (loop)
        {
            t = std::fmod(t, duration);
            if (t < 0.f)
                t += duration;
        }
        else
            t = std::clamp(t, 0.f, duration);
        const float f = t * clip.frameRate;
        const uint32_t first = std::min(uint32_t(std::floor(f)), clip.frameCount - 1);
        const uint32_t second = std::min(first + 1, clip.frameCount - 1);
        const float blend = std::clamp(f - float(first), 0.f, 1.f);
        const BoneTransform* a = &clip.frames[size_t(first) * boneCount];
        const BoneTransform* b = &clip.frames[size_t(second) * boneCount];
        for (size_t i = 0; i < boneCount; ++i)
            pose[i] = BlendBones(a[i], b[i], blend);
    }

    void RestPose(const std::vector<Bone>& bones, std::vector<BoneTransform>& pose)
    {
        pose.resize(bones.size());
        for (size_t i = 0; i < bones.size(); ++i)
            pose[i] = bones[i].rest;
    }

    void PoseToMesh(const std::vector<Bone>& bones, const std::vector<BoneTransform>& pose, std::vector<affine3>& boneToMesh)
    {
        boneToMesh.resize(bones.size());
        for (size_t i = 0; i < bones.size(); ++i)
        {
            const affine3 local = BoneMatrix(i < pose.size() ? pose[i] : bones[i].rest);
            const int32_t parent = bones[i].parent;
            boneToMesh[i] = parent >= 0 ? local * boneToMesh[size_t(parent)] : local;
        }
    }

    void SkinPositions(const MeshData& mesh, const std::vector<affine3>& boneToMesh, std::vector<float3>& positions)
    {
        positions = mesh.positions;
        if (!mesh.Skinned() || boneToMesh.size() < mesh.bones.size())
            return;
        std::vector<affine3> skin(mesh.bones.size());
        for (size_t b = 0; b < mesh.bones.size(); ++b)
            skin[b] = mesh.bones[b].inverseBind * boneToMesh[b];
        for (size_t v = 0; v < positions.size(); ++v)
        {
            const uint4 i = mesh.boneIndices[v];
            const float4 w = mesh.boneWeights[v];
            const float3 p = mesh.positions[v];
            positions[v] = skin[i.x].transformPoint(p) * w.x + skin[i.y].transformPoint(p) * w.y + skin[i.z].transformPoint(p) * w.z
                + skin[i.w].transformPoint(p) * w.w;
        }
    }

    void BakePose(MeshData& mesh, const std::vector<affine3>& boneToMesh)
    {
        if (!mesh.Skinned() || boneToMesh.size() < mesh.bones.size() || mesh.boneIndices.size() != mesh.positions.size())
        {
            DropSkin(mesh);
            return;
        }
        std::vector<affine3> skin(mesh.bones.size());
        for (size_t b = 0; b < mesh.bones.size(); ++b)
            skin[b] = mesh.bones[b].inverseBind * boneToMesh[b];
        for (size_t v = 0; v < mesh.positions.size(); ++v)
        {
            const uint4 i = mesh.boneIndices[v];
            const float4 w = mesh.boneWeights[v];
            const uint32_t count = uint32_t(skin.size());
            auto bone = [&](uint32_t b) -> const affine3& { return skin[std::min(b, count - 1)]; };
            affine3 m;
            m.m_linear = bone(i.x).m_linear * w.x + bone(i.y).m_linear * w.y + bone(i.z).m_linear * w.z + bone(i.w).m_linear * w.w;
            m.m_translation = bone(i.x).m_translation * w.x + bone(i.y).m_translation * w.y + bone(i.z).m_translation * w.z
                + bone(i.w).m_translation * w.w;
            mesh.positions[v] = m.transformPoint(mesh.positions[v]);
            if (v < mesh.normals.size())
            {
                const float3 n = m.transformVector(mesh.normals[v]);
                if (dot(n, n) > 1e-12f)
                    mesh.normals[v] = normalize(n);
            }
            if (v < mesh.tangents.size())
            {
                const float3 t = m.transformVector(mesh.tangents[v].xyz());
                if (dot(t, t) > 1e-12f)
                    mesh.tangents[v] = float4(normalize(t), mesh.tangents[v].w);
            }
        }
        DropSkin(mesh);
        ComputeBounds(mesh);
    }

    void DropSkin(MeshData& mesh)
    {
        mesh.boneIndices.clear();
        mesh.boneWeights.clear();
    }

    int FindBone(const std::vector<Bone>& bones, const std::string& name)
    {
        for (size_t i = 0; i < bones.size(); ++i)
            if (bones[i].name == name)
                return int(i);
        // (Rigs prefix their bones' names: "mixamorig:Hips", "Armature|Hips".)
        auto plain = [](const std::string& s) {
            size_t start = s.find_last_of(":|");
            std::string out = start == std::string::npos ? s : s.substr(start + 1);
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return out;
        };
        const std::string wanted = plain(name);
        for (size_t i = 0; i < bones.size(); ++i)
            if (plain(bones[i].name) == wanted)
                return int(i);
        return -1;
    }
}

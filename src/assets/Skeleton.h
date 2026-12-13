// RayEngine - skeletons and clips (animation A1, docs/plans/animation.md): a pose from a clip at a
// moment, blended between its frames, and each bone's place in the mesh's space from the pose. What
// the skinning moves vertices by (A2) and what sockets follow (A4). No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

#include <string>
#include <vector>

namespace ray
{
    // A bone transform as a matrix (scale, then rotation, then translation).
    donut::math::affine3 BoneMatrix(const BoneTransform& t);

    // A matrix (no shear) back to a bone transform: BoneMatrix's inverse.
    BoneTransform MatrixToBone(const donut::math::affine3& m);

    // Between two transforms (`t` 0: a, 1: b): positions and scales straight, rotations the shorter
    // way round.
    BoneTransform BlendBones(const BoneTransform& a, const BoneTransform& b, float t);

    // Every bone of `bones` at `time` seconds into `clip` (wrapped round when `loop`, else held at its
    // ends), blended between the two frames either side: `pose` gets one transform per bone, each
    // relative to its parent.
    void SampleClip(const AnimationClip& clip, size_t boneCount, float time, bool loop, std::vector<BoneTransform>& pose);

    // The skeleton's rest pose (each bone's `rest`).
    void RestPose(const std::vector<Bone>& bones, std::vector<BoneTransform>& pose);

    // Each bone's place in the mesh's space for a pose (parents before children, as `bones` are).
    void PoseToMesh(const std::vector<Bone>& bones, const std::vector<BoneTransform>& pose, std::vector<donut::math::affine3>& boneToMesh);

    // A skinned mesh's vertices moved by a pose's bones (`boneToMesh`, PoseToMesh): each vertex by its
    // bones' bone-to-mesh times their inverse binds, blended by its weights. What the GPU's skinning
    // pass does (A2); here for tests and for anything the CPU needs (picking a posed character).
    void SkinPositions(const MeshData& mesh, const std::vector<donut::math::affine3>& boneToMesh,
        std::vector<donut::math::float3>& positions);

    // Animation A3: a skinned mesh bent into a pose for good (a Static Mesh that isn't Animated, in
    // the pose its Animator holds): positions, normals and tangents moved as SkinPositions moves
    // positions, the bounds made again, and its skin (bones per vertex) dropped, so it's drawn as any
    // still mesh. Its skeleton and clips stay.
    void BakePose(MeshData& mesh, const std::vector<donut::math::affine3>& boneToMesh);
    // The same, dropping the skin only: the mesh as imported (its bind pose).
    void DropSkin(MeshData& mesh);

    // The bone named `name` (exactly, then ignoring letter case and a "mixamorig:"-style prefix), or -1.
    int FindBone(const std::vector<Bone>& bones, const std::string& name);
}

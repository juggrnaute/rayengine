// RayEngine - an imported mesh as plain data: what the glTF and FBX importers produce, what the
// mesh cache stores, and what the renderer uploads. No GPU types, so it can be tested anywhere.
//
// Conventions (docs/decisions/0002): Y-up, right-handed, metres; counter-clockwise front faces;
// texture coordinates with (0, 0) at the image's top-left (glTF's convention; FBX's are flipped
// on import). A whole file becomes one mesh: every node's geometry is baked into the file's
// coordinate space, grouped by material slot. A skinned file (animation A1, docs/plans/animation.md)
// keeps its skeleton, each vertex's bones and weights, and its animations (clips) beside the
// geometry, which is in the bind pose (where the skin was bound to the bones); a file with only
// animations has clips and a skeleton and no triangles.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ray
{
    // The material a mesh file itself defines for one slot. The engine draws its colours until a
    // material asset is assigned to the slot (step 3c), much as Unity shows a model's imported
    // materials; its texture links are for the Import Assistant, which makes those assets.
    struct SlotMaterial
    {
        std::string name;                                           // as named in the file
        donut::math::float3 baseColor = { 0.8f, 0.8f, 0.8f };
        float metallic = 0.f;
        float roughness = 0.5f;
        donut::math::float3 emissive = { 0.f, 0.f, 0.f };           // radiance; colour times strength
        // The pictures the file links to it: a map ("BaseColor", "Normal", "Specular", "Roughness",
        // "Metalness", "MetallicRoughness", "Emission", "Opacity") and the file as the mesh file writes
        // it (often relative to it; sometimes a path on the maker's computer). Not kept in the mesh cache.
        std::vector<std::pair<std::string, std::string>> textures;
    };

    // A run of triangles that share a material slot.
    struct MeshPart
    {
        uint32_t firstIndex = 0;
        uint32_t indexCount = 0;
        uint32_t slot = 0;          // into MeshData::slots
    };

    // A bone's place relative to its parent bone (or, for a root, to the file's space): its
    // translation, rotation (a unit quaternion, x y z w) and scale, as animation keys store them.
    struct BoneTransform
    {
        donut::math::float3 translation = { 0.f, 0.f, 0.f };
        donut::math::float4 rotation = { 0.f, 0.f, 0.f, 1.f };
        donut::math::float3 scale = { 1.f, 1.f, 1.f };
    };

    struct Bone
    {
        std::string name;                       // as named in the file (clips and sockets find bones by it)
        int32_t parent = -1;                    // an earlier bone's index, or -1 for a root
        BoneTransform rest;                     // where it is when no clip plays (the file's pose)
        // From the mesh's space (the bind pose) to the bone's own: skinning moves a vertex by
        // bone-to-world now times this. Identity for a bone no vertex follows.
        donut::math::affine3 inverseBind = donut::math::affine3::identity();
    };

    // An animation: each bone's transform at a fixed rate, from the file's keys (sampled, so
    // every bone has a value every frame; frames between are blended when played).
    struct AnimationClip
    {
        std::string name;
        float frameRate = 30.f;
        uint32_t frameCount = 0;                // at least 1
        std::vector<BoneTransform> frames;      // frameCount x the skeleton's bones, frame by frame
        // The blend shapes it moves (a face's), by name, and each one's weight (0 to 1) every frame:
        // frameCount x shapes, frame by frame. Shapes it holds at 0 throughout aren't listed.
        std::vector<std::string> shapes;
        std::vector<float> shapeFrames;

        [[nodiscard]] float Duration() const { return frameCount > 1 ? float(frameCount - 1) / frameRate : 0.f; }
    };

    // A blend shape (docs/plans/blend-shapes.md): a named pose of some of the mesh's points (a smile, a
    // closed eye), as how far each one it moves goes at weight 1. By the file's points
    // (MeshData::shapePoints), not by vertex: one point is several vertices wherever its normal or
    // texture place differs. Kept small, since a character's face can have hundreds of shapes: 16 bytes
    // a point moved, its numbers 16 bits each.
    struct BlendShape
    {
        struct Offset
        {
            uint32_t point = 0;
            int16_t position[3] = {};       // times `scale` / 32767: metres
            int16_t normal[3] = {};         // times 2 / 32767: added to the normal
        };
        std::string name;                   // as named in the file, without its deformer's ("blendShape1.")
        float scale = 0.f;                  // the furthest any vertex goes along one axis, metres
        std::vector<Offset> offsets;        // by point, rising

        [[nodiscard]] donut::math::float3 Position(const Offset& o) const
        {
            return donut::math::float3(o.position[0], o.position[1], o.position[2]) * (scale / 32767.f);
        }
        [[nodiscard]] static donut::math::float3 Normal(const Offset& o)
        {
            return donut::math::float3(o.normal[0], o.normal[1], o.normal[2]) * (2.f / 32767.f);
        }
    };

    struct MeshData
    {
        std::vector<donut::math::float3> positions;
        std::vector<donut::math::float3> normals;   // unit length, one per position
        std::vector<donut::math::float2> uvs;       // one per position, or empty if the file has none
        std::vector<donut::math::float4> tangents;  // one per position (MeshTangents.h: xyz along +U, w the bitangent's sign), or empty without UVs
        std::vector<uint32_t> indices;              // three per triangle
        std::vector<MeshPart> parts;                // consecutive ranges of `indices`, one per used slot
        std::vector<SlotMaterial> slots;            // the file's material slots, in file order
        donut::math::box3 bounds = donut::math::box3::empty();

        // Animation (A1). The skeleton, parents before children; for a skinned mesh, each vertex's up
        // to four bones (indices into `bones`) and weights (summing to 1; empty when not skinned);
        // the file's clips.
        std::vector<Bone> bones;
        std::vector<donut::math::uint4> boneIndices;
        std::vector<donut::math::float4> boneWeights;
        std::vector<AnimationClip> clips;
        // Its blend shapes, in file order (only a skinned mesh's: one without a skeleton is given a
        // single bone, so its shapes move through the same pass). Shapes of the same name on several of
        // the file's objects (a face and its tongue) are one.
        std::vector<BlendShape> shapes;
        // Each vertex's point, which the shapes move (kNoShapePoint: none do); empty without shapes.
        std::vector<uint32_t> shapePoints;
        static constexpr uint32_t kNoShapePoint = UINT32_MAX;

        // The file's objects (its nodes with a mesh, in file order: a "props sheet" holds many), for
        // Split objects (the mesh file's Import Settings, ExtractObject): each one's name (unique in the
        // file) and origin (its node's place, in the mesh's space), and each triangle's object.
        struct Object
        {
            std::string name;
            donut::math::float3 origin = { 0.f, 0.f, 0.f };
        };
        std::vector<Object> objects;
        std::vector<uint32_t> triangleObjects;   // one per triangle (in `indices` order); empty: a single object

        [[nodiscard]] uint32_t TriangleCount() const { return uint32_t(indices.size() / 3); }
        [[nodiscard]] uint32_t VertexCount() const { return uint32_t(positions.size()); }
        [[nodiscard]] bool Skinned() const { return !boneWeights.empty(); }
        // Nothing to draw: a file of animations only (its skeleton and clips).
        [[nodiscard]] bool ClipsOnly() const { return indices.empty() && !clips.empty(); }
    };

    // Moves a mesh so its pivot is the middle of its bottom (a mesh import setting, the Import
    // Assistant's Pivot): every vertex shifted, the bounds with them. A skinned mesh is left as it is
    // (its bones are placed by the file). Returns whether it moved.
    bool MovePivotToBottomCentre(MeshData& mesh);

    // Checks the invariants above (sizes match, indices in range, parts cover the indices, finite
    // numbers). Returns an empty string when valid, else what is wrong. Importers and the cache
    // both run it, so a bad file never reaches the GPU.
    std::string ValidateMesh(const MeshData& mesh);
    // One object of a file holding several (Split objects): its triangles alone, the vertices they use,
    // placed so its origin (its node's place in the file: its pivot as authored) is at zero. Only the
    // slots it uses (by name, as the file's; renumbered), as the modelling program shows that object.
    // No skeleton or animation. Empty when there's no such object.
    MeshData ExtractObject(const MeshData& mesh, uint32_t object);

    // Recomputes `bounds` from the positions.
    void ComputeBounds(MeshData& mesh);

    // Which vertices a deforming mesh moves (Deform D2): those of the parts whose slot's material
    // deforms (`slotDeforms[slot]`), one bit each (bit v % 32 of word v / 32). Empty when every part
    // deforms (or none is told apart): every vertex moves. A tree's leaves sway, its trunk (another
    // material, not deforming) stays put; a vertex shared by both moves.
    std::vector<uint32_t> DeformVertexMask(const MeshData& mesh, const std::vector<bool>& slotDeforms);
}

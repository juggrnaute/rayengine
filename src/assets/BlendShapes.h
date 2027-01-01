// RayEngine - blend shapes (docs/plans/blend-shapes.md): the named poses a face is made of (a smile, a
// closed eye), found by name whatever program named them, and packed for the skinning pass, which adds
// each by its weight before the bones. No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ray
{
    // The most blend shapes a mesh may have (their numbers are 16 bits; this keeps a pose's upload small).
    inline constexpr size_t kMaxBlendShapes = 4096;

    // A shape's name without what programs write differently: "Mouth_Smile_L", "mouthSmileLeft" and
    // "mouthSmile_L" are the same shape. Small letters and digits only, a last "left" or "right" as "l"
    // or "r".
    std::string PlainShapeName(const std::string& name);

    // A mesh's shapes by name: exactly, else by PlainShapeName. -1: none.
    class ShapeNames
    {
    public:
        ShapeNames() = default;
        explicit ShapeNames(const std::vector<std::string>& names);
        [[nodiscard]] int Find(const std::string& name) const;

    private:
        std::unordered_map<std::string, int> m_exact, m_plain;
    };

    // A clip's shapes' weights at `time` seconds (past its ends: round again when `loop`, else held),
    // in the order of its `shapes`.
    void SampleShapes(const AnimationClip& clip, float time, bool loop, std::vector<float>& weights);

    // What the skinning pass reads of a mesh's shapes (SkinParameters.h): each vertex's point, where each
    // point's entries start (one more than the points), then the entries. Empty: no shape moves anything.
    struct PackedShapes
    {
        std::vector<uint32_t> words;
        uint32_t points = 0;
    };
    PackedShapes PackShapes(const MeshData& mesh);

    // The names in the groups the Inspector lists them in: by their first word ("Mouth", "Brow", "Eye")
    // when three or more share it, the rest under "Other", last. Each group in the file's order.
    std::vector<std::pair<std::string, std::vector<std::string>>> GroupShapes(const std::vector<std::string>& names);
}

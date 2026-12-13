// RayEngine - humanoid retargeting (animation A5, docs/plans/animation.md): one list of a human's
// body parts (hips, spine, arms, legs, fingers), each skeleton's bones matched to it by their names
// (fixable by hand in the file's Inspector, kept in its sidecar), and a clip made on one humanoid
// played on another through those parts: each part's turn from its own standing pose, the hips'
// travel scaled by leg length, and the feet put where the clip's feet are, scaled the same way, so
// they stay planted. No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ray
{
    // The body parts, parents before children. Fingers last.
    enum class HumanPart : uint8_t
    {
        Hips, Spine, Chest, UpperChest, Neck, Head,
        LeftShoulder, LeftUpperArm, LeftLowerArm, LeftHand,
        RightShoulder, RightUpperArm, RightLowerArm, RightHand,
        LeftUpperLeg, LeftLowerLeg, LeftFoot, LeftToes,
        RightUpperLeg, RightLowerLeg, RightFoot, RightToes,
        // Fingers: thumb, index, middle, ring, little; each proximal (nearest the hand), intermediate, distal.
        LeftThumb1, LeftThumb2, LeftThumb3, LeftIndex1, LeftIndex2, LeftIndex3, LeftMiddle1, LeftMiddle2, LeftMiddle3,
        LeftRing1, LeftRing2, LeftRing3, LeftLittle1, LeftLittle2, LeftLittle3,
        RightThumb1, RightThumb2, RightThumb3, RightIndex1, RightIndex2, RightIndex3, RightMiddle1, RightMiddle2, RightMiddle3,
        RightRing1, RightRing2, RightRing3, RightLittle1, RightLittle2, RightLittle3,
        Count
    };
    inline constexpr size_t kHumanParts = size_t(HumanPart::Count);

    // A part's name in sidecars and tools ("LeftUpperArm") and as shown ("Left Upper Arm").
    const char* HumanPartKey(HumanPart part);
    std::string HumanPartLabel(HumanPart part);
    // The part with that key, or Count.
    HumanPart HumanPartFromKey(const std::string& key);
    // The parts a skeleton must have to be played as a humanoid: hips, spine, head, both arms (upper,
    // lower, hand) and both legs (upper, lower, foot). The rest (chest, neck, shoulders, toes,
    // fingers) are used when there.
    bool HumanPartRequired(HumanPart part);

    // Which bone of a skeleton is each part (-1: none).
    struct HumanoidMap
    {
        std::array<int32_t, kHumanParts> bone;
        HumanoidMap() { bone.fill(-1); }
        [[nodiscard]] int32_t operator[](HumanPart part) const { return bone[size_t(part)]; }
        int32_t& operator[](HumanPart part) { return bone[size_t(part)]; }
        // Every required part has a bone.
        [[nodiscard]] bool IsHumanoid() const;
        [[nodiscard]] size_t Matched() const;
        // The required parts without a bone, as shown ("Left Foot, Head").
        [[nodiscard]] std::string MissingRequired() const;
        friend bool operator==(const HumanoidMap&, const HumanoidMap&) = default;
    };

    // Each part's bone guessed from the bones' names: the common schemes (bones named as in Mixamo,
    // Blender's Rigify, the "_l"/".L"/"Left"/"L " side marks, "thigh"/"calf"/"clavicle" and the
    // like); the spine bones between the hips and the neck taken in order. A skeleton without the
    // usual names gets few or none (fixed by hand in the Inspector).
    HumanoidMap GuessHumanoid(const std::vector<Bone>& bones);

    // A file's own choices (its sidecar's "humanoid": part key to bone name, "" for none) over the
    // guess. Names no bone has are skipped (and listed in `unknown`).
    HumanoidMap ApplyHumanoidChoices(const std::vector<Bone>& bones, const std::map<std::string, std::string>& choices,
        std::vector<std::string>* unknown = nullptr);

    // Whether a clip from `source` can play on `target` by its bones' names as they are (the same
    // rig: every part of the target found in the source under the same name, whatever their sizes, as
    // a store's figures and their animation files share one rig); else, both being humanoid, it's
    // retargeted. (Until 2026-10-28's review legs as long within 1% were asked too: the author's Mixamo
    // figure and its own animation files came out bent through the parts.)
    bool SameRig(const std::vector<Bone>& target, const HumanoidMap& targetMap, const std::vector<Bone>& source,
        const HumanoidMap& sourceMap);

    // How one humanoid's pose becomes another's, worked out once per pair of skeletons.
    struct Retargeting
    {
        bool valid = false;
        // Per part: the turn taking the target's standing bone's way along to the source's (its
        // direction to the next part), in the mesh's space (row vectors, as BoneMatrix).
        std::array<donut::math::float3x3, kHumanParts> align;
        // Per part: the source's standing turn, inverted, and the target's (in the mesh's space).
        std::array<donut::math::float3x3, kHumanParts> sourceRestInverse;
        std::array<donut::math::float3x3, kHumanParts> targetRest;
        donut::math::float3 sourceHips = { 0.f, 0.f, 0.f };   // where each one's hips stand
        donut::math::float3 targetHips = { 0.f, 0.f, 0.f };
        float scale = 1.f;      // the target's leg length over the source's: the hips' travel and the feet's
        // From the source's mesh space to the target's, by how each body stands (up from the hips to the
        // head, across from the right thigh to the left): files exported with other axes (Z up, or a
        // root bone turned) agree once turned by it (2026-10-28: the author's Mixamo figures came out bent).
        donut::math::float3x3 frame = donut::math::float3x3::identity();
        float frameDegrees = 0.f;   // how far it turns (for the Console)
    };
    Retargeting MakeRetargeting(const std::vector<Bone>& target, const HumanoidMap& targetMap, const std::vector<Bone>& source,
        const HumanoidMap& sourceMap);

    // `target`'s pose (each bone relative to its parent) from `source`'s pose `sourcePose`: each part
    // turned as the source's part turned from its standing pose, the hips moved as far (scaled), the
    // feet put where the source's are (scaled from the hips, the knee bending in its own plane) when
    // `feet`. Bones that aren't parts keep their standing pose.
    void RetargetPose(const Retargeting& retargeting, const std::vector<Bone>& target, const HumanoidMap& targetMap,
        const std::vector<Bone>& source, const HumanoidMap& sourceMap, const std::vector<BoneTransform>& sourcePose,
        std::vector<BoneTransform>& pose, bool feet = true);
}

// RayEngine - humanoid retargeting.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/Humanoid.h"

#include "assets/Skeleton.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <tuple>

using namespace donut::math;

namespace ray
{
    namespace
    {
        using P = HumanPart;

        constexpr const char* kKeys[kHumanParts] = {
            "Hips", "Spine", "Chest", "UpperChest", "Neck", "Head",
            "LeftShoulder", "LeftUpperArm", "LeftLowerArm", "LeftHand",
            "RightShoulder", "RightUpperArm", "RightLowerArm", "RightHand",
            "LeftUpperLeg", "LeftLowerLeg", "LeftFoot", "LeftToes",
            "RightUpperLeg", "RightLowerLeg", "RightFoot", "RightToes",
            "LeftThumb1", "LeftThumb2", "LeftThumb3", "LeftIndex1", "LeftIndex2", "LeftIndex3",
            "LeftMiddle1", "LeftMiddle2", "LeftMiddle3", "LeftRing1", "LeftRing2", "LeftRing3",
            "LeftLittle1", "LeftLittle2", "LeftLittle3",
            "RightThumb1", "RightThumb2", "RightThumb3", "RightIndex1", "RightIndex2", "RightIndex3",
            "RightMiddle1", "RightMiddle2", "RightMiddle3", "RightRing1", "RightRing2", "RightRing3",
            "RightLittle1", "RightLittle2", "RightLittle3",
        };

        // The part above each (its turn is taken when a part has no next part to point along).
        P ParentPart(P part)
        {
            switch (part)
            {
            case P::Hips: return P::Count;
            case P::Spine: return P::Hips;
            case P::Chest: return P::Spine;
            case P::UpperChest: return P::Chest;
            case P::Neck: return P::UpperChest;
            case P::Head: return P::Neck;
            case P::LeftShoulder: return P::UpperChest;
            case P::LeftUpperArm: return P::LeftShoulder;
            case P::LeftLowerArm: return P::LeftUpperArm;
            case P::LeftHand: return P::LeftLowerArm;
            case P::RightShoulder: return P::UpperChest;
            case P::RightUpperArm: return P::RightShoulder;
            case P::RightLowerArm: return P::RightUpperArm;
            case P::RightHand: return P::RightLowerArm;
            case P::LeftUpperLeg: return P::Hips;
            case P::LeftLowerLeg: return P::LeftUpperLeg;
            case P::LeftFoot: return P::LeftLowerLeg;
            case P::LeftToes: return P::LeftFoot;
            case P::RightUpperLeg: return P::Hips;
            case P::RightLowerLeg: return P::RightUpperLeg;
            case P::RightFoot: return P::RightLowerLeg;
            case P::RightToes: return P::RightFoot;
            default: break;
            }
            // Fingers: the first joint's parent is the hand, the others the joint before.
            const size_t finger = size_t(part) - size_t(P::LeftThumb1);
            const bool right = finger >= 15;
            if (finger % 3 == 0)
                return right ? P::RightHand : P::LeftHand;
            return P(size_t(part) - 1);
        }

        // The parts a part points to, nearest first (its way along is towards the first one there).
        std::vector<P> NextParts(P part)
        {
            switch (part)
            {
            case P::Spine: return { P::Chest, P::UpperChest, P::Neck, P::Head };
            case P::Chest: return { P::UpperChest, P::Neck, P::Head };
            case P::UpperChest: return { P::Neck, P::Head };
            case P::Neck: return { P::Head };
            case P::LeftShoulder: return { P::LeftUpperArm };
            case P::LeftUpperArm: return { P::LeftLowerArm };
            case P::LeftLowerArm: return { P::LeftHand };
            case P::LeftHand: return { P::LeftMiddle1, P::LeftIndex1, P::LeftRing1 };
            case P::RightShoulder: return { P::RightUpperArm };
            case P::RightUpperArm: return { P::RightLowerArm };
            case P::RightLowerArm: return { P::RightHand };
            case P::RightHand: return { P::RightMiddle1, P::RightIndex1, P::RightRing1 };
            case P::LeftUpperLeg: return { P::LeftLowerLeg };
            case P::LeftLowerLeg: return { P::LeftFoot };
            case P::LeftFoot: return { P::LeftToes };
            case P::RightUpperLeg: return { P::RightLowerLeg };
            case P::RightLowerLeg: return { P::RightFoot };
            case P::RightFoot: return { P::RightToes };
            default: break;
            }
            if (part >= P::LeftThumb1 && part < P::Count)
            {
                const size_t finger = size_t(part) - size_t(P::LeftThumb1);
                if (finger % 3 != 2)
                    return { P(size_t(part) + 1) };
            }
            return {};
        }

        // ---- Names -------------------------------------------------------------------------------

        enum class Side
        {
            None,
            Left,
            Right,
        };

        struct BoneName
        {
            Side side = Side::None;
            std::string word;       // the name's letters, without the side mark or a rig's prefix ("upperarm")
            int number = -1;        // its number, if it has one ("01": 1)
        };

        BoneName ReadName(const std::string& raw)
        {
            // (Rigs prefix their bones' names: "mixamorig:Hips", "Armature|Hips".)
            const size_t start = raw.find_last_of(":|");
            const std::string name = start == std::string::npos ? raw : raw.substr(start + 1);
            // Words: split at anything not a letter or digit, where a small letter meets a capital,
            // and between letters and digits ("LeftUpLeg": left up leg; "spine_01": spine 01).
            std::vector<std::string> tokens;
            std::string token;
            auto flush = [&] {
                if (!token.empty())
                    tokens.push_back(token);
                token.clear();
            };
            for (size_t i = 0; i < name.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(name[i]);
                if (!std::isalnum(c))
                {
                    flush();
                    continue;
                }
                if (!token.empty())
                {
                    const unsigned char before = static_cast<unsigned char>(token.back());
                    const bool caseTurn = std::islower(static_cast<unsigned char>(name[i - 1])) && std::isupper(c);
                    const bool kindTurn = (std::isdigit(before) != 0) != (std::isdigit(c) != 0);
                    if (caseTurn || kindTurn)
                        flush();
                }
                token += char(std::tolower(c));
            }
            flush();
            BoneName out;
            bool first = true;
            std::string digits;
            for (size_t i = 0; i < tokens.size(); ++i)
            {
                const std::string& t = tokens[i];
                // (A rig's own words: Rigify's "DEF-", "Bip01 ", "jnt_".)
                if (t == "def" || t == "org" || t == "mch" || t == "bip" || t == "jnt" || t == "joint" || t == "bn" || t == "bone")
                    continue;
                if (std::isdigit(static_cast<unsigned char>(t[0])))
                {
                    if (!first)
                        digits += digits.empty() ? t : "";   // (the first number counts: "spine.001.L")
                    continue;
                }
                first = false;
                if (t == "l" || t == "left" || t == "lf" || t == "lft")
                    out.side = Side::Left;
                else if (t == "r" || t == "right" || t == "rt" || t == "rgt")
                    out.side = Side::Right;
                else
                    out.word += t;
            }
            if (!digits.empty())
                out.number = std::atoi(digits.c_str());
            return out;
        }

        bool Is(const std::string& word, std::initializer_list<const char*> options)
        {
            for (const char* option : options)
                if (word == option)
                    return true;
            return false;
        }

        // The part a sided bone's name says (without its side), or Count.
        P SidedPart(const BoneName& name, bool left)
        {
            auto pick = [&](P l, P r) { return left ? l : r; };
            const std::string& w = name.word;
            if (name.number < 0)
            {
                if (Is(w, { "shoulder", "clavicle", "collar", "collarbone" }))
                    return pick(P::LeftShoulder, P::RightShoulder);
                if (Is(w, { "arm", "upperarm", "uparm" }))
                    return pick(P::LeftUpperArm, P::RightUpperArm);
                if (Is(w, { "forearm", "lowerarm", "loarm", "elbow" }))
                    return pick(P::LeftLowerArm, P::RightLowerArm);
                if (Is(w, { "hand", "wrist" }))
                    return pick(P::LeftHand, P::RightHand);
                if (Is(w, { "upleg", "upperleg", "thigh", "hip" }))
                    return pick(P::LeftUpperLeg, P::RightUpperLeg);
                if (Is(w, { "leg", "lowerleg", "loleg", "calf", "shin", "knee" }))
                    return pick(P::LeftLowerLeg, P::RightLowerLeg);
                if (Is(w, { "foot", "ankle" }))
                    return pick(P::LeftFoot, P::RightFoot);
                if (Is(w, { "toe", "toes", "toebase", "ball" }))
                    return pick(P::LeftToes, P::RightToes);
                return P::Count;
            }
            // Fingers: their joints numbered 1 to 3 (Mixamo's 4th is its tip, not a joint).
            if (name.number < 1 || name.number > 3)
                return P::Count;
            std::string finger = w;
            for (const char* lead : { "hand", "finger", "f" })
                if (finger.rfind(lead, 0) == 0 && finger.size() > std::strlen(lead))
                {
                    finger = finger.substr(std::strlen(lead));
                    break;
                }
            int which = -1;
            if (finger == "thumb")
                which = 0;
            else if (finger == "index" || finger == "indexfinger" || finger == "pointer")
                which = 1;
            else if (finger == "middle" || finger == "middlefinger")
                which = 2;
            else if (finger == "ring" || finger == "ringfinger")
                which = 3;
            else if (finger == "pinky" || finger == "little" || finger == "littlefinger" || finger == "pinkie")
                which = 4;
            if (which < 0)
                return P::Count;
            return P(size_t(P::LeftThumb1) + (left ? 0 : 15) + size_t(which) * 3 + size_t(name.number - 1));
        }

        bool Descends(const std::vector<Bone>& bones, int32_t bone, int32_t ancestor)
        {
            for (int32_t b = bone; b >= 0; b = bones[size_t(b)].parent)
                if (b == ancestor)
                    return true;
            return false;
        }

        // The spine: the bones between the hips and the neck (or head), from the hips up: the first
        // the Spine, the second the Chest, the last of three or more the Upper Chest. Parts in `keep`
        // (picked by hand) stay.
        void FillSpine(HumanoidMap& map, const std::vector<Bone>& bones, const std::map<std::string, std::string>& keep)
        {
            for (const P part : { P::Spine, P::Chest, P::UpperChest })
                if (!keep.count(HumanPartKey(part)))
                    map[part] = -1;
            const int32_t top = map[P::Neck] >= 0 ? map[P::Neck] : map[P::Head];
            if (map[P::Hips] < 0 || top < 0 || !Descends(bones, top, map[P::Hips]))
                return;
            std::vector<int32_t> between;
            for (int32_t b = bones[size_t(top)].parent; b >= 0 && b != map[P::Hips]; b = bones[size_t(b)].parent)
                between.push_back(b);
            std::reverse(between.begin(), between.end());
            auto fill = [&](P part, size_t index) {
                if (!keep.count(HumanPartKey(part)) && index < between.size())
                    map[part] = between[index];
            };
            fill(P::Spine, 0);
            if (between.size() >= 2)
                fill(P::Chest, 1);
            if (between.size() >= 3)
                fill(P::UpperChest, between.size() - 1);
        }

        // ---- Turns -------------------------------------------------------------------------------

        float3x3 TurnOf(const affine3& m)
        {
            auto unit = [](float3 v, float3 fallback) {
                const float len = length(v);
                return len > 1e-12f ? v / len : fallback;
            };
            return float3x3(unit(m.m_linear.row0, float3(1.f, 0.f, 0.f)), unit(m.m_linear.row1, float3(0.f, 1.f, 0.f)),
                unit(m.m_linear.row2, float3(0.f, 0.f, 1.f)));
        }

        // The shortest turn taking direction `from` to `to` (unit vectors): from * Arc(from, to) = to.
        float3x3 Arc(float3 from, float3 to)
        {
            const float c = std::clamp(dot(from, to), -1.f, 1.f);
            float3 axis = cross(from, to);
            float s = length(axis);
            if (s < 1e-6f)
            {
                if (c > 0.f)
                    return float3x3::identity();
                // (Opposite: half a turn about any axis across them.)
                axis = std::abs(from.x) < 0.9f ? cross(from, float3(1.f, 0.f, 0.f)) : cross(from, float3(0.f, 1.f, 0.f));
                axis = normalize(axis);
                s = 0.f;
            }
            else
                axis /= s;
            // (Rodrigues for row vectors: the column form's transpose.)
            const float3 k = axis;
            const float t = 1.f - c;
            return float3x3(
                float3(c + t * k.x * k.x, t * k.x * k.y + s * k.z, t * k.x * k.z - s * k.y),
                float3(t * k.y * k.x - s * k.z, c + t * k.y * k.y, t * k.y * k.z + s * k.x),
                float3(t * k.z * k.x + s * k.y, t * k.z * k.y - s * k.x, c + t * k.z * k.z));
        }

        float3 Unit(float3 v)
        {
            const float len = length(v);
            return len > 1e-12f ? v / len : float3(0.f, 1.f, 0.f);
        }

        float LegLength(const std::vector<affine3>& rest, const HumanoidMap& map)
        {
            float total = 0.f;
            int legs = 0;
            for (const auto& [upper, lower, foot] : { std::tuple{ P::LeftUpperLeg, P::LeftLowerLeg, P::LeftFoot },
                     std::tuple{ P::RightUpperLeg, P::RightLowerLeg, P::RightFoot } })
            {
                if (map[upper] < 0 || map[lower] < 0 || map[foot] < 0)
                    continue;
                total += length(rest[size_t(map[lower])].m_translation - rest[size_t(map[upper])].m_translation)
                    + length(rest[size_t(map[foot])].m_translation - rest[size_t(map[lower])].m_translation);
                ++legs;
            }
            return legs > 0 ? total / float(legs) : 0.f;
        }
    }

    const char* HumanPartKey(HumanPart part)
    {
        return part < HumanPart::Count ? kKeys[size_t(part)] : "";
    }

    std::string HumanPartLabel(HumanPart part)
    {
        // "LeftUpperArm" -> "Left Upper Arm"; "LeftIndex1" -> "Left Index 1".
        const std::string key = HumanPartKey(part);
        std::string label;
        for (size_t i = 0; i < key.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(key[i]);
            if (i > 0 && (std::isupper(c) || (std::isdigit(c) && !std::isdigit(static_cast<unsigned char>(key[i - 1])))))
                label += ' ';
            label += key[i];
        }
        return label;
    }

    HumanPart HumanPartFromKey(const std::string& key)
    {
        for (size_t i = 0; i < kHumanParts; ++i)
            if (key == kKeys[i])
                return HumanPart(i);
        return HumanPart::Count;
    }

    bool HumanPartRequired(HumanPart part)
    {
        switch (part)
        {
        case P::Hips: case P::Spine: case P::Head:
        case P::LeftUpperArm: case P::LeftLowerArm: case P::LeftHand:
        case P::RightUpperArm: case P::RightLowerArm: case P::RightHand:
        case P::LeftUpperLeg: case P::LeftLowerLeg: case P::LeftFoot:
        case P::RightUpperLeg: case P::RightLowerLeg: case P::RightFoot:
            return true;
        default:
            return false;
        }
    }

    bool HumanoidMap::IsHumanoid() const
    {
        for (size_t i = 0; i < kHumanParts; ++i)
            if (HumanPartRequired(HumanPart(i)) && bone[i] < 0)
                return false;
        return true;
    }

    size_t HumanoidMap::Matched() const
    {
        return size_t(std::count_if(bone.begin(), bone.end(), [](int32_t b) { return b >= 0; }));
    }

    std::string HumanoidMap::MissingRequired() const
    {
        std::string missing;
        for (size_t i = 0; i < kHumanParts; ++i)
            if (HumanPartRequired(HumanPart(i)) && bone[i] < 0)
                missing += (missing.empty() ? "" : ", ") + HumanPartLabel(HumanPart(i));
        return missing;
    }

    HumanoidMap GuessHumanoid(const std::vector<Bone>& bones)
    {
        HumanoidMap map;
        std::vector<BoneName> names(bones.size());
        for (size_t b = 0; b < bones.size(); ++b)
            names[b] = ReadName(bones[b].name);

        // The middle line: hips, neck, head (the first of each, nearest the root).
        for (size_t b = 0; b < bones.size(); ++b)
        {
            const BoneName& n = names[b];
            if (n.side != Side::None)
                continue;
            if (map[P::Hips] < 0 && n.number < 0 && Is(n.word, { "hips", "hip", "pelvis" }))
                map[P::Hips] = int32_t(b);
            else if (map[P::Head] < 0 && n.number < 0 && n.word == "head")
                map[P::Head] = int32_t(b);
            else if (map[P::Neck] < 0 && n.word == "neck")
                map[P::Neck] = int32_t(b);
        }
        // (A neck that isn't above the head is someone else's.)
        if (map[P::Neck] >= 0 && map[P::Head] >= 0 && !Descends(bones, map[P::Head], map[P::Neck]))
            map[P::Neck] = -1;

        // The sided parts, each the first named so (below its parent part when that's found).
        for (size_t p = size_t(P::LeftShoulder); p < kHumanParts; ++p)
        {
            const P part = P(p);
            if (part == P::Count)
                break;
            const bool left = (part >= P::LeftShoulder && part <= P::LeftHand) || (part >= P::LeftUpperLeg && part <= P::LeftToes)
                || (part >= P::LeftThumb1 && part <= P::LeftLittle3);
            const P parent = ParentPart(part);
            const int32_t above = parent < P::Count ? map[parent] : -1;
            int32_t first = -1;
            for (size_t b = 0; b < bones.size(); ++b)
            {
                const BoneName& n = names[b];
                if (n.side != (left ? Side::Left : Side::Right) || SidedPart(n, left) != part)
                    continue;
                if (above >= 0 && !Descends(bones, int32_t(b), above))
                {
                    if (first < 0)
                        first = int32_t(b);
                    continue;
                }
                map[part] = int32_t(b);
                break;
            }
            if (map[part] < 0 && above < 0)
                map[part] = first;
        }

        FillSpine(map, bones, {});
        return map;
    }

    HumanoidMap ApplyHumanoidChoices(const std::vector<Bone>& bones, const std::map<std::string, std::string>& choices,
        std::vector<std::string>* unknown)
    {
        HumanoidMap map = GuessHumanoid(bones);
        for (const auto& [key, boneName] : choices)
        {
            const HumanPart part = HumanPartFromKey(key);
            if (part == HumanPart::Count)
                continue;
            if (boneName.empty())
            {
                map[part] = -1;
                continue;
            }
            int32_t found = -1;
            for (size_t b = 0; b < bones.size(); ++b)
                if (bones[b].name == boneName)
                    found = int32_t(b);
            if (found >= 0)
                map[part] = found;
            else if (unknown)
                unknown->push_back(boneName);
        }
        // (The hips, neck or head picked by hand: the spine between them found again.)
        if (choices.count("Hips") || choices.count("Neck") || choices.count("Head"))
            FillSpine(map, bones, choices);
        return map;
    }

    bool SameRig(const std::vector<Bone>& target, const HumanoidMap& targetMap, const std::vector<Bone>& source,
        const HumanoidMap& sourceMap)
    {
        (void)sourceMap;
        for (size_t p = 0; p < kHumanParts; ++p)
            if (targetMap.bone[p] >= 0 && FindBone(source, target[size_t(targetMap.bone[p])].name) < 0)
                return false;
        return true;
    }

    Retargeting MakeRetargeting(const std::vector<Bone>& target, const HumanoidMap& targetMap, const std::vector<Bone>& source,
        const HumanoidMap& sourceMap)
    {
        Retargeting r;
        r.align.fill(float3x3::identity());
        r.sourceRestInverse.fill(float3x3::identity());
        r.targetRest.fill(float3x3::identity());
        if (!targetMap.IsHumanoid() || !sourceMap.IsHumanoid())
            return r;
        std::vector<BoneTransform> pose;
        std::vector<affine3> t, s;
        RestPose(target, pose);
        PoseToMesh(target, pose, t);
        RestPose(source, pose);
        PoseToMesh(source, pose, s);
        auto both = [&](P part) { return targetMap[part] >= 0 && sourceMap[part] >= 0; };
        // Each body's own axes: across (right thigh to left), up (hips to head), forward.
        auto bodyAxes = [](const std::vector<affine3>& rest, const HumanoidMap& map) {
            const float3 hips = rest[size_t(map[P::Hips])].m_translation;
            const float3 up = Unit(rest[size_t(map[P::Head])].m_translation - hips);
            float3 across = rest[size_t(map[P::LeftUpperLeg])].m_translation - rest[size_t(map[P::RightUpperLeg])].m_translation;
            across = Unit(across - up * dot(across, up));
            return float3x3(across, up, cross(across, up));
        };
        const float3x3 sourceAxes = bodyAxes(s, sourceMap);
        const float3x3 targetAxes = bodyAxes(t, targetMap);
        r.frame = transpose(sourceAxes) * targetAxes;
        r.frameDegrees = std::acos(std::clamp((r.frame.row0.x + r.frame.row1.y + r.frame.row2.z - 1.f) * 0.5f, -1.f, 1.f)) * 57.2957795f;
        for (size_t p = 0; p < kHumanParts; ++p)
        {
            const P part = P(p);
            if (!both(part))
                continue;
            const affine3& tm = t[size_t(targetMap[part])];
            const affine3& sm = s[size_t(sourceMap[part])];
            r.targetRest[p] = TurnOf(tm);
            r.sourceRestInverse[p] = transpose(TurnOf(sm));
            // Along to the next part both have, else as the part above it turned.
            bool aligned = false;
            for (const P next : NextParts(part))
                if (both(next))
                {
                    const float3 towardsT = t[size_t(targetMap[next])].m_translation - tm.m_translation;
                    const float3 towardsS = (s[size_t(sourceMap[next])].m_translation - sm.m_translation) * r.frame;
                    if (length(towardsT) > 1e-6f && length(towardsS) > 1e-6f)
                    {
                        r.align[p] = Arc(Unit(towardsT), Unit(towardsS));
                        aligned = true;
                    }
                    break;
                }
            if (!aligned)
                for (P above = ParentPart(part); above < P::Count; above = ParentPart(above))
                    if (both(above))
                    {
                        r.align[p] = r.align[size_t(above)];
                        break;
                    }
        }
        r.sourceHips = s[size_t(sourceMap[P::Hips])].m_translation;
        r.targetHips = t[size_t(targetMap[P::Hips])].m_translation;
        const float sourceLegs = LegLength(s, sourceMap);
        const float targetLegs = LegLength(t, targetMap);
        r.scale = sourceLegs > 1e-6f && targetLegs > 1e-6f ? targetLegs / sourceLegs : 1.f;
        r.valid = true;
        return r;
    }

    void RetargetPose(const Retargeting& r, const std::vector<Bone>& target, const HumanoidMap& targetMap,
        const std::vector<Bone>& source, const HumanoidMap& sourceMap, const std::vector<BoneTransform>& sourcePose,
        std::vector<BoneTransform>& pose, bool feet)
    {
        RestPose(target, pose);
        if (!r.valid)
            return;
        thread_local std::vector<affine3> sourceNow, targetNow;
        PoseToMesh(source, sourcePose, sourceNow);

        // Each part's turn in the mesh's space: the target's standing turn, aligned with the source's
        // part, then turned as the source's part turned from its own standing pose.
        thread_local std::vector<int32_t> partOf;
        partOf.assign(target.size(), -1);
        thread_local std::vector<float3x3> wanted;
        wanted.assign(kHumanParts, float3x3::identity());
        for (size_t p = 0; p < kHumanParts; ++p)
        {
            const int32_t tb = targetMap.bone[p];
            const int32_t sb = sourceMap.bone[p];
            if (tb < 0 || sb < 0 || size_t(sb) >= sourceNow.size() || size_t(tb) >= target.size())
                continue;
            partOf[size_t(tb)] = int32_t(p);
            // (How the source's part turned from its standing pose, seen from the target's axes.)
            const float3x3 turned = transpose(r.frame) * (r.sourceRestInverse[p] * TurnOf(sourceNow[size_t(sb)])) * r.frame;
            wanted[p] = r.targetRest[p] * r.align[p] * turned;
        }
        // The hips moved as far as the source's moved from where they stand, scaled.
        const float3 hips = r.targetHips + (sourceNow[size_t(sourceMap[P::Hips])].m_translation - r.sourceHips) * r.frame * r.scale;

        // Each bone's own transform from what's wanted of it in the mesh's space (parents first).
        auto build = [&] {
            targetNow.resize(target.size());
            for (size_t b = 0; b < target.size(); ++b)
            {
                const int32_t parent = target[b].parent;
                const affine3 parentNow = parent >= 0 ? targetNow[size_t(parent)] : affine3::identity();
                BoneTransform local = target[b].rest;
                if (partOf[b] >= 0)
                {
                    const size_t p = size_t(partOf[b]);
                    affine3 turn = affine3::identity();
                    turn.m_linear = wanted[p] * transpose(TurnOf(parentNow));
                    local.rotation = MatrixToBone(turn).rotation;
                    if (P(p) == P::Hips)
                        local.translation = (hips - parentNow.m_translation) * inverse(parentNow.m_linear);
                }
                pose[b] = local;
                targetNow[b] = BoneMatrix(local) * parentNow;
            }
        };
        build();
        if (!feet)
            return;

        // The feet where the source's are from its hips, scaled: each leg bent to reach (two bones,
        // the knee kept in the plane it bends in), the foot keeping its turn.
        bool moved = false;
        const float3 sourceHipsNow = sourceNow[size_t(sourceMap[P::Hips])].m_translation;
        for (const auto& [upper, lower, foot] : { std::tuple{ P::LeftUpperLeg, P::LeftLowerLeg, P::LeftFoot },
                 std::tuple{ P::RightUpperLeg, P::RightLowerLeg, P::RightFoot } })
        {
            const int32_t tu = targetMap[upper], tl = targetMap[lower], tf = targetMap[foot];
            const int32_t sf = sourceMap[foot];
            if (tu < 0 || tl < 0 || tf < 0 || sf < 0 || partOf[size_t(tu)] < 0 || partOf[size_t(tl)] < 0)
                continue;
            const float3 goal = targetNow[size_t(targetMap[P::Hips])].m_translation
                + (sourceNow[size_t(sf)].m_translation - sourceHipsNow) * r.frame * r.scale;
            const float3 a = targetNow[size_t(tu)].m_translation;
            const float3 b = targetNow[size_t(tl)].m_translation;
            const float3 c = targetNow[size_t(tf)].m_translation;
            const float upperLength = length(b - a);
            const float lowerLength = length(c - b);
            const float3 reach = goal - a;
            const float far = length(reach);
            if (upperLength < 1e-6f || lowerLength < 1e-6f || far < 1e-6f)
                continue;
            // (Out of reach: the leg straight towards it.)
            const float d = std::clamp(far, std::abs(upperLength - lowerLength) + 1e-5f, upperLength + lowerLength);
            const float3 n = reach / far;
            // (The knee's side: where it is now, off the line to the goal; straight legs bend forward.)
            float3 side = (b - a) - n * dot(b - a, n);
            if (length(side) < 1e-5f * upperLength)
                side = float3(0.f, 0.f, 1.f) - n * n.z;
            side = Unit(side);
            const float along = (upperLength * upperLength - lowerLength * lowerLength + d * d) / (2.f * d);
            const float out = std::sqrt(std::max(upperLength * upperLength - along * along, 0.f));
            const float3 knee = a + n * along + side * out;
            const float3x3 turnUpper = Arc(Unit(b - a), Unit(knee - a));
            const float3x3 turnLower = Arc(Unit((c - b) * turnUpper), Unit(a + n * d - knee));
            const size_t pu = size_t(partOf[size_t(tu)]);
            const size_t pl = size_t(partOf[size_t(tl)]);
            const float3x3 footTurn = TurnOf(targetNow[size_t(tf)]);
            wanted[pu] = wanted[pu] * turnUpper;
            wanted[pl] = wanted[pl] * turnUpper * turnLower;
            if (partOf[size_t(tf)] >= 0)
                wanted[size_t(partOf[size_t(tf)])] = footTurn;
            moved = true;
        }
        if (moved)
            build();
    }
}

// RayEngine - animation A5 (docs/plans/animation.md): humanoid body parts guessed from the bones'
// names of the common rigs, picked by hand in the sidecar, and clips played between humanoids of
// different rigs, standing poses and sizes.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "assets/Humanoid.h"
#include "assets/Skeleton.h"
#include "project/AssetMeta.h"
#include "scene/Animation.h"
#include "scene/SceneWorld.h"

#include <algorithm>
#include <cmath>
#include <map>

using namespace ray;
using namespace ray::test;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    enum class Scheme
    {
        Mixamo,     // "mixamorig:LeftForeArm", the hips the root
        Engine,     // "lowerarm_l", "thigh_l", a "root" above the pelvis, twist bones beside the arms
        Rigify,     // "DEF-forearm.L"; its middle line "DEF-spine.001" ... (not guessed: picked by hand)
    };

    struct Shape
    {
        float upperLeg = 0.5f;
        float lowerLeg = 0.45f;
        bool aPose = false;     // the arms hanging 45 degrees down (else straight out: a T)
    };

    // A humanoid skeleton facing +Z, its left along +X, standing turns all none (the bones' places
    // in their translations): hips, three spine bones, neck, head, both arms with three index joints,
    // both legs with toes.
    std::vector<Bone> MakeHumanoid(Scheme scheme, Shape shape = Shape())
    {
        std::vector<Bone> bones;
        std::map<std::string, int32_t> index;
        auto add = [&](const std::string& name, const std::string& parent, float3 offset) {
            Bone bone;
            bone.name = name;
            bone.parent = parent.empty() ? -1 : index.at(parent);
            bone.rest.translation = offset;
            index[name] = int32_t(bones.size());
            bones.push_back(bone);
        };
        auto name = [&](const char* mixamo, const char* engine, const char* rigify, bool left) {
            std::string n = scheme == Scheme::Mixamo ? mixamo : scheme == Scheme::Engine ? engine : rigify;
            if (scheme == Scheme::Mixamo)
                return "mixamorig:" + std::string(left ? "Left" : "Right") + n;
            if (scheme == Scheme::Engine)
                return n + (left ? "_l" : "_r");
            return "DEF-" + n + (left ? ".L" : ".R");
        };
        const float hipsHeight = 0.05f + shape.upperLeg + shape.lowerLeg;
        std::string hips, spine, chest, upper, neck, head;
        if (scheme == Scheme::Mixamo)
        {
            hips = "mixamorig:Hips", spine = "mixamorig:Spine", chest = "mixamorig:Spine1", upper = "mixamorig:Spine2";
            neck = "mixamorig:Neck", head = "mixamorig:Head";
            add(hips, "", float3(0.f, hipsHeight, 0.f));
        }
        else if (scheme == Scheme::Engine)
        {
            hips = "pelvis", spine = "spine_01", chest = "spine_02", upper = "spine_03", neck = "neck_01", head = "head";
            add("root", "", float3(0.f));
            add(hips, "root", float3(0.f, hipsHeight, 0.f));
        }
        else
        {
            hips = "DEF-spine", spine = "DEF-spine.001", chest = "DEF-spine.002", upper = "DEF-spine.003", neck = "DEF-spine.004";
            head = "DEF-spine.006";
            add("root", "", float3(0.f));
            add(hips, "root", float3(0.f, hipsHeight, 0.f));
        }
        add(spine, hips, float3(0.f, 0.1f, 0.f));
        add(chest, spine, float3(0.f, 0.15f, 0.f));
        add(upper, chest, float3(0.f, 0.15f, 0.f));
        add(neck, upper, float3(0.f, 0.15f, 0.f));
        add(head, neck, float3(0.f, 0.1f, 0.f));
        for (const bool left : { true, false })
        {
            const float side = left ? 1.f : -1.f;
            const float3 along = shape.aPose ? float3(side * 0.70710678f, -0.70710678f, 0.f) : float3(side, 0.f, 0.f);
            const std::string shoulder = name("Shoulder", "clavicle", "shoulder", left);
            const std::string arm = name("Arm", "upperarm", "upper_arm", left);
            const std::string forearm = name("ForeArm", "lowerarm", "forearm", left);
            const std::string hand = name("Hand", "hand", "hand", left);
            add(shoulder, upper, float3(side * 0.05f, 0.1f, 0.f));
            add(arm, shoulder, float3(side * 0.15f, 0.f, 0.f));
            std::string forearmParent = arm;
            float3 forearmOffset = along * 0.3f;
            if (scheme == Scheme::Rigify)
            {
                // (Rigify's twist bone between the upper arm and the forearm.)
                const std::string twist = arm.substr(0, arm.size() - 2) + (left ? ".L.001" : ".R.001");
                add(twist, arm, along * 0.15f);
                forearmParent = twist;
                forearmOffset = along * 0.15f;
            }
            if (scheme == Scheme::Engine)
                add(name("upperarm_twist_01", "upperarm_twist_01", "", left), arm, along * 0.15f);
            add(forearm, forearmParent, forearmOffset);
            add(hand, forearm, along * 0.25f);
            std::string previous = hand;
            for (int joint = 1; joint <= 3; ++joint)
            {
                std::string finger;
                if (scheme == Scheme::Mixamo)
                    finger = name(("HandIndex" + std::to_string(joint)).c_str(), "", "", left);
                else if (scheme == Scheme::Engine)
                    finger = name("", ("index_0" + std::to_string(joint)).c_str(), "", left);
                else
                    finger = std::string("DEF-f_index.0") + std::to_string(joint) + (left ? ".L" : ".R");
                add(finger, previous, along * (joint == 1 ? 0.08f : 0.03f));
                previous = finger;
            }
            const std::string thigh = name("UpLeg", "thigh", "thigh", left);
            const std::string shin = name("Leg", "calf", "shin", left);
            const std::string foot = name("Foot", "foot", "foot", left);
            const std::string toes = name("ToeBase", "ball", "toe", left);
            add(thigh, hips, float3(side * 0.1f, -0.05f, 0.f));
            add(shin, thigh, float3(0.f, -shape.upperLeg, 0.f));
            add(foot, shin, float3(0.f, -shape.lowerLeg, 0.f));
            add(toes, foot, float3(0.f, -0.05f, 0.12f));
        }
        return bones;
    }

    std::string BoneOf(const std::vector<Bone>& bones, const HumanoidMap& map, HumanPart part)
    {
        return map[part] >= 0 ? bones[size_t(map[part])].name : std::string("(none)");
    }

    float4 TurnAbout(float3 axis, float degrees)
    {
        const float half = degrees * 3.14159265f / 360.f;
        const float3 a = normalize(axis) * std::sin(half);
        return float4(a.x, a.y, a.z, std::cos(half));
    }

    float3 Where(const std::vector<Bone>& bones, const std::vector<BoneTransform>& pose, int32_t bone)
    {
        std::vector<affine3> boneToMesh;
        PoseToMesh(bones, pose, boneToMesh);
        return boneToMesh[size_t(bone)].m_translation;
    }

    // A transform's axes, unit length (its turn).
    float3x3 TurnOfRows(const affine3& m)
    {
        return float3x3(normalize(m.m_linear.row0), normalize(m.m_linear.row1), normalize(m.m_linear.row2));
    }

    bool Near(float3 a, float3 b, float tolerance = 1e-3f)
    {
        return length(a - b) <= tolerance;
    }

    // The same skeleton with every bone turned in its standing pose (as exported rigs are: each bone's
    // axes its own), standing in the same places; with `zUp`, its root turned so the file's up is +Z.
    std::vector<Bone> Twisted(std::vector<Bone> bones, bool zUp)
    {
        std::vector<BoneTransform> pose;
        RestPose(bones, pose);
        std::vector<affine3> at;
        PoseToMesh(bones, pose, at);
        std::vector<affine3> turned(bones.size());
        uint32_t seed = 12345;
        auto random = [&] {
            seed = seed * 1664525u + 1013904223u;
            return float(seed >> 8) / float(1u << 24) * 2.f - 1.f;
        };
        for (size_t b = 0; b < bones.size(); ++b)
        {
            BoneTransform turn;
            turn.rotation = TurnAbout(float3(random(), random(), random() + 0.01f), 170.f * random());
            affine3 global = BoneMatrix(turn);
            global.m_translation = at[b].m_translation;
            if (zUp)
                global = global * BoneMatrix({ float3(0.f), TurnAbout(float3(1.f, 0.f, 0.f), 90.f), float3(1.f) });
            turned[b] = global;
            const int32_t parent = bones[b].parent;
            bones[b].rest = MatrixToBone(parent >= 0 ? global * inverse(turned[size_t(parent)]) : global);
        }
        return bones;
    }

    // A bone turned by `turn` in its own axes (as a clip turns it).
    void Bend(std::vector<BoneTransform>& pose, int32_t bone, float4 turn)
    {
        affine3 extra = affine3::identity();
        extra.m_linear = BoneMatrix({ float3(0.f), turn, float3(1.f) }).m_linear;
        pose[size_t(bone)] = MatrixToBone(extra * BoneMatrix(pose[size_t(bone)]));
    }
}

TEST_CASE("Humanoid: body parts are guessed from the common rigs' bone names")
{
    const std::vector<Bone> mixamo = MakeHumanoid(Scheme::Mixamo);
    const HumanoidMap m = GuessHumanoid(mixamo);
    CHECK(m.IsHumanoid());
    CHECK(BoneOf(mixamo, m, HumanPart::Hips) == "mixamorig:Hips");
    CHECK(BoneOf(mixamo, m, HumanPart::Spine) == "mixamorig:Spine");
    CHECK(BoneOf(mixamo, m, HumanPart::Chest) == "mixamorig:Spine1");
    CHECK(BoneOf(mixamo, m, HumanPart::UpperChest) == "mixamorig:Spine2");
    CHECK(BoneOf(mixamo, m, HumanPart::Neck) == "mixamorig:Neck");
    CHECK(BoneOf(mixamo, m, HumanPart::LeftUpperArm) == "mixamorig:LeftArm");
    CHECK(BoneOf(mixamo, m, HumanPart::LeftLowerArm) == "mixamorig:LeftForeArm");
    CHECK(BoneOf(mixamo, m, HumanPart::RightHand) == "mixamorig:RightHand");
    CHECK(BoneOf(mixamo, m, HumanPart::LeftUpperLeg) == "mixamorig:LeftUpLeg");
    CHECK(BoneOf(mixamo, m, HumanPart::LeftLowerLeg) == "mixamorig:LeftLeg");
    CHECK(BoneOf(mixamo, m, HumanPart::RightToes) == "mixamorig:RightToeBase");
    CHECK(BoneOf(mixamo, m, HumanPart::LeftIndex2) == "mixamorig:LeftHandIndex2");
    CHECK(m[HumanPart::LeftThumb1] < 0);

    const std::vector<Bone> engine = MakeHumanoid(Scheme::Engine);
    const HumanoidMap e = GuessHumanoid(engine);
    CHECK(e.IsHumanoid());
    CHECK(BoneOf(engine, e, HumanPart::Hips) == "pelvis");
    CHECK(BoneOf(engine, e, HumanPart::Spine) == "spine_01");
    CHECK(BoneOf(engine, e, HumanPart::UpperChest) == "spine_03");
    CHECK(BoneOf(engine, e, HumanPart::Neck) == "neck_01");
    CHECK(BoneOf(engine, e, HumanPart::LeftShoulder) == "clavicle_l");
    CHECK(BoneOf(engine, e, HumanPart::LeftUpperArm) == "upperarm_l");   // (not its twist bone)
    CHECK(BoneOf(engine, e, HumanPart::RightLowerLeg) == "calf_r");
    CHECK(BoneOf(engine, e, HumanPart::LeftToes) == "ball_l");
    CHECK(BoneOf(engine, e, HumanPart::RightIndex3) == "index_03_r");

    // Rigify's limbs are guessed; its middle line ("DEF-spine.004") isn't, so it isn't a humanoid
    // until those are picked by hand; then the spine between them is found.
    const std::vector<Bone> rigify = MakeHumanoid(Scheme::Rigify);
    const HumanoidMap r = GuessHumanoid(rigify);
    CHECK_FALSE(r.IsHumanoid());
    CHECK(r.MissingRequired() == "Hips, Spine, Head");
    CHECK(BoneOf(rigify, r, HumanPart::LeftUpperArm) == "DEF-upper_arm.L");   // (not its twist, .L.001)
    CHECK(BoneOf(rigify, r, HumanPart::LeftLowerArm) == "DEF-forearm.L");
    CHECK(BoneOf(rigify, r, HumanPart::RightUpperLeg) == "DEF-thigh.R");
    CHECK(BoneOf(rigify, r, HumanPart::LeftIndex1) == "DEF-f_index.01.L");
    std::vector<std::string> unknown;
    const HumanoidMap picked = ApplyHumanoidChoices(rigify,
        { { "Hips", "DEF-spine" }, { "Neck", "DEF-spine.004" }, { "Head", "DEF-spine.006" }, { "LeftThumb1", "nothing.L" } }, &unknown);
    CHECK(picked.IsHumanoid());
    CHECK(BoneOf(rigify, picked, HumanPart::Spine) == "DEF-spine.001");
    CHECK(BoneOf(rigify, picked, HumanPart::Chest) == "DEF-spine.002");
    CHECK(BoneOf(rigify, picked, HumanPart::UpperChest) == "DEF-spine.003");
    REQUIRE(unknown.size() == 1);
    CHECK(unknown[0] == "nothing.L");
    // None, picked by hand, takes a guessed part away.
    const HumanoidMap without = ApplyHumanoidChoices(mixamo, { { "LeftToes", "" } });
    CHECK(without[HumanPart::LeftToes] < 0);
    CHECK(without.IsHumanoid());

    // Parts by key and label.
    CHECK(std::string(HumanPartKey(HumanPart::LeftUpperArm)) == "LeftUpperArm");
    CHECK(HumanPartLabel(HumanPart::LeftUpperArm) == "Left Upper Arm");
    CHECK(HumanPartLabel(HumanPart::RightIndex2) == "Right Index 2");
    CHECK(HumanPartFromKey("RightFoot") == HumanPart::RightFoot);
    CHECK(HumanPartFromKey("Tail") == HumanPart::Count);
}

TEST_CASE("Humanoid: a sidecar keeps the parts picked by hand beside its other fields")
{
    TempFolder folder;
    const fs::path meta = folder / "Hero.fbx.meta";
    WriteFile(meta, R"({ "guid": "0123456789abcdef0123456789abcdef", "clips": { "Run": "0123456789abcdef0123456789abcdee" } })");
    MetaHumanoid choices;
    choices.parts["Head"] = "DEF-spine.006";
    choices.parts["LeftToes"] = "";
    bool changed = false;
    std::string error;
    REQUIRE(WriteMetaHumanoid(meta, choices, changed, error));
    CHECK(changed);
    MetaHumanoid back;
    REQUIRE(ReadMetaHumanoid(meta, back, error));
    CHECK(back == choices);
    MetaClips clips;
    REQUIRE(ReadMetaClips(meta, clips, error));
    CHECK(clips.clips.size() == 1);   // (the rest kept)
    REQUIRE(WriteMetaHumanoid(meta, choices, changed, error));
    CHECK_FALSE(changed);
    // None picked: the field goes.
    REQUIRE(WriteMetaHumanoid(meta, MetaHumanoid(), changed, error));
    std::string text;
    REQUIRE(ReadTextFile(meta, text));
    CHECK(text.find("humanoid") == std::string::npos);
}

TEST_CASE("Humanoid: a pose played on the same rig through its parts is the same pose")
{
    const std::vector<Bone> bones = MakeHumanoid(Scheme::Engine);
    const HumanoidMap map = GuessHumanoid(bones);
    std::vector<BoneTransform> pose;
    RestPose(bones, pose);
    pose[size_t(map[HumanPart::LeftUpperArm])].rotation = TurnAbout(float3(0.f, 0.f, 1.f), -60.f);
    pose[size_t(map[HumanPart::LeftLowerArm])].rotation = TurnAbout(float3(0.f, 1.f, 0.f), 45.f);
    pose[size_t(map[HumanPart::RightUpperLeg])].rotation = TurnAbout(float3(1.f, 0.f, 0.f), -30.f);
    pose[size_t(map[HumanPart::RightLowerLeg])].rotation = TurnAbout(float3(1.f, 0.f, 0.f), 50.f);
    pose[size_t(map[HumanPart::Spine])].rotation = TurnAbout(float3(0.f, 1.f, 0.f), 20.f);
    pose[size_t(map[HumanPart::Hips])].translation += float3(0.f, -0.1f, 0.3f);
    const Retargeting r = MakeRetargeting(bones, map, bones, map);
    REQUIRE(r.valid);
    CHECK(r.scale == doctest::Approx(1.f));
    for (const bool feet : { false, true })
    {
        std::vector<BoneTransform> out;
        RetargetPose(r, bones, map, bones, map, pose, out, feet);
        std::vector<affine3> want, got;
        PoseToMesh(bones, pose, want);
        PoseToMesh(bones, out, got);
        for (size_t b = 0; b < bones.size(); ++b)
        {
            INFO(bones[b].name, " feet ", feet);
            CHECK(Near(got[b].m_translation, want[b].m_translation));
        }
    }
    CHECK(SameRig(bones, map, bones, map));
}

TEST_CASE("Humanoid: a clip made on an A-posed rig plays on a T-posed one with the arms as the clip has them")
{
    const std::vector<Bone> source = MakeHumanoid(Scheme::Mixamo, { 0.5f, 0.45f, true });
    const std::vector<Bone> target = MakeHumanoid(Scheme::Engine, { 0.5f, 0.45f, false });
    const HumanoidMap s = GuessHumanoid(source);
    const HumanoidMap t = GuessHumanoid(target);
    CHECK_FALSE(SameRig(target, t, source, s));
    // (Named the same, any size: the same rig, played by names as made.)
    const std::vector<Bone> big = MakeHumanoid(Scheme::Mixamo, { 1.f, 0.9f, false });
    CHECK(SameRig(big, GuessHumanoid(big), source, s));
    const Retargeting r = MakeRetargeting(target, t, source, s);
    REQUIRE(r.valid);
    auto direction = [](const std::vector<Bone>& bones, const std::vector<BoneTransform>& pose, int32_t from, int32_t to) {
        return normalize(Where(bones, pose, to) - Where(bones, pose, from));
    };
    // The source standing (arms 45 degrees down): the target's arms go down too.
    std::vector<BoneTransform> sourcePose, out;
    RestPose(source, sourcePose);
    RetargetPose(r, target, t, source, s, sourcePose, out);
    CHECK(Near(direction(target, out, t[HumanPart::LeftUpperArm], t[HumanPart::LeftLowerArm]),
        direction(source, sourcePose, s[HumanPart::LeftUpperArm], s[HumanPart::LeftLowerArm])));
    CHECK(Near(direction(target, out, t[HumanPart::RightLowerArm], t[HumanPart::RightHand]),
        direction(source, sourcePose, s[HumanPart::RightLowerArm], s[HumanPart::RightHand])));
    // The source raising its left arm straight up: the target's too.
    sourcePose[size_t(s[HumanPart::LeftUpperArm])].rotation = TurnAbout(float3(0.f, 0.f, 1.f), 135.f);
    RetargetPose(r, target, t, source, s, sourcePose, out);
    const float3 up = direction(target, out, t[HumanPart::LeftUpperArm], t[HumanPart::LeftLowerArm]);
    CHECK(Near(up, direction(source, sourcePose, s[HumanPart::LeftUpperArm], s[HumanPart::LeftLowerArm])));
    CHECK(up.y == doctest::Approx(1.f).epsilon(0.001));
    // (Bones that aren't parts, the twist bones, keep their standing pose.)
    const int twist = FindBone(target, "upperarm_twist_01_l");
    REQUIRE(twist >= 0);
    CHECK(out[size_t(twist)].rotation.w == doctest::Approx(1.f));
}

TEST_CASE("Humanoid: a taller rig's clip moves a shorter one's hips as far as its legs allow and keeps its feet where the clip puts them")
{
    // The source's legs twice as long; the target's shins shorter than its thighs.
    const std::vector<Bone> source = MakeHumanoid(Scheme::Mixamo, { 1.f, 0.9f, false });
    const std::vector<Bone> target = MakeHumanoid(Scheme::Engine, { 0.55f, 0.4f, false });
    const HumanoidMap s = GuessHumanoid(source);
    const HumanoidMap t = GuessHumanoid(target);
    const Retargeting r = MakeRetargeting(target, t, source, s);
    REQUIRE(r.valid);
    CHECK(r.scale == doctest::Approx(0.5f));
    // A stride: the hips a metre forward and lower, the left leg forward, the right back, knees bent.
    std::vector<BoneTransform> pose, out;
    RestPose(source, pose);
    pose[size_t(s[HumanPart::Hips])].translation += float3(0.f, -0.2f, 1.f);
    pose[size_t(s[HumanPart::LeftUpperLeg])].rotation = TurnAbout(float3(1.f, 0.f, 0.f), -35.f);
    pose[size_t(s[HumanPart::LeftLowerLeg])].rotation = TurnAbout(float3(1.f, 0.f, 0.f), 30.f);
    pose[size_t(s[HumanPart::RightUpperLeg])].rotation = TurnAbout(float3(1.f, 0.f, 0.f), 25.f);
    pose[size_t(s[HumanPart::RightLowerLeg])].rotation = TurnAbout(float3(1.f, 0.f, 0.f), 10.f);
    RetargetPose(r, target, t, source, s, pose, out);
    const float3 hips = Where(target, out, t[HumanPart::Hips]);
    const float3 standing = Where(target, std::vector<BoneTransform>(), t[HumanPart::Hips]);
    CHECK(Near(hips - standing, float3(0.f, -0.1f, 0.5f)));
    const float3 sourceHips = Where(source, pose, s[HumanPart::Hips]);
    for (const auto [foot, knee] : { std::pair{ HumanPart::LeftFoot, HumanPart::LeftLowerLeg }, std::pair{ HumanPart::RightFoot, HumanPart::RightLowerLeg } })
    {
        const float3 want = hips + (Where(source, pose, s[foot]) - sourceHips) * 0.5f;
        CHECK(Near(Where(target, out, t[foot]), want));
        // (Bent the way the knee bends: forward of the line from hip to foot.)
        const float3 hip = Where(target, out, t[foot == HumanPart::LeftFoot ? HumanPart::LeftUpperLeg : HumanPart::RightUpperLeg]);
        const float3 k = Where(target, out, t[knee]);
        const float3 line = normalize(Where(target, out, t[foot]) - hip);
        const float3 off = (k - hip) - line * dot(k - hip, line);
        CHECK(off.z > 0.f);
    }
    // Without the feet put in place, they land where the turns alone take them: elsewhere here.
    std::vector<BoneTransform> loose;
    RetargetPose(r, target, t, source, s, pose, loose, false);
    const float3 want = hips + (Where(source, pose, s[HumanPart::LeftFoot]) - sourceHips) * 0.5f;
    CHECK_FALSE(Near(Where(target, loose, t[HumanPart::LeftFoot]), want));
}

TEST_CASE("Humanoid: the Animator plays another rig's clip on a humanoid through its parts")
{
    const std::vector<Bone> source = MakeHumanoid(Scheme::Mixamo, { 1.f, 0.9f, true });
    const std::vector<Bone> target = MakeHumanoid(Scheme::Engine);
    const HumanoidMap s = GuessHumanoid(source);
    const HumanoidMap t = GuessHumanoid(target);
    // A clip of one frame: the source's left arm straight up.
    AnimationClip clip;
    clip.name = "ArmUp";
    clip.frameCount = 1;
    RestPose(source, clip.frames);
    clip.frames[size_t(s[HumanPart::LeftUpperArm])].rotation = TurnAbout(float3(0.f, 0.f, 1.f), 135.f);
    const std::string clipGuid = Guid::Generate().ToString();
    const Guid meshGuid = Guid::Generate();
    AnimationSources sources;
    sources.clip = [&](const std::string& guid) -> ClipSource {
        return guid == clipGuid ? ClipSource{ &clip, &source, "ArmUp.fbx", &s } : ClipSource{};
    };
    sources.skeleton = [&](const Guid& mesh) -> const std::vector<Bone>* { return mesh == meshGuid ? &target : nullptr; };
    sources.humanoid = [&](const Guid& mesh) -> const HumanoidMap* { return mesh == meshGuid ? &t : nullptr; };

    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ meshGuid });
    Animator animator;
    animator.clip = clipGuid;
    animator.mode = Animator::Mode::HoldPose;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    AnimationSystem system;
    system.Update(world, 0.f, AnimationSystem::Mode::Editing, sources);
    REQUIRE(body.has<SkinPose>());
    const std::vector<affine3>& now = body.get<SkinPose>().boneToMesh;
    const float3 arm = normalize(now[size_t(t[HumanPart::LeftLowerArm])].m_translation - now[size_t(t[HumanPart::LeftUpperArm])].m_translation);
    CHECK(arm.y == doctest::Approx(1.f).epsilon(0.001));
    // The right arm hangs as the source's does (45 degrees down), though the target stands in a T.
    const float3 right = normalize(now[size_t(t[HumanPart::RightLowerArm])].m_translation - now[size_t(t[HumanPart::RightUpperArm])].m_translation);
    CHECK(right.y == doctest::Approx(-0.70710678f).epsilon(0.001));
    const std::vector<std::string> messages = system.TakeMessages();
    REQUIRE(messages.size() == 1);   // (which way it plays, said once)
    CHECK(messages[0].find("through their humanoid body parts") != std::string::npos);
}

TEST_CASE("Humanoid: rigs whose bones have axes of their own, and files with Z up, retarget as well")
{
    // The same rig, its bones' axes all different: through the parts, the very same pose.
    const std::vector<Bone> twisted = Twisted(MakeHumanoid(Scheme::Mixamo), false);
    const HumanoidMap map = GuessHumanoid(twisted);
    REQUIRE(map.IsHumanoid());
    std::vector<BoneTransform> pose, out;
    RestPose(twisted, pose);
    Bend(pose, map[HumanPart::LeftUpperArm], TurnAbout(float3(0.3f, 1.f, 0.2f), 70.f));
    Bend(pose, map[HumanPart::RightLowerArm], TurnAbout(float3(1.f, 0.f, 0.5f), 40.f));
    Bend(pose, map[HumanPart::LeftUpperLeg], TurnAbout(float3(1.f, 0.2f, 0.f), 35.f));
    Bend(pose, map[HumanPart::LeftLowerLeg], TurnAbout(float3(0.f, 0.f, 1.f), 25.f));
    Bend(pose, map[HumanPart::Chest], TurnAbout(float3(0.f, 1.f, 1.f), 15.f));
    {
        const Retargeting r = MakeRetargeting(twisted, map, twisted, map);
        REQUIRE(r.valid);
        CHECK(r.frameDegrees == doctest::Approx(0.f).epsilon(0.01));
        RetargetPose(r, twisted, map, twisted, map, pose, out);
        std::vector<affine3> want, got;
        PoseToMesh(twisted, pose, want);
        PoseToMesh(twisted, out, got);
        for (size_t b = 0; b < twisted.size(); ++b)
        {
            INFO(twisted[b].name);
            CHECK(Near(got[b].m_translation, want[b].m_translation));
        }
    }
    // The same clip made on a copy exported with Z up (and its own bone axes), played on a plain rig
    // with Y up: every bone where the plain rig's own clip puts it.
    const std::vector<Bone> plain = MakeHumanoid(Scheme::Engine);
    const HumanoidMap plainMap = GuessHumanoid(plain);
    const std::vector<Bone> zUp = Twisted(MakeHumanoid(Scheme::Mixamo), true);
    const HumanoidMap zUpMap = GuessHumanoid(zUp);
    const Retargeting r = MakeRetargeting(plain, plainMap, zUp, zUpMap);
    REQUIRE(r.valid);
    CHECK(r.frameDegrees == doctest::Approx(90.f).epsilon(0.01));
    CHECK(r.scale == doctest::Approx(1.f));
    // (The clip in each file's own terms: the same bends in the mesh's space.)
    std::vector<BoneTransform> zPose, plainPose;
    RestPose(zUp, zPose);
    RestPose(plain, plainPose);
    std::vector<affine3> zRest;
    PoseToMesh(zUp, zPose, zRest);
    auto bendBoth = [&](HumanPart part, float3 axisYUp, float degrees) {
        // Bend each in mesh space: a turn about a mesh-space axis, written in the bone's own axes.
        auto bendMesh = [&](const std::vector<Bone>& bones, std::vector<BoneTransform>& p, int32_t bone, float3 meshAxis) {
            std::vector<affine3> now;
            PoseToMesh(bones, p, now);
            const float3x3 axes = TurnOfRows(now[size_t(bone)]);
            const float3 local = meshAxis * transpose(axes);
            Bend(p, bone, TurnAbout(local, degrees));
        };
        bendMesh(plain, plainPose, plainMap[part], axisYUp);
        bendMesh(zUp, zPose, zUpMap[part], float3(axisYUp.x, -axisYUp.z, axisYUp.y));   // (Y up becomes Z up)
    };
    bendBoth(HumanPart::LeftUpperArm, float3(0.f, 0.f, 1.f), 120.f);
    bendBoth(HumanPart::RightUpperLeg, float3(1.f, 0.f, 0.f), -40.f);
    bendBoth(HumanPart::RightLowerLeg, float3(1.f, 0.f, 0.f), 60.f);
    bendBoth(HumanPart::Spine, float3(0.f, 1.f, 0.f), 30.f);
    RetargetPose(r, plain, plainMap, zUp, zUpMap, zPose, out);
    std::vector<affine3> want, got;
    PoseToMesh(plain, plainPose, want);
    PoseToMesh(plain, out, got);
    for (size_t p = 0; p < kHumanParts; ++p)
    {
        const int32_t b = plainMap.bone[p];
        if (b < 0)
            continue;
        INFO(plain[size_t(b)].name);
        CHECK(Near(got[size_t(b)].m_translation, want[size_t(b)].m_translation));
    }
}

TEST_CASE("Animator layers: a layer plays over the base on its mask's bones, by its weight (animation A6)")
{
    const std::vector<Bone> bones = MakeHumanoid(Scheme::Mixamo);
    const HumanoidMap map = GuessHumanoid(bones);
    // Masks: the upper body is the spine up (arms, head), the lower body the hips and legs.
    const std::vector<float> upper = MaskWeights(bones, map, 1u, "");
    const std::vector<float> lower = MaskWeights(bones, map, 2u, "");
    const std::vector<float> leftArm = MaskWeights(bones, map, 8u, "");
    const std::vector<float> byBone = MaskWeights(bones, map, 0u, "mixamorig:Neck");
    for (const HumanPart part : { HumanPart::Spine, HumanPart::Head, HumanPart::LeftHand, HumanPart::RightIndex2 })
    {
        CHECK(upper[size_t(map[part])] == 1.f);
        CHECK(lower[size_t(map[part])] == 0.f);
    }
    for (const HumanPart part : { HumanPart::Hips, HumanPart::LeftFoot, HumanPart::RightToes })
    {
        CHECK(upper[size_t(map[part])] == 0.f);
        CHECK(lower[size_t(map[part])] == 1.f);
    }
    CHECK(leftArm[size_t(map[HumanPart::LeftIndex3])] == 1.f);
    CHECK(leftArm[size_t(map[HumanPart::RightHand])] == 0.f);
    CHECK(leftArm[size_t(map[HumanPart::Head])] == 0.f);
    CHECK(byBone[size_t(map[HumanPart::Head])] == 1.f);
    CHECK(byBone[size_t(map[HumanPart::Chest])] == 0.f);
    const std::vector<float> all = MaskWeights(bones, map, 0u, "");
    CHECK(std::count(all.begin(), all.end(), 1.f) == std::ptrdiff_t(bones.size()));

    // The base bends the left leg; layer 1 raises the left arm, masked to the upper body.
    auto clipOf = [&](HumanPart part, float3 axis, float degrees) {
        AnimationClip clip;
        clip.frameCount = 1;
        RestPose(bones, clip.frames);
        clip.frames[size_t(map[part])].rotation = TurnAbout(axis, degrees);
        return clip;
    };
    AnimationClip legs = clipOf(HumanPart::LeftUpperLeg, float3(1.f, 0.f, 0.f), -60.f);
    AnimationClip arm = clipOf(HumanPart::LeftUpperArm, float3(0.f, 0.f, 1.f), 90.f);
    arm.frames[size_t(map[HumanPart::LeftUpperLeg])].rotation = TurnAbout(float3(1.f, 0.f, 0.f), 60.f);   // (the other way: masked out)
    legs.name = "Legs";
    arm.name = "Arm";
    const std::string legsGuid = Guid::Generate().ToString(), armGuid = Guid::Generate().ToString();
    const Guid meshGuid = Guid::Generate();
    AnimationSources sources;
    sources.clip = [&](const std::string& guid) -> ClipSource {
        if (guid == legsGuid)
            return { &legs, &bones, "Legs.fbx", &map };
        if (guid == armGuid)
            return { &arm, &bones, "Arm.fbx", &map };
        return {};
    };
    sources.skeleton = [&](const Guid& mesh) -> const std::vector<Bone>* { return mesh == meshGuid ? &bones : nullptr; };
    sources.humanoid = [&](const Guid& mesh) -> const HumanoidMap* { return mesh == meshGuid ? &map : nullptr; };
    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ meshGuid });
    Animator animator;
    animator.clip = legsGuid;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    AnimationSystem system;
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    {
        AnimatorPlayback& playback = body.get_mut<AnimatorPlayback>();
        playback.layers.resize(1);
        AnimatorLayer& layer = playback.layers[0];
        layer.clips = { { armGuid, 0.f } };
        layer.weight = 1.f;
        layer.targetWeight = 1.f;
        layer.maskParts = 1u;
        ++layer.change;
    }
    auto armDirection = [&] {
        const std::vector<affine3>& now = body.get<SkinPose>().boneToMesh;
        return normalize(now[size_t(map[HumanPart::LeftLowerArm])].m_translation - now[size_t(map[HumanPart::LeftUpperArm])].m_translation);
    };
    auto legDirection = [&] {
        const std::vector<affine3>& now = body.get<SkinPose>().boneToMesh;
        return normalize(now[size_t(map[HumanPart::LeftLowerLeg])].m_translation - now[size_t(map[HumanPart::LeftUpperLeg])].m_translation);
    };
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    CHECK(armDirection().y == doctest::Approx(1.f).epsilon(0.001));        // (the layer's arm)
    CHECK(legDirection().z == doctest::Approx(std::sin(60.f * 3.14159265f / 180.f)).epsilon(0.001));   // (the base's leg, forward)
    // Half its weight: the arm half way up.
    body.get_mut<AnimatorPlayback>().layers[0].weight = 0.5f;
    body.get_mut<AnimatorPlayback>().layers[0].targetWeight = 0.5f;
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    CHECK(armDirection().y == doctest::Approx(std::sin(45.f * 3.14159265f / 180.f)).epsilon(0.001));
    // Let go over a second: half way through, a quarter.
    body.get_mut<AnimatorPlayback>().layers[0].targetWeight = 0.f;
    body.get_mut<AnimatorPlayback>().layers[0].weightRate = 1.f;
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().layers[0].weight == doctest::Approx(0.25f));
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().layers[0].weight == doctest::Approx(0.f));
    CHECK(armDirection().y == doctest::Approx(0.f).epsilon(0.001));        // (the base's arm: straight out)
}

TEST_CASE("Root motion: a clip's travel moves the object, or is reported, and the pose plays in place (animation A6c)")
{
    const std::vector<Bone> bones = MakeHumanoid(Scheme::Mixamo);
    const HumanoidMap map = GuessHumanoid(bones);
    const size_t hips = size_t(map[HumanPart::Hips]);
    // A second of walking a metre forward (+Z) and, in `turning`, a quarter turn to the left too.
    auto makeClip = [&](bool turning) {
        AnimationClip clip;
        clip.name = turning ? "Turn" : "Walk";
        clip.frameRate = 10.f;
        clip.frameCount = 11;
        for (uint32_t f = 0; f < clip.frameCount; ++f)
        {
            std::vector<BoneTransform> pose;
            RestPose(bones, pose);
            pose[hips].translation += float3(0.f, 0.f, 0.1f * float(f));
            if (turning)
                pose[hips].rotation = TurnAbout(float3(0.f, 1.f, 0.f), 9.f * float(f));
            clip.frames.insert(clip.frames.end(), pose.begin(), pose.end());
        }
        return clip;
    };
    const AnimationClip walk = makeClip(false), turn = makeClip(true);
    const std::string walkGuid = Guid::Generate().ToString(), turnGuid = Guid::Generate().ToString();
    const Guid meshGuid = Guid::Generate();
    AnimationSources sources;
    sources.clip = [&](const std::string& guid) -> ClipSource {
        if (guid == walkGuid)
            return { &walk, &bones, "Walk.fbx", &map };
        if (guid == turnGuid)
            return { &turn, &bones, "Turn.fbx", &map };
        return {};
    };
    sources.skeleton = [&](const Guid& mesh) -> const std::vector<Bone>* { return mesh == meshGuid ? &bones : nullptr; };
    sources.humanoid = [&](const Guid& mesh) -> const HumanoidMap* { return mesh == meshGuid ? &map : nullptr; };

    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ meshGuid });
    Animator animator;
    animator.clip = walkGuid;
    animator.rootMotion = Animator::RootMotion::MoveObject;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    AnimationSystem system;
    const float standing = Where(bones, std::vector<BoneTransform>(), int32_t(hips)).z;
    auto hipsZ = [&] { return body.get<SkinPose>().boneToMesh[hips].m_translation.z; };

    // Move the Object: half a second, half a metre forward; the hips stay over where they started.
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().rootMove.z == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(hipsZ() == doctest::Approx(standing).epsilon(0.001));
    ApplyRootMotion(world, nullptr);
    CHECK(body.get<Transform>().position.z == doctest::Approx(0.5f).epsilon(0.01));
    // Round the end of the loop: 0.5 to 1.2 s is 0.7 m on (to the end, then from the start).
    system.Update(world, 0.7f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().rootMove.z == doctest::Approx(0.7f).epsilon(0.01));

    // Report Only: nothing moves; the travel is there for game code.
    animator.rootMotion = Animator::RootMotion::ReportOnly;
    body.set<Animator>(animator);
    const float before = body.get<Transform>().position.z;
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    ApplyRootMotion(world, nullptr);
    CHECK(body.get<AnimatorPlayback>().rootMove.z == doctest::Approx(0.25f).epsilon(0.01));
    CHECK(body.get<Transform>().position.z == doctest::Approx(before));

    // Through a Character: the travel goes to it, not the Transform.
    animator.rootMotion = Animator::RootMotion::MoveObject;
    body.set<Animator>(animator);
    body.set<Character>(Character{});
    float3 given(0.f);
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    ApplyRootMotion(world, [&](flecs::entity, const float3& distance) {
        given = distance;
        return true;
    });
    CHECK(given.z == doctest::Approx(0.25f).epsilon(0.01));
    CHECK(body.get<Transform>().position.z == doctest::Approx(before));
    body.remove<Character>();

    // Turning: a quarter turn over the clip; half way, the object has turned an eighth (to its left,
    // +Z towards +X) and the pose faces as it started.
    animator.clip = turnGuid;
    body.set<Animator>(animator);
    body.set<Transform>(Transform{});
    system.Reset(world);
    world.UpdateTransforms();
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().rootTurn == doctest::Approx(45.f).epsilon(0.01));
    ApplyRootMotion(world, nullptr);
    const Transform turned = body.get<Transform>();
    const float3 facing = float3(0.f, 0.f, 1.f)
        * BoneMatrix({ float3(0.f), float4(turned.rotation.x, turned.rotation.y, turned.rotation.z, turned.rotation.w), float3(1.f) }).m_linear;
    CHECK(facing.x == doctest::Approx(0.70710678f).epsilon(0.01));
    const RootPlace place = RootPlaceOf(bones, map, [&] {
        std::vector<BoneTransform> pose(bones.size());
        std::vector<affine3> now = body.get<SkinPose>().boneToMesh;
        for (size_t b = 0; b < bones.size(); ++b)
            pose[b] = MatrixToBone(bones[b].parent >= 0 ? now[b] * inverse(now[size_t(bones[b].parent)]) : now[b]);
        return pose;
    }());
    CHECK(std::abs(place.yaw) < 0.01f);

    // While editing, it plays in place and moves nothing.
    system.Reset(world);
    animator.clip = walkGuid;
    animator.animateInEditor = true;
    body.set<Animator>(animator);
    body.set<Transform>(Transform{});
    system.Update(world, 0.5f, AnimationSystem::Mode::Editing, sources);
    CHECK(hipsZ() == doctest::Approx(standing).epsilon(0.001));
    CHECK(body.get<Transform>().position.z == doctest::Approx(0.f));
}

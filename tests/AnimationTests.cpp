// RayEngine - animation A1 (docs/plans/animation.md): skeletons, skins and clips imported from glTF
// and FBX, kept in the mesh cache and the sidecar, and the pose math the skinning will use. The FBX
// files are ufbx's own test files (skinned and animated in 3ds Max and Maya), checked against ufbx's
// own evaluation of the same moment.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "assets/Skeleton.h"
#include "project/AssetMeta.h"

#include <ufbx.h>

#include <cmath>

using namespace ray;
using namespace ray::test;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    const fs::path kSource = RAY_SOURCE_DIR;

    std::string Base64(const std::string& bytes)
    {
        static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        for (size_t i = 0; i < bytes.size(); i += 3)
        {
            uint32_t n = uint32_t(uint8_t(bytes[i])) << 16;
            if (i + 1 < bytes.size()) n |= uint32_t(uint8_t(bytes[i + 1])) << 8;
            if (i + 2 < bytes.size()) n |= uint32_t(uint8_t(bytes[i + 2]));
            out += table[(n >> 18) & 63];
            out += table[(n >> 12) & 63];
            out += i + 1 < bytes.size() ? table[(n >> 6) & 63] : '=';
            out += i + 2 < bytes.size() ? table[n & 63] : '=';
        }
        return out;
    }

    template <typename T> void Append(std::string& bytes, const T* values, size_t count)
    {
        bytes.append(reinterpret_cast<const char*>(values), count * sizeof(T));
    }

    // A two-bone arm: Hips at the origin, Spine a metre up; a triangle whose corners follow Hips,
    // both halves, and Spine; "Wave" turns Spine 90 degrees about Z over a second. The mesh's node
    // stands 5 m along X, which glTF ignores for a skinned mesh. With `meshes` false: the bones and
    // the animation only (a file of animations).
    std::string ArmGltf(bool meshes)
    {
        std::string bytes;
        const float positions[9] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
        const uint8_t joints[12] = { 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0 };
        const float weights[12] = { 1, 0, 0, 0, 0.5f, 0.5f, 0, 0, 2, 0, 0, 0 };   // (the last not summing to 1: made to)
        const float binds[32] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
            1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1 };
        const float times[2] = { 0, 1 };
        const float turns[8] = { 0, 0, 0, 1, 0, 0, 0.70710678f, 0.70710678f };
        Append(bytes, positions, 9);   // 0
        Append(bytes, joints, 12);     // 36
        Append(bytes, weights, 12);    // 48
        Append(bytes, binds, 32);      // 96
        Append(bytes, times, 2);       // 224
        Append(bytes, turns, 8);       // 232
        const std::string buffer = R"("buffers": [ { "byteLength": 264, "uri": "data:application/octet-stream;base64,)" + Base64(bytes) + R"(" } ])";
        const std::string views = R"("bufferViews": [ { "buffer": 0, "byteOffset": 0, "byteLength": 36 }, { "buffer": 0, "byteOffset": 36, "byteLength": 12 },
            { "buffer": 0, "byteOffset": 48, "byteLength": 48 }, { "buffer": 0, "byteOffset": 96, "byteLength": 128 },
            { "buffer": 0, "byteOffset": 224, "byteLength": 8 }, { "buffer": 0, "byteOffset": 232, "byteLength": 32 } ])";
        const std::string accessors = R"("accessors": [ { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0] },
            { "bufferView": 1, "componentType": 5121, "count": 3, "type": "VEC4" }, { "bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC4" },
            { "bufferView": 3, "componentType": 5126, "count": 2, "type": "MAT4" }, { "bufferView": 4, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1] },
            { "bufferView": 5, "componentType": 5126, "count": 2, "type": "VEC4" } ])";
        const std::string animation = R"("animations": [ { "name": "Wave", "samplers": [ { "input": 4, "output": 5 } ],
            "channels": [ { "sampler": 0, "target": { "node": 2, "path": "rotation" } } ] } ])";
        if (!meshes)
            return R"({ "asset": { "version": "2.0" }, "scene": 0, "scenes": [ { "nodes": [ 1 ] } ],
                "nodes": [ { "name": "Unused" }, { "name": "Hips", "children": [ 2 ] }, { "name": "Spine", "translation": [0, 1, 0] } ],
                )" + animation + ",\n" + accessors + ",\n" + views + ",\n" + buffer + "}";
        return R"({ "asset": { "version": "2.0" }, "scene": 0, "scenes": [ { "nodes": [ 0 ] } ],
            "nodes": [ { "name": "Armature", "children": [ 1, 3 ] }, { "name": "Hips", "children": [ 2 ] }, { "name": "Spine", "translation": [0, 1, 0] },
                { "name": "Body", "mesh": 0, "skin": 0, "translation": [5, 0, 0] } ],
            "skins": [ { "joints": [ 1, 2 ], "inverseBindMatrices": 3 } ],
            "meshes": [ { "primitives": [ { "attributes": { "POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2 } } ] } ],
            )" + animation + ",\n" + accessors + ",\n" + views + ",\n" + buffer + "}";
    }

    MeshData Import(const fs::path& path)
    {
        MeshData mesh;
        std::string error;
        std::vector<std::string> warnings;
        INFO("importing ", path.generic_string(), ": ", error);
        REQUIRE(ImportMeshFile(path, mesh, error, warnings));
        return mesh;
    }

    bool Near(const float3& a, const float3& b, float tolerance = 1e-4f) { return length(a - b) <= tolerance; }

    bool NearIdentity(const affine3& m, float tolerance = 1e-4f)
    {
        return Near(m.m_linear.row0, float3(1, 0, 0), tolerance) && Near(m.m_linear.row1, float3(0, 1, 0), tolerance)
            && Near(m.m_linear.row2, float3(0, 0, 1), tolerance) && Near(m.m_translation, float3(0.f), tolerance);
    }

    box3 Bounds(const std::vector<float3>& points)
    {
        box3 b = box3::empty();
        for (const float3& p : points)
            b = b | p;
        return b;
    }
}

TEST_CASE("Animation: a skinned glTF keeps its skeleton, each vertex's bones and its clip")
{
    TempFolder folder;
    WriteFile(folder / "Arm.gltf", ArmGltf(true));
    const MeshData mesh = Import(folder / "Arm.gltf");
    REQUIRE(mesh.Skinned());
    REQUIRE(mesh.bones.size() == 4);   // the engine's root, Armature, Hips, Spine
    CHECK(mesh.bones[0].name == "Root");
    CHECK(mesh.bones[1].name == "Armature");
    CHECK(mesh.bones[2].name == "Hips");
    CHECK(mesh.bones[3].name == "Spine");
    CHECK(mesh.bones[3].parent == 2);
    CHECK(mesh.bones[2].parent == 1);
    CHECK(mesh.bones[1].parent == 0);
    // The skinned mesh where its skin binds it (its node's 5 m ignored), its weights summing to 1.
    CHECK(mesh.bounds.m_maxs.x == doctest::Approx(1.f));
    for (size_t v = 0; v < mesh.positions.size(); ++v)
    {
        const float4 w = mesh.boneWeights[v];
        CHECK(w.x + w.y + w.z + w.w == doctest::Approx(1.f));
    }
    // The rest pose agrees with the binds: each bone's place times its inverse bind is nothing.
    std::vector<BoneTransform> pose;
    std::vector<affine3> boneToMesh;
    RestPose(mesh.bones, pose);
    PoseToMesh(mesh.bones, pose, boneToMesh);
    for (size_t b = 0; b < mesh.bones.size(); ++b)
    {
        INFO("bone ", mesh.bones[b].name);
        CHECK(NearIdentity(mesh.bones[b].inverseBind * boneToMesh[b]));
    }
    std::vector<float3> skinned;
    SkinPositions(mesh, boneToMesh, skinned);
    for (size_t v = 0; v < skinned.size(); ++v)
        CHECK(Near(skinned[v], mesh.positions[v]));

    // The clip: 31 frames over a second; half way, Spine turned 45 degrees; at the end, 90, and the
    // corner on Spine swung from (0, 1, 0) round Spine's base (0, 1, 0): it stays put; the shared
    // corner moves half as far as a Spine-only one would.
    REQUIRE(mesh.clips.size() == 1);
    const AnimationClip& wave = mesh.clips[0];
    CHECK(wave.name == "Wave");
    CHECK(wave.frameCount == 31);
    CHECK(wave.Duration() == doctest::Approx(1.f));
    SampleClip(wave, mesh.bones.size(), 0.5f, false, pose);
    const float angle = 2.f * std::acos(std::clamp(pose[3].rotation.w, -1.f, 1.f));
    CHECK(angle == doctest::Approx(3.14159265f / 4.f).epsilon(1e-3));
    SampleClip(wave, mesh.bones.size(), 1.f, false, pose);
    PoseToMesh(mesh.bones, pose, boneToMesh);
    SkinPositions(mesh, boneToMesh, skinned);
    for (size_t v = 0; v < mesh.positions.size(); ++v)
        if (Near(mesh.positions[v], float3(1, 0, 0)))
        {
            // Half Hips (stays at (1, 0, 0)), half Spine (turned 90 about (0, 1, 0): (1, 0, 0) to (1, 2, 0)).
            CHECK(Near(skinned[v], float3(1.f, 1.f, 0.f), 1e-3f));
        }
    // Looping wraps; held clamps.
    std::vector<BoneTransform> a, b;
    SampleClip(wave, mesh.bones.size(), 1.25f, true, a);
    SampleClip(wave, mesh.bones.size(), 0.25f, false, b);
    CHECK(a[3].rotation.z == doctest::Approx(b[3].rotation.z).epsilon(1e-4));
}

TEST_CASE("Animation: a file of animations only has a skeleton and clips, nothing to draw")
{
    TempFolder folder;
    WriteFile(folder / "Wave.gltf", ArmGltf(false));
    const MeshData mesh = Import(folder / "Wave.gltf");
    CHECK(mesh.ClipsOnly());
    CHECK(mesh.indices.empty());
    CHECK_FALSE(mesh.Skinned());
    REQUIRE(mesh.clips.size() == 1);
    CHECK(FindBone(mesh.bones, "Spine") >= 0);
    CHECK(FindBone(mesh.bones, "Unused") < 0);   // (not animated, no skin: not a bone)
    CHECK(ValidateMesh(mesh).empty());
}

TEST_CASE("Animation: bones, skins and clips survive the mesh cache; clips get GUIDs in the sidecar")
{
    TempFolder folder;
    WriteFile(folder / "Arm.gltf", ArmGltf(true));
    const MeshData mesh = Import(folder / "Arm.gltf");
    const MeshCacheKey key{ 1234, 99, kMeshImporterVersion };
    REQUIRE(WriteMeshCache(folder / "Arm.mesh", mesh, key));
    MeshData read;
    REQUIRE(ReadMeshCache(folder / "Arm.mesh", key, read));
    REQUIRE(read.bones.size() == mesh.bones.size());
    CHECK(read.bones[3].name == "Spine");
    CHECK(read.bones[3].parent == 2);
    CHECK(Near(read.bones[3].inverseBind.m_translation, mesh.bones[3].inverseBind.m_translation));
    CHECK(read.boneWeights.size() == mesh.boneWeights.size());
    CHECK(all(read.boneIndices[1] == mesh.boneIndices[1]));
    REQUIRE(read.clips.size() == 1);
    CHECK(read.clips[0].name == "Wave");
    CHECK(read.clips[0].frames.size() == mesh.clips[0].frames.size());
    CHECK(read.clips[0].frames.back().rotation.z == doctest::Approx(mesh.clips[0].frames.back().rotation.z));

    // A sidecar's clips: their GUIDs kept beside its other fields.
    const fs::path meta = folder / "Arm.gltf.meta";
    WriteFile(meta, R"({ "guid": "0123456789abcdef0123456789abcdef", "materials": { "Default": "" } })");
    MetaClips clips;
    clips.clips["Wave"] = Guid::Generate();
    bool changed = false;
    std::string error;
    REQUIRE(WriteMetaClips(meta, clips, changed, error));
    CHECK(changed);
    MetaClips back;
    REQUIRE(ReadMetaClips(meta, back, error));
    CHECK(back == clips);
    MetaMaterials materials;
    REQUIRE(ReadMetaMaterials(meta, materials, error));
    CHECK(materials.slots.count("Default") == 1);   // (the rest of the sidecar kept)
    REQUIRE(WriteMetaClips(meta, clips, changed, error));
    CHECK_FALSE(changed);
}

TEST_CASE("Animation: pose math: matrices and bone transforms round trip; bones found by name")
{
    BoneTransform t;
    t.translation = float3(1.f, -2.f, 3.f);
    t.rotation = normalize(float4(0.2f, -0.5f, 0.3f, 0.8f));
    t.scale = float3(2.f, 0.5f, 1.5f);
    const BoneTransform back = MatrixToBone(BoneMatrix(t));
    CHECK(Near(back.translation, t.translation));
    CHECK(Near(back.scale, t.scale));
    CHECK(std::fabs(dot(back.rotation, t.rotation)) == doctest::Approx(1.f).epsilon(1e-4));
    // Blending the shorter way round, whichever sign the second quaternion has.
    BoneTransform a, b;
    b.rotation = -float4(0.f, 0.f, 0.70710678f, 0.70710678f);
    const BoneTransform half = BlendBones(a, b, 0.5f);
    CHECK(std::fabs(half.rotation.z) == doctest::Approx(0.38268343f).epsilon(1e-3));

    std::vector<Bone> bones(3);
    bones[0].name = "Root";
    bones[1].name = "mixamorig:Hips";
    bones[2].name = "mixamorig:RightHand";
    CHECK(FindBone(bones, "mixamorig:Hips") == 1);
    CHECK(FindBone(bones, "righthand") == 2);
    CHECK(FindBone(bones, "LeftHand") == -1);
}

namespace
{
    // ufbx's own skinning of a file at `time` (seconds into its first take), loaded as the importer
    // loads it: every skinned vertex in the engine's space.
    std::vector<float3> UfbxSkinned(const fs::path& path, double time)
    {
        ufbx_load_opts options = {};
        options.target_axes = ufbx_axes_right_handed_y_up;
        options.target_unit_meters = 1.0;
        options.space_conversion = UFBX_SPACE_CONVERSION_TRANSFORM_ROOT;
        options.generate_missing_normals = true;
        ufbx_error error = {};
        ufbx_scene* scene = ufbx_load_file(path.string().c_str(), &options, &error);
        REQUIRE(scene);
        REQUIRE(scene->anim_stacks.count > 0);
        ufbx_evaluate_opts evaluate = {};
        evaluate.evaluate_skinning = true;
        const ufbx_anim_stack* stack = scene->anim_stacks.data[0];
        ufbx_scene* posed = ufbx_evaluate_scene(scene, stack->anim, stack->time_begin + time, &evaluate, &error);
        REQUIRE(posed);
        std::vector<float3> points;
        for (size_t n = 0; n < posed->nodes.count; ++n)
        {
            const ufbx_node* node = posed->nodes.data[n];
            if (!node->mesh || !node->visible)
                continue;
            const ufbx_mesh* mesh = node->mesh;
            for (size_t i = 0; i < mesh->skinned_position.values.count; ++i)
            {
                ufbx_vec3 p = mesh->skinned_position.values.data[i];
                if (mesh->skinned_is_local)
                    p = ufbx_transform_position(&node->geometry_to_world, p);
                points.push_back(float3(float(p.x), float(p.y), float(p.z)));
            }
        }
        ufbx_free_scene(posed);
        ufbx_free_scene(scene);
        return points;
    }
}

TEST_CASE("Animation: skinned, animated FBX files (3ds Max, Maya) pose as ufbx poses them")
{
    for (const char* name : { "max_transformed_skin_7500_binary.fbx", "maya_advanced_skinned_pivot_7700_binary.fbx" })
    {
        const fs::path path = kSource / "external/ufbx/data" / name;
        INFO(name);
        if (!fs::exists(path))
            continue;
        const MeshData mesh = Import(path);
        REQUIRE(mesh.Skinned());
        REQUIRE_FALSE(mesh.bones.empty());
        REQUIRE_FALSE(mesh.clips.empty());
        const AnimationClip& clip = mesh.clips[0];
        for (float time : { 0.f, 0.3f, clip.Duration() * 0.5f })
        {
            INFO("at ", time, " s");
            const double sampled = std::round(double(time) * clip.frameRate) / clip.frameRate;   // (on a frame: no blending between)
            std::vector<BoneTransform> pose;
            std::vector<affine3> boneToMesh;
            SampleClip(clip, mesh.bones.size(), float(sampled), false, pose);
            PoseToMesh(mesh.bones, pose, boneToMesh);
            std::vector<float3> ours;
            SkinPositions(mesh, boneToMesh, ours);
            const box3 a = Bounds(ours), b = Bounds(UfbxSkinned(path, sampled));
            const float size = std::max(length(b.diagonal()), 1e-3f);
            CHECK(length(a.m_mins - b.m_mins) < size * 0.01f);
            CHECK(length(a.m_maxs - b.m_maxs) < size * 0.01f);
        }
    }
}

// ---- Animation A2: the Animator ----

#include "agents/SceneTools.h"
#include "ProjectContent.h"
#include "project/AssetDatabase.h"
#include "project/Project.h"
#include "scene/Animation.h"
#include "scene/Components.h"
#include "scene/ValueComponents.h"

namespace
{
    // The arm (its skeleton: Root, Armature, Hips, Spine) and the clip-only file's Wave (Root, Hips,
    // Spine), as the Animator finds them.
    struct ArmFixture
    {
        TempFolder folder;
        MeshData arm;
        MeshData wave;
        Guid armGuid = Guid::Generate();
        std::string clipGuid = Guid::Generate().ToString();
        AnimationSources sources;

        ArmFixture()
        {
            WriteFile(folder / "Arm.gltf", ArmGltf(true));
            WriteFile(folder / "Wave.gltf", ArmGltf(false));
            arm = Import(folder / "Arm.gltf");
            wave = Import(folder / "Wave.gltf");
            sources.skeleton = [this](const Guid& mesh) -> const std::vector<Bone>* { return mesh == armGuid ? &arm.bones : nullptr; };
            sources.clip = [this](const std::string& guid) -> ClipSource {
                if (guid != clipGuid)
                    return {};
                return { &wave.clips[0], &wave.bones, "Wave.gltf" };
            };
        }
    };

    // The rotation (about Z) of a bone's X axis in the mesh's space, in degrees.
    float TurnOfX(const affine3& boneToMesh)
    {
        return degrees(std::atan2(boneToMesh.m_linear.row0.y, boneToMesh.m_linear.row0.x));
    }
}

TEST_CASE("Animation: bones are matched to a clip's by name; the files' roots together; the rest keep their rest pose")
{
    std::vector<Bone> target(4), source(3);
    target[0].name = "Root";
    target[1] = { "mixamorig:Hips", 0 };
    target[2] = { "mixamorig:Spine", 1 };
    target[3] = { "Sword", 2 };
    target[3].rest.translation = float3(7.f, 0.f, 0.f);
    source[0].name = "Scene Root";   // (another file's root, called something else)
    source[1] = { "Hips", 0 };
    source[2] = { "Spine", 1 };
    const std::vector<int32_t> match = MatchBones(target, source);
    REQUIRE(match.size() == 4);
    CHECK(match[0] == 0);
    CHECK(match[1] == 1);
    CHECK(match[2] == 2);
    CHECK(match[3] == -1);

    AnimationClip clip;
    clip.frameCount = 1;
    clip.frames.resize(3);
    clip.frames[2].translation = float3(0.f, 2.f, 0.f);
    std::vector<BoneTransform> pose;
    SampleClipOnto(clip, source, target, match, 0.f, true, pose);
    REQUIRE(pose.size() == 4);
    CHECK(Near(pose[2].translation, float3(0.f, 2.f, 0.f)));
    CHECK(Near(pose[3].translation, float3(7.f, 0.f, 0.f)));   // (unmatched: its rest)
}

TEST_CASE("Animation: the Animator poses skinned meshes in the editor as its Mode says, and plays them in Play")
{
    ArmFixture f;
    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ f.armGuid });
    Animator animator;
    animator.clip = f.clipGuid;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    const int spine = FindBone(f.arm.bones, "Spine");
    REQUIRE(spine >= 0);
    AnimationSystem system;

    // Play Clip (the default) while editing: the rest pose, the mesh as made.
    system.Update(world, 0.1f, AnimationSystem::Mode::Editing, f.sources);
    CHECK_FALSE(body.has<SkinPose>());
    CHECK(system.LastStats().animators == 1);

    // Hold Pose: held at its moment (the end of Wave: the spine turned 90 degrees about Z).
    animator.mode = Animator::Mode::HoldPose;
    animator.moment = 1.f;
    animator.loop = false;   // (looping, its end is its start again)
    body.set<Animator>(animator);
    system.Update(world, 0.1f, AnimationSystem::Mode::Editing, f.sources);
    REQUIRE(body.has<SkinPose>());
    const uint64_t held = body.get<SkinPose>().version;
    REQUIRE(body.get<SkinPose>().boneToMesh.size() == f.arm.bones.size());
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[size_t(spine)]) == doctest::Approx(90.f).epsilon(0.01));
    // Holding still: the pose isn't written again (the GPU skins nothing).
    system.Update(world, 0.1f, AnimationSystem::Mode::Editing, f.sources);
    CHECK(body.get<SkinPose>().version == held);
    CHECK(system.LastStats().changed == 0);
    // And in Play too: still held, time or not.
    system.Reset(world);
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, f.sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[size_t(spine)]) == doctest::Approx(90.f).epsilon(0.01));
    const uint64_t heldInPlay = body.get<SkinPose>().version;
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, f.sources);
    CHECK(body.get<SkinPose>().version == heldInPlay);

    // Play Clip with Animate in Editor: the clip runs while editing.
    animator.mode = Animator::Mode::PlayClip;
    animator.animateInEditor = true;
    animator.loop = true;
    body.set<Animator>(animator);
    system.Reset(world);
    system.Update(world, 0.5f, AnimationSystem::Mode::Editing, f.sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[size_t(spine)]) == doctest::Approx(45.f).epsilon(0.02));
    const uint64_t moving = body.get<SkinPose>().version;
    system.Update(world, 0.25f, AnimationSystem::Mode::Editing, f.sources);
    CHECK(body.get<SkinPose>().version != moving);

    // Frozen (the measuring switch): every pose held, time or not.
    const uint64_t frozen = body.get<SkinPose>().version;
    system.Update(world, 0.25f, AnimationSystem::Mode::Frozen, f.sources);
    CHECK(body.get<SkinPose>().version == frozen);

    // Play: from the start, at its Speed.
    animator.animateInEditor = false;
    animator.speed = 2.f;
    body.set<Animator>(animator);
    system.Reset(world);
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, f.sources);
    REQUIRE(body.has<SkinPose>());
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[size_t(spine)]) == doctest::Approx(45.f).epsilon(0.02));

    // Switched off: the rest pose again.
    animator.enabled = false;
    body.set<Animator>(animator);
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, f.sources);
    CHECK_FALSE(body.has<SkinPose>());

    // A Static Mesh that isn't Animated is never posed (it's a still mesh, made in its held pose once).
    animator.enabled = true;
    body.set<Animator>(animator);
    body.set<MeshAsset>({ f.armGuid, false });
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, f.sources);
    CHECK_FALSE(body.has<SkinPose>());
}

TEST_CASE("Animation: game code's cross-fade starts from the pose shown; a blend mixes two clips by a value")
{
    ArmFixture f;
    // A second clip, Still: Wave's first frame throughout (the spine straight).
    AnimationClip still = f.wave.clips[0];
    still.name = "Still";
    for (uint32_t frame = 0; frame < still.frameCount; ++frame)
        for (size_t b = 0; b < f.wave.bones.size(); ++b)
            still.frames[frame * f.wave.bones.size() + b] = f.wave.clips[0].frames[b];
    const std::string stillGuid = Guid::Generate().ToString();
    AnimationSources sources = f.sources;
    sources.clip = [&](const std::string& guid) -> ClipSource {
        if (guid == stillGuid)
            return { &still, &f.wave.bones, "Wave.gltf" };
        return f.sources.clip(guid);
    };
    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ f.armGuid });
    Animator animator;
    animator.clip = f.clipGuid;
    animator.loop = false;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    const size_t spine = size_t(FindBone(f.arm.bones, "Spine"));
    AnimationSystem system;

    // Wave to its end (90 degrees).
    system.Update(world, 1.f, AnimationSystem::Mode::Playing, sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[spine]) == doctest::Approx(90.f).epsilon(0.01));

    // CrossFade("Still", 0.5): starts where it was; half way through the fade, half way there (smoothly).
    {
        AnimatorPlayback& playback = body.get_mut<AnimatorPlayback>();
        playback.clips = { { stillGuid, 0.f } };
        playback.time = 0.f;
        playback.fade = 0.5f;
        ++playback.change;
    }
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[spine]) == doctest::Approx(90.f).epsilon(0.01));
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[spine]) == doctest::Approx(45.f).epsilon(0.02));
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    CHECK(std::abs(TurnOfX(body.get<SkinPose>().boneToMesh[spine])) < 0.5f);

    // A blend by value: Still at 0, Wave at 2; at 1, half each, at the end of their cycle.
    {
        AnimatorPlayback& blend = body.get_mut<AnimatorPlayback>();
        blend.clips = { { stillGuid, 0.f }, { f.clipGuid, 2.f } };
        blend.value = 1.f;
        blend.time = 1.f;   // (the end of the cycle; not looping)
        blend.fade = 0.f;
        ++blend.change;
    }
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[spine]) == doctest::Approx(45.f).epsilon(0.02));
    body.get_mut<AnimatorPlayback>().value = 5.f;   // (past the last: that clip alone)
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[spine]) == doctest::Approx(90.f).epsilon(0.01));

    // Which two a value falls between, the entries in any order.
    const std::vector<AnimatorPlayback::Entry> entries = { { "run", 5.f }, { "idle", 0.f }, { "walk", 1.5f } };
    BlendPick pick = PickBlend(entries, 3.25f);
    CHECK(pick.first == 2);
    CHECK(pick.second == 0);
    CHECK(pick.t == doctest::Approx(0.5f));
    pick = PickBlend(entries, -1.f);
    CHECK(pick.first == 1);
    CHECK(pick.second == 1);
}

TEST_CASE("Animation: a 2D blend mixes the clips around a point (A6d); a blend's value eases over its smoothing time")
{
    // Where each clip counts: alone at its own point, shared between, nothing past a nearer one.
    const std::vector<std::pair<float, float>> cross = { { 0.f, 0.f }, { 0.f, 2.f }, { 0.f, -2.f }, { 2.f, 0.f }, { -2.f, 0.f } };
    std::vector<float> w = PlaneWeights(cross, 0.f, 0.f);
    CHECK(w[0] == doctest::Approx(1.f));
    w = PlaneWeights(cross, 0.f, 2.f);
    CHECK(w[1] == doctest::Approx(1.f));
    CHECK(w[0] == doctest::Approx(0.f));
    w = PlaneWeights(cross, 0.f, 1.f);   // (half way forward: idle and forward, half each)
    CHECK(w[0] == doctest::Approx(0.5f));
    CHECK(w[1] == doctest::Approx(0.5f));
    CHECK(w[3] == doctest::Approx(0.f));
    w = PlaneWeights(cross, 1.f, 1.f);   // (forward and to the side: forward and side the same)
    CHECK(w[1] == doctest::Approx(w[3]));
    CHECK(w[1] > 0.f);
    CHECK(w[2] == doctest::Approx(0.f));
    float total = 0.f;
    for (float x : w)
        total += x;
    CHECK(total == doctest::Approx(1.f));
    w = PlaneWeights(cross, 0.f, 9.f);   // (past the last: that clip alone)
    CHECK(w[1] == doctest::Approx(1.f));

    ArmFixture f;
    AnimationClip still = f.wave.clips[0];
    still.name = "Still";
    for (uint32_t frame = 0; frame < still.frameCount; ++frame)
        for (size_t b = 0; b < f.wave.bones.size(); ++b)
            still.frames[frame * f.wave.bones.size() + b] = f.wave.clips[0].frames[b];
    const std::string stillGuid = Guid::Generate().ToString();
    AnimationSources sources = f.sources;
    sources.clip = [&](const std::string& guid) -> ClipSource {
        if (guid == stillGuid)
            return { &still, &f.wave.bones, "Wave.gltf" };
        return f.sources.clip(guid);
    };
    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ f.armGuid });
    Animator animator;
    animator.clip = f.clipGuid;
    animator.loop = false;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    const size_t spine = size_t(FindBone(f.arm.bones, "Spine"));
    AnimationSystem system;
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);

    // Still at (0, 0) and (2, 0), Wave (90 degrees at its end) at (0, 2): three clips mixed.
    {
        AnimatorPlayback& blend = body.get_mut<AnimatorPlayback>();
        blend.clips = { { stillGuid, 0.f, 0.f }, { f.clipGuid, 0.f, 2.f }, { stillGuid, 2.f, 0.f } };
        blend.twoD = true;
        blend.value = 0.f;
        blend.valueY = 1.f;
        blend.time = 1.f;
        blend.fade = 0.f;
        ++blend.change;
    }
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[spine]) == doctest::Approx(45.f).epsilon(0.02));
    const std::vector<std::pair<size_t, float>> weights = BlendWeights(body.get<AnimatorPlayback>());
    REQUIRE(weights.size() == 2);
    CHECK(weights[0].second == doctest::Approx(0.5f));
    body.get_mut<AnimatorPlayback>().valueY = 2.f;
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    CHECK(TurnOfX(body.get<SkinPose>().boneToMesh[spine]) == doctest::Approx(90.f).epsilon(0.01));
    body.get_mut<AnimatorPlayback>().value = 2.f;
    body.get_mut<AnimatorPlayback>().valueY = 0.f;
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    CHECK(std::abs(TurnOfX(body.get<SkinPose>().boneToMesh[spine])) < 0.5f);

    // Smoothing: the value goes 95% of the way to its target in valueSeconds, never past it.
    {
        AnimatorPlayback& blend = body.get_mut<AnimatorPlayback>();
        blend.clips = { { stillGuid, 0.f }, { f.clipGuid, 2.f } };
        blend.twoD = false;
        blend.value = 0.f;
        blend.targetValue = 2.f;
        blend.valueSeconds = 0.5f;
        ++blend.change;
    }
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().value > 1.f);
    CHECK(body.get<AnimatorPlayback>().value < 2.f);
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().value == doctest::Approx(2.f * (1.f - std::exp(-3.f))).epsilon(0.001));
    body.get_mut<AnimatorPlayback>().valueSeconds = 0.f;   // (none: the value is game code's, as set)
    body.get_mut<AnimatorPlayback>().value = 1.f;
    system.Update(world, 0.25f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().value == doctest::Approx(1.f));
}

TEST_CASE("Animation: a still skinned mesh is bent into its held pose for good, as skinning would move it")
{
    ArmFixture f;
    std::vector<BoneTransform> pose;
    SampleClipOnto(f.wave.clips[0], f.wave.bones, f.arm.bones, MatchBones(f.arm.bones, f.wave.bones), 1.f, false, pose);
    std::vector<affine3> boneToMesh;
    PoseToMesh(f.arm.bones, pose, boneToMesh);
    std::vector<float3> skinned;
    SkinPositions(f.arm, boneToMesh, skinned);
    MeshData still = f.arm;
    BakePose(still, boneToMesh);
    CHECK_FALSE(still.Skinned());   // (drawn as any still mesh)
    CHECK(still.bones.size() == f.arm.bones.size());
    REQUIRE(still.positions.size() == skinned.size());
    for (size_t v = 0; v < skinned.size(); ++v)
        CHECK(Near(still.positions[v], skinned[v]));
    CHECK(Near(still.bounds.m_maxs, Bounds(skinned).m_maxs));
    MeshData rest = f.arm;
    DropSkin(rest);
    CHECK_FALSE(rest.Skinned());
    CHECK(Near(rest.positions[1], f.arm.positions[1]));
}

TEST_CASE("Animation: an Animator above a skinned mesh poses it; a missing clip is said once")
{
    ArmFixture f;
    SceneWorld world;
    flecs::entity character = world.CreateEntity("Character", Transform{});
    flecs::entity body = world.CreateEntity("Body", Transform{}, character);
    body.set<MeshAsset>({ f.armGuid });
    flecs::entity rock = world.CreateEntity("Rock", Transform{}, character);
    rock.set<MeshAsset>({ Guid::Generate() });   // (not skinned: left alone)
    Animator animator;
    animator.clip = f.clipGuid;
    character.set<Animator>(animator);
    world.UpdateTransforms();
    AnimationSystem system;
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, f.sources);
    CHECK(body.has<SkinPose>());
    CHECK_FALSE(rock.has<SkinPose>());
    CHECK(system.LastStats().posed == 1);
    // (The arm has a bone the clip doesn't move, its Armature: said, once.)
    std::vector<std::string> said = system.TakeMessages();
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("moves 3 of the 4 bones of Body") != std::string::npos);
    CHECK(said[0].find("Armature") != std::string::npos);

    animator.clip = Guid::Generate().ToString();
    character.set<Animator>(animator);
    system.Reset(world);   // (Play again: its playback made afresh from the component)
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, f.sources);
    CHECK_FALSE(body.has<SkinPose>());
    said = system.TakeMessages();
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("no clip has GUID") != std::string::npos);
    system.Update(world, 0.5f, AnimationSystem::Mode::Playing, f.sources);
    CHECK(system.TakeMessages().empty());
}

TEST_CASE("Animation: the Animator component reads its fields; a Clip field takes a GUID or none")
{
    const ValueType* type = FindValueType("Animator");
    REQUIRE(type);
    SceneWorld world;
    flecs::entity entity = world.CreateEntity("Old Man", Transform{});
    Json::Value fields(Json::objectValue);
    const std::string clip = Guid::Generate().ToString();
    fields["clip"] = clip;
    fields["mode"] = "Hold Pose";
    fields["moment"] = 1.5;
    fields["speed"] = 0.5;
    type->set(entity, WithDefaults(*type, fields), true);
    REQUIRE(entity.has<Animator>());
    const Animator& animator = entity.get<Animator>();
    CHECK(animator.clip == clip);
    CHECK(animator.mode == Animator::Mode::HoldPose);
    CHECK(animator.moment == doctest::Approx(1.5f));
    CHECK(animator.speed == doctest::Approx(0.5f));
    CHECK(animator.loop);
    CHECK(animator.enabled);
    CHECK_FALSE(animator.animateInEditor);
    std::string error;
    CHECK(CheckValueField(*type, "clip", Json::Value(""), error));
    CHECK(CheckValueField(*type, "clip", Json::Value(clip), error));
    CHECK_FALSE(CheckValueField(*type, "clip", Json::Value("Run"), error));
    // Moment shows only for Hold Pose, Animate in Editor only for Play Clip.
    const ValueField* moment = FindValueField(*type, "moment");
    const ValueField* animate = FindValueField(*type, "animateInEditor");
    REQUIRE(moment);
    REQUIRE(animate);
    CHECK(FieldShown(*type, *moment, fields));
    CHECK_FALSE(FieldShown(*type, *animate, fields));
    fields["mode"] = "Play Clip";
    CHECK_FALSE(FieldShown(*type, *moment, fields));
    CHECK(FieldShown(*type, *animate, fields));

    // A2's "In Editor", left in a file, is ignored: re-read from it every time the component was set,
    // it switched Animate in Editor back on as soon as it was unticked (2026-10-28).
    Json::Value old(Json::objectValue);
    old["clip"] = clip;
    old["inEditor"] = "Animate";
    old["animateInEditor"] = false;
    type->set(entity, WithDefaults(*type, old), true);
    CHECK_FALSE(entity.get<Animator>().animateInEditor);
}

TEST_CASE("Animation: a project's clips are listed with their files and found by GUID; agents name them file#clip")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Game", error);
    REQUIRE(project);
    WriteFile(project->AssetsFolder() / "Characters/Arm.gltf", ArmGltf(true));
    WriteFile(project->AssetsFolder() / "Characters/Anim_Wave.gltf", ArmGltf(false));
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    for (int i = 0; i < 3; ++i)
        assets.Refresh();

    // (Never imported, but small: looked into, which gives their clips GUIDs in their sidecars.)
    std::vector<ProjectContent::ClipChoice> choices;
    {
        ProjectContent content(*project, assets);
        choices = content.ClipChoices();
    }
    REQUIRE(choices.size() == 2);
    CHECK(choices[0].path == "Characters/Anim_Wave.gltf");
    CHECK(choices[0].name == "Wave");
    CHECK(choices[0].seconds == doctest::Approx(1.f));
    CHECK(choices[1].path == "Characters/Arm.gltf");
    MetaClips listed;
    REQUIRE(ReadMetaClips(project->AssetsFolder() / "Characters/Anim_Wave.gltf.meta", listed, error));
    CHECK(listed.clips.at("Wave") == choices[0].guid);

    ProjectContent content(*project, assets);
    const std::optional<ProjectContent::ClipLocation> found = content.FindClip(choices[1].guid);
    REQUIRE(found);
    CHECK(found->path == "Characters/Arm.gltf");
    CHECK(found->name == "Wave");
    CHECK_FALSE(content.FindClip(Guid::Generate()));
    const std::vector<std::pair<std::string, Guid>> of = content.ClipsOf(found->file);
    REQUIRE(of.size() == 1);
    CHECK(of[0].second == choices[1].guid);

    // Agents: "<file>#<clip>", or the file alone for its first clip.
    const ClipList clips = [&] {
        std::vector<ClipInfo> list;
        for (const ProjectContent::ClipChoice& c : choices)
            list.push_back({ c.guid, c.name, c.path, c.seconds });
        return list;
    };
    std::string guid;
    CHECK(ResolveClipValue(clips, "Characters/Anim_Wave.gltf#Wave", guid, error));
    CHECK(guid == choices[0].guid.ToString());
    CHECK(ResolveClipValue(clips, "Characters/Arm.gltf", guid, error));
    CHECK(guid == choices[1].guid.ToString());
    CHECK_FALSE(ResolveClipValue(clips, "Characters/Arm.gltf#Run", guid, error));
    CHECK(error.find("list_clips") != std::string::npos);
    CHECK(ResolveClipValue(clips, "", guid, error));
    CHECK(guid.empty());
}

TEST_CASE("Animation: a Socket holds its object on a bone, its Transform the grip; what's under it follows (A4)")
{
    ArmFixture f;
    SceneWorld world;
    Transform at;
    at.position = float3(5.f, 0.f, 0.f);
    flecs::entity body = world.CreateEntity("Body", at);
    body.set<MeshAsset>({ f.armGuid });
    Transform grip;
    grip.position = float3(0.1f, 0.f, 0.f);
    flecs::entity socket = world.CreateEntity("Spine Socket", grip, body);
    socket.set<Socket>({ true, "Spine" });
    flecs::entity sword = world.CreateEntity("Sword", Transform{}, socket);
    world.UpdateTransforms();
    AnimationSystem system;
    auto frame = [&](AnimationSystem::Mode mode) {
        system.Update(world, 0.f, mode, f.sources);
        system.UpdateSockets(world, f.sources);
        world.UpdateTransforms();
    };

    // No Animator: the rest pose (the spine a metre up), the grip along its X.
    frame(AnimationSystem::Mode::Editing);
    CHECK(system.LastStats().sockets == 1);
    CHECK(Near(socket.get<WorldTransform>().value.m_translation, float3(5.1f, 1.f, 0.f)));
    CHECK(Near(sword.get<WorldTransform>().value.m_translation, float3(5.1f, 1.f, 0.f)));

    // Held at Wave's end: the spine turned 90 degrees about Z takes the grip with it.
    Animator animator;
    animator.clip = f.clipGuid;
    animator.mode = Animator::Mode::HoldPose;
    animator.moment = 1.f;
    animator.loop = false;
    body.set<Animator>(animator);
    frame(AnimationSystem::Mode::Editing);
    CHECK(Near(socket.get<WorldTransform>().value.m_translation, float3(5.f, 1.1f, 0.f)));
    CHECK(Near(sword.get<WorldTransform>().value.m_translation, float3(5.f, 1.1f, 0.f)));

    // A still mesh (not Animated) in its held pose: its sockets hold the pose too.
    body.set<MeshAsset>({ f.armGuid, false });
    frame(AnimationSystem::Mode::Playing);
    CHECK(Near(socket.get<WorldTransform>().value.m_translation, float3(5.f, 1.1f, 0.f)));

    // A bone the skeleton hasn't: said once, and the socket is an ordinary child again.
    socket.set<Socket>({ true, "Tail" });
    frame(AnimationSystem::Mode::Editing);
    CHECK_FALSE(socket.has<BoneAttachment>());
    CHECK(Near(socket.get<WorldTransform>().value.m_translation, float3(5.1f, 0.f, 0.f)));
    std::vector<std::string> said = system.TakeMessages();
    REQUIRE_FALSE(said.empty());
    CHECK(said.back().find("no bone \"Tail\"") != std::string::npos);

    // Taken off: the same.
    socket.set<Socket>({ true, "Spine" });
    frame(AnimationSystem::Mode::Editing);
    CHECK(socket.has<BoneAttachment>());
    socket.remove<Socket>();
    frame(AnimationSystem::Mode::Editing);
    CHECK_FALSE(socket.has<BoneAttachment>());

    // The skeleton is found below the object it hangs under too (a character whose model is a child).
    flecs::entity character = world.CreateEntity("Character", Transform{});
    flecs::entity model = world.CreateEntity("Model", Transform{}, character);
    model.set<MeshAsset>({ f.armGuid });
    flecs::entity hand = world.CreateEntity("Socket", Transform{}, character);
    hand.set<Socket>({ true, "Spine" });
    world.UpdateTransforms();
    CHECK(SocketMesh(hand, f.sources) == model);
    frame(AnimationSystem::Mode::Editing);
    CHECK(Near(hand.get<WorldTransform>().value.m_translation, float3(0.f, 1.f, 0.f)));
}

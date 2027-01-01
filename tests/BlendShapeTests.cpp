// RayEngine - blend shapes (docs/plans/blend-shapes.md): a face's named poses read from a file, packed
// for the graphics card, kept in the mesh cache, and moved by clips and by the Blend Shapes component.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "assets/BlendShapes.h"
#include "assets/MeshBuilder.h"
#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "assets/MeshTangents.h"
#include "scene/Animation.h"
#include "scene/ValueComponents.h"

#include <ufbx.h>

#include <cmath>
#include <cstring>

using namespace ray;
using namespace ray::test;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    MeshBuilder::Vertex Corner(float3 position, float2 uv, uint32_t point)
    {
        MeshBuilder::Vertex v;
        v.position = position;
        v.normal = float3(0.f, 0.f, 1.f);
        v.uv = uv;
        v.weights = float4(1.f, 0.f, 0.f, 0.f);
        v.point = point;
        return v;
    }

    // Two triangles meeting at an edge, as closed lips do: the same places, different points. "Open"
    // lowers the bottom one's.
    MeshData Lips(const affine3& transform = affine3::identity(), bool normals = true)
    {
        MeshBuilder builder;
        builder.SetHasSkin();
        builder.SetHasUvs();
        builder.AddSlot({ "Skin" });
        builder.SetTransform(transform);
        const uint32_t first = builder.AddPoints(6);
        const float3 left(0, 0, 0), right(1, 0, 0), up(0, 1, 0), down(0, -1, 0);
        builder.AddTriangle(0, Corner(left, { 0, 0 }, first), Corner(right, { 1, 0 }, first + 1), Corner(up, { 0, 1 }, first + 2));
        builder.AddTriangle(0, Corner(left, { 0, 0 }, first + 3), Corner(down, { 0, 1 }, first + 4), Corner(right, { 1, 0 }, first + 5));
        const float3 still(0.f);
        const float3 turn(0.f, 0.5f, 0.f);
        for (uint32_t p = 3; p < 6; ++p)
            builder.AddShapeOffset("Open", first + p, { 0.f, p == 4 ? -0.25f : -0.125f, 0.f }, normals ? &turn : nullptr);
        for (uint32_t p = 0; p < 6; ++p)
            builder.AddShapeOffset("Nothing", first + p, float3(1e-7f), &still);   // (every point listed, moved by nothing)
        MeshData mesh = builder.Finish();
        mesh.bones.push_back({ "Root" });
        return mesh;
    }

    // What the skinning pass's AddShapes does, on the CPU, from the packed data itself.
    float3 Moved(const MeshData& mesh, const PackedShapes& packed, uint32_t vertex, const std::vector<float>& weights, float3* normal = nullptr)
    {
        const uint32_t* starts = packed.words.data() + mesh.positions.size();
        const uint32_t* entries = starts + packed.points + 1;
        const uint32_t point = packed.words[vertex];
        auto extend = [](uint32_t bits, int count) { return float(int32_t(bits << (32 - count)) >> (32 - count)); };
        float3 position = mesh.positions[vertex];
        for (uint32_t i = point < packed.points ? starts[point] : 0; point < packed.points && i < starts[point + 1]; ++i)
        {
            const uint32_t* e = entries + i * 3;
            const uint32_t shape = e[0] & 0xFFFF;
            position += float3(extend(e[0] >> 16, 16), extend(e[1] & 0xFFFF, 16), extend(e[1] >> 16, 16)) / 32767.f * mesh.shapes[shape].scale * weights[shape];
            if (normal)
                *normal += float3(extend(e[2] & 0x3FF, 10), extend((e[2] >> 10) & 0x3FF, 10), extend((e[2] >> 20) & 0x3FF, 10)) / 511.f * 2.f * weights[shape];
        }
        return position;
    }
}

TEST_CASE("Blend shapes: closed lips stay two, a shape moves only its own, and what moves nothing isn't kept")
{
    const MeshData mesh = Lips();
    CHECK(ValidateMesh(mesh).empty());
    CHECK(mesh.positions.size() == 6);   // (4 without the points: the lips would be one)
    REQUIRE(mesh.shapes.size() == 2);
    CHECK(mesh.shapes[0].name == "Open");
    CHECK(mesh.shapes[0].offsets.size() == 3);
    CHECK(mesh.shapes[1].offsets.empty());
    const PackedShapes packed = PackShapes(mesh);
    REQUIRE(packed.points == 6);
    REQUIRE(packed.words.size() == 6 + 7 + 3 * 3);   // (each vertex's point, each point's start, the entries)
    int lowered = 0;
    for (uint32_t v = 0; v < 6; ++v)
    {
        float3 normal = mesh.normals[v];
        const float3 at = Moved(mesh, packed, v, { 0.5f, 1.f }, &normal);
        const float fell = mesh.positions[v].y - at.y;
        lowered += fell > 0.01f ? 1 : 0;
        CHECK(fell == doctest::Approx(fell > 0.1f ? 0.125f : fell > 0.01f ? 0.0625f : 0.f).epsilon(0.001));
        CHECK(normal.y == doctest::Approx(fell > 0.01f ? 0.25f : 0.f).epsilon(0.01));
    }
    CHECK(lowered == 3);
}

TEST_CASE("Blend shapes: turned and scaled with the file's node, normals worked out where the file has none")
{
    affine3 transform = affine3::identity();
    transform.m_linear = float3x3(0.f, 0.f, 0.01f, 0.01f, 0.f, 0.f, 0.f, 0.01f, 0.f);   // (x to z, y to x, z to y; centimetres)
    const MeshData mesh = Lips(transform);
    REQUIRE(mesh.shapes[0].offsets.size() == 3);
    CHECK(mesh.shapes[0].scale == doctest::Approx(0.0025f));
    for (const BlendShape::Offset& o : mesh.shapes[0].offsets)
    {
        CHECK(mesh.shapes[0].Position(o).x < -0.001f);
        CHECK(std::abs(mesh.shapes[0].Position(o).y) < 1e-6f);
        CHECK(BlendShape::Normal(o).x == doctest::Approx(0.5f).epsilon(0.001));   // (a normal's change isn't scaled)
    }
    // No normals in the file: a flat triangle lowered stays flat, one folded turns.
    MeshBuilder builder;
    builder.SetHasSkin();
    builder.AddSlot({ "Skin" });
    const uint32_t first = builder.AddPoints(3);
    builder.AddTriangle(0, Corner({ 0, 0, 0 }, {}, first), Corner({ 1, 0, 0 }, {}, first + 1), Corner({ 0, 1, 0 }, {}, first + 2));
    builder.AddShapeOffset("Fold", first + 2, { 0.f, -1.f, 1.f }, nullptr);   // (its top corner swung to face down -Y)
    builder.AddShapeOffset("Slide", first + 2, { 0.5f, 0.f, 0.f }, nullptr);
    const MeshData folded = builder.Finish();
    REQUIRE(folded.shapes[0].offsets.size() == 1);
    const float3 turned = folded.normals[2] + BlendShape::Normal(folded.shapes[0].offsets[0]);
    CHECK(turned.y == doctest::Approx(-1.f).epsilon(0.001));
    CHECK(std::abs(turned.z) < 0.001f);
    CHECK(length(BlendShape::Normal(folded.shapes[1].offsets[0])) < 0.001f);
}

TEST_CASE("Blend shapes: still right after vertices are split for tangents, and through the mesh cache")
{
    MeshData mesh = Lips();
    // (The texture's direction differs between the two triangles, so a shared vertex would split.)
    ComputeTangents(mesh);
    CHECK(ValidateMesh(mesh).empty());
    const PackedShapes packed = PackShapes(mesh);
    int lowered = 0;
    for (uint32_t v = 0; v < mesh.positions.size(); ++v)
        lowered += mesh.positions[v].y - Moved(mesh, packed, v, { 1.f, 0.f }).y > 0.1f ? 1 : 0;
    CHECK(lowered == 3);

    TempFolder f;
    AnimationClip clip;
    clip.name = "Talk";
    clip.frameCount = 2;
    clip.frames.resize(2);
    clip.shapes = { "Open" };
    clip.shapeFrames = { 0.f, 1.f };
    mesh.clips.push_back(clip);
    const MeshCacheKey key{ 12, 34, kMeshImporterVersion };
    const fs::path file = f.Path() / "Face.mesh";
    REQUIRE(WriteMeshCache(file, mesh, key));
    MeshData read;
    REQUIRE(ReadMeshCache(file, key, read));
    REQUIRE(read.shapes.size() == 2);
    CHECK(read.shapes[0].name == "Open");
    CHECK(read.shapes[0].scale == mesh.shapes[0].scale);
    CHECK(std::memcmp(read.shapes[0].offsets.data(), mesh.shapes[0].offsets.data(), mesh.shapes[0].offsets.size() * sizeof(BlendShape::Offset)) == 0);
    REQUIRE(read.clips.size() == 1);
    CHECK(read.clips[0].shapes == clip.shapes);
    CHECK(read.clips[0].shapeFrames == clip.shapeFrames);

    CHECK(read.shapePoints == mesh.shapePoints);

    mesh.shapePoints.pop_back();
    CHECK_FALSE(ValidateMesh(mesh).empty());
}

TEST_CASE("Blend shapes: a glTF head with no skeleton gets its shapes, their names and its clip's weights")
{
    // One triangle with two targets ("jawOpen", "smile"); a clip opens the jaw over a second.
    const float numbers[] = {
        0, 0, 0, 1, 0, 0, 0, 1, 0,          // 0: positions
        0, 0, 0, 0, 0, 0, 0, -0.5f, 0,      // 36: jawOpen's
        0, 0, 0, 0.25f, 0, 0, 0, 0, 0,      // 72: smile's
        0, 1,                               // 108: times
        0, 0, 1, 0 };                       // 116: weights (two targets a key)
    std::string hex;
    const auto* bytes = reinterpret_cast<const unsigned char*>(numbers);
    for (size_t i = 0; i < sizeof(numbers); ++i)
    {
        hex.push_back(char(bytes[i]));
    }
    TempFolder f;
    WriteFile(f.Path() / "Head.bin", hex);
    WriteFile(f.Path() / "Head.gltf", R"({ "asset": { "version": "2.0" }, "scene": 0, "scenes": [ { "nodes": [ 0 ] } ],
        "nodes": [ { "mesh": 0, "name": "Head" } ],
        "meshes": [ { "primitives": [ { "attributes": { "POSITION": 0 }, "targets": [ { "POSITION": 1 }, { "POSITION": 2 } ] } ],
                      "extras": { "targetNames": [ "jawOpen", "smile" ] } } ],
        "animations": [ { "name": "Talk", "samplers": [ { "input": 3, "output": 4 } ],
                          "channels": [ { "sampler": 0, "target": { "node": 0, "path": "weights" } } ] } ],
        "buffers": [ { "uri": "Head.bin", "byteLength": 132 } ],
        "bufferViews": [ { "buffer": 0, "byteOffset": 0, "byteLength": 36 }, { "buffer": 0, "byteOffset": 36, "byteLength": 36 },
                         { "buffer": 0, "byteOffset": 72, "byteLength": 36 }, { "buffer": 0, "byteOffset": 108, "byteLength": 8 },
                         { "buffer": 0, "byteOffset": 116, "byteLength": 16 } ],
        "accessors": [ { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0] },
                       { "bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3" }, { "bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC3" },
                       { "bufferView": 3, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1] },
                       { "bufferView": 4, "componentType": 5126, "count": 4, "type": "SCALAR" } ] })");
    MeshData mesh;
    std::string error;
    std::vector<std::string> warnings;
    const bool imported = ImportMeshFile(f.Path() / "Head.gltf", mesh, error, warnings);
    INFO(error);
    REQUIRE(imported);
    CHECK(mesh.Skinned());
    CHECK(mesh.bones.size() == 1);
    REQUIRE(mesh.shapes.size() == 2);
    CHECK(mesh.shapes[0].name == "jawOpen");
    CHECK(mesh.shapes[1].name == "smile");
    REQUIRE(mesh.shapes[0].offsets.size() == 1);
    CHECK(mesh.shapes[0].Position(mesh.shapes[0].offsets[0]).y == doctest::Approx(-0.5f));
    REQUIRE(mesh.clips.size() == 1);
    REQUIRE(mesh.clips[0].shapes == std::vector<std::string>{ "jawOpen" });   // (the one that moves)
    std::vector<float> weights;
    SampleShapes(mesh.clips[0], 0.25f, true, weights);
    CHECK(weights[0] == doctest::Approx(0.25f).epsilon(0.01));
    SampleShapes(mesh.clips[0], 9.f, false, weights);
    CHECK(weights[0] == 1.f);
}

TEST_CASE("Blend shapes: an FBX from Blender, its shapes, clip and moved vertices as ufbx works them out")
{
    const fs::path shaped = fs::path(RAY_SOURCE_DIR) / "external/ufbx/data/blender440_shape_weight_anim_7400_binary.fbx";
    if (!fs::exists(shaped))
        return;
    MeshData mesh;
    std::string error;
    std::vector<std::string> warnings;
    REQUIRE(ImportMeshFile(shaped, mesh, error, warnings));
    REQUIRE_FALSE(mesh.shapes.empty());
    CHECK(mesh.Skinned());
    REQUIRE(mesh.clips.size() >= 1);
    REQUIRE_FALSE(mesh.clips[0].shapes.empty());

    ufbx_load_opts options = {};
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1.0;
    ufbx_scene* scene = ufbx_load_file(shaped.string().c_str(), &options, nullptr);
    REQUIRE(scene);
    const float time = 0.4f;
    std::vector<float> weights, clip;
    SampleShapes(mesh.clips[0], time, false, clip);
    weights.assign(mesh.shapes.size(), 0.f);
    std::vector<std::string> names;
    for (const BlendShape& shape : mesh.shapes)
        names.push_back(shape.name);
    for (size_t s = 0; s < clip.size(); ++s)
        weights[size_t(ShapeNames(names).Find(mesh.clips[0].shapes[s]))] = clip[s];
    // Every vertex we move ends on one of ufbx's own moved ones.
    ufbx_scene* moved = ufbx_evaluate_scene(scene, scene->anim_stacks.data[0]->anim, scene->anim_stacks.data[0]->time_begin + double(time), nullptr, nullptr);
    REQUIRE(moved);
    std::vector<float3> places;
    for (size_t n = 0; n < moved->nodes.count; ++n)
        if (const ufbx_node* node = moved->nodes.data[n]; node->mesh)
        {
            const ufbx_blend_deformer* blend = node->mesh->blend_deformers.count ? node->mesh->blend_deformers.data[0] : nullptr;
            for (size_t v = 0; v < node->mesh->num_vertices; ++v)
            {
                ufbx_vec3 p = node->mesh->vertices.data[v];
                if (blend)
                {
                    const ufbx_vec3 o = ufbx_get_blend_vertex_offset(blend, v);
                    p = { p.x + o.x, p.y + o.y, p.z + o.z };
                }
                p = ufbx_transform_position(&node->geometry_to_world, p);
                places.push_back(float3(float(p.x), float(p.y), float(p.z)));
            }
        }
    const PackedShapes packed = PackShapes(mesh);
    float furthest = 0.f, most = 0.f;
    for (uint32_t v = 0; v < mesh.positions.size(); ++v)
    {
        const float3 at = Moved(mesh, packed, v, weights);
        most = std::max(most, length(at - mesh.positions[v]));
        float nearest = 1e9f;
        for (const float3& p : places)
            nearest = std::min(nearest, length(at - p));
        furthest = std::max(furthest, nearest);
    }
    CHECK(most > 0.01f);
    CHECK(furthest < 0.001f);
    ufbx_free_scene(moved);
    ufbx_free_scene(scene);
}

TEST_CASE("Blend shapes: found by name however it's written, and grouped for the Inspector")
{
    const std::vector<std::string> names = { "Mouth_Smile_L", "Mouth_Smile_R", "Mouth_Close", "Jaw_Open", "Eye_Blink_L", "Eye_Blink_R", "Eye_Wide_L" };
    const ShapeNames shapes(names);
    CHECK(shapes.Find("Mouth_Smile_R") == 1);
    CHECK(shapes.Find("mouthSmileLeft") == 0);
    CHECK(shapes.Find("jawOpen") == 3);
    CHECK(shapes.Find("eyeBlinkRight") == 5);
    CHECK(shapes.Find("Frown") == -1);
    CHECK(PlainShapeName("left") == "left");
    const auto groups = GroupShapes(names);
    REQUIRE(groups.size() == 3);
    CHECK(groups[0].first == "Mouth");
    CHECK(groups[1].first == "Eye");
    CHECK(groups[1].second.size() == 3);
    CHECK(groups[2].first == "Other");
    CHECK(groups[2].second == std::vector<std::string>{ "Jaw_Open" });
    CHECK(GroupShapes({ "mouthClose", "mouthLeft", "mouthRight" })[0].first == "Mouth");
}

TEST_CASE("Blend shapes: a clip's weights and the component's add up, and change only when they do")
{
    SceneWorld world;
    const std::vector<Bone> bones = { { "Root" } };
    const std::vector<std::string> names = { "Jaw_Open", "Smile", "Blink" };
    AnimationClip clip;
    clip.name = "Talk";
    clip.frameCount = 31;
    clip.frames.resize(31);
    clip.shapes = { "jawOpen", "Frown" };   // (one named another way, one this mesh hasn't)
    for (int i = 0; i <= 30; ++i)
    {
        clip.shapeFrames.push_back(float(i) / 30.f);
        clip.shapeFrames.push_back(1.f);
    }
    AnimationSources sources;
    sources.clip = [&](const std::string&) { return ClipSource{ &clip, &bones, "Talk.fbx" }; };
    sources.skeleton = [&](const Guid&) { return &bones; };
    sources.shapes = [&](const Guid&) { return &names; };

    const flecs::entity body = world.CreateEntity("Body", Transform{});
    const flecs::entity face = world.CreateEntity("Face", Transform{}, body);
    face.set<MeshAsset>({ Guid::Generate(), true });
    AnimationSystem animation;
    animation.Update(world, 0.1f, AnimationSystem::Mode::Playing, sources);
    CHECK_FALSE(face.has<ShapeWeights>());   // (nothing set: nothing sent)

    const ValueType* type = FindValueType("BlendShapes");
    REQUIRE(type);
    Json::Value fields(Json::objectValue);
    fields["shape.Smile"] = 0.5f;
    fields["shape.Jaw_Open"] = 0.25f;
    std::string error;
    CHECK(CheckValueField(*type, "shape.Smile", 0.5f, error));
    CHECK_FALSE(CheckValueField(*type, "shape.Smile", "wide", error));
    CHECK_FALSE(CheckValueField(*type, "Smile", 0.5f, error));
    type->set(body, fields, true);
    animation.Update(world, 0.1f, AnimationSystem::Mode::Playing, sources);
    REQUIRE(face.has<ShapeWeights>());   // (no Animator: the component alone)
    CHECK(face.get<ShapeWeights>().weights == std::vector<float>{ 0.25f, 0.5f, 0.f });
    const uint64_t version = face.get<ShapeWeights>().version;
    animation.Update(world, 0.1f, AnimationSystem::Mode::Playing, sources);
    CHECK(face.get<ShapeWeights>().version == version);

    Animator animator;
    animator.clip = "talk";
    animator.mode = Animator::Mode::HoldPose;
    animator.moment = 0.5f;
    body.set<Animator>(animator);
    animation.Update(world, 0.1f, AnimationSystem::Mode::Editing, sources);
    CHECK(face.get<ShapeWeights>().weights[0] == doctest::Approx(0.75f));
    CHECK(face.get<ShapeWeights>().weights[1] == 0.5f);
    fields["enabled"] = false;
    type->set(body, fields, true);
    animation.Update(world, 0.1f, AnimationSystem::Mode::Editing, sources);
    CHECK(face.get<ShapeWeights>().weights == std::vector<float>{ face.get<ShapeWeights>().weights[0], 0.f, 0.f });
    CHECK(face.get<ShapeWeights>().weights[0] == doctest::Approx(0.5f));
    body.remove<Animator>();
    animation.Update(world, 0.1f, AnimationSystem::Mode::Editing, sources);
    CHECK(face.get<ShapeWeights>().weights == std::vector<float>{ 0.f, 0.f, 0.f });
}

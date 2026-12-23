// RayEngine tests - Volumes, the boxes a Volume shader fills (decision 0025, step 2).
// Copyright (c) 2026 RayEngine contributors.

#include <algorithm>
#include <doctest/doctest.h>
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneVolumes.h"
#include "scene/SceneDocument.h"
#include "scene/StarterObjects.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    // A Volume of `scale` metres at `position`, set as `fields` say.
    flecs::entity AddVolume(SceneDocument& document, const Guid& prefab, const float3& position, const float3& scale,
        const std::vector<std::pair<std::string, Json::Value>>& fields = {}, const float3& degrees = float3(0.f))
    {
        SceneDocument::Placement placement;
        placement.position = position;
        placement.rotationDegrees = degrees;
        placement.scale = scale;
        const flecs::entity entity = document.AddInstance(prefab, position);
        document.SetPlacement(entity, placement);
        std::string error;
        for (const auto& [field, value] : fields)
            REQUIRE_MESSAGE(document.SetOverride(entity, "Volume#00f0", field, value, error), error);
        return entity;
    }

    Guid VolumePrefab(SceneDocument& document)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "a1b2c3d4";
        root.name = "Volume";
        root.components = { ComponentData{ "Volume#00f0" } };
        prefab.entities.push_back(root);
        const Guid guid = Guid::Generate();
        document.SetPrefab(guid, "Volume.prefab", prefab);
        return guid;
    }

    float3 Through(const float4& x, const float4& y, const float4& z, const float3& p)
    {
        const float4 at(p.x, p.y, p.z, 1.f);
        return float3(dot(x, at), dot(y, at), dot(z, at));
    }
}

TEST_CASE("Volumes: cells are about cubes, in whole groups")
{
    CHECK(all(VolumeCells(float3(4.f, 2.f, 4.f), 96u) == uint3(96u, 48u, 96u)));
    CHECK(all(VolumeCells(float3(1.f, 1.f, 1.f), 128u) == uint3(128u)));
    CHECK(all(VolumeCells(float3(10.f, 0.01f, 5.1f), 48u) == uint3(48u, 4u, 28u)));   // (never none; rounded up)
}

TEST_CASE("Volumes: they lie one after another in one texture, and a box reads back only its own cells")
{
    std::vector<VolumeSeen> volumes(2);
    volumes[0].cells = uint3(96u, 48u, 96u);
    volumes[1].cells = uint3(48u, 48u, 24u);
    uint3 size;
    const std::vector<uint3> places = VolumeAtlasPlaces(volumes, size);
    REQUIRE(places.size() == 2);
    CHECK(all(size == uint3(96u, 48u, 120u)));
    CHECK(all(places[1] == uint3(0u, 0u, 96u)));
    const shader::VolumeBox box = VolumeBoxFrom(volumes[1], places[1], size);
    CHECK(box.atlasAt.z == doctest::Approx(96.f / 120.f));
    CHECK(box.atlasSize.x == doctest::Approx(0.5f));
    CHECK(box.halfCell.z == doctest::Approx(0.5f / 120.f));
    VolumeAtlasPlaces({}, size);
    CHECK(all(size == uint3(0u)));
}

TEST_CASE("Volumes: a turned, stretched box's cells land where the passes that look through it look")
{
    SceneWorld world;
    SceneDocument document(world);
    const Guid prefab = VolumePrefab(document);
    AddVolume(document, prefab, float3(3.f, 1.f, -2.f), float3(4.f, 2.f, 1.f), { { "maxDistance", 200.0 } }, float3(20.f, 35.f, 10.f));
    world.UpdateTransforms();
    const std::vector<VolumeSeen> volumes = SceneVolumes(world, float3(0.f), float3(1.f, 0.f, 0.f), 0.8f);
    REQUIRE(volumes.size() == 1);
    uint3 size;
    const std::vector<uint3> places = VolumeAtlasPlaces(volumes, size);
    const shader::VolumeBox box = VolumeBoxFrom(volumes[0], places[0], size);
    const shader::VolumeFillConstants fill = VolumeFillFrom(volumes[0], places[0], 0u, 0u);
    for (const float3& local : { float3(0.f), float3(1.f), float3(0.2f, 0.9f, 0.4f) })
    {
        const float3 back = Through(box.toLocalX, box.toLocalY, box.toLocalZ, Through(fill.toWorldX, fill.toWorldY, fill.toWorldZ, local));
        CHECK(length(back - local) < 1e-4f);
    }
    // Its middle is the object's place, and its sides as long as the object is scaled.
    CHECK(length(Through(fill.toWorldX, fill.toWorldY, fill.toWorldZ, float3(0.5f)) - float3(3.f, 1.f, -2.f)) < 1e-4f);
    CHECK(length(Through(fill.toWorldX, fill.toWorldY, fill.toWorldZ, float3(1.f, 0.f, 0.f))
        - Through(fill.toWorldX, fill.toWorldY, fill.toWorldZ, float3(0.f))) == doctest::Approx(4.f));
    CHECK(fill.edge.x == doctest::Approx(0.125f));   // (0.5 m of 4)
    CHECK(fill.edge.z == doctest::Approx(0.5f));     // (0.5 m of 1: the whole way in)
    CHECK(VolumesReach(volumes, float3(0.f)) > volumes[0].distance);
}

TEST_CASE("Volumes: at most eight, those in view first and then the nearest; none that's off or too far")
{
    SceneWorld world;
    SceneDocument document(world);
    const Guid prefab = VolumePrefab(document);
    for (int i = 0; i < 9; ++i)
        AddVolume(document, prefab, float3(10.f + 4.f * float(i), 0.f, 0.f), float3(1.f));
    const flecs::entity behind = AddVolume(document, prefab, float3(-5.f, 0.f, 0.f), float3(1.f));
    AddVolume(document, prefab, float3(3.f, 0.f, 0.f), float3(1.f), { { "enabled", false } });
    AddVolume(document, prefab, float3(8.f, 0.f, 0.f), float3(1.f), { { "maxDistance", 5.0 } });
    AddVolume(document, prefab, float3(8.f, 0.f, 0.f), float3(1.f, 0.f, 1.f));   // (flat: nothing in it)
    world.UpdateTransforms();
    size_t outOf = 0;
    std::vector<VolumeSeen> volumes = SceneVolumes(world, float3(0.f), float3(1.f, 0.f, 0.f), 0.8f, VOLUMES_MOST, &outOf);
    CHECK(outOf == 10);
    REQUIRE(volumes.size() == 8);
    for (const VolumeSeen& volume : volumes)
    {
        CHECK(volume.entity != behind.id());
        CHECK(volume.distance < 38.f);
    }
    // Looking the other way, the one behind is in.
    volumes = SceneVolumes(world, float3(0.f), float3(-1.f, 0.f, 0.f), 0.8f);
    CHECK(std::any_of(volumes.begin(), volumes.end(), [&](const VolumeSeen& volume) { return volume.entity == behind.id(); }));
}

TEST_CASE("Volumes: one fades out over the last of its Max Distance")
{
    SceneWorld world;
    SceneDocument document(world);
    const Guid prefab = VolumePrefab(document);
    AddVolume(document, prefab, float3(0.f), float3(2.f), { { "maxDistance", 20.0 } });
    world.UpdateTransforms();
    const auto at = [&](float x) { return SceneVolumes(world, float3(x, 0.f, 0.f), float3(-1.f, 0.f, 0.f), 0.8f); };
    REQUIRE(at(0.f).size() == 1);
    CHECK(at(0.f)[0].distance == doctest::Approx(0.f));   // (inside it)
    CHECK(at(11.f)[0].strength == doctest::Approx(1.f));
    CHECK(at(19.5f)[0].strength == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(at(21.5f).empty());
}

TEST_CASE("Volumes: the component takes Volume shaders only, and Create > Volume makes one with Mist")
{
    const ValueType* type = FindValueType("Volume");
    REQUIRE(type);
    const ValueField* shader = FindValueField(*type, "shader");
    REQUIRE(shader);
    CHECK(shader->kind == ValueKind::Shader);
    CHECK(std::string(shader->choices) == "Volume");
    const PrefabFileData object = VolumeObject();
    const PrefabEntityData& made = object.entities.front();
    const auto volume = std::find_if(made.components.begin(), made.components.end(),
        [](const ComponentData& component) { return component.id.rfind("Volume#", 0) == 0; });
    REQUIRE(volume != made.components.end());
    std::string error;
    for (const std::string& name : volume->fields.getMemberNames())
        CHECK_MESSAGE(CheckValueField(*type, name, volume->fields[name], error), name, ": ", error);
    CHECK(volume->fields["shader"].asString() == kMistShader.ToString());
}

TEST_CASE("Volumes: whether a shader moves (its box is filled again each frame) and whether it glows")
{
    const auto parse = [](const std::string& code) {
        ShaderHeader header;
        std::vector<std::string> errors;
        REQUIRE(ParseShaderHeader("// [Shader] name \"V\" model Volume\nvoid Volume(VolumeInput input, inout VolumeOutput o)\n{\n" + code + "\n}\n", header, errors));
        return header;
    };
    CHECK_FALSE(parse("o.density *= input.local.x;").volumeMoves);
    CHECK_FALSE(parse("o.density *= input.local.x;").volumeGlows);
    CHECK(parse("o.density *= frac(input.time);").volumeMoves);
    CHECK(parse("o.density += ComputeTexture(0, input.local.xz).x;").volumeMoves);
    CHECK(parse("o.emission = float3(1, 0, 0);").volumeGlows);
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    const SurfaceShader* mist = library.Find(kMistShader);
    REQUIRE(mist);
    CHECK(mist->header.volumeMoves);
    CHECK_FALSE(mist->header.volumeGlows);
}

TEST_CASE("Volumes: a glowing one is split into about cubes, at most 64 lights, and gives off as much light as its cells do")
{
    CHECK(all(VolumeLightChunks(uint3(96u, 96u, 96u)) == uint3(4u)));
    CHECK(all(VolumeLightChunks(uint3(96u, 48u, 4u)) == uint3(4u, 2u, 1u)));
    CHECK(all(VolumeLightChunks(uint3(4u, 128u, 20u)) == uint3(1u, 4u, 1u)));
    SceneWorld world;
    SceneDocument document(world);
    const Guid prefab = VolumePrefab(document);
    AddVolume(document, prefab, float3(3.f, 1.f, -2.f), float3(4.f, 2.f, 1.f), {}, float3(20.f, 35.f, 10.f));
    AddVolume(document, prefab, float3(3.f, 1.f, 2.f), float3(1.f), { { "lightsScene", false } });
    world.UpdateTransforms();
    const std::vector<VolumeSeen> volumes = SceneVolumes(world, float3(0.f), float3(1.f, 0.f, 0.f), 0.8f);
    REQUIRE(volumes.size() == 2);
    const size_t lit = volumes[0].lights ? 0 : 1;
    CHECK(volumes[lit].lights);
    CHECK_FALSE(volumes[1 - lit].lights);
    const shader::VolumeLightConstants lights = VolumeLightsFrom(volumes[lit], uint3(0u, 0u, 8u), 5u);
    CHECK(lights.firstLight == 5u);
    CHECK(lights.atlasAt.z == 8u);
    // All its cells together: the box's 8 cubic metres, turned or not.
    CHECK(lights.cellVolume * float(lights.cells.x * lights.cells.y * lights.cells.z) == doctest::Approx(8.f));
}

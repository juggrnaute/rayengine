// RayEngine tests - Volume shaders, and the Fog's own (decision 0025).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "render/Zeroed.h"
#include "assets/MaterialAsset.h"
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneFog.h"
#include "render/ShaderBuild.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const std::string kSource = RAY_SOURCE_DIR;

    std::string ReadText(const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

    SurfaceShaderLibrary Library()
    {
        SurfaceShaderLibrary library;
        std::vector<std::string> warnings;
        library.Load(kSource + "/shaders/library", "library/", warnings);
        REQUIRE(warnings.empty());
        return library;
    }
}

TEST_CASE("Volume shaders: `model Volume` is a shader of its own kind, not a surface's")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Haze\" model Volume\n// [Property] float Amount = 0.5 range(0, 1) \"Amount\"\n", header, errors));
    CHECK(header.model == ShadingModel::Volume);
    CHECK_FALSE(IsSurfaceModel(header.model));
    CHECK(std::string(ShadingModelName(header.model)) == "Volume");
    for (const char* line : { "// [Shader] name \"P\" model Volume cutout\n", "// [Shader] name \"P\" model Volume lean\n",
             "// [Shader] name \"P\" model Volume deform\n" })
    {
        CAPTURE(line);
        ShaderHeader refused;
        errors.clear();
        CHECK_FALSE(ParseShaderHeader(line, refused, errors));
        REQUIRE_FALSE(errors.empty());
        CHECK(errors.front().find("a Volume shader can't") != std::string::npos);
    }
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"P\" model Volume\n// [Property] float Volume = 1 \"Volume\"\n", header, errors));
}

TEST_CASE("Volume shaders: the library's Mist, and the generated code run only by the passes that ask for it")
{
    const SurfaceShaderLibrary library = Library();
    const SurfaceShader* mist = library.Find(kMistShader);
    REQUIRE(mist);
    CHECK(mist->header.name == "Mist");
    CHECK(mist->header.model == ShadingModel::Volume);
    for (const char* setting : { "Patchiness", "PatchSize", "Flatness", "Drift", "Churn" })
        CHECK(mist->header.Find(setting));
    CHECK(MeshShaderIndex(library, kMistShader) == library.StandardIndex());   // (on a mesh: Standard)

    const std::string number = std::to_string(library.IndexOf(kMistShader));
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    const size_t include = generated.find("Mist.surface.hlsl\"");
    REQUIRE(include != std::string::npos);
    const size_t guard = generated.rfind("#if defined(RAY_RUNS_VOLUMES)", include);
    REQUIRE(guard != std::string::npos);
    CHECK(generated.find("#endif", guard) > include);
    CHECK(generated.find("Volume_" + number + "(input, o);") != std::string::npos);
    CHECK(generated.find("Surface_" + number + "(") == std::string::npos);
    CHECK(generated.find("Opacity_" + number + "(") == std::string::npos);

    // The passes that run them say so: the fog's own, and the Reference's two.
    CHECK(PassKinds("// [Runs] volumes\n", false) == kRunsVolumes);
    CHECK((kRunsAll & kRunsVolumes) == 0u);
    CHECK(PassKinds(ReadText(kSource + "/shaders/fog/FogVolume.hlsl"), false) == kRunsVolumes);
    CHECK((PassKinds(ReadText(kSource + "/shaders/PathTrace.hlsl"), false) & kRunsVolumes) != 0u);
    CHECK((PassKinds(ReadText(kSource + "/shaders/PathTraceDxr.hlsl"), true) & kRunsVolumes) != 0u);
    // The fog's other passes read what it made: a project's Volume shader compiles into none of them.
    for (const char* pass : { "FogLight", "FogIntegrate", "FogAccumulate" })
        CHECK((PassKinds(ReadText(kSource + "/shaders/fog/" + pass + ".hlsl"), false) & kRunsVolumes) == 0u);
}

TEST_CASE("Volume shaders: the Fog's settings have a place of their own in the property buffer")
{
    CHECK(kVolumeBlockOffset == kComputeBlockOffset + sizeof(SurfaceBlock));
    CHECK(SurfaceBlockOffset(0) == kVolumeBlockOffset + sizeof(SurfaceBlock));
    CHECK(ReadText(kSource + "/shaders/surface/SurfaceProperties.hlsli").find("#define VOLUME_BLOCK (4 * SURFACE_BLOCK_BYTES)") != std::string::npos);
}

TEST_CASE("Fog: its Shader is None until one is picked, and the fog that counts hands it over with its settings")
{
    const ValueType* type = FindValueType("HeightFog");
    REQUIRE(type);
    const ValueField* shader = FindValueField(*type, "shader");
    REQUIRE(shader);
    CHECK(shader->kind == ValueKind::Shader);
    CHECK(std::string(shader->choices) == "Volume");
    CHECK(DefaultValue(*shader).asString().empty());
    CHECK(ComponentOwnShader("HeightFog").IsNull());   // (so the Inspector offers None)
    std::string error;
    CHECK(CheckValueField(*type, "shader.PatchSize", Json::Value(20.0), error));

    SceneWorld world;
    SceneDocument document(world);
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "a1b2c3d4";
    root.name = "Fog";
    root.components = { ComponentData{ "HeightFog#00f0" } };
    prefab.entities.push_back(root);
    const Guid guid = Guid::Generate();
    document.SetPrefab(guid, "Fog.prefab", prefab);
    const flecs::entity a = document.AddInstance(guid, float3(0.f));

    HeightFog chosen;
    shader::FogConstants constants = SceneFog(world, nullptr, HeightFog::Quality::High, &chosen);
    CHECK(constants.enabled == 1u);
    CHECK(constants.shaded == 0u);   // (the viewer sets it, once it has found the shader)
    CHECK(chosen.shader.IsNull());
    REQUIRE(document.SetOverride(a, "HeightFog#00f0", "shader", kMistShader.ToString(), error));
    REQUIRE(document.SetOverride(a, "HeightFog#00f0", "shader.PatchSize", 20.0, error));
    constants = SceneFog(world, nullptr, HeightFog::Quality::High, &chosen);
    CHECK(chosen.shader == kMistShader);
    CHECK(chosen.settings["PatchSize"].asFloat() == doctest::Approx(20.f));
    // Nothing else of the fog changes with a shader on.
    CHECK(constants.density == doctest::Approx(1.f / 200.f));

    // Spray and lit particles in a scene without fog make a fog of no thickness: never a shaded one.
    CHECK(FogForSpray(Zeroed<shader::FogConstants>(), 50.f).shaded == 0u);
}

TEST_CASE("Volume shaders: the guide's samples have a Volume shader's header and function")
{
    const std::string guide = ReadText(kSource + "/docs/shaders.md");
    size_t at = 0, samples = 0;
    while ((at = guide.find("```hlsl\n", at)) != std::string::npos)
    {
        const size_t start = at + 8, end = guide.find("```", start);
        REQUIRE(end != std::string::npos);
        const std::string block = guide.substr(start, end - start);
        at = end + 3;
        if (block.find("model Volume") == std::string::npos)
            continue;
        ++samples;
        CAPTURE(block);
        ShaderHeader header;
        std::vector<std::string> errors;
        CHECK(ParseShaderHeader(block, header, errors));
        CHECK(block.find("void Volume(VolumeInput input, inout VolumeOutput o)") != std::string::npos);
    }
    CHECK(samples == 6);
}

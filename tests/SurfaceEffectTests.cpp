// RayEngine tests - surface effects (2026-11-26): a project's own step after every surface's shader.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "assets/MaterialAsset.h"
#include "assets/MaterialResolve.h"
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"
#include "render/ScenePost.h"
#include "scene/ComponentReflection.h"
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

    // The guide's sample effect (Dust): the ```hlsl block of docs/shaders.md that says `model SurfaceEffect`.
    std::string GuideSample()
    {
        const std::string guide = ReadText(kSource + "/docs/shaders.md");
        size_t at = 0;
        while ((at = guide.find("```hlsl\n", at)) != std::string::npos)
        {
            const size_t start = at + 8, end = guide.find("```", start);
            if (end == std::string::npos)
                break;
            const std::string block = guide.substr(start, end - start);
            if (block.find("model SurfaceEffect") != std::string::npos)
                return block;
            at = end + 3;
        }
        return {};
    }
}

TEST_CASE("Surface effects: `model SurfaceEffect` is a shader of its own kind, not a surface's")
{
    // (2026-11-26: copies of the library's shaders "take an eternity to compile"; one step after
    // every surface's shader instead.)
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Weather\" model SurfaceEffect\n// [Property] float Wetness = 0 range(0, 1) \"Wetness\"\n", header, errors));
    CHECK(header.model == ShadingModel::SurfaceEffect);
    CHECK_FALSE(IsSurfaceModel(header.model));
    CHECK(std::string(ShadingModelName(ShadingModel::SurfaceEffect)) == "SurfaceEffect");
    REQUIRE(header.properties.size() == 1);
    // What only a surface has is refused, and a property can't take the function's name.
    for (const char* line : { "// [Shader] name \"L\" model SurfaceEffect cutout\n", "// [Shader] name \"L\" model SurfaceEffect lean\n",
             "// [Shader] name \"L\" model SurfaceEffect deform\n", "// [Shader] name \"L\" model SurfaceEffect terrain\n" })
    {
        CAPTURE(line);
        ShaderHeader refused;
        errors.clear();
        CHECK_FALSE(ParseShaderHeader(line, refused, errors));
    }
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"L\" model SurfaceEffect\n// [Property] float SurfaceEffect = 1 \"E\"\n", header, errors));
}

TEST_CASE("Surface effects: the library's is Weather; a project's own is run by its number after a surface's shader, on a block of its own")
{
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(kSource + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    // Weather: the one the engine has, compiled with it (a project using it has nothing to compile), dry
    // and snowless until a slider moves.
    size_t effects = 0;
    for (const SurfaceShader& shader : library.Shaders())
        effects += shader.header.model == ShadingModel::SurfaceEffect ? 1 : 0;
    CHECK(effects == 1);
    const SurfaceShader* weather = library.Find(kWeatherShader);
    REQUIRE(weather);
    CHECK(weather->header.name == "Weather");
    CHECK(weather->header.model == ShadingModel::SurfaceEffect);
    for (const char* wanted : { "Wetness", "Puddles", "PuddleSize", "Snow", "SnowColor" })
    {
        CAPTURE(wanted);
        CHECK(weather->header.Find(wanted));
    }
    CHECK(weather->header.Find("Wetness")->defaults.x == 0.f);
    CHECK(weather->header.Find("Snow")->defaults.x == 0.f);
    CHECK(ComponentOwnShader("SurfaceEffect") == kWeatherShader);
    const std::string none = GenerateSurfaceShaders(library.Shaders());
    CHECK(none.find("void RunSurfaceEffect(uint shader, SurfaceInput input, inout SurfaceOutput o)\n{") != std::string::npos);
    const std::string weatherNumber = std::to_string(library.IndexOf(kWeatherShader));
    CHECK(none.find("        SurfaceEffect_" + weatherNumber + "(input, o);\n") != std::string::npos);

    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("ray-surface-effect-tests-" + Guid::Generate().ToString());
    std::filesystem::create_directories(folder);
    const std::filesystem::path file = folder / "Dust.surface.hlsl";
    {
        std::ofstream out(file, std::ios::binary);
        out << "// [Shader] name \"Dust\" model SurfaceEffect\n// [Property] float Amount = 0.5 range(0, 1) \"Amount\"\n"
               "void SurfaceEffect(SurfaceInput input, inout SurfaceOutput o) { o.roughness = lerp(o.roughness, 0.9, Amount); }\n";
    }
    const Guid dust = Guid::Generate();
    const size_t engine = library.Shaders().size();
    library.AddProjectShaders({ { "Shaders/Dust.surface.hlsl", file, dust } }, warnings);
    REQUIRE(warnings.empty());
    REQUIRE(library.Shaders().size() == engine + 1);
    const std::string number = std::to_string(engine);
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    // Its function under a name of its own, its properties bound as a material's (after the two
    // words every block starts with)...
    CHECK(generated.find("#define SurfaceEffect SurfaceEffect_" + number + "\n#define Amount SurfaceFloat(2)\n#include \"" + file.generic_string() + "\"\n#undef SurfaceEffect\n") != std::string::npos);
    // ...run by its number, in every pass that runs surfaces (no RAY_SURFACE_HIT guard: a surface of
    // any shader can be under it), and never as a surface itself.
    CHECK(generated.find("    case " + number + ":\n        SurfaceEffect_" + number + "(input, o);\n        break;\n") != std::string::npos);
    CHECK(generated.find("Surface_" + number + "(") == std::string::npos);
    CHECK(generated.find("Opacity_" + number + "(") == std::string::npos);
    // A material that names it by mistake is drawn as Standard.
    CHECK(MeshShaderIndex(library, dust) == library.StandardIndex());
    CHECK(MeshShaderIndex(library, kWeatherShader) == library.StandardIndex());

    // Its settings fill a block as a material's do; with no effect the block says so (never zeros:
    // 0 is Standard's number).
    MaterialValues values;
    Json::Value settings(Json::objectValue);
    settings["Amount"] = 0.25;
    std::string error;
    REQUIRE(ReadMaterialValues(settings, values, error));
    const SurfaceBlock block = FillSurfaceBlock(int(engine), library.Shaders()[engine].header, values,
        [](const ShaderProperty&, const MaterialValue&) { return -1; });
    CHECK(block[0] == engine);
    float amount;
    std::memcpy(&amount, &block[2], sizeof(amount));
    CHECK(amount == 0.25f);
    CHECK(NoSurfaceEffectBlock()[0] == kNoSurfaceEffect);
    CHECK(kNoSurfaceEffect != 0u);
    std::filesystem::remove_all(folder);
}

TEST_CASE("Surface effects: the blocks' places: the engine's, the effect's, then the materials'; a material's Ignore Surface Effect in its Alpha Clip's sign")
{
    // shaders/surface/SurfaceProperties.hlsli reads the same: SURFACE_EFFECT_BLOCK, SurfaceBlockOf, SurfaceFlags.
    CHECK(kSurfaceEffectOffset == sizeof(SurfaceBlock));
    CHECK(SurfaceBlockOffset(0) == 5 * sizeof(SurfaceBlock));   // (the Sky's, the compute textures' and the Fog's Shader's blocks between: tests/SkyDetailTests.cpp)
    CHECK(kSurfaceEngineWords == 2);   // (no third word: the clouds' block, laid out as a material's, is full)
    CHECK(kSurfaceIgnoresEffectBit == 0x80000000u);
    // The sign of a number from 0 to 1: the clip reads the same without it, opaque (0) still not a cutout.
    for (const float clip : { 0.f, 0.5f, 1.f })
    {
        uint32_t word;
        std::memcpy(&word, &clip, sizeof(word));
        word |= kSurfaceIgnoresEffectBit;
        float read;
        std::memcpy(&read, &word, sizeof(read));
        CHECK(std::abs(read) == clip);
    }
    const std::string hlsl = ReadText(kSource + "/shaders/surface/SurfaceProperties.hlsli");
    CHECK(hlsl.find("uint SurfaceBlockOf(uint material) { return (material + 5) * SURFACE_BLOCK_BYTES; }") != std::string::npos);
    CHECK(hlsl.find("#define SURFACE_EFFECT_BLOCK SURFACE_BLOCK_BYTES") != std::string::npos);
    CHECK(hlsl.find("#define SURFACE_EFFECT_NONE 0xFFFFFFFFu") != std::string::npos);
    CHECK(hlsl.find("#define SURFACE_IGNORES_EFFECT_BIT 0x80000000u") != std::string::npos);
    CHECK(hlsl.find("float SurfaceAlphaClip() { return abs(SurfaceFloat(1)); }") != std::string::npos);
    // Where it runs: after the surface's shader and its decals, not on water or glass or a material that
    // ignores it, and never changing the light a surface gives off.
    const std::string access = ReadText(kSource + "/shaders/SceneAccess.hlsli");
    const size_t decals = access.find("ApplyDecals(input, coneWidth, surface);");
    const size_t effect = access.find("RunSurfaceEffect(effectShader, input, surface);");
    REQUIRE(decals != std::string::npos);
    REQUIRE(effect != std::string::npos);
    CHECK(decals < effect);
    CHECK(access.find("effectShader != SURFACE_EFFECT_NONE && shadingModel != SHADING_MODEL_TRANSPARENT") != std::string::npos);
    CHECK(access.find("&& !SurfaceIgnoresEffect())") != std::string::npos);
    CHECK(access.find("abs(asfloat(t_SurfaceProperties.Load(s_SurfaceBlock + 4))) > 0.0") != std::string::npos);
    CHECK(access.find("surface.emission = emission;", effect) != std::string::npos);
}

TEST_CASE("Surface effects: a material's Ignore Surface Effect is kept in its file, off by default")
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("ray-surface-effect-material-" + Guid::Generate().ToString());
    std::filesystem::create_directories(folder);
    const std::filesystem::path file = folder / "Awning.material";
    MaterialAsset material;
    CHECK_FALSE(material.ignoreSurfaceEffect);
    std::string error;
    REQUIRE(WriteMaterialFile(file, material, error));
    CHECK(ReadText(file.string()).find("ignoreSurfaceEffect") == std::string::npos);   // (off: not written)
    material.ignoreSurfaceEffect = true;
    REQUIRE(WriteMaterialFile(file, material, error));
    MaterialAsset read;
    REQUIRE(ReadMaterialFile(file, read, error));
    CHECK(read.ignoreSurfaceEffect);
    {
        std::ofstream out(file, std::ios::binary);
        out << "{ \"version\": 2, \"ignoreSurfaceEffect\": \"yes\" }";
    }
    CHECK_FALSE(ReadMaterialFile(file, read, error));
    CHECK(error.find("ignoreSurfaceEffect") != std::string::npos);
    std::filesystem::remove_all(folder);
}

TEST_CASE("Surface effects: the guide's sample is a SurfaceEffect shader that does nothing at 0")
{
    const std::string sample = GuideSample();
    REQUIRE_FALSE(sample.empty());
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(sample, header, errors));
    CHECK(errors.empty());
    CHECK(header.model == ShadingModel::SurfaceEffect);
    CHECK(header.name == "Dust");
    CHECK(sample.find("void SurfaceEffect(SurfaceInput input, inout SurfaceOutput o)") != std::string::npos);
    CHECK(header.Find("Amount"));
    CHECK(header.Find("DustColor"));
    CHECK(sample.find("if (Amount <= 0.0)\n        return;") != std::string::npos);
    // The guide's table of Weather's settings names the library shader's own.
    const std::string guide = ReadText(kSource + "/docs/shaders.md");
    for (const char* label : { "| **Wetness** (0 to 1) |", "| **Puddles** (0 to 1) |", "| **Puddle Size** |", "| **Snow** (0 to 1) |", "| **Snow Color** |" })
    {
        CAPTURE(label);
        CHECK(guide.find(label) != std::string::npos);
    }
}

TEST_CASE("Surface Effect: a component with a shader choice of the SurfaceEffect kind, Weather until another is picked")
{
    const ValueType* type = FindValueType("SurfaceEffect");
    REQUIRE(type);
    CHECK(ComponentLabel("SurfaceEffect") == "Surface Effect");
    CHECK(AddComponentGroupOf("SurfaceEffect") == "Atmosphere");   // (with the sky and the fog: weather, mostly)
    CHECK(HoldsShaderSettings(*type));   // (so code sets its settings by name: SetShaderValue)
    bool shaderField = false;
    for (const ValueField& field : type->fields)
        if (std::string(field.name) == "shader")
        {
            shaderField = true;
            CHECK(field.kind == ValueKind::Shader);
            CHECK(std::string(field.choices) == "SurfaceEffect");   // (the dropdown: the project's Surface Effect shaders)
        }
    CHECK(shaderField);
    CHECK(ComponentOwnShader("SurfaceEffect") == kWeatherShader);   // (no shader to write or compile for rain and snow)
    bool addable = false;
    for (const auto& entry : AddableComponents())
        addable = addable || entry.first == "SurfaceEffect";
    CHECK(addable);
}

TEST_CASE("Surface Effect: the first one on counts, with its shader and settings; off or none, nothing")
{
    SceneWorld world;
    SceneDocument document(world);
    SurfaceEffect effect;
    size_t on = 9;
    CHECK_FALSE(SceneSurfaceEffect(world, effect, &on));
    CHECK(on == 0);

    const Guid shader = Guid::Generate();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "a1b2c3d4";
    root.name = "Atmosphere";
    ComponentData data{ "SurfaceEffect#00a1" };
    data.fields["shader"] = shader.ToString();
    data.fields["shader.Wetness"] = 0.7;
    root.components = { data };
    prefab.entities.push_back(root);
    const Guid prefabGuid = Guid::Generate();
    document.SetPrefab(prefabGuid, "Atmosphere.prefab", prefab);
    const flecs::entity a = document.AddInstance(prefabGuid, float3(0.f));
    REQUIRE(SceneSurfaceEffect(world, effect, &on));
    CHECK(on == 1);
    CHECK(effect.shader == shader);
    CHECK(effect.settings["Wetness"].asFloat() == doctest::Approx(0.7f));

    std::string error;
    REQUIRE(document.SetOverride(a, "SurfaceEffect#00a1", "enabled", false, error));
    CHECK_FALSE(SceneSurfaceEffect(world, effect, &on));
    CHECK(on == 0);
}

TEST_CASE("A field that isn't one: the error names the fields there are (and a shader's settings, where the component has them)")
{
    // (the author's agentTest, 2026-11-26: an agent set a Point Light's "color"; the field is "colour", and
    // the error gave it nothing to go on.)
    std::string error;
    const ValueType* light = FindValueType("PointLight");
    REQUIRE(light);
    CHECK_FALSE(CheckValueField(*light, "color", Json::Value(1.0), error));
    CHECK(error.find("Point Light has no field \"color\". Its fields: ") == 0);
    CHECK(error.find("colour") != std::string::npos);
    CHECK(error.find("intensity") != std::string::npos);
    CHECK(error.find("shader") == std::string::npos);
    const ValueType* effect = FindValueType("SurfaceEffect");
    REQUIRE(effect);
    CHECK_FALSE(CheckValueField(*effect, "wetness", Json::Value(1.0), error));
    CHECK(error.find("its shader's settings as \"shader.<Name>\"") != std::string::npos);
}

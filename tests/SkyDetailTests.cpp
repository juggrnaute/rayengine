// Sky detail (2026-11-26): a Sky shader's SkyDetail function, run for each ray that reaches the sky (the
// stars of Sky Atmosphere), on the Sky's block in the scene's property buffer. No GPU.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cstring>
#include <fstream>
#include <sstream>
#include <json/json.h>
#include "assets/MaterialAsset.h"
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"
#include "render/ShaderBuild.h"

using namespace ray;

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
}

TEST_CASE("Sky detail: `detail` on a Sky shader's line, and on the properties only its SkyDetail reads")
{
    // (2026-11-26, on stars: sliders bolted onto the engine's sky lookup "seems a bit hacky";
    // a second function of the Sky shader instead.)
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Night\" model Sky detail\n// [Property] color Tint = (1, 1, 1) \"Tint\"\n"
                              "// [Property] float Stars = 0 range(0, 1) \"Stars\" detail\n// [Property] color StarTint = (1, 1, 1) \"Star Tint\" detail\n",
        header, errors));
    CHECK(header.skyDetail);
    REQUIRE(header.properties.size() == 3);
    CHECK_FALSE(header.properties[0].detail);
    CHECK(header.properties[1].detail);
    CHECK(header.properties[2].detail);
    // Without it a Sky shader is as before.
    ShaderHeader plain;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Day\" model Sky\n", plain, errors));
    CHECK_FALSE(plain.skyDetail);
    // Refused: on another kind of shader; a `detail` property without `detail` on the line; a property
    // with the function's name.
    for (const char* text : { "// [Shader] name \"S\" model Standard detail\n", "// [Shader] name \"S\" model Clouds detail\n",
             "// [Shader] name \"S\" model Sky\n// [Property] float Stars = 0 \"Stars\" detail\n",
             "// [Shader] name \"S\" model Sky detail\n// [Property] float SkyDetail = 0 \"Sky Detail\"\n" })
    {
        CAPTURE(text);
        ShaderHeader refused;
        std::vector<std::string> why;
        CHECK_FALSE(ParseShaderHeader(text, refused, why));
        CHECK_FALSE(why.empty());
    }
}

TEST_CASE("Sky detail: the library's Sky Atmosphere has stars, none until its Stars is raised; run by its number")
{
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(kSource + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    const SurfaceShader* sky = library.Find(kSkyAtmosphereShader);
    REQUIRE(sky);
    CHECK(sky->header.skyDetail);
    CHECK(sky->header.atmosphere);
    CHECK_FALSE(sky->header.animated);   // (its twinkle is the detail's: the map isn't drawn again for it)
    for (const char* wanted : { "Stars", "StarBrightness", "StarSize", "StarTwinkle", "StarRotation" })
    {
        CAPTURE(wanted);
        const ShaderProperty* property = sky->header.Find(wanted);
        REQUIRE(property);
        CHECK(property->detail);
    }
    CHECK(sky->header.Find("Stars")->defaults.x == 0.f);   // (a sky as before until it's raised)
    for (const char* map : { "Haze", "GroundColor", "Tint" })
        CHECK_FALSE(sky->header.Find(map)->detail);
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    const std::string number = std::to_string(library.IndexOf(kSkyAtmosphereShader));
    CHECK(generated.find("#define Sky Sky_" + number + "\n#define SkyDetail SkyDetail_" + number + "\n") != std::string::npos);
    CHECK(generated.find("float3 RunSkyDetail(uint shader, SkyInput input)\n{") != std::string::npos);
    CHECK(generated.find("    case " + number + ":\n        return SkyDetail_" + number + "(input);\n") != std::string::npos);
    // A Sky shader without `detail` has no case (it has no such function): the library's Sky Gradient.
    for (size_t i = 0; i < library.Shaders().size(); ++i)
        if (library.Shaders()[i].header.model == ShadingModel::Sky && int(i) != library.IndexOf(kSkyAtmosphereShader))
        {
            CHECK_FALSE(library.Shaders()[i].header.skyDetail);
            CHECK(generated.find("SkyDetail_" + std::to_string(i) + "(input)") == std::string::npos);
        }
}

TEST_CASE("Sky detail: the Sky's block's place, and the map's block without the settings only the detail reads")
{
    // shaders/surface/SurfaceProperties.hlsli reads the same: SKY_BLOCK, SKY_DETAIL_NONE, SurfaceBlockOf.
    CHECK(kSkyBlockOffset == 2 * sizeof(SurfaceBlock));
    CHECK(kSkyBlockOffset == kSurfaceEffectOffset + sizeof(SurfaceBlock));
    CHECK(kComputeBlockOffset == kSkyBlockOffset + sizeof(SurfaceBlock));   // (then the compute passes' textures: decision 0024)
    CHECK(SurfaceBlockOffset(0) == kComputeBlockOffset + sizeof(SurfaceBlock));
    CHECK(NoComputeTexturesBlock()[0] == 0xFFFFFFFFu);
    CHECK(NoSkyDetailBlock()[0] == kNoSkyDetail);
    const std::string hlsl = ReadText(kSource + "/shaders/surface/SurfaceProperties.hlsli");
    CHECK(hlsl.find("#define SKY_BLOCK (2 * SURFACE_BLOCK_BYTES)") != std::string::npos);
    CHECK(hlsl.find("#define SKY_DETAIL_NONE 0xFFFFFFFFu") != std::string::npos);
    CHECK(ReadText(kSource + "/shaders/sky/Sky.hlsl").find("s_SurfaceBlock = SKY_BLOCK;") != std::string::npos);

    // Turning the stars (game code, every frame) changes the block the rays read, not the one the
    // sky's map is drawn from: the map isn't drawn again. Its Tint does change it.
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(kSource + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    const int index = library.IndexOf(kSkyAtmosphereShader);
    REQUIRE(index >= 0);
    const ShaderHeader& header = library.Shaders()[size_t(index)].header;
    auto block = [&](const char* name, const Json::Value& value) {
        Json::Value settings(Json::objectValue);
        settings["Stars"] = 1.0;
        settings[name] = value;
        MaterialValues values;
        std::string error;
        REQUIRE(ReadMaterialValues(settings, values, error));
        return FillSurfaceBlock(index, header, values, [](const ShaderProperty&, const MaterialValue&) { return -1; });
    };
    const SurfaceBlock still = block("StarRotation", Json::Value(0.0)), turned = block("StarRotation", Json::Value(90.0));
    CHECK(still != turned);
    CHECK(SkyMapBlock(header, still) == SkyMapBlock(header, turned));
    CHECK(SkyMapBlock(header, still)[0] == uint32_t(index));
    Json::Value red(Json::arrayValue);
    red.append(1.0), red.append(0.0), red.append(0.0);
    CHECK(SkyMapBlock(header, block("Tint", red)) != SkyMapBlock(header, still));
}

TEST_CASE("Sky detail: the passes whose rays look at the sky name `sky` on their [Runs] line; the lighting's don't run it")
{
    // (A project's compile leaves out the kinds a pass doesn't name: a pass that ran SkyDetail without
    // naming it would fail to compile there, though the engine's own build passes.)
    for (const char* file : { "/shaders/lighting/GBufferInitial.hlsl", "/shaders/lighting/ReflectionLayer.hlsl", "/shaders/PathTrace.hlsl" })
    {
        CAPTURE(file);
        CHECK((PassKinds(ReadText(kSource + file), false) & kRunsSky) != 0);
    }
    for (const char* file : { "/shaders/lighting/GBufferDxr.hlsl", "/shaders/PathTraceDxr.hlsl" })
    {
        CAPTURE(file);
        CHECK((PassKinds(ReadText(kSource + file), true) & kRunsSky) != 0);
    }
    // Only what is looked at: bounce light's rays and the fog read the map, which has no stars in it.
    for (const char* file : { "/shaders/lighting/PathTracer.hlsli", "/shaders/lighting/Bridge.hlsli", "/shaders/fog/FogLight.hlsl", "/shaders/fog/FogSky.hlsli" })
    {
        CAPTURE(file);
        CHECK(ReadText(kSource + file).find("SkyDetail") == std::string::npos);
    }
}

TEST_CASE("Sky detail: the guide's two samples (a moon, the Black Hole) are Sky shaders with a SkyDetail, their detail settings marked")
{
    // (Black Hole: 2026-11-26: "not in the engine but as something someone could copy in
    // themselves." That it compiles as pasted: tests/ShaderBuildTests.cpp.)
    const std::string guide = ReadText(kSource + "/docs/shaders.md");
    size_t found = 0;
    for (size_t at = 0; (at = guide.find("```hlsl\n", at)) != std::string::npos;)
    {
        const size_t start = at + 8, end = guide.find("\n```", start);
        REQUIRE(end != std::string::npos);
        const std::string sample = guide.substr(start, end - start);
        at = end + 4;
        if (sample.find("model Sky") == std::string::npos || sample.find(" detail\n") == std::string::npos
            || sample.find("float3 SkyDetail(SkyInput input)") == std::string::npos)
            continue;
        ShaderHeader header;
        std::vector<std::string> errors;
        CAPTURE(sample.substr(0, 200));
        REQUIRE(ParseShaderHeader(sample, header, errors));
        CHECK(header.model == ShadingModel::Sky);
        CHECK(header.skyDetail);
        CHECK(sample.find("float3 Sky(SkyInput input)") != std::string::npos);
        if (header.name == "Black Hole")
        {
            // What only SkyDetail reads never draws the map again; what the map reads isn't marked.
            for (const char* detail : { "Turbulence", "GasScale", "GasSpeed", "Stars", "StarBrightness", "StarSize" })
            {
                CAPTURE(detail);
                REQUIRE(header.Find(detail));
                CHECK(header.Find(detail)->detail);
            }
            for (const char* map : { "HoleSize", "DiscBrightness", "DiscLight", "SpaceColor" })
            {
                CAPTURE(map);
                REQUIRE(header.Find(map));
                CHECK_FALSE(header.Find(map)->detail);
            }
            CHECK_FALSE(header.animated);
        }
        ++found;
    }
    CHECK(found == 2);
}

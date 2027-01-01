// RayEngine - the clouds (lights and sky K4a): the Clouds component, the Clouds shader model and
// the library's Clouds Simple, the engine's block every pass reads them from, and where rays meet
// the layer.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include <cstddef>
#include <utility>
#include "render/Zeroed.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneClouds.h"
#include "render/SceneSky.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"
#include "sky/CloudGeometry.h"
#include "sky/CloudVolume.h"
#include <vector>

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kCloudsPrefab = Guid::Parse("c10dc10da1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData CloudsPrefab()
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "c10d5d3c";
        root.name = "Settings";
        ComponentData clouds{ "Clouds#c10d" };
        clouds.fields["altitude"] = 3000.0;
        clouds.fields["shadows"] = 0.5;
        clouds.fields["shader.Coverage"] = 0.7;
        root.components.push_back(clouds);
        prefab.entities.push_back(root);
        return prefab;
    }

    SurfaceShaderLibrary LoadLibrary()
    {
        SurfaceShaderLibrary library;
        std::vector<std::string> warnings;
        library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
        CHECK(warnings.empty());
        return library;
    }

    ShaderHeader Parse(const std::string& text, std::vector<std::string>& errors)
    {
        ShaderHeader header;
        ParseShaderHeader(text, header, errors);
        return header;
    }
}

TEST_CASE("Clouds: a value component, below the Sky in the list; Altitude, Shadows and a Shader of the Clouds model")
{
    const ValueType* type = FindValueType("Clouds");
    REQUIRE(type);
    CHECK(ComponentLabel("Clouds") == "Clouds");
    const Json::Value fields = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(fields["enabled"].asBool());
    CHECK(fields["altitude"].asFloat() == doctest::Approx(2000.f));
    CHECK(fields["shadows"].asFloat() == doctest::Approx(0.f));   // (none by default: 2026-11-10)
    const ValueField* shader = FindValueField(*type, "shader");
    REQUIRE(shader);
    CHECK(shader->kind == ValueKind::Shader);
    CHECK(std::string(shader->choices) == "Clouds");   // (the Shader list offers Clouds shaders)
    // Add Component lists it right after the Sky.
    const auto addable = AddableComponents();
    for (size_t i = 0; i + 1 < addable.size(); ++i)
        if (addable[i].first == "Sky")
            CHECK(addable[i + 1].first == "Clouds");
}

TEST_CASE("The renderer's clouds: the first Clouds on and drawn, with their altitude, shadows and shader settings")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kCloudsPrefab, "Settings.prefab", CloudsPrefab());
    size_t count = 0;
    CHECK_FALSE(SceneClouds(world, &count).enabled);
    CHECK(count == 0);
    const flecs::entity a = document.AddInstance(kCloudsPrefab, float3(0.f));
    SceneCloudSettings clouds = SceneClouds(world, &count);
    CHECK(count == 1);
    REQUIRE(clouds.enabled);
    CHECK(clouds.altitude == doctest::Approx(3000.f));
    CHECK(clouds.shadows == doctest::Approx(0.5f));
    CHECK(clouds.shader.IsNull());   // (none set: the component's own, Clouds)
    CHECK(ComponentOwnShader("Clouds") == kCloudsSimpleShader);   // (the flat one since 2026-10-26, the author; the volumetric one 2026-10-24 to then)
    CHECK(ComponentOwnShader("Sky") == kSkyAtmosphereShader);
    CHECK(ComponentOwnShader("StaticMesh").IsNull());
    CHECK(clouds.settings["Coverage"].asFloat() == doctest::Approx(0.7f));
    // A second one on: counted, the first still the one used.
    document.AddInstance(kCloudsPrefab, float3(0.f));
    CHECK(SceneClouds(world, &count).enabled);
    CHECK(count == 2);
    // Switched off on the instance: not counted.
    std::string error;
    REQUIRE(document.SetOverride(a, "Clouds#c10d", "enabled", false, error));
    SceneClouds(world, &count);
    CHECK(count == 1);
}

TEST_CASE("The engine's block carries the clouds: their words where Clouds.hlsli reads them, their shader's block in its second half")
{
    // (Clouds.hlsli loads the words at these byte offsets; the shader's values at CLOUD_BLOCK_OFFSET.)
    CHECK(offsetof(shader::EngineBlock, cloudShader) == 48);
    CHECK(offsetof(shader::EngineBlock, cloudAltitude) == 52);
    CHECK(offsetof(shader::EngineBlock, cloudShadows) == 56);
    CHECK(offsetof(shader::EngineBlock, clearSkyTexture) == 60);
    CHECK(offsetof(shader::EngineBlock, cloudShadowTexture) == 64);
    CHECK(offsetof(shader::EngineBlock, cloudShadowSize) == 68);
    CHECK(offsetof(shader::EngineBlock, cloudShadowCenter) == 72);
    CHECK(CLOUD_BLOCK_OFFSET + kCloudBlockWords * 4 == sizeof(SurfaceBlock));

    shader::EngineBlock engine = Zeroed<shader::EngineBlock>();
    engine.time = 12.5f;
    SceneCloudSettings clouds;
    clouds.enabled = true;
    clouds.altitude = 2500.f;
    clouds.shadows = 0.75f;
    SetEngineClouds(engine, clouds, 7, 42);
    CHECK(engine.cloudShader == 7u);
    CHECK(engine.cloudAltitude == doctest::Approx(2500.f));
    CHECK(engine.cloudShadows == doctest::Approx(0.75f));
    CHECK(engine.clearSkyTexture == 42);

    SurfaceBlock shaderBlock = {};
    for (uint32_t i = 0; i < kSurfaceBlockWords; ++i)
        shaderBlock[i] = 1000 + i;
    const SurfaceBlock block = MakeEngineBlock(engine, &shaderBlock);
    float time = 0.f;
    std::memcpy(&time, &block[0], sizeof(float));
    CHECK(time == doctest::Approx(12.5f));
    CHECK(block[12] == 7u);
    CHECK(block[CLOUD_BLOCK_OFFSET / 4] == 1000u);                                   // (its shader's number: word 0)
    CHECK(block[CLOUD_BLOCK_OFFSET / 4 + kCloudBlockWords - 1] == 1000u + kCloudBlockWords - 1);
    CHECK(block[16] == 0u);                                                           // (nothing between the two)

    // The version: the same for the same clouds whatever the time; another for other values.
    shader::EngineBlock later = engine;
    later.time = 99.f;
    CHECK(CloudVersion(MakeEngineBlock(later, &shaderBlock)) == CloudVersion(block));
    SurfaceBlock thicker = shaderBlock;
    thicker[3] += 1;
    CHECK(CloudVersion(MakeEngineBlock(engine, &thicker)) != CloudVersion(block));
    shader::EngineBlock higher = engine;
    higher.cloudAltitude = 3000.f;
    CHECK(CloudVersion(MakeEngineBlock(higher, &shaderBlock)) != CloudVersion(block));

    // No clouds (none on, or no shader): CLOUD_SHADER_NONE, and no shader block copied.
    clouds.enabled = false;
    SetEngineClouds(engine, clouds, 7, 42);
    CHECK(engine.cloudShader == CLOUD_SHADER_NONE);
    CHECK(MakeEngineBlock(engine, &shaderBlock)[CLOUD_BLOCK_OFFSET / 4] == 0u);
    clouds.enabled = true;
    SetEngineClouds(engine, clouds, CLOUD_SHADER_NONE, 42);
    CHECK(engine.cloudShader == CLOUD_SHADER_NONE);
}

TEST_CASE("The Clouds model: a shader with no surface; its properties fit in half a block")
{
    std::vector<std::string> errors;
    ShaderHeader header = Parse("// [Shader] name \"Mine\" model Clouds animated\n// [Property] float Coverage = 0.5 \"Coverage\"\n", errors);
    CHECK(errors.empty());
    CHECK(header.model == ShadingModel::Clouds);
    CHECK(header.animated);
    CHECK_FALSE(IsSurfaceModel(header.model));
    CHECK(IsSurfaceModel(ShadingModel::Standard));
    CHECK(std::string(ShadingModelName(ShadingModel::Clouds)) == "Clouds");

    for (const char* line : { "// [Shader] name \"Mine\" model Clouds cutout\n", "// [Shader] name \"Mine\" model Clouds deform\n",
             "// [Shader] name \"Mine\" model Clouds lean\n", "// [Shader] name \"Mine\" model Clouds atmosphere\n" })
    {
        errors.clear();
        Parse(line, errors);
        CHECK_FALSE(errors.empty());
    }
    // A property named after the function would break every pass's compile.
    errors.clear();
    Parse("// [Shader] name \"Mine\" model Clouds\n// [Property] float Clouds = 1 \"Clouds\"\n", errors);
    CHECK_FALSE(errors.empty());
    // Too many properties for half a block: 2 words, then 21 colours of three is 65.
    std::string many = "// [Shader] name \"Mine\" model Clouds\n";
    for (int i = 0; i < 21; ++i)
        many += "// [Property] color C" + std::to_string(i) + " = (1, 1, 1) \"C\"\n";
    errors.clear();
    Parse(many, errors);
    CHECK_FALSE(errors.empty());
}

TEST_CASE("The library's Clouds Simple (Cloud Layer until 2026-10-23): a Clouds shader that moves with time, its properties fitting the clouds' block")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    const int index = library.IndexOf(kCloudsSimpleShader);
    REQUIRE(index >= 0);
    const ShaderHeader& header = library.Shaders()[size_t(index)].header;
    CHECK(header.name == "Clouds Simple");
    CHECK(header.model == ShadingModel::Clouds);
    CHECK(header.animated);
    // Since 2026-10-26 the Clouds shader's own settings, drawn flat ("switching shaders should
    // just be swapping between it being volumetric or not"): the same properties, in the same order,
    // with the same defaults, and the same presets; flat, so not `volumetric`; with the cover map
    // (2026-10-26: its placement read from it, not worked out at every look-up). One default differs:
    // Layer 2 (Stratocumulus) is on in Clouds Simple (2026-10-26: "have Layer 2 enabled by
    // default for Clouds simple").
    const ShaderHeader& volumetric = library.Shaders()[size_t(library.IndexOf(kCloudsShader))].header;
    REQUIRE(header.properties.size() == volumetric.properties.size());
    for (size_t i = 0; i < header.properties.size(); ++i)
    {
        CHECK(header.properties[i].name == volumetric.properties[i].name);
        if (header.properties[i].name == "StratocumulusEnabled")
        {
            CHECK(header.properties[i].defaults.x == 1.f);
            CHECK(volumetric.properties[i].defaults.x == 0.f);
        }
        else
            CHECK(header.properties[i].defaults.x == volumetric.properties[i].defaults.x);
        CHECK(header.properties[i].section == volumetric.properties[i].section);
    }
    CHECK(header.presets.size() == volumetric.presets.size());
    CHECK_FALSE(header.volumetric);
    CHECK(header.coverMap);
    std::vector<uint32_t> words;
    REQUIRE(PropertyWords(header, words));
    CHECK(words.back() + 1 <= kCloudBlockWords);
    // On a mesh's material: drawn as Standard (it has no surface).
    CHECK(MeshShaderIndex(library, kCloudsSimpleShader) == library.StandardIndex());
}

TEST_CASE("Where rays meet the cloud layer: overhead at its altitude, further when slanted, never below the horizon from under it")
{
    const float altitude = 2000.f;
    const float3 ground(10.f, 0.f, -20.f);
    CHECK(shader::CloudLayerDistance(altitude, ground, float3(0.f, 1.f, 0.f)) == doctest::Approx(2000.f));
    CHECK(shader::CloudLayerDistance(altitude, float3(0.f, 500.f, 0.f), float3(0.f, 1.f, 0.f)) == doctest::Approx(1500.f));
    // At 30 degrees up, about twice as far (a little less: the planet curves the layer down).
    const float slanted = shader::CloudLayerDistance(altitude, ground, normalize(float3(std::sqrt(3.f), 1.f, 0.f)));
    CHECK(slanted < 4000.f);
    CHECK(slanted > 3990.f);
    // Level, from the ground: the layer meets the horizon about sqrt(2 R h) away (160 km), not infinitely.
    const float level = shader::CloudLayerDistance(altitude, ground, float3(1.f, 0.f, 0.f));
    CHECK(level == doctest::Approx(std::sqrt(2.f * CLOUD_PLANET_RADIUS * altitude)).epsilon(0.01));
    // Looking a little down from under it, it still curves round to meet it; straight down, never.
    CHECK(shader::CloudLayerDistance(altitude, ground, normalize(float3(1.f, -0.001f, 0.f))) > level);
    CHECK(shader::CloudLayerDistance(altitude, ground, float3(0.f, -1.f, 0.f)) > 2.f * CLOUD_PLANET_RADIUS);
    // From above it: down meets it, up doesn't.
    const float3 high(0.f, 3000.f, 0.f);
    CHECK(shader::CloudLayerDistance(altitude, high, float3(0.f, -1.f, 0.f)) == doctest::Approx(1000.f));
    CHECK(shader::CloudLayerDistance(altitude, high, float3(0.f, 1.f, 0.f)) < 0.f);
}

TEST_CASE("The clouds' shadow map: over the layer where the sun's rays from round the camera cross it, moved in whole texels")
{
    shader::EngineBlock engine = Zeroed<shader::EngineBlock>();
    SceneCloudSettings clouds;
    clouds.enabled = true;
    clouds.altitude = 2000.f;
    SetEngineClouds(engine, clouds, 3, 5);
    // The sun 45 degrees up towards +x: the rays from a camera at the origin cross the layer 2 km to +x.
    const float3 sun = normalize(float3(1.f, 1.f, 0.f));
    SetEngineCloudShadows(engine, 9, 512, 12000.f, float3(0.f, 0.f, 0.f), sun);
    CHECK(engine.cloudShadowTexture == 9);
    CHECK(engine.cloudShadowSize == doctest::Approx(12000.f));
    const float texel = 12000.f / 512.f;
    CHECK(engine.cloudShadowCenter.x == doctest::Approx(2000.f).epsilon(texel / 2000.f));
    CHECK(engine.cloudShadowCenter.y == doctest::Approx(0.f));
    CHECK(std::fabs(engine.cloudShadowCenter.x / texel - std::round(engine.cloudShadowCenter.x / texel)) < 1e-3f);   // (whole texels)
    // Moving the camera less than a texel doesn't move the map (no crawling shadows).
    // (From a camera whose map lands on a whole texel, then 0.3 of one along.)
    const float onTexel = 100.f * texel - 2000.f;
    shader::EngineBlock moved = engine;
    SetEngineCloudShadows(moved, 9, 512, 12000.f, float3(onTexel, 0.f, 0.f), sun);
    const float before = moved.cloudShadowCenter.x;
    SetEngineCloudShadows(moved, 9, 512, 12000.f, float3(onTexel + texel * 0.3f, 0.f, 0.f), sun);
    CHECK(moved.cloudShadowCenter.x == before);
    // ... nor does the sky map's version change as it moves (only the clouds' look counts).
    SetEngineCloudShadows(moved, 9, 512, 12000.f, float3(500.f, 0.f, 0.f), sun);
    CHECK(moved.cloudShadowCenter.x != engine.cloudShadowCenter.x);
    CHECK(CloudVersion(MakeEngineBlock(moved, nullptr)) == CloudVersion(MakeEngineBlock(engine, nullptr)));
    // No sun above the horizon, no texture, or no clouds: no map (the shader is asked instead, or nothing).
    SetEngineCloudShadows(moved, 9, 512, 12000.f, float3(0.f), float3(0.f, -1.f, 0.f));
    CHECK(moved.cloudShadowTexture == -1);
    SetEngineCloudShadows(moved, -1, 512, 12000.f, float3(0.f), sun);
    CHECK(moved.cloudShadowTexture == -1);
    clouds.enabled = false;
    SetEngineClouds(moved, clouds, 3, 5);
    SetEngineCloudShadows(moved, 9, 512, 12000.f, float3(0.f), sun);
    CHECK(moved.cloudShadowTexture == -1);
}

TEST_CASE("Still clouds aren't drawn again every frame: Clouds Simple moves only while its Wind Speed (marked `motion`) isn't 0")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    const ShaderHeader& header = library.Shaders()[size_t(library.IndexOf(kCloudsSimpleShader))].header;
    REQUIRE(header.Find("WindSpeed"));
    CHECK(header.Find("WindSpeed")->motion);
    MaterialValues values;
    CHECK(ShaderMoves(header, values));   // (its default: 8 m/s)
    values["WindSpeed"] = MaterialValue::MakeFloat(0.f);
    CHECK_FALSE(ShaderMoves(header, values));
    values["WindSpeed"] = MaterialValue::MakeFloat(2.f);
    CHECK(ShaderMoves(header, values));
    // Without `animated`, never; `motion` only on numbers.
    std::vector<std::string> errors;
    CHECK_FALSE(ShaderMoves(Parse("// [Shader] name \"S\" model Clouds\n// [Property] float Speed = 1 \"Speed\" motion\n", errors), {}));
    CHECK(errors.empty());
    Parse("// [Shader] name \"S\" model Clouds\n// [Property] color Tint = (1, 1, 1) \"Tint\" motion\n", errors);
    CHECK_FALSE(errors.empty());
}

// ---- Volumetric clouds (lights and sky K4b, decision 0016) ----

TEST_CASE("Volumetric clouds: `volumetric` is a Clouds shader's, and the library's Clouds has it")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    CHECK(ParseShaderHeader("// [Shader] name \"V\" model Clouds animated volumetric\n", header, errors));
    CHECK(header.volumetric);
    ShaderHeader wrong;
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"W\" model Standard volumetric\n", wrong, errors));
    // The library's Clouds: volumetric, moving with time, its properties fitting the clouds' block.
    const SurfaceShaderLibrary library = LoadLibrary();
    const int index = library.IndexOf(kCloudsShader);
    REQUIRE(index >= 0);
    const ShaderHeader& clouds = library.Shaders()[size_t(index)].header;
    CHECK(clouds.name == "Clouds");
    CHECK(clouds.model == ShadingModel::Clouds);
    CHECK(clouds.volumetric);
    CHECK(clouds.animated);
    for (const char* name : { "EdgeSharpness", "WindSpeed", "WindDirection", "Color" })
        CHECK(clouds.Find(name));
    // Nothing over the layers that only scales theirs (2026-10-24): each layer's own Size and
    // Density.
    CHECK_FALSE(clouds.Find("Size"));
    CHECK_FALSE(clouds.Find("Density"));
    // Its five layers (K4b-4), each a cloud type to start from and a section of the Inspector with
    // an Enabled checkbox in its heading, every control described (its tooltip); Cumulus on at
    // first, the others folded and off.
    std::vector<std::string> sections;
    for (const ShaderProperty& property : clouds.properties)
        if (!property.section.empty())
        {
            sections.push_back(property.section);
            const std::string kind = property.section.substr(property.section.find(": ") + 2);
            CHECK(property.sectionSwitch == kind + "Enabled");
            CHECK(clouds.IsSectionSwitch(kind + "Enabled"));
            CHECK(property.sectionClosed == (kind != "Cumulus"));
        }
    CHECK(sections == std::vector<std::string>{ "Layer 1: Cumulus", "Layer 2: Stratocumulus", "Layer 3: Stratus", "Layer 4: Cirrus", "Layer 5: Wisps" });
    // Each layer's clouds placed one by one (2026-10-25: "just a few, big cumulus clouds"):
    // how many (Amount), how big (Size, and for the heaps Size Variety) and how tall (Height); the
    // Cirrus, a flat layer of streaks, keeps a Coverage.
    for (const char* kind : { "Cumulus", "Stratocumulus", "Stratus", "Cirrus", "Wisps" })
        for (const char* field : { "Enabled", "Density", "Size", "Detail", "Wispiness", "Stretch" })
        {
            const ShaderProperty* property = clouds.Find(std::string(kind) + field);
            REQUIRE(property);
            CHECK_FALSE(property->tooltip.empty());
        }
    for (const char* kind : { "Cumulus", "Stratocumulus", "Stratus", "Wisps" })
    {
        CHECK(clouds.Find(std::string(kind) + "Amount"));
        CHECK(clouds.Find(std::string(kind) + "Clumping"));
        CHECK_FALSE(clouds.Find(std::string(kind) + "Coverage"));
    }
    for (const char* kind : { "Cumulus", "Stratocumulus" })
    {
        CHECK(clouds.Find(std::string(kind) + "SizeVariety"));
        CHECK(clouds.Find(std::string(kind) + "Height"));
    }
    CHECK(clouds.Find("CirrusCoverage"));
    CHECK(clouds.Find("CumulusDensity")->defaults.x == 1.f);
    CHECK(clouds.Find("CumulusEnabled")->defaults.x == 1.f);
    for (const char* kind : { "Stratocumulus", "Stratus", "Cirrus", "Wisps" })
    {
        CHECK(clouds.Find(std::string(kind) + "Enabled")->defaults.x == 0.f);
        CHECK(clouds.Find(std::string(kind) + "Density")->defaults.x > 0.f);   // (turned on, it shows)
    }
    CHECK_FALSE(clouds.Find("CirrusPuffiness"));   // (a flat layer: nothing to puff)
    CHECK(clouds.Find("CirrusAltitude"));   // (a flat layer high up: an altitude, not a band)
    CHECK(clouds.Find("StratusBottom"));
    // Presets: each names only the shader's own properties (the header would have failed otherwise).
    std::vector<std::string> presets;
    for (const ShaderPreset& preset : clouds.presets)
        presets.push_back(preset.label);
    CHECK(presets == std::vector<std::string>{ "Fair Weather", "A Few Big Clouds", "Busy Cumulus", "Broken Deck", "Overcast", "Towering", "High Cirrus", "Clear" });
    std::vector<uint32_t> words;
    REQUIRE(PropertyWords(clouds, words));
    CHECK(words.back() + 1 <= kCloudBlockWords);   // (full since 2026-10-25: the last word is the Wisps' Top)
    // Clouds Simple stays a flat layer.
    CHECK_FALSE(library.Shaders()[size_t(library.IndexOf(kCloudsSimpleShader))].header.volumetric);
}

TEST_CASE("Volumetric clouds' real-time light: the ground lights the bases, more with a higher sun")
{
    // (2026-10-25: bigger clouds' undersides black; a thick base sees little sun or sky, but
    // the ground under it, CLOUD_GROUND_ALBEDO of the light on it.)
    const float3 sun(3.f), sky(0.15f);
    const float3 high = shader::CloudGroundLight(sun, normalize(float3(0.f, 1.f, 0.f)), sky);
    const float3 low = shader::CloudGroundLight(sun, normalize(float3(1.f, 0.2f, 0.f)), sky);
    CHECK(high.x == doctest::Approx(CLOUD_GROUND_ALBEDO * (3.f / 3.14159265f + 0.15f)));
    CHECK(low.x < high.x);
    CHECK(shader::CloudGroundLight(sun, float3(0.f, -1.f, 0.f), sky).x == doctest::Approx(CLOUD_GROUND_ALBEDO * 0.15f));   // (the sun down: the sky's alone)
    // Under no cloud a base gets most of it, under a thick one little (the sky's law, from below).
    CHECK(shader::CloudSkyShare(0.f) > 0.7f);
    CHECK(shader::CloudSkyShare(200.f) < 0.05f);
}

TEST_CASE("Volumetric clouds: the Clouds' Thickness reaches the shaders only with a volumetric shader")
{
    Clouds defaults;
    CHECK(defaults.thickness == doctest::Approx(2500.f));
    CHECK(offsetof(shader::EngineBlock, cloudThickness) == 248);
    SceneCloudSettings clouds;
    clouds.enabled = true;
    clouds.altitude = 1500.f;
    clouds.thickness = 4000.f;
    shader::EngineBlock engine = Zeroed<shader::EngineBlock>();
    SetEngineClouds(engine, clouds, 3, 5, true);
    CHECK(engine.cloudThickness == doctest::Approx(4000.f));
    SetEngineClouds(engine, clouds, 3, 5, false);
    CHECK(engine.cloudThickness == 0.f);                 // (a flat layer)
    clouds.enabled = false;
    SetEngineClouds(engine, clouds, 3, 5, true);
    CHECK(engine.cloudThickness == 0.f);                 // (no clouds)
}

TEST_CASE("Volumetric clouds: where a ray is in their slab, from below, inside and above")
{
    const float base = 1500.f, top = 4000.f;
    float enter, leave;
    // From the ground, straight up: in at the base, out at the top.
    REQUIRE(shader::CloudSlabSpan(float3(0.f), float3(0.f, 1.f, 0.f), base, top, enter, leave));
    CHECK(enter == doctest::Approx(1500.f));
    CHECK(leave == doctest::Approx(4000.f));
    // Slanted 30 degrees up: about twice as far in and out (a little less: the slab curves away).
    REQUIRE(shader::CloudSlabSpan(float3(0.f), normalize(float3(0.866f, 0.5f, 0.f)), base, top, enter, leave));
    CHECK(enter == doctest::Approx(3000.f).epsilon(0.01));
    CHECK(leave == doctest::Approx(8000.f).epsilon(0.01));
    // Level with the horizon: the base is over 100 km off, past CLOUD_REACH (the haze): none. A little
    // above it: in within reach, cut at CLOUD_REACH.
    CHECK_FALSE(shader::CloudSlabSpan(float3(0.f), float3(1.f, 0.f, 0.f), base, top, enter, leave));
    REQUIRE(shader::CloudSlabSpan(float3(0.f), normalize(float3(1.f, 0.035f, 0.f)), base, top, enter, leave));
    CHECK(enter < CLOUD_REACH);
    CHECK(leave == doctest::Approx(CLOUD_REACH));
    // Inside, straight down: from here out through the base.
    REQUIRE(shader::CloudSlabSpan(float3(0.f, 2000.f, 0.f), float3(0.f, -1.f, 0.f), base, top, enter, leave));
    CHECK(enter == 0.f);
    CHECK(leave == doctest::Approx(500.f));
    // Above, looking down: in at the top; looking up: never.
    REQUIRE(shader::CloudSlabSpan(float3(0.f, 5000.f, 0.f), float3(0.f, -1.f, 0.f), base, top, enter, leave));
    CHECK(enter == doctest::Approx(1000.f));
    CHECK(leave == doctest::Approx(3500.f));
    CHECK_FALSE(shader::CloudSlabSpan(float3(0.f, 5000.f, 0.f), float3(0.f, 1.f, 0.f), base, top, enter, leave));
    // Below, looking down: never.
    CHECK_FALSE(shader::CloudSlabSpan(float3(0.f, 10.f, 0.f), float3(0.f, -1.f, 0.f), base, top, enter, leave));
}

namespace
{
    // The reference's CloudPhaseCosine (shaders/pathtrace/PathTraceCommon.hlsli), with a C++ random number.
    template <typename Random>
    float DrawPhaseCosine(Random& random)
    {
        const shader::CloudMie m = shader::CloudMieFor(CLOUD_DROPLET);
        if (!shader::CloudPhaseTakesDraine(random()))
            return shader::CloudHgCosine(m.gHg, random());
        float c = 1.f;
        for (int i = 0; i < 16; ++i)
        {
            c = shader::CloudHgCosine(m.gDraine, random());
            if (shader::CloudDraineKeeps(c, random()))
                break;
        }
        return c;
    }
}

TEST_CASE("Volumetric clouds: the droplets' phase function adds up to all the light, peaks sharply forward, and the reference draws from it exactly")
{
    // Jendersie and d'Eon's fit at 20 micrometres (their equations: a near-1 forward lobe, Draine's half).
    const shader::CloudMie m = shader::CloudMieFor(20.f);
    CHECK(m.gHg == doctest::Approx(0.9946f).epsilon(0.001));
    CHECK(m.gDraine == doctest::Approx(0.594f).epsilon(0.01));
    CHECK(m.alpha == doctest::Approx(27.1f).epsilon(0.02));
    CHECK(m.wDraine == doctest::Approx(0.498f).epsilon(0.01));
    // Over every way (by the cosine, 2 pi d cos): 1.
    double phase = 0.0, meanCos = 0.0;
    const int n = 400000;
    for (int i = 0; i < n; ++i)
    {
        // (Finely near the forward peak: the cosine as 1 - 2 x^4.)
        const double x = (double(i) + 0.5) / n;
        const double c = 1.0 - 2.0 * x * x * x * x;
        const double dc = 8.0 * x * x * x / n;
        phase += 6.2831853 * shader::CloudPhaseMie(float(c)) * dc;
        meanCos += 6.2831853 * shader::CloudPhaseMie(float(c)) * c * dc;
    }
    CHECK(phase == doctest::Approx(1.0).epsilon(0.01));
    CHECK(meanCos > 0.7);   // (mostly forward)
    // Sharp forward, some backward: far brighter straight on than sideways, and more back than sideways.
    CHECK(shader::CloudPhaseMie(1.f) > 1000.f * shader::CloudPhaseMie(0.f));
    CHECK(shader::CloudPhaseMie(-1.f) > shader::CloudPhaseMie(0.f));
    // The sampling (the reference's CloudPhaseCosine: a lobe, Draine's by rejection) draws cosines
    // as the function has them: the same mean, and the same share backwards and sideways.
    uint32_t state = 99u;
    auto random = [&state]() {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    double sampledMean = 0.0, sampledBack = 0.0, sampledSide = 0.0;
    const int draws = 400000;
    for (int i = 0; i < draws; ++i)
    {
        const float c = DrawPhaseCosine(random);
        sampledMean += c;
        sampledBack += c < -0.5f ? 1.0 : 0.0;
        sampledSide += std::fabs(c) < 0.25f ? 1.0 : 0.0;
    }
    double back = 0.0, side = 0.0;
    for (int i = 0; i < 20000; ++i)
    {
        const double c = -1.0 + 2.0 * (double(i) + 0.5) / 20000.0;
        const double share = 6.2831853 * shader::CloudPhaseMie(float(c)) * (2.0 / 20000.0);
        back += c < -0.5 ? share : 0.0;
        side += std::fabs(c) < 0.25 ? share : 0.0;
    }
    CHECK(sampledMean / draws == doctest::Approx(meanCos).epsilon(0.01));
    CHECK(sampledBack / draws == doctest::Approx(back).epsilon(0.05));
    CHECK(sampledSide / draws == doctest::Approx(side).epsilon(0.05));
}

namespace
{
    // The reference's tracking (pathtrace/PathTraceCommon.hlsli's CloudCollision and
    // CloudTransmittanceTraced), on the CPU, for a density function and a column bound.
    template <typename Density, typename Bound, typename Random>
    float RatioTracked(float3 origin, float3 dir, float base, float top, Density density, Bound bound, Random& random,
        bool roulette = false)
    {
        float enter, leave;
        if (!shader::CloudSlabSpan(origin, dir, base, top, enter, leave))
            return 1.f;
        float kept = 1.f, t = enter;
        while (t < leave)
        {
            const float end = std::min(t + CLOUD_SEGMENT, leave);
            const float most = bound(origin + dir * (0.5f * (t + end)));
            if (most > 0.f)
            {
                const float sigma = most * CLOUD_EXTINCTION;
                float s = t;
                while (true)
                {
                    s += -std::log(1.f - random()) / sigma;
                    if (s >= end)
                        break;
                    kept *= 1.f - std::min(density(origin + dir * s) / most, 1.f);
                    if (roulette)
                        kept = shader::CloudKeptRoulette(kept, random());
                    if (!(kept > 0.f))
                        return 0.f;
                }
            }
            t = end;
        }
        return kept;
    }

    template <typename Density, typename Bound, typename Random>
    float DeltaTracked(float3 origin, float3 dir, float base, float top, Density density, Bound bound, Random& random)
    {
        float enter, leave;
        if (!shader::CloudSlabSpan(origin, dir, base, top, enter, leave))
            return -1.f;
        float t = enter;
        while (t < leave)
        {
            const float end = std::min(t + CLOUD_SEGMENT, leave);
            const float most = bound(origin + dir * (0.5f * (t + end)));
            if (most > 0.f)
            {
                const float sigma = most * CLOUD_EXTINCTION;
                float s = t;
                while (true)
                {
                    s += -std::log(1.f - random()) / sigma;
                    if (s >= end)
                        break;
                    if (random() * most < density(origin + dir * s))
                        return s;
                }
            }
            t = end;
        }
        return -1.f;
    }
}

TEST_CASE("Volumetric clouds: the reference's tracking gets the light through a cloud right, striding over clear sky")
{
    uint32_t state = 12345u;
    auto random = [&state]() {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    const float base = 1500.f, top = 1900.f;   // (a slab 400 m deep)
    // A uniform cloud of density 0.05 (optical depth 0.05 x 0.05 x 400 = 1 straight up), its column
    // bound twice that: both trackings agree with Beer's law.
    auto uniform = [](float3) { return 0.05f; };
    auto loose = [](float3) { return 0.1f; };
    double kept = 0.0, through = 0.0;
    const int n = 40000;
    for (int i = 0; i < n; ++i)
    {
        kept += RatioTracked(float3(0.f), float3(0.f, 1.f, 0.f), base, top, uniform, loose, random);
        through += DeltaTracked(float3(0.f), float3(0.f, 1.f, 0.f), base, top, uniform, loose, random) < 0.f ? 1.0 : 0.0;
    }
    const double beer = std::exp(-0.05 * CLOUD_EXTINCTION * 400.0);
    CHECK(kept / n == doctest::Approx(beer).epsilon(0.02));
    CHECK(through / n == doctest::Approx(beer).epsilon(0.03));
    // Clear sky with a bound of 0 there: nothing stops it, and nothing is asked of the density.
    int asked = 0;
    auto counted = [&asked](float3) { ++asked; return 0.f; };
    auto clear = [](float3) { return 0.f; };
    CHECK(RatioTracked(float3(0.f), normalize(float3(1.f, 0.2f, 0.f)), base, top, counted, clear, random) == 1.f);
    CHECK(asked == 0);
    // A cloud only in one place: patchy density with a matching bound (0 elsewhere) gives what the
    // uniform cloud gives where the path crosses it.
    auto patch = [](float3 p) { return std::fabs(p.x) < 100.f ? 0.05f : 0.f; };
    auto patchBound = [](float3 p) { return std::fabs(p.x) < 400.f ? 0.1f : 0.f; };
    double patchKept = 0.0;
    for (int i = 0; i < n; ++i)
        patchKept += RatioTracked(float3(0.f), float3(0.f, 1.f, 0.f), base, top, patch, patchBound, random);
    CHECK(patchKept / n == doctest::Approx(beer).epsilon(0.02));
}

TEST_CASE("Volumetric clouds: the sun's tracking ends early deep in a cloud, still right on average")
{
    uint32_t state = 777u;
    auto random = [&state]() {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    const float base = 1500.f, top = 1900.f;
    // A thick cloud (optical depth 0.3 x 0.05 x 400 = 6 straight up: a quarter of a percent through).
    int asked = 0;
    auto thick = [&asked](float3) { ++asked; return 0.3f; };
    auto bound = [](float3) { return 0.5f; };
    const int n = 200000;
    double plain = 0.0;
    for (int i = 0; i < n; ++i)
        plain += RatioTracked(float3(0.f), float3(0.f, 1.f, 0.f), base, top, thick, bound, random);
    const int plainAsked = asked;
    asked = 0;
    double roulette = 0.0;
    for (int i = 0; i < n; ++i)
        roulette += RatioTracked(float3(0.f), float3(0.f, 1.f, 0.f), base, top, thick, bound, random, true);
    const double beer = std::exp(-0.3 * CLOUD_EXTINCTION * 400.0);
    CHECK(plain / n == doctest::Approx(beer).epsilon(0.02));
    CHECK(roulette / n == doctest::Approx(beer).epsilon(0.06));
    CHECK(asked * 2 < plainAsked);   // (at most half the density look-ups)
    // Where much gets through, it changes nothing.
    CHECK(shader::CloudKeptRoulette(0.5f, 0.99f) == 0.5f);
    CHECK(shader::CloudKeptRoulette(0.05f, 0.4f) == doctest::Approx(CLOUD_ROULETTE_BELOW));
    CHECK(shader::CloudKeptRoulette(0.05f, 0.6f) == 0.f);
}

TEST_CASE("Volumetric clouds: the real-time light is within a factor of five of the light walked through a slab")
{
    // A uniform slab of cloud (density 1), seen from below; the sun's light 1. The truth: light traced
    // from the sun through it, scattering as the reference does (CloudPhaseCosine, absorbed by chance),
    // what leaves its base towards the camera counted. Against it the panorama's march, with the
    // sun's depth through the cloud above exact and CloudOctaves for its light.
    uint32_t state = 4242u;
    auto random = [&state]() {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    const float degree = 3.14159265f / 180.f;
    auto around = [](float3 d, float c, float u) {
        const float s = std::sqrt(std::max(0.f, 1.f - c * c)), phi = 6.2831853f * u;
        const float3 h = std::fabs(d.y) < 0.999f ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
        const float3 t = normalize(cross(h, d)), b = cross(d, t);
        return normalize(d * c + (t * std::cos(phi) + b * std::sin(phi)) * s);
    };
    struct Case { float depth, sun, view, azimuth; };
    for (const Case k : { Case{ 300.f, 50.f, 30.f, 180.f }, Case{ 1000.f, 50.f, 30.f, 0.f }, Case{ 1000.f, 85.f, 70.f, 180.f } })
    {
        const float3 sun(std::cos(k.sun * degree), std::sin(k.sun * degree), 0.f);
        const float sigma = CLOUD_EXTINCTION;
        const int photons = 60000;
        double counted = 0.0;
        for (int i = 0; i < photons; ++i)
        {
            float3 d = -sun, p(0.f, k.depth, 0.f);
            for (int step = 0; step < 1000000; ++step)
            {
                p = p + d * (-std::log(1.f - random()) / sigma);
                if (p.y > k.depth)
                    break;
                if (p.y < 0.f)
                {
                    const float3 v = -d;
                    const float elevation = std::asin(v.y) / degree;
                    float azimuth = std::atan2(v.z, v.x) / degree;
                    azimuth = azimuth < 0.f ? azimuth + 360.f : azimuth;
                    const float off = std::min(std::fabs(azimuth - k.azimuth), 360.f - std::fabs(azimuth - k.azimuth));
                    if (std::fabs(elevation - k.view) < 6.f && off < 20.f)
                        counted += 1.0;
                    break;
                }
                if (random() >= CLOUD_ALBEDO)
                    break;
                d = around(d, DrawPhaseCosine(random), random());
            }
        }
        const double solidAngle = (std::sin((k.view + 6.f) * degree) - std::sin((k.view - 6.f) * degree)) * (40.f * degree);
        const double truth = counted / photons * sun.y / (solidAngle * std::sin(k.view * degree));
        const float3 view(std::cos(k.view * degree) * std::cos(k.azimuth * degree), std::sin(k.view * degree),
            std::cos(k.view * degree) * std::sin(k.azimuth * degree));
        const int steps = 2000;
        const float dt = k.depth / view.y / steps;
        double light = 0.0, clear = 1.0;
        for (int i = 0; i < steps; ++i)
        {
            const float3 p = view * ((float(i) + 0.5f) * dt);
            const float through = std::exp(-sigma * dt);
            light += clear * CLOUD_ALBEDO * shader::CloudOctaves(sigma * (k.depth - p.y) / sun.y, dot(view, sun)) * (1.f - through);
            clear *= through;
        }
        INFO("slab " << k.depth << " m, sun " << k.sun << " degrees up, seen " << k.view << " up: truth " << truth << ", real time " << light);
        CHECK(truth > 0.0);
        // (Fitted with single clouds too, weighted to them, whose light escapes sideways: slabs come out
        // darker, 0.24 to 0.47 of the truth since 2026-10-25.)
        CHECK(light / truth > 0.2);
        CHECK(light / truth < 3.0);
    }
}

TEST_CASE("Volumetric clouds: the panorama's texels map to directions above the horizon and back")
{
    for (float v : { 0.01f, 0.1f, 0.5f, 0.9f, 0.99f })
        for (float u : { 0.03f, 0.25f, 0.5f, 0.77f, 0.97f })
        {
            const float3 dir = shader::CloudPanoramaDirection(float2(u, v));
            CHECK(length(dir) == doctest::Approx(1.f).epsilon(1e-4));
            CHECK(dir.y >= 0.f);
            const float2 back = shader::CloudPanoramaUv(dir);
            CHECK(back.x == doctest::Approx(u).epsilon(1e-3));
            CHECK(back.y == doctest::Approx(v).epsilon(1e-3));
        }
    // Finer towards the horizon: the lowest tenth of the texels covers the lowest degree.
    CHECK(std::asin(shader::CloudPanoramaDirection(float2(0.5f, 0.1f)).y) < 1.f * 3.14159265f / 180.f);
    // Below the horizon: the horizon's row.
    CHECK(shader::CloudPanoramaUv(normalize(float3(1.f, -0.3f, 0.f))).y == doctest::Approx(0.f));
    // Clouds fade with distance: all near by, none from CLOUD_REACH on.
    CHECK(shader::CloudDistanceFade(0.f) == 1.f);
    CHECK(shader::CloudDistanceFade(0.5f * CLOUD_REACH) == doctest::Approx(0.25f));
    CHECK(shader::CloudDistanceFade(CLOUD_REACH * 1.5f) == 0.f);
}

TEST_CASE("The cloud panorama follows a slowly moving sun by blending, and starts over for a fast one (2026-10-27)")
{
    // (2026-10-27: the player's clouds flickered between sharp and grainy; the log said the
    // panorama started over again and again because "the sun changed": his scene's sun moves.)
    const float d = kPanoramaSunFastDegrees, l = kPanoramaSunFastLight;
    const float3 sun = normalize(float3(0.3f, 0.5f, 0.8f));
    const float3 light(2.f, 1.8f, 1.5f);
    CHECK_FALSE(PanoramaSunChanged(sun, light, sun, light, d, l));
    auto turned = [&](float degrees) {
        const float a = degrees * 3.14159265f / 180.f;
        return normalize(float3(sun.x * std::cos(a) - sun.z * std::sin(a), sun.y, sun.x * std::sin(a) + sun.z * std::cos(a)));
    };
    // A time of day going by (a few hundredths of a degree a frame, its light a little redder): slow.
    CHECK_FALSE(PanoramaSunChanged(turned(0.03f), light * float3(1.f, 0.99f, 0.98f), sun, light, d, l));
    // Dragged (a degree a frame), or its light jumping: fast.
    CHECK(PanoramaSunChanged(turned(1.f), light, sun, light, d, l));
    CHECK(PanoramaSunChanged(sun, light * 1.2f, sun, light, d, l));
    // Set or risen: always; no sun either way: never.
    CHECK(PanoramaSunChanged(float3(0.f), float3(0.f), sun, light, d, l));
    CHECK(PanoramaSunChanged(sun, light, float3(0.f), float3(0.f), d, l));
    CHECK_FALSE(PanoramaSunChanged(float3(0.f), float3(0.f), float3(0.f, 1.f, 0.f), float3(0.f), d, l));
}

TEST_CASE("The cloud panorama fills in what it hasn't redrawn yet: the cells each march redraws, and each other cell's nearest (since 2026-10-26)")
{
    // (2026-10-26: a grid of dots for about a second when the sun is dragged fast.)
    // One cell of each 8 x 8 block a frame, every cell once in 64 turns; quick (4 x 4), four a frame,
    // all in 16.
    uint64_t all = 0;
    for (uint32_t turn = 0; turn < 64; ++turn)
    {
        const uint64_t cells = PanoramaCellsMarched(turn, 8);
        CHECK(cells != 0);
        CHECK((cells & (cells - 1)) == 0);   // (one bit)
        CHECK((all & cells) == 0);
        all |= cells;
    }
    CHECK(all == ~uint64_t(0));
    CHECK(PanoramaCellsMarched(0, 8) == 1u);   // (the first turn: the block's first cell, as the march's)
    all = 0;
    for (uint32_t turn = 0; turn < 16; ++turn)
    {
        const uint64_t cells = PanoramaCellsMarched(turn, 4);
        int bits = 0;
        for (uint64_t c = cells; c != 0; c &= c - 1)
            ++bits;
        CHECK(bits == 4);
        all |= cells;
    }
    CHECK(all == ~uint64_t(0));

    // Only the first cell redrawn: every other cell's four nearest are its copies round it (in its own
    // block and the next ones), the nearest first.
    uint32_t table[kPanoramaFillWords];
    PanoramaFillTable(1u, table);
    auto offset = [&](int x, int y, int i) {
        const uint32_t packed = table[(y * 8 + x) * 2 + i / 2] >> (16 * (i % 2));
        return std::pair<int, int>(int(packed & 0xFFu) - 8, int((packed >> 8) & 0xFFu) - 8);
    };
    CHECK(table[0] == 0u);   // (a redrawn cell: not read)
    CHECK(table[1] == 0u);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
        {
            if (x == 0 && y == 0)
                continue;
            int last = -1;
            for (int i = 0; i < 4; ++i)
            {
                const auto [dx, dy] = offset(x, y, i);
                CHECK(((x + dx) % 8 + 8) % 8 == 0);   // (lands on a redrawn cell)
                CHECK(((y + dy) % 8 + 8) % 8 == 0);
                CHECK(dx * dx + dy * dy >= last);
                last = dx * dx + dy * dy;
            }
        }
    CHECK(offset(1, 0, 0) == std::pair<int, int>(-1, 0));
    CHECK(offset(7, 7, 0) == std::pair<int, int>(1, 1));
    const auto [cx, cy] = offset(4, 4, 0);
    CHECK(std::abs(cx) == 4);
    CHECK(std::abs(cy) == 4);
    // Every cell redrawn: nothing to fill in.
    PanoramaFillTable(~uint64_t(0), table);
    for (uint32_t word : table)
        CHECK(word == 0u);

    // The sun moved more than a degree: quick; less (a day going by), not.
    const float3 sun = normalize(float3(0.f, 1.f, 1.f));
    const float a = 0.5f * 3.14159265f / 180.f, b = 2.f * 3.14159265f / 180.f;
    CHECK_FALSE(PanoramaSunMovedFar(normalize(float3(std::sin(a), 1.f, 1.f)), sun));
    CHECK(PanoramaSunMovedFar(normalize(float3(std::sin(b) * 1.5f, 1.f, 1.f)), sun));
}

TEST_CASE("Volumetric clouds: the panorama starts over for new clouds, a new sun or a camera gone far, and rests when settled")
{
    const uint32_t round = CLOUD_PANORAMA_STEP * CLOUD_PANORAMA_STEP;
    // New clouds: start over, the first round replacing what was there.
    PanoramaPlan plan = PlanCloudPanorama(7u, 3u, 100u, false, false);
    CHECK(plan.startOver);
    CHECK(plan.march);
    CHECK(plan.replace);
    // Halfway through the first round: still replacing; after it, blending.
    plan = PlanCloudPanorama(7u, 7u, round / 2, false, false);
    CHECK_FALSE(plan.startOver);
    CHECK(plan.replace);
    plan = PlanCloudPanorama(7u, 7u, round + 1, false, false);
    CHECK(plan.march);
    CHECK_FALSE(plan.replace);
    // Still clouds, settled: nothing more to march; drifting ones go on.
    CHECK_FALSE(PlanCloudPanorama(7u, 7u, round * 4, false, false, 4).march);
    CHECK(PlanCloudPanorama(7u, 7u, round * 40, true, false, 4).march);
    // The camera gone far: start over.
    CHECK(PlanCloudPanorama(7u, 7u, round * 40, false, true).startOver);
    // At half the rate (View > Debug > Cloud Redraw: Every Two Seconds), a round is twice the frames:
    // still replacing past one round's frames, settled after twice as many.
    CHECK(PlanCloudPanorama(7u, 7u, round + 1, false, false, 4, 2).replace);
    CHECK_FALSE(PlanCloudPanorama(7u, 7u, round * 2 + 1, false, false, 4, 2).replace);
    CHECK(PlanCloudPanorama(7u, 7u, round * 4, false, false, 4, 2).march);
    CHECK_FALSE(PlanCloudPanorama(7u, 7u, round * 8, false, false, 4, 2).march);
    // The key: changes with the sun and the clouds' thickness, not with the time.
    SceneCloudSettings clouds;
    clouds.enabled = true;
    shader::EngineBlock engine = Zeroed<shader::EngineBlock>();
    SetEngineClouds(engine, clouds, 2u, 5, true);
    CHECK(engine.cloudPanoramaTexture == -1);   // (the viewer gives it)
    const SurfaceBlock block = MakeEngineBlock(engine, nullptr);
    const uint32_t key = PanoramaKey(block, float3(0.f, 1.f, 0.f), float3(1.f));
    CHECK(key != PanoramaKey(block, normalize(float3(0.1f, 1.f, 0.f)), float3(1.f)));
    shader::EngineBlock later = engine;
    later.time = 30.f;
    CHECK(key == PanoramaKey(MakeEngineBlock(later, nullptr), float3(0.f, 1.f, 0.f), float3(1.f)));
    shader::EngineBlock deeper = engine;
    deeper.cloudThickness = 4000.f;
    CHECK(key != PanoramaKey(MakeEngineBlock(deeper, nullptr), float3(0.f, 1.f, 0.f), float3(1.f)));
}

TEST_CASE("Volumetric clouds: the real-time sky light inside a cloud is close to the sky light walked down through it")
{
    // Sky light (radiance 1 from every way above) walked down through a uniform slab 1 km deep, what
    // leaves its base within 30 degrees of straight up, against the panorama's march with CloudSkyShare.
    uint32_t state = 777u;
    auto random = [&state]() {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    auto around = [](float3 d, float c, float u) {
        const float s = std::sqrt(std::max(0.f, 1.f - c * c)), phi = 6.2831853f * u;
        const float3 h = std::fabs(d.y) < 0.999f ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
        const float3 t = normalize(cross(h, d)), b = cross(d, t);
        return normalize(d * c + (t * std::cos(phi) + b * std::sin(phi)) * s);
    };
    const float depth = 1000.f, sigma = CLOUD_EXTINCTION, cone = std::cos(30.f * 3.14159265f / 180.f);
    const int rays = 100000;
    double counted = 0.0;
    for (int i = 0; i < rays; ++i)
    {
        const float r = std::sqrt(random()), phi = 6.2831853f * random();
        float3 d(r * std::cos(phi), -std::sqrt(1.f - r * r), r * std::sin(phi)), p(0.f, depth, 0.f);
        for (int step = 0; step < 1000000; ++step)
        {
            p = p + d * (-std::log(1.f - random()) / sigma);
            if (p.y > depth)
                break;
            if (p.y < 0.f)
            {
                counted += -d.y > cone ? 1.0 : 0.0;
                break;
            }
            if (random() >= CLOUD_ALBEDO)
                break;
            d = around(d, DrawPhaseCosine(random), random());
        }
    }
    const double truth = counted / rays * 3.14159265 / (6.2831853 * (1.0 - cone) * 0.5 * (1.0 + cone));
    const int steps = 2000;
    const float dt = depth / steps;
    double light = 0.0, clear = 1.0;
    for (int i = 0; i < steps; ++i)
    {
        const float y = (float(i) + 0.5f) * dt;
        const float through = std::exp(-sigma * dt);
        light += clear * CLOUD_ALBEDO * shader::CloudSkyShare(sigma * (depth - y)) * (1.f - through);
        clear *= through;
    }
    INFO("truth " << truth << ", real time " << light + clear);
    CHECK((light + clear) / truth == doctest::Approx(1.0).epsilon(0.3));
}

TEST_CASE("Volumetric clouds: the real-time light keeps a lone cloud's light and shade")
{
    // A heap of cloud (soft spheres, a flat base, density 1) lit from the side, seen from the ground.
    // The truth: light traced from the sun, each scattering connected to the camera through the cloud.
    // Its sunlit side and its shaded side: the real-time light (CloudOctaves, the sun's depth exact)
    // gets the sunlit side within a factor of two and keeps the shaded side clearly darker (the first
    // fit, to slabs alone, glowed evenly through it at three times the truth).
    uint32_t state = 2026u;
    auto random = [&state]() {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    auto around = [](float3 d, float c, float u) {
        const float s = std::sqrt(std::max(0.f, 1.f - c * c)), phi = 6.2831853f * u;
        const float3 h = std::fabs(d.y) < 0.999f ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
        const float3 t = normalize(cross(h, d)), b = cross(d, t);
        return normalize(d * c + (t * std::cos(phi) + b * std::sin(phi)) * s);
    };
    struct Ball { float3 c; float r; };
    const float3 centre(0.f, 2100.f, 5000.f);
    const float bound = 1300.f, floorY = 1600.f, sigma = CLOUD_EXTINCTION;
    const Ball balls[] = { { centre, 620.f }, { centre + float3(-550.f, -150.f, 100.f), 480.f }, { centre + float3(520.f, -200.f, -50.f), 500.f },
        { centre + float3(150.f, 380.f, 0.f), 450.f } };
    auto density = [&](float3 p) {
        if (p.y < floorY)
            return 0.f;
        float most = 0.f;
        for (const Ball& b : balls)
        {
            const float d = length(p - b.c);
            most = std::max(most, d < b.r - 60.f ? 1.f : d > b.r ? 0.f : (b.r - d) / 60.f);
        }
        return most;
    };
    const float3 sun = normalize(float3(-1.f, 0.5f, 0.2f));   // (from the left)
    const float3 camera(0.f), forward = normalize(float3(0.f, 0.42f, 1.f));
    const float3 right = normalize(cross(float3(0.f, 1.f, 0.f), forward)), up = cross(forward, right);
    // Two patches of the view: the cloud's left (sunlit) side and its right (shaded) side, 3 degrees
    // across, a little above the base.
    const float3 litDir = normalize(forward + right * -0.12f), shadedDir = normalize(forward + right * 0.12f);
    const float patch = std::cos(1.5f * 3.14159265f / 180.f);
    const double patchSolid = 6.2831853 * (1.0 - patch);
    double lit = 0.0, shaded = 0.0;
    const int photons = 400000;
    const double power = 3.14159265 * bound * bound / photons;
    const float3 a = normalize(cross(sun, float3(0.f, 1.f, 0.f))), b = cross(sun, a);
    for (int i = 0; i < photons; ++i)
    {
        const float rr = bound * std::sqrt(random()), th = 6.2831853f * random();
        float3 p = centre + sun * bound + a * (rr * std::cos(th)) + b * (rr * std::sin(th)), d = -sun;
        for (int step = 0; step < 100000; ++step)
        {
            p = p + d * (-std::log(1.f - random()) / sigma);
            if (length(p - centre) > bound * 1.01f && dot(p - centre, d) > 0.f)
                break;
            if (random() >= density(p))
                continue;   // (a null collision)
            float3 toCamera = camera - p;
            const float distance = length(toCamera);
            toCamera = toCamera / distance;
            const float onLit = dot(-toCamera, litDir), onShaded = dot(-toCamera, shadedDir);
            if (onLit > patch || onShaded > patch)
            {
                double through = 1.0;
                for (float3 q = p;;)
                {
                    q = q + toCamera * (-std::log(1.f - random()) / sigma);
                    if (length(q - centre) > bound)
                        break;
                    through *= 1.0 - density(q);
                }
                const double radiance = power * CLOUD_ALBEDO * through * shader::CloudPhaseMie(dot(d, toCamera)) / (distance * distance * patchSolid);
                (onLit > patch ? lit : shaded) += radiance;
            }
            if (random() >= CLOUD_ALBEDO)
                break;
            d = around(d, DrawPhaseCosine(random), random());
        }
    }
    auto realTime = [&](float3 dir) {
        // The patch's middle: marched as the panorama does, the sun's depth exact.
        double light = 0.0, clear = 1.0;
        for (float t = 3000.f; t < 8000.f && clear > 1e-3; t += 8.f)
        {
            const float3 p = dir * t;
            const float dn = density(p);
            if (!(dn > 0.f))
                continue;
            double depth = 0.0;
            for (float u = 5.f; u < 2.f * bound; u += 10.f)
            {
                const float3 q = p + sun * u;
                if (length(q - centre) > bound)
                    break;
                depth += density(q) * sigma * 10.f;
            }
            const float through = std::exp(-dn * sigma * 8.f);
            light += clear * CLOUD_ALBEDO * shader::CloudOctaves(float(depth), dot(dir, sun)) * (1.f - through);
            clear *= through;
        }
        return light;
    };
    const double litReal = realTime(litDir), shadedReal = realTime(shadedDir);
    INFO("sunlit side: truth " << lit << ", real time " << litReal << "; shaded side: truth " << shaded << ", real time " << shadedReal);
    CHECK(lit > 10.0 * shaded);   // (a lone cloud's shaded side, lit by the sun alone, is very dark)
    CHECK(litReal / lit > 0.5);
    CHECK(litReal / lit < 2.0);
    CHECK(shadedReal < 0.35 * litReal);   // (the shade kept: the slabs-only fit had them nearly alike)
    // The shaded side's sunlight about three times the truth (about six before 2026-10-25, which drew
    // evenly white clouds: the octaves can't tell a heap, whose light escapes sideways, from a deck),
    // and the light against the shade 12 where the truth's is about 28 (it was 3.6). The sky's light,
    // left out here, is most of what lights a shaded side.
    CHECK(shadedReal / shaded < 4.0);
    CHECK(litReal / shadedReal > 0.35 * lit / shaded);
}

TEST_CASE("Volumetric clouds: the baked noise's textures reach the shaders in the clouds' block")
{
    SurfaceBlock block = {};
    SetCloudNoise(block, 12, 345);
    const uint32_t word = block[CLOUD_BLOCK_OFFSET / 4 + 1];
    CHECK((word & 0xFFFFu) == 12u);
    CHECK((word >> 16) == 345u);
    SetCloudNoise(block, -1, 7);   // (not made yet: 0xFFFF, the shaders' "none")
    CHECK((block[CLOUD_BLOCK_OFFSET / 4 + 1] & 0xFFFFu) == 0xFFFFu);
    CHECK((block[CLOUD_BLOCK_OFFSET / 4 + 1] >> 16) == 7u);
}

TEST_CASE("Volumetric clouds' real-time light: the droplets' forward peak capped, so a low sun behind a cloud's edge isn't drawn thousands of times brighter")
{
    // (2026-10-24: the sky went white as the sun set; the cloud panorama held texels at its
    // 60,000 limit beside the sun, from the peak's top, ~2700 per steradian straight on.)
    CHECK(shader::CloudPhaseMie(1.f) > 1000.f);   // (the droplets' own peak: still there for the reference)
    float most = 0.f;
    for (int i = 0; i <= 1000; ++i)
        most = std::max(most, shader::CloudOctaves(0.f, 1.f - float(i) * 1e-5f));
    CHECK(most < 3.f * CLOUD_PHASE_MOST_SEEN);
    // Away from the sun (past 1.5 degrees) the light is as before.
    const float c = std::cos(3.f * 3.14159265f / 180.f);
    float expected = 0.f, strength = 1.f, dimming = 1.f, forward = 1.f;
    for (int k = 0; k < CLOUD_ORDERS; ++k)
    {
        expected += strength * std::exp(-2.f * dimming) * ((1.f - forward) / (4.f * 3.14159265f) + forward * shader::CloudPhaseMie(c));
        strength *= CLOUD_ORDER_STRENGTH;
        dimming *= CLOUD_ORDER_DIMMING;
        forward *= CLOUD_ORDER_FORWARD;
    }
    CHECK(shader::CloudOctaves(2.f, c) == doctest::Approx(expected).epsilon(1e-4));
}

TEST_CASE("Clouds' cover map: where a position is in it, and when it's made again")
{
    // A texel's middle maps back to its own place; the map spans CLOUD_COVER_SPAN round its centre.
    const float2 centre(1200.f, -300.f);
    const float2 p = shader::CloudCoverPosition(float2(10.f, 2000.f), centre);
    const float2 uv = shader::CloudCoverUv(p, centre);
    CHECK(uv.x * CLOUD_COVER_SIZE == doctest::Approx(10.5f).epsilon(1e-3));
    CHECK(uv.y * CLOUD_COVER_SIZE == doctest::Approx(2000.5f).epsilon(1e-4));
    CHECK(shader::CloudCoverUv(centre, centre).x == doctest::Approx(0.5f));
    CHECK(CLOUD_COVER_SPAN >= 2.f * CLOUD_REACH + 2.f * CLOUD_COVER_MOVE * 0.5f);   // (the camera may wander half a move)
    CHECK(CLOUD_COVER_SIZE % CLOUD_COVER_ROWS == 0u);

    // The library's Clouds answers the cover map's question.
    const SurfaceShaderLibrary library = LoadLibrary();
    CHECK(library.Shaders()[size_t(library.IndexOf(kCloudsShader))].header.coverMap);
    CHECK(library.Shaders()[size_t(library.IndexOf(kCloudsSimpleShader))].header.coverMap);   // (since 2026-10-26)

    CloudCoverCopy none;
    CloudCoverCopy ready;
    ready.made = true;
    ready.centre = float2(0.f);
    ready.time = 100.f;
    ready.key = 7;
    // Not wanted: whatever is read is dropped, nothing started.
    CloudCoverPlan plan = PlanCloudCover(false, 7, float2(0.f), 100.f, ready, false, none);
    CHECK(plan.dropReady);
    CHECK_FALSE(plan.start);
    // None yet: one is started.
    plan = PlanCloudCover(true, 7, float2(0.f), 0.f, none, false, none);
    CHECK_FALSE(plan.dropReady);
    CHECK(plan.start);
    // Good: nothing to do.
    plan = PlanCloudCover(true, 7, float2(100.f, 0.f), 110.f, ready, false, none);
    CHECK_FALSE(plan.dropReady);
    CHECK_FALSE(plan.start);
    // The settings changed: dropped at once (the shader works its cover out meanwhile), a new one started.
    plan = PlanCloudCover(true, 8, float2(0.f), 100.f, ready, false, none);
    CHECK(plan.dropReady);
    CHECK(plan.start);
    // ... and carried on while it's being made for those settings, not started again every frame.
    CloudCoverCopy making;
    making.centre = float2(0.f);
    making.time = 100.f;
    making.key = 8;
    plan = PlanCloudCover(true, 8, float2(0.f), 100.5f, ready, true, making);
    CHECK(plan.dropReady);
    CHECK_FALSE(plan.start);
    // The camera went half a move away, or the wind has had a minute: a new one, the old still read meanwhile.
    plan = PlanCloudCover(true, 7, float2(0.6f * CLOUD_COVER_MOVE, 0.f), 100.f, ready, false, none);
    CHECK_FALSE(plan.dropReady);
    CHECK(plan.start);
    plan = PlanCloudCover(true, 7, float2(0.f), 100.f + kCloudCoverKeepSeconds + 1.f, ready, false, none);
    CHECK_FALSE(plan.dropReady);
    CHECK(plan.start);
}

TEST_CASE("The cloud panorama is drawn for flat clouds' shaders too, not only volumetric ones")
{
    // (2026-10-26: Clouds Simple drawn into the panorama, but the sky pass still skipped it
    // without a slab; the never-drawn panorama read as cloud everywhere, a black sky.)
    SceneCloudSettings clouds;
    clouds.enabled = true;
    shader::EngineBlock flat = Zeroed<shader::EngineBlock>();
    SetEngineClouds(flat, clouds, 2u, 5, false);
    CHECK(flat.cloudThickness == 0.f);
    CHECK_FALSE(CloudPanoramaDrawn(flat));   // (no panorama given yet: the viewer gives it)
    flat.cloudPanoramaTexture = 7;
    CHECK(CloudPanoramaDrawn(flat));
    shader::EngineBlock none = flat;
    none.cloudShader = CLOUD_SHADER_NONE;
    CHECK_FALSE(CloudPanoramaDrawn(none));
}

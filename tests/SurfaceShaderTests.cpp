// RayEngine - the surface shader library and materials' property blocks (src/assets/SurfaceShaders):
// the library loads, blocks are laid out and filled as the HLSL reads them, which materials give
// off light, and the generated HLSL is up to date with the library's headers.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <iterator>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include "assets/MaterialAsset.h"
#include "assets/SurfaceShaders.h"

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

    // A folder of shader files for a test, removed after it.
    struct TempShaderFolder
    {
        std::filesystem::path root = std::filesystem::temp_directory_path() / ("ray-shaders-" + Guid::Generate().ToString());
        ~TempShaderFolder() { std::error_code ec; std::filesystem::remove_all(root, ec); }
        std::filesystem::path Path(const std::string& relative) const { return root / relative; }
        void Write(const std::string& relative, const std::string& text) const
        {
            std::filesystem::create_directories(Path(relative).parent_path());
            std::ofstream out(Path(relative), std::ios::binary);
            out << text;
        }
    };

    SurfaceShaderLibrary LoadLibrary()
    {
        SurfaceShaderLibrary library;
        std::vector<std::string> warnings;
        library.Load(kSource + "/shaders/library", "library/", warnings);
        for (const std::string& warning : warnings)
            MESSAGE(warning);   // (which one, when the check below fails)
        CHECK(warnings.empty());
        return library;
    }

    ShaderHeader Parse(const std::string& text)
    {
        ShaderHeader header;
        std::vector<std::string> errors;
        REQUIRE(ParseShaderHeader(text, header, errors));
        return header;
    }

    float WordFloat(const SurfaceBlock& block, uint32_t word)
    {
        float value;
        std::memcpy(&value, &block[word], sizeof(float));
        return value;
    }

    int32_t WordInt(const SurfaceBlock& block, uint32_t word)
    {
        int32_t value;
        std::memcpy(&value, &block[word], sizeof(int32_t));
        return value;
    }
}

TEST_CASE("The engine's shader library: Standard, Transparent, Translucent, then the rest by file name")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    REQUIRE(library.Shaders().size() >= 1);
    CHECK(library.StandardIndex() == 0);
    CHECK(library.Find(kStandardShader)->header.name == "Standard");
    CHECK(library.Find(kStandardShader)->include == "library/Standard.surface.hlsl");
    // Translucent (S4b; called Foliage until the author renamed it, 2026-10-14): on the Translucent
    // model, with Cutout, and Variation off by default.
    const SurfaceShader* translucent = nullptr;
    for (const SurfaceShader& shader : library.Shaders())
        if (shader.header.name == "Translucent")
            translucent = &shader;
    REQUIRE(translucent);
    CHECK(translucent->header.model == ShadingModel::Translucent);
    CHECK(translucent->header.cutout);
    REQUIRE(translucent->header.Find("Variation"));
    CHECK(translucent->header.Find("Variation")->defaults.x == doctest::Approx(0.f));
    // Transparent (S5a): on the Transparent model, glass by default (IOR 1.5, clear, solid).
    const SurfaceShader* transparent = nullptr;
    for (const SurfaceShader& shader : library.Shaders())
        if (shader.header.name == "Transparent")
            transparent = &shader;
    REQUIRE(transparent);
    CHECK(transparent->header.model == ShadingModel::Transparent);
    CHECK_FALSE(transparent->header.cutout);
    REQUIRE(transparent->header.Find("IOR"));
    CHECK(transparent->header.Find("IOR")->defaults.x == doctest::Approx(1.5f));
    // Emission is on every library surface shader (S6: a feature, not a shader of its own).
    for (const SurfaceShader& shader : library.Shaders())
    {
        INFO(shader.header.name);
        if (!IsSurfaceModel(shader.header.model))
            continue;   // (Sky and Clouds shaders have no surface)
        REQUIRE(shader.header.Find("Emission"));
        CHECK(shader.header.Find("Emission")->emission);
        CHECK(shader.header.Find("EmissionStrength")->emission);
    }
    REQUIRE(transparent->header.Find("Thin"));
    CHECK(transparent->header.Find("Thin")->defaults.x == doctest::Approx(0.f));
    // The order the author asked for (2026-10-14), then any others by file name.
    REQUIRE(library.Shaders().size() >= 3);
    CHECK(library.Shaders()[0].header.name == "Standard");
    CHECK(library.Shaders()[1].header.name == "Transparent");
    CHECK(library.Shaders()[2].header.name == "Translucent");
    for (size_t i = 4; i < library.Shaders().size(); ++i)
        CHECK(library.Shaders()[i - 1].include < library.Shaders()[i].include);
    CHECK(library.IndexOf(Guid::Generate()) == -1);
    CHECK(library.Find(Guid()) == nullptr);
    // Grass (Deform D4; Foliage until 2026-10-19): on the Translucent model, with Cutout, Lean and Deform.
    const SurfaceShader* foliage = library.Find(kGrassShader);
    REQUIRE(foliage);
    CHECK(foliage->header.name == "Grass");   // (Foliage until 2026-10-19)
    CHECK(foliage->header.model == ShadingModel::Translucent);
    CHECK(foliage->header.cutout);
    CHECK(foliage->header.lean);
    CHECK(foliage->header.deform);
    REQUIRE(foliage->header.Find("BendHeight"));
    CHECK(foliage->header.Find("BendHeight")->defaults.x == doctest::Approx(1.f));
    // Sky shaders (lights and sky K3): the atmosphere as a shader to start from, and a gradient.
    int skies = 0;
    for (const SurfaceShader& shader : library.Shaders())
        skies += shader.header.model == ShadingModel::Sky ? 1 : 0;
    CHECK(skies == 2);
}

TEST_CASE("The library's shaders all have ids, all different")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    for (size_t i = 0; i < library.Shaders().size(); ++i)
    {
        INFO(library.Shaders()[i].include);
        CHECK_FALSE(library.Shaders()[i].header.id.IsNull());
        for (size_t j = 0; j < i; ++j)
            CHECK(library.Shaders()[i].header.id != library.Shaders()[j].header.id);
    }
}

TEST_CASE("Property blocks: laid out in header order, a colour three words, filled as the HLSL reads them")
{
    const ShaderHeader header = Parse(
        "// [Shader] name \"S\" model Standard\n"
        "// [Property] texture Map \"Map\"\n"
        "// [Property] color Tint = (0.25, 0.5, 0.75) \"Tint\"\n"
        "// [Property] float Amount = 0.5 range(0, 1) \"Amount\"\n"
        "// [Property] toggle Flag = true \"Flag\"\n"
        "// [Property] texture Other \"Other\"\n");
    std::vector<uint32_t> words;
    REQUIRE(PropertyWords(header, words));
    CHECK(words == std::vector<uint32_t>{ 2, 3, 6, 7, 8 });   // (after the shader's number and the Alpha Clip)

    // Defaults.
    SurfaceBlock block = FillSurfaceBlock(3, header, {}, nullptr);
    CHECK(block[0] == 3u);
    CHECK(WordInt(block, 2) == -1);
    CHECK(WordFloat(block, 3) == doctest::Approx(0.25f));
    CHECK(WordFloat(block, 5) == doctest::Approx(0.75f));
    CHECK(WordFloat(block, 6) == doctest::Approx(0.5f));
    CHECK(block[7] == 1u);
    CHECK(WordInt(block, 8) == -1);

    // A material's own values: clamped to the range; a texture through the GPU's index for it.
    MaterialValues values;
    values["Amount"] = MaterialValue::MakeFloat(4.f);
    values["Tint"] = MaterialValue::MakeColor({ 1.f, 2.f, 3.f });
    values["Flag"] = MaterialValue::MakeToggle(false);
    values["Map"] = MaterialValue::MakeTexture(Guid::Generate());
    values["Unknown"] = MaterialValue::MakeFloat(9.f);   // (a property the shader doesn't have: ignored)
    values["Other"] = MaterialValue::MakeColor({ 1.f, 1.f, 1.f });   // (the wrong type: the default, none)
    block = FillSurfaceBlock(0, header, values, [&](const ShaderProperty& p, const MaterialValue& v) {
        CHECK(p.name == "Map");
        CHECK(v.texture == values["Map"].texture);
        return 42;
    });
    CHECK(WordInt(block, 2) == 42);
    CHECK(WordFloat(block, 4) == doctest::Approx(2.f));
    CHECK(WordFloat(block, 6) == doctest::Approx(1.f));
    CHECK(block[7] == 0u);
    CHECK(WordInt(block, 8) == -1);   // no texture set: no lookup
}

TEST_CASE("Material values: switching shader keeps what still fits")
{
    const ShaderHeader header = Parse(
        "// [Shader] name \"S\" model Standard\n"
        "// [Property] float Amount = 0.5 \"Amount\"\n"
        "// [Property] toggle Flag = false \"Flag\"\n"
        "// [Property] color Tint = (1, 0, 0) \"Tint\"\n");
    MaterialValues values;
    values["Amount"] = MaterialValue::MakeToggle(true);       // a number either way: kept
    values["Flag"] = MaterialValue::MakeFloat(2.f);           // kept, as on
    values["Tint"] = MaterialValue::MakeFloat(0.25f);         // a number for a colour: the default
    CHECK(ValueOf(values, *header.Find("Amount")).number.x == doctest::Approx(1.f));
    CHECK(ValueOf(values, *header.Find("Flag")).number.x == doctest::Approx(1.f));
    CHECK(ValueOf(values, *header.Find("Tint")).number.x == doctest::Approx(1.f));
    CHECK(ValueOf(values, *header.Find("Tint")).type == ShaderPropertyType::Color);
}

TEST_CASE("Property blocks: a shader whose properties don't fit is left out of the library's layout")
{
    std::string text = "// [Shader] name \"Big\" model Standard\n";
    for (int i = 0; i < 43; ++i)   // 43 colours = 129 words, more than the 126 there are
        text += "// [Property] color C" + std::to_string(i) + " \"C\"\n";
    std::vector<uint32_t> words;
    CHECK_FALSE(PropertyWords(Parse(text), words));
}

TEST_CASE("Which materials give off light: every emission property above zero")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    const ShaderHeader& standard = library.Find(kStandardShader)->header;
    MaterialValues values;
    CHECK_FALSE(MaterialEmits(standard, values));   // Emission's default is black
    values["Emission"] = MaterialValue::MakeColor({ 0.f, 0.f, 1.f });
    CHECK(MaterialEmits(standard, values));         // (strength's default is 1)
    values["EmissionStrength"] = MaterialValue::MakeFloat(0.f);
    CHECK_FALSE(MaterialEmits(standard, values));

    const ShaderHeader glow = Parse("// [Shader] name \"S\" model Standard\n// [Property] color C = (1, 1, 1) \"C\" emission\n");
    CHECK(MaterialEmits(glow, {}));                 // its default is above zero: a light as it is

    const ShaderHeader none = Parse("// [Shader] name \"S\" model Standard\n// [Property] color C \"C\"\n");
    CHECK_FALSE(MaterialEmits(none, {}));           // nothing marked: never a light
}

TEST_CASE("The generated HLSL is up to date with the library (RAY_UPDATE_GENERATED=1 rewrites it)")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    const std::string path = kSource + "/shaders/surface/SurfaceShaders.generated.hlsli";
    const char* update = std::getenv("RAY_UPDATE_GENERATED");
    if (update && std::string(update) == "1")
    {
        std::ofstream out(path, std::ios::binary);
        out << generated;
    }
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    INFO("shaders/surface/SurfaceShaders.generated.hlsli is out of date: run the tests with RAY_UPDATE_GENERATED=1");
    CHECK(text.str() == generated);

    // Every surface shader is in the switch, Standard also as the default; every Sky shader
    // (lights and sky K3) in the sky's instead, and the atmosphere as its default.
    // Clouds shaders (K4a) in the clouds' switch, no clouds its default.
    for (size_t i = 0; i < library.Shaders().size(); ++i)
    {
        const bool sky = library.Shaders()[i].header.model == ShadingModel::Sky;
        const bool clouds = library.Shaders()[i].header.model == ShadingModel::Clouds;
        const bool particles = library.Shaders()[i].header.model == ShadingModel::Particles;   // (particles P1)
        const bool effect = library.Shaders()[i].header.model == ShadingModel::SurfaceEffect;
        const bool volume = library.Shaders()[i].header.model == ShadingModel::Volume;   // (the Fog's: tests/VolumeShaderTests.cpp)   // (the library's Weather)
        CHECK((generated.find("Surface_" + std::to_string(i) + "(input, o);") != std::string::npos) == !(sky || clouds || particles || effect || volume));
        CHECK((generated.find("SurfaceEffect_" + std::to_string(i) + "(input, o);") != std::string::npos) == effect);
        CHECK((generated.find("Particle_" + std::to_string(i) + "(input, o);") != std::string::npos) == particles);
        CHECK((generated.find("return Sky_" + std::to_string(i) + "(input);") != std::string::npos) == sky);
        CHECK((generated.find("Clouds_" + std::to_string(i) + "(input, o);") != std::string::npos) == clouds);
    }
    CHECK(library.IndexOf(kCloudsSimpleShader) >= 0);
    CHECK(generated.find("void RunCloudShader(uint shader, CloudInput input, inout CloudOutput o)") != std::string::npos);
    // No flat-only switch since 2026-10-26: the real-time passes compile no clouds' shader at all
    // (sky/Clouds.hlsli), every one drawn into the panorama by the sky pass.
    CHECK(generated.find("RunFlatCloudShader") == std::string::npos);
    CHECK(generated.find("float3 RunSkyShader(uint shader, SkyInput input)") != std::string::npos);
    CHECK(generated.find("return input.atmosphere;") != std::string::npos);
    CHECK(generated.find("default:") != std::string::npos);
    CHECK(generated.find("SHADING_MODEL_TRANSLUCENT") != std::string::npos);   // (the Translucent shader)
    CHECK(generated.find("SHADING_MODEL_TRANSPARENT") != std::string::npos);   // (the Transparent shader)
    // Rays passing glass ask whether a material's shader is Transparent without running it (S5b):
    // the Transparent shader is number 1 (and Water, water W1, is on the same model).
    // The Water shader (simulated, R1) on the same model too.
    const std::string water = std::to_string(library.IndexOf(kWaterSimpleShader));
    const std::string realistic = std::to_string(library.IndexOf(kWaterRealisticShader));
    const std::string first = std::to_string(std::min(library.IndexOf(kWaterSimpleShader), library.IndexOf(kWaterRealisticShader)));
    const std::string second = std::to_string(std::max(library.IndexOf(kWaterSimpleShader), library.IndexOf(kWaterRealisticShader)));
    CHECK(generated.find("bool SurfaceShaderTransparent(uint shader)\n{\n    return shader == 1u || shader == " + first + "u || shader == " + second
              + "u;\n}") != std::string::npos);
    // Cutout shaders' Opacity is in its switch (Standard is one).
    CHECK(generated.find("return Opacity_" + std::to_string(library.StandardIndex()) + "(input);") != std::string::npos);
}

TEST_CASE("Property blocks are placed by the material's number, not the order they were made")
{
    // Donut numbers materials in its own order: a block made second may be material 0.
    SurfaceBlock a{}, b{}, c{};
    a[1] = 11;
    b[1] = 22;
    c[1] = 33;
    const std::vector<SurfaceBlock> placed = PlaceSurfaceBlocks({ { 2, a }, { 0, b }, { 3, c } });
    REQUIRE(placed.size() == 4);
    CHECK(placed[0][1] == 22u);
    CHECK(placed[1][1] == 0u);   // (no material has number 1: an empty block)
    CHECK(placed[2][1] == 11u);
    CHECK(placed[3][1] == 33u);
    CHECK(PlaceSurfaceBlocks({}).size() == 1);   // always a buffer to bind
}

TEST_CASE("A material's block is rewritten in place when only its numbers change")
{
    const ShaderHeader header = Parse(
        "// [Shader] name \"S\" model Standard\n"
        "// [Property] texture Map \"Map\"\n"
        "// [Property] float Rough = 0.5 \"Rough\"\n"
        "// [Property] color Glow = (0, 0, 0) \"Glow\" emission\n");
    const Guid texture = Guid::Generate();
    MaterialValues current;
    current["Map"] = MaterialValue::MakeTexture(texture);
    SurfaceBlock block = FillSurfaceBlock(2, header, current, [](const ShaderProperty&, const MaterialValue&) { return 7; });
    REQUIRE(WordInt(block, 2) == 7);

    // A number: in place, the texture's index kept.
    MaterialValues next = current;
    next["Rough"] = MaterialValue::MakeFloat(0.9f);
    SurfaceBlock updated = block;
    CHECK(UpdateBlockInPlace(2, header, current, next, updated));
    CHECK(WordFloat(updated, 3) == doctest::Approx(0.9f));
    CHECK(WordInt(updated, 2) == 7);
    CHECK(updated[0] == 2u);
    // The Alpha Clip (the material's, word 1) is kept too.
    SurfaceBlock clipped = block;
    clipped[1] = 0x3f000000u;   // 0.5
    CHECK(UpdateBlockInPlace(2, header, current, next, clipped));
    CHECK(clipped[1] == 0x3f000000u);

    // Another texture, starting to glow, or another shader: not in place (and the block untouched).
    MaterialValues other = current;
    other["Map"] = MaterialValue::MakeTexture(Guid::Generate());
    updated = block;
    CHECK_FALSE(UpdateBlockInPlace(2, header, current, other, updated));
    CHECK(updated == block);
    MaterialValues glowing = current;
    glowing["Glow"] = MaterialValue::MakeColor({ 1.f, 0.f, 0.f });
    CHECK_FALSE(UpdateBlockInPlace(2, header, current, glowing, updated));
    CHECK_FALSE(UpdateBlockInPlace(3, header, current, next, updated));
    // A glowing material's colour changing: still a light, so in place.
    MaterialValues brighter = glowing;
    brighter["Glow"] = MaterialValue::MakeColor({ 2.f, 0.f, 0.f });
    SurfaceBlock lit = FillSurfaceBlock(2, header, glowing, nullptr);
    CHECK(UpdateBlockInPlace(2, header, glowing, brighter, lit));
    CHECK(WordFloat(lit, 4) == doctest::Approx(2.f));
}

TEST_CASE("A project's shaders join the library after it, by path, with their sidecar's id")
{
    TempShaderFolder folder;
    const std::string standard = ReadText(kSource + "/shaders/library/Standard.surface.hlsl");
    const std::string copy = DuplicateShaderText(standard, "Wet Rock");
    folder.Write("Shaders/Wet Rock.surface.hlsl", copy);
    folder.Write("Shaders/Broken.surface.hlsl", "// [Shader] model Standard\n");
    folder.Write("A/Moss.surface.hlsl", "// [Shader] name \"Moss\" model Standard\nvoid Surface(SurfaceInput input, inout SurfaceOutput o) { }\n");

    SurfaceShaderLibrary library = LoadLibrary();
    const size_t engine = library.Shaders().size();
    const Guid wet = Guid::Generate(), moss = Guid::Generate(), broken = Guid::Generate();
    std::vector<std::string> warnings;
    library.AddProjectShaders({ { "Shaders/Wet Rock.surface.hlsl", folder.Path("Shaders/Wet Rock.surface.hlsl"), wet },
                                  { "Shaders/Broken.surface.hlsl", folder.Path("Shaders/Broken.surface.hlsl"), broken },
                                  { "A/Moss.surface.hlsl", folder.Path("A/Moss.surface.hlsl"), moss } }, warnings);
    REQUIRE(library.Shaders().size() == engine + 2);
    CHECK(library.IndexOf(moss) == int(engine));        // "A/..." before "Shaders/..."
    CHECK(library.IndexOf(wet) == int(engine + 1));
    CHECK(library.Find(wet)->header.name == "Wet Rock");
    CHECK(library.Find(wet)->asset == "Shaders/Wet Rock.surface.hlsl");
    CHECK(library.Find(wet)->header.properties.size() == library.Find(kStandardShader)->header.properties.size());
    CHECK(library.Find(kStandardShader) != nullptr);     // the copy's id isn't Standard's
    CHECK(library.IndexOf(kStandardShader) == 0);
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find("Broken") != std::string::npos);

    // The generated HLSL includes it by its full path, and numbers it.
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    CHECK(generated.find("#include \"" + folder.Path("Shaders/Wet Rock.surface.hlsl").generic_string() + "\"") != std::string::npos);
    CHECK(generated.find("Surface_" + std::to_string(engine + 1) + "(input, o);") != std::string::npos);
}

TEST_CASE("Duplicating a library shader: a new name, no id, everything else kept")
{
    const std::string text =
        "// Comment\r\n"
        "// [Shader] name \"Standard\" id \"a4ee46f5419c42d494a2393cafcc37ab\" model Standard\r\n"
        "// [Property] float Roughness = 0.5 \"Roughness\"\r\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { }\r\n";
    const std::string copy = DuplicateShaderText(text, "My Standard");
    CHECK(copy.find("// [Shader] name \"My Standard\" model Standard\r\n") != std::string::npos);
    CHECK(copy.find("a4ee46f5") == std::string::npos);
    CHECK(copy.find("// Comment\r\n") == 0);
    CHECK(copy.find("[Property] float Roughness") != std::string::npos);
    ShaderHeader header;
    std::vector<std::string> errors;
    CHECK(ParseShaderHeader(copy, header, errors));
    CHECK(header.name == "My Standard");
    CHECK(header.id.IsNull());
}

TEST_CASE("Renaming a shader's [Shader] name keeps everything else, its id included")
{
    const std::string text = "// [Shader] name \"Rock\" id \"0123456789abcdef0123456789abcdef\" model Standard\nvoid Surface() {}\n";
    const std::string renamed = ShaderTextWithName(text, "Wet Rock");
    CHECK(renamed == "// [Shader] name \"Wet Rock\" id \"0123456789abcdef0123456789abcdef\" model Standard\nvoid Surface() {}\n");
}

TEST_CASE("Property blocks on the GPU: the engine's block (Time) first, then the materials' by number")
{
    // SurfaceProperties.hlsli's SurfaceBlockOf and SurfaceTime read the same layout.
    // (The engine's block, the Surface Effect's, then the materials': tests/SurfaceEffectTests.cpp.)
    CHECK(SurfaceBlockOffset(0) == 5 * sizeof(SurfaceBlock));   // (after the engine's, the Surface Effect's, the Sky's, the compute textures' and the Fog's Shader's)
    CHECK(SurfaceBlockOffset(3) == 8 * sizeof(SurfaceBlock));
    CHECK(sizeof(SurfaceBlock) == kSurfaceBlockWords * 4);
}

TEST_CASE("Property blocks: a pass's own buffer has its blocks where the shaders look, after the leading ones")
{
    // (2026-12-23: the particles' leading blocks were pushed by hand, three of the five, so each emitter read another's settings.)
    SurfaceBlock engine{}, compute{};
    engine[0] = 11;
    compute[0] = 22;
    std::vector<SurfaceBlock> blocks = LeadingSurfaceBlocks(engine, compute);
    CHECK(blocks.size() * sizeof(SurfaceBlock) == SurfaceBlockOffset(0));
    CHECK(blocks[0] == engine);
    CHECK(blocks[size_t(kSurfaceEffectOffset / sizeof(SurfaceBlock))] == NoSurfaceEffectBlock());
    CHECK(blocks[size_t(kSkyBlockOffset / sizeof(SurfaceBlock))] == NoSkyDetailBlock());
    CHECK(blocks[size_t(kComputeBlockOffset / sizeof(SurfaceBlock))] == compute);
    // Two emitters' (or Volumes') with different settings: each is found by its own number.
    for (uint32_t number = 0; number < 2; ++number)
    {
        SurfaceBlock own{};
        own[2] = 100 + number;
        blocks.push_back(own);
        CHECK(blocks[size_t(SurfaceBlockOffset(number) / sizeof(SurfaceBlock))][2] == 100 + number);
    }
    // The shaders count the same leading blocks.
    std::ifstream file(std::string(RAY_SOURCE_DIR) + "/shaders/surface/SurfaceProperties.hlsli");
    const std::string hlsl((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    CHECK(hlsl.find("return (material + " + std::to_string(kLeadingSurfaceBlocks) + ") * SURFACE_BLOCK_BYTES;") != std::string::npos);
}

TEST_CASE("A mesh's material with a Sky or Clouds shader (or none this engine has) is drawn with Standard")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    for (size_t i = 0; i < library.Shaders().size(); ++i)
    {
        const SurfaceShader& shader = library.Shaders()[i];
        INFO(shader.header.name);
        const int drawn = MeshShaderIndex(library, shader.header.id);
        if (shader.header.model == ShadingModel::Decal)
            CHECK(drawn == int(i));   // (its own block, for Decal components; on a mesh RunSurfaceShader draws it plain: the test below)
        else if (!IsSurfaceModel(shader.header.model))
            CHECK(drawn == library.StandardIndex());   // (2026-10-15: a mesh material switched to a sky hung the laptop's GPU)
        else
            CHECK(drawn == int(i));
    }
    CHECK(MeshShaderIndex(library, Guid::Generate()) == library.StandardIndex());
}

TEST_CASE("Lean (Deform D1): a shader with `lean` gets its Lean called per instance; without the keyword, a warning")
{
    TempShaderFolder folder;
    folder.Write("Shaders/Grass.surface.hlsl",
        "// [Shader] name \"Grass\" model Standard lean\n"
        "// [Property] float LeanStrength = 1 range(0, 4) \"Lean Strength\"\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { }\n"
        "float3 Lean(LeanInput input) { return LeanWithWind(input.wind, LeanStrength, 0.3); }\n");
    folder.Write("Shaders/Forgot.surface.hlsl",
        "// [Shader] name \"Forgot\" model Standard\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { }\n"
        "float3 Lean(LeanInput input) { return 0; }\n");
    folder.Write("Shaders/NoFunction.surface.hlsl",
        "// [Shader] name \"No Function\" model Standard lean\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { }\n");
    folder.Write("Shaders/Words.surface.hlsl",
        "// [Shader] name \"Words\" model Standard\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { o.roughness = IsLean(1) ? 0 : 1; }\n");

    SurfaceShaderLibrary library = LoadLibrary();
    const size_t engine = library.Shaders().size();
    const Guid grass = Guid::Generate(), forgot = Guid::Generate(), words = Guid::Generate(), none = Guid::Generate();
    std::vector<std::string> warnings;
    library.AddProjectShaders({ { "Shaders/Grass.surface.hlsl", folder.Path("Shaders/Grass.surface.hlsl"), grass },
                                  { "Shaders/Forgot.surface.hlsl", folder.Path("Shaders/Forgot.surface.hlsl"), forgot },
                                  { "Shaders/NoFunction.surface.hlsl", folder.Path("Shaders/NoFunction.surface.hlsl"), none },
                                  { "Shaders/Words.surface.hlsl", folder.Path("Shaders/Words.surface.hlsl"), words } }, warnings);
    REQUIRE(library.Find(grass));
    CHECK(library.Find(grass)->header.lean);
    CHECK_FALSE(library.Find(forgot)->header.lean);
    REQUIRE(warnings.size() == 2);   // (Forgot and No Function: "IsLean(" isn't a Lean function)
    CHECK(warnings[0].find("Forgot") != std::string::npos);
    CHECK(warnings[0].find("`lean`") != std::string::npos);
    CHECK(warnings[1].find("NoFunction") != std::string::npos);
    CHECK_FALSE(library.Find(none)->header.lean);   // (dropped: the generated code would call a missing function)

    const int index = library.IndexOf(grass);
    const std::string n = std::to_string(index);
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    CHECK(generated.find("#define Lean Lean_" + n + "\n") != std::string::npos);
    CHECK(generated.find("return Lean_" + n + "(input);") != std::string::npos);
    // The library's Grass leans too (Deform D4), so the list is it and this one.
    const std::string f = std::to_string(library.IndexOf(kGrassShader));
    CHECK(generated.find("bool SurfaceShaderLeans(uint shader)\n{\n    return shader == " + f + "u || shader == " + n + "u;") != std::string::npos);
    CHECK(generated.find("return Lean_" + std::to_string(library.IndexOf(forgot)) + "(input);") == std::string::npos);
    (void)engine;

    // The library alone: only Grass leans.
    const std::string libraryOnly = GenerateSurfaceShaders(LoadLibrary().Shaders());
    CHECK(libraryOnly.find("bool SurfaceShaderLeans(uint shader)\n{\n    return shader == " + f + "u;") != std::string::npos);
}

TEST_CASE("Deform (Deform D2): a shader with `deform` gets its Deform called per vertex; a keyword without its function is dropped")
{
    TempShaderFolder folder;
    folder.Write("Shaders/Bend.surface.hlsl",
        "// [Shader] name \"Bend\" model Standard deform\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { }\n"
        "void Deform(inout DeformVertex v, DeformInput input) { BendByHeight(v, input.wind * 0.04, 1.0); }\n");
    folder.Write("Shaders/Empty.surface.hlsl",
        "// [Shader] name \"Empty\" model Standard deform\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { }\n");
    SurfaceShaderLibrary library = LoadLibrary();
    const Guid bend = Guid::Generate(), empty = Guid::Generate();
    std::vector<std::string> warnings;
    library.AddProjectShaders({ { "Shaders/Bend.surface.hlsl", folder.Path("Shaders/Bend.surface.hlsl"), bend },
                                  { "Shaders/Empty.surface.hlsl", folder.Path("Shaders/Empty.surface.hlsl"), empty } }, warnings);
    CHECK(library.Find(bend)->header.deform);
    CHECK_FALSE(library.Find(empty)->header.deform);
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find("Empty") != std::string::npos);
    CHECK(warnings[0].find("`deform`") != std::string::npos);

    const std::string n = std::to_string(library.IndexOf(bend));
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    CHECK(generated.find("#define Deform Deform_" + n + "\n") != std::string::npos);
    CHECK(generated.find("Deform_" + n + "(v, input);") != std::string::npos);
    // (The library's Grass, Water, Tree Bark and Tree Leaves deform too: Deform D4, water W1, trees T6a.)
    std::string deforming;
    for (size_t i = 0; i < library.Shaders().size(); ++i)
        if (library.Shaders()[i].header.deform)
            deforming += (deforming.empty() ? "shader == " : " || shader == ") + std::to_string(i) + "u";
    CHECK(deforming.find("shader == " + n + "u") != std::string::npos);
    CHECK(generated.find("bool SurfaceShaderDeforms(uint shader)\n{\n    return " + deforming + ";") != std::string::npos);
    const std::string f = std::to_string(library.IndexOf(kGrassShader)), w = std::to_string(library.IndexOf(kWaterSimpleShader));
    CHECK(deforming.find("shader == " + f + "u") != std::string::npos);
    CHECK(deforming.find("shader == " + w + "u") != std::string::npos);
    const std::string libraryOnly = GenerateSurfaceShaders(LoadLibrary().Shaders());
    CHECK(libraryOnly.find("bool SurfaceShaderDeforms(uint shader)\n{\n    return shader == ") != std::string::npos);
    CHECK(libraryOnly.find("shader == " + n + "u;") == std::string::npos);   // (the project's Bend isn't in the library's)
}

TEST_CASE("Tree Bark and Tree Leaves: drop-in tree shaders whose sway has no settings to mismatch (terrain T6a)")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    const SurfaceShader* bark = nullptr;
    const SurfaceShader* leaves = nullptr;
    for (const SurfaceShader& shader : library.Shaders())
    {
        if (shader.header.name == "Tree Bark")
            bark = &shader;
        if (shader.header.name == "Tree Leaves")
            leaves = &shader;
    }
    REQUIRE(bark);
    REQUIRE(leaves);
    CHECK(bark->header.deform);
    CHECK(leaves->header.deform);
    CHECK_FALSE(bark->header.lean);     // (the tree's sway replaces the whole-instance tilt)
    CHECK_FALSE(leaves->header.lean);
    CHECK(leaves->header.cutout);
    CHECK(leaves->header.model == ShadingModel::Translucent);
    CHECK(bark->header.Find("RoughnessMap"));
    CHECK(leaves->header.Find("RoughnessMap"));
    // Bark has no wind settings at all; leaves only their flutter (which can't tear them off).
    for (const char* name : { "BendStrength", "BendHeight", "LeanStrength", "Stiffness", "Flutter" })
        CHECK_FALSE(bark->header.Find(name));
    CHECK(leaves->header.Find("Flutter"));
    CHECK_FALSE(leaves->header.Find("BendHeight"));
    // Grass has a roughness map too (2026-10-19: an ORM map then).
    const SurfaceShader* foliage = library.Find(kGrassShader);
    REQUIRE(foliage);
    CHECK(foliage->header.Find("RoughnessMap"));
}

TEST_CASE("Decal shaders: a material on one keeps its own shader (Decal components read its block); a mesh with it is drawn plain")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    const int decal = library.IndexOf(kDecalShader);
    REQUIRE(decal >= 0);
    CHECK(library.Shaders()[size_t(decal)].header.model == ShadingModel::Decal);
    // Its own number, not Standard's: with Standard's, the block was laid out for Standard and no decal showed.
    CHECK(MeshShaderIndex(library, kDecalShader) == decal);
    CHECK(MeshShaderIndex(library, kSkyAtmosphereShader) == library.StandardIndex());   // (a Sky shader on a mesh: Standard, as before)
    // The generated switches: the decal shader is run by RunDecalShader, and RunSurfaceShader gives
    // its number the defaults (never Standard's Surface on the decal's block).
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    const std::string number = std::to_string(decal);
    CHECK(generated.find("    case " + number + ":   // (a Decal shader: no surface of its own)\n        shadingModel = SHADING_MODEL_STANDARD;\n        break;") != std::string::npos);
    const size_t runDecal = generated.find("SurfaceOutput RunDecalShader(uint shader, SurfaceInput input, SurfaceOutput under)\n{");
    REQUIRE(runDecal != std::string::npos);
    CHECK(generated.find("    case " + number + ":\n        o.opacity = 1.0;\n        Surface_" + number + "(input, o);", runDecal) != std::string::npos);
}

TEST_CASE("The Decal shader has Standard's properties by the same names and kinds (2026-11-14), bar Height and Coat")
{
    const SurfaceShaderLibrary library = LoadLibrary();
    const SurfaceShader* decal = library.Find(kDecalShader);
    const SurfaceShader* standard = library.Find(kStandardShader);
    REQUIRE(decal);
    REQUIRE(standard);
    for (const char* name : { "BaseColorMap", "BaseColor", "RoughnessMap", "MetallicMap", "Roughness", "Metallic", "NormalMap", "NormalStrength",
                              "Emission", "EmissionStrength", "EmissionMap" })
    {
        const ShaderProperty* ours = decal->header.Find(name);
        const ShaderProperty* theirs = standard->header.Find(name);
        REQUIRE_MESSAGE(ours, name);
        REQUIRE_MESSAGE(theirs, name);
        CHECK_MESSAGE(ours->type == theirs->type, name);
        CHECK_MESSAGE(ours->label == theirs->label, name);
        CHECK_MESSAGE(ours->ignoredWith == theirs->ignoredWith, name);
        CHECK_MESSAGE(ours->channel == theirs->channel, name);
    }
    for (const char* name : { "HeightMap", "Height", "Coat", "CoatRoughness", "AlphaClip", "Color", "ColorMap" })
        CHECK_FALSE_MESSAGE(decal->header.Find(name), name);
    // A decal's own: how much of it, and of each thing a surface always has.
    for (const char* name : { "Amount", "EdgeFade", "ColorAmount", "RoughnessAmount" })
        CHECK_MESSAGE(decal->header.Find(name), name);
    CHECK(decal->header.Find("RoughnessAmount")->ignoredWith == "RoughnessMap");   // (the map's, in full)
}

TEST_CASE("A decal material's Alpha Clip in its block: 0 for Blend, the material's for Cutout and never 0")
{
    CHECK(DecalAlphaClip(SurfaceType::Opaque, 0.5f) == 0.f);
    CHECK(DecalAlphaClip(SurfaceType::Cutout, 0.5f) == 0.5f);
    CHECK(DecalAlphaClip(SurfaceType::Cutout, 0.f) > 0.f);
    CHECK(DecalAlphaClip(SurfaceType::Cutout, 7.f) == 1.f);
}

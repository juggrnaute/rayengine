// RayEngine - surface shader headers (decision 0004, src/assets/ShaderHeader): the library's
// Standard shader reads as it should and matches the code that binds its properties, every kind
// of property line reads, and every mistake is reported with its line.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include "assets/ShaderHeader.h"

using namespace ray;

namespace
{
    std::string ReadSource(const char* path)
    {
        std::ifstream file(std::string(RAY_SOURCE_DIR) + "/" + path, std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    }

    std::vector<std::string> Errors(const std::string& text)
    {
        ShaderHeader header;
        std::vector<std::string> errors;
        ParseShaderHeader(text, header, errors);
        return errors;
    }
}

TEST_CASE("The library's Standard shader: its header reads, and every property is bound for the renderer")
{
    const std::string source = ReadSource("shaders/library/Standard.surface.hlsl");
    REQUIRE_FALSE(source.empty());
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(source, header, errors));
    CHECK(errors.empty());
    CHECK(header.name == "Standard");
    CHECK(header.id == *Guid::Parse("a4ee46f5419c42d494a2393cafcc37ab"));
    CHECK(header.model == ShadingModel::Standard);
    REQUIRE(header.properties.size() == 17);   // (EmissionTemperature; Roughness and Metallic Maps for the ORM map, 2026-11-18)

    const ShaderProperty* base = header.Find("BaseColorMap");
    REQUIRE(base);
    CHECK(base->type == ShaderPropertyType::Texture);
    CHECK(base->srgb);
    CHECK(base->fallback == TextureFallback::White);
    CHECK(base->label == "Base Color Map");
    const ShaderProperty* roughness = header.Find("Roughness");
    REQUIRE(roughness);
    CHECK(roughness->type == ShaderPropertyType::Float);
    CHECK(roughness->defaults.x == doctest::Approx(0.5f));
    CHECK(roughness->hasRange);
    CHECK(roughness->max == doctest::Approx(1.f));
    CHECK(header.Find("NormalMap")->fallback == TextureFallback::FlatNormal);
    // Normal maps' strength (material fundamentals, 2026-10-15): as baked by default.
    REQUIRE(header.Find("NormalStrength"));
    CHECK(header.Find("NormalStrength")->defaults.x == doctest::Approx(1.f));
    CHECK(header.Find("BaseColor")->defaults.y == doctest::Approx(1.f));
    CHECK(header.Find("Emission")->emission);
    CHECK(header.Find("EmissionStrength")->emission);
    CHECK_FALSE(header.Find("BaseColor")->emission);
    // Clear Coat is a feature of Standard (S6, 2026-10-14): off (0) unless a material asks.
    REQUIRE(header.Find("Coat"));
    CHECK(header.Find("Coat")->defaults.x == doctest::Approx(0.f));
    REQUIRE(header.Find("CoatRoughness"));
    // Parallax (demo scene, step 2): no map, nothing happens; 2 cm deep when there is one.
    REQUIRE(header.Find("HeightMap"));
    CHECK(header.Find("HeightMap")->fallback == TextureFallback::White);
    CHECK_FALSE(header.Find("HeightMap")->srgb);
    CHECK(header.Find("Height")->defaults.x == doctest::Approx(0.02f));

    // The generated binding (shaders/surface/SurfaceShaders.generated.hlsli): every property the
    // header names must be bound there, and undefined after, or the shader wouldn't compile (or a
    // name would leak into the next shader).
    const std::string binding = ReadSource("shaders/surface/SurfaceShaders.generated.hlsli");
    for (const ShaderProperty& p : header.properties)
    {
        INFO(p.name);
        CHECK(binding.find("#define " + p.name + " ") != std::string::npos);
        CHECK(binding.find("#undef " + p.name + "\n") != std::string::npos);
    }
}

TEST_CASE("Shader headers: every kind of property line")
{
    const std::string text =
        "// [Shader] name \"Rock\" model Standard\n"
        "// [Property] texture BaseColorMap \"Base Color\" srgb white\n"
        "// [Property] texture Mask \"Mask\" black\n"
        "//[Property] float RoughnessScale = 1.0 range(0, 2) \"Roughness Scale\"\n"
        "// [Property] float Height = -0.25 \"Height\"\n"
        "// [Property] color Tint = (1, 0.5, 0.25) \"Tint\"\n"
        "// [Property] color Glow \"Glow\" hdr\n"
        "// [Property] toggle UseMoss = true \"Moss\"\r\n"
        "// An ordinary comment, and code below, are left alone.\n"
        "void Surface(SurfaceInput input, inout SurfaceOutput o) { }\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(text, header, errors));
    CHECK(header.name == "Rock");
    REQUIRE(header.properties.size() == 7);
    CHECK(header.Find("Mask")->fallback == TextureFallback::Black);
    CHECK_FALSE(header.Find("Mask")->srgb);
    CHECK(header.Find("RoughnessScale")->min == doctest::Approx(0.f));
    CHECK(header.Find("RoughnessScale")->max == doctest::Approx(2.f));
    CHECK_FALSE(header.Find("Height")->hasRange);
    CHECK(header.Find("Height")->defaults.x == doctest::Approx(-0.25f));
    CHECK(header.Find("Tint")->defaults.z == doctest::Approx(0.25f));
    CHECK(header.Find("Glow")->defaults.x == doctest::Approx(1.f));   // a colour without a default: white
    CHECK(header.Find("UseMoss")->defaults.x == doctest::Approx(1.f));
    CHECK(header.id.IsNull());   // a project's shader: its id comes from its sidecar
    CHECK(header.properties[0].name == "BaseColorMap");   // in the file's order (the Inspector's)
}

TEST_CASE("Shader headers: mistakes are reported with their line, and say what's expected")
{
    auto first = [](const std::string& text) {
        const std::vector<std::string> errors = Errors(text);
        return errors.empty() ? std::string() : errors[0];
    };
    const std::string shader = "// [Shader] name \"S\" model Standard\n";
    CHECK(first("// nothing\n").find("no [Shader] line") != std::string::npos);
    CHECK(first("// [Shader] model Standard\n").find("needs a name") != std::string::npos);
    CHECK(first("// [Shader] name \"S\" model Glass\n").find("unknown shading model") != std::string::npos);
    CHECK(first(shader + "// [Property] vector V \"V\"\n").find("line 2: unknown property type") != std::string::npos);
    CHECK(first(shader + "// [Property] float 2fast \"V\"\n").find("isn't a name") != std::string::npos);
    CHECK(first(shader + "// [Property] float V = 1\n").find("needs a label") != std::string::npos);
    CHECK(first(shader + "// [Property] float V = lots \"V\"\n").find("isn't a number") != std::string::npos);
    CHECK(first(shader + "// [Property] float V = 3 range(0, 1) \"V\"\n").find("outside the range") != std::string::npos);
    CHECK(first(shader + "// [Property] float V range(1, 0) \"V\"\n").find("range(min, max)") != std::string::npos);
    CHECK(first(shader + "// [Property] color C = (1, 1) \"C\"\n").find("(r, g, b)") != std::string::npos);
    CHECK(first(shader + "// [Property] toggle T = yes \"T\"\n").find("true or false") != std::string::npos);
    CHECK(first(shader + "// [Property] texture M = 1 \"M\"\n").find("no \"= default\"") != std::string::npos);
    CHECK(first(shader + "// [Property] float V \"V\" srgb\n").find("doesn't apply") != std::string::npos);
    CHECK(first(shader + "// [Property] float V \"V\"\n// [Property] color V \"V\"\n").find("line 3: \"V\" is already") != std::string::npos);
    CHECK(first(shader + "// [Property] float V \"V\n").find("closing quote") != std::string::npos);
    CHECK(first(shader + shader).find("second [Shader]") != std::string::npos);
    CHECK(first("// [Shader] name \"S\" id \"xyz\" model Standard\n").find("32 hex digits") != std::string::npos);
    CHECK(first(shader + "// [Property] texture M \"M\" emission\n").find("doesn't apply") != std::string::npos);
    // Several mistakes: all reported.
    CHECK(Errors(shader + "// [Property] vector A \"A\"\n// [Property] vector B \"B\"\n").size() == 2);
}

TEST_CASE("Shader headers: `cutout` says the shader has an Opacity function")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Leaf\" model Standard cutout\n", header, errors));
    CHECK(header.cutout);
    REQUIRE(ParseShaderHeader("// [Shader] name \"Rock\" model Standard\n", header, errors));
    CHECK_FALSE(header.cutout);
}

TEST_CASE("Shader headers: `cutout from Texture` names what Opacity reads, for opacity micromaps")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Leaf\" model Translucent cutout from LeafMap deform\n"
                              "// [Property] texture LeafMap \"Leaf Map\" srgb white\n", header, errors));
    CHECK(header.cutout);
    CHECK(header.deform);
    CHECK(header.opacityTexture == "LeafMap");
    CHECK(header.opacityMap.empty());
    ShaderHeader both;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Leaf\" model HairSimple cutout from LeafMap or HolesMap deform\n"
                              "// [Property] texture LeafMap \"Leaf Map\" srgb white\n// [Property] texture HolesMap \"Holes Map\" white channel\n", both, errors));
    CHECK(both.opacityMap == "HolesMap");
    CHECK(both.deform);
    CHECK(both.model == ShadingModel::HairSimple);
    // (A map without `channel` can't be read as one value.)
    CHECK(Errors("// [Shader] name \"Leaf\" model Standard cutout from LeafMap or HolesMap\n"
                 "// [Property] texture LeafMap \"Leaf Map\" srgb white\n// [Property] texture HolesMap \"Holes Map\" white\n").size() == 1);
    ShaderHeader plain;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Leaf\" model Standard cutout\n", plain, errors));
    CHECK(plain.opacityTexture.empty());
    // It must be one of the shader's textures.
    CHECK(Errors("// [Shader] name \"Leaf\" model Standard cutout from Tint\n"
                 "// [Property] color Tint = (1, 1, 1) \"Tint\"\n").size() == 1);
    CHECK(Errors("// [Shader] name \"Leaf\" model Standard cutout from Nothing\n").size() == 1);
    // Every library shader that can be Cutout reads its Base Color Map's alpha.
    for (const char* file : { "Standard", "Translucent", "Grass", "TreeLeaves" })
    {
        std::ifstream in(std::filesystem::path(RAY_SOURCE_DIR) / "shaders" / "library" / (std::string(file) + ".surface.hlsl"));
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        ShaderHeader library;
        INFO(file);
        REQUIRE(ParseShaderHeader(text, library, errors));
        CHECK(library.opacityTexture == "BaseColorMap");
    }
}

TEST_CASE("Shader headers: the Translucent shading model")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Leaf\" model Translucent cutout\n", header, errors));
    CHECK(header.model == ShadingModel::Translucent);
    CHECK(std::string(ShadingModelName(header.model)) == "Translucent");
}

TEST_CASE("Shader headers: the Transparent shading model")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Bottle\" model Transparent\n", header, errors));
    CHECK(header.model == ShadingModel::Transparent);
    CHECK(std::string(ShadingModelName(header.model)) == "Transparent");
}

TEST_CASE("Shader headers: `ignoredWhen(Toggle)` names the toggle that, while on, leaves a value unused")
{
    const std::string shader = "// [Shader] name \"S\" model Transparent\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(shader
        + "// [Property] toggle SceneWind = true \"Scene Wind\"\n"
        + "// [Property] float WindSpeed = 6 \"Wind Speed\" ignoredWhen(SceneWind)\n"
        + "// [Property] color Tint = (1, 1, 1) \"Tint\" ignoredWhen(SceneWind)\n"
        + "// [Property] float Fetch = 2 \"Fetch\"\n", header, errors));
    CHECK(header.Find("WindSpeed")->ignoredWhen == "SceneWind");
    CHECK(header.Find("Tint")->ignoredWhen == "SceneWind");
    CHECK(header.Find("Fetch")->ignoredWhen.empty());
    // The toggle must exist, be a toggle, and come first; only numbers and colours take it.
    CHECK(Errors(shader + "// [Property] float R \"R\" ignoredWhen(Missing)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] float F \"F\"\n// [Property] float R \"R\" ignoredWhen(F)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] float R \"R\" ignoredWhen(T)\n// [Property] toggle T \"T\"\n").size() == 1);
    CHECK(Errors(shader + "// [Property] toggle T \"T\"\n// [Property] toggle U \"U\" ignoredWhen(T)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] toggle T \"T\"\n// [Property] float R \"R\" ignoredWhen\n").size() == 1);
    // The library's Water: its own wind is unused while it follows the scene's.
    REQUIRE(ParseShaderHeader(ReadSource("shaders/library/Water.surface.hlsl"), header, errors));
    CHECK(header.Find("WindSpeed")->ignoredWhen == "SceneWind");
    CHECK(header.Find("WindDirection")->ignoredWhen == "SceneWind");
    CHECK(header.Find("Fetch")->ignoredWhen.empty());
}

TEST_CASE("Shader headers: `ignoredUnless(Toggle)` names the toggle that, while off, leaves a value unused")
{
    const std::string shader = "// [Shader] name \"S\" model Transparent\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(shader
        + "// [Property] toggle Shore = true \"Shore\"\n"
        + "// [Property] toggle Surf = true \"Surf\" ignoredUnless(Shore)\n"
        + "// [Property] float Amount = 1 \"Amount\" ignoredUnless(Shore)\n"
        + "// [Property] color Tint = (1, 1, 1) \"Tint\" ignoredUnless(Shore)\n"
        + "// [Property] float Fetch = 2 \"Fetch\"\n", header, errors));
    CHECK(header.Find("Surf")->ignoredUnless == "Shore");
    CHECK(header.Find("Amount")->ignoredUnless == "Shore");
    CHECK(header.Find("Tint")->ignoredUnless == "Shore");
    CHECK(header.Find("Fetch")->ignoredUnless.empty());
    // The toggle must exist, be a toggle, and come first; textures don't take it.
    CHECK(Errors(shader + "// [Property] float R \"R\" ignoredUnless(Missing)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] float F \"F\"\n// [Property] float R \"R\" ignoredUnless(F)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] float R \"R\" ignoredUnless(T)\n// [Property] toggle T \"T\"\n").size() == 1);
    CHECK(Errors(shader + "// [Property] toggle T \"T\"\n// [Property] texture M \"M\" ignoredUnless(T)\n").size() == 1);
    // The library's Water: the shore's features need its Shore Waves.
    REQUIRE(ParseShaderHeader(ReadSource("shaders/library/Water.surface.hlsl"), header, errors));
    for (const char* name : { "Surf", "SprayAmount", "Caustics" })
        CHECK_MESSAGE(header.Find(name)->ignoredUnless == "ShoreWaves", name);
}

TEST_CASE("Shader headers: `ignoredWith(Map)` names the texture that overrides a value")
{
    const std::string shader = "// [Shader] name \"S\" model Standard\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(shader
        + "// [Property] texture RoughnessMap \"Roughness Map\" white\n"
        + "// [Property] float Roughness = 0.5 range(0, 1) \"Roughness\" ignoredWith(RoughnessMap)\n"
        + "// [Property] float Metallic = 0 \"Metallic\"\n", header, errors));
    CHECK(header.Find("Roughness")->ignoredWith == "RoughnessMap");
    CHECK(header.Find("Metallic")->ignoredWith.empty());
    // The texture must exist, be a texture, and come first.
    CHECK(Errors(shader + "// [Property] float R \"R\" ignoredWith(Missing)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] float F \"F\"\n// [Property] float R \"R\" ignoredWith(F)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] float R \"R\" ignoredWith(M)\n// [Property] texture M \"M\"\n").size() == 1);
    CHECK(Errors(shader + "// [Property] texture M \"M\"\n// [Property] toggle T \"T\" ignoredWith(M)\n").size() == 1);
    CHECK(Errors(shader + "// [Property] texture M \"M\"\n// [Property] float R \"R\" ignoredWith\n").size() == 1);
    // The library's Standard shader: each map takes over its number, and picks its channel.
    REQUIRE(ParseShaderHeader(ReadSource("shaders/library/Standard.surface.hlsl"), header, errors));
    CHECK(header.Find("Roughness")->ignoredWith == "RoughnessMap");
    CHECK(header.Find("Metallic")->ignoredWith == "MetallicMap");
    for (const char* map : { "RoughnessMap", "MetallicMap", "HeightMap" })
        CHECK_MESSAGE(header.Find(map)->channel, map);
    CHECK_FALSE(header.Find("BaseColorMap")->channel);
    CHECK_FALSE(header.Find("OrmMap"));
}

TEST_CASE("Shader headers: `channel` marks a single-value texture, only on a texture")
{
    const std::string shader = "// [Shader] name \"S\" model Standard\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(shader + "// [Property] texture M \"M\" white channel\n", header, errors));
    CHECK(header.Find("M")->channel);
    CHECK(Errors(shader + "// [Property] float F \"F\" channel\n").size() == 1);
}

TEST_CASE("Shader headers: the Sky model (lights and sky K3), `animated`, and no Cutout for a sky")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Clouds\" model Sky animated\n", header, errors));
    CHECK(header.model == ShadingModel::Sky);
    CHECK(header.animated);
    CHECK(std::string(ShadingModelName(header.model)) == "Sky");
    REQUIRE(ParseShaderHeader("// [Shader] name \"Rock\" model Standard\n", header, errors));
    CHECK_FALSE(header.animated);
    CHECK(Errors("// [Shader] name \"Sky\" model Sky cutout\n").size() == 1);
}

TEST_CASE("Shader headers: `lean` (Deform D1) on a surface shader, not on a Sky shader")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Grass\" model Translucent cutout lean\n", header, errors));
    CHECK(header.lean);
    CHECK(header.cutout);
    ShaderHeader plain;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Plain\" model Standard\n", plain, errors));
    CHECK_FALSE(plain.lean);
    const std::vector<std::string> sky = Errors("// [Shader] name \"Windy Sky\" model Sky lean\n");
    REQUIRE(sky.size() == 1);
    CHECK(sky[0].find("lean") != std::string::npos);
}

TEST_CASE("Shader headers: a property can't take a shader function's name")
{
    for (const char* name : { "Surface", "Opacity", "Lean", "Deform", "Sky" })
    {
        CAPTURE(name);
        const std::vector<std::string> errors = Errors(std::string("// [Shader] name \"X\" model Standard\n// [Property] float ") + name + " = 1 \"Label\"\n");
        REQUIRE(errors.size() == 1);
        CHECK(errors[0].find("shader function") != std::string::npos);
    }
    CHECK(Errors("// [Shader] name \"X\" model Standard\n// [Property] float LeanStrength = 1 \"Lean Strength\"\n").empty());
}

TEST_CASE("Shader headers: `deform` (Deform D2) on a surface shader, not on a Sky shader")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Grass\" model Translucent cutout lean deform\n", header, errors));
    CHECK(header.deform);
    CHECK(header.lean);
    const std::vector<std::string> sky = Errors("// [Shader] name \"Wavy Sky\" model Sky deform\n");
    REQUIRE(sky.size() == 1);
    CHECK(sky[0].find("deform") != std::string::npos);
}

TEST_CASE("Shader header: `covermap` is for a Clouds shader, volumetric or flat (since 2026-10-26)")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"C\" model Clouds animated volumetric covermap\n", header, errors));
    CHECK(header.coverMap);
    ShaderHeader flat;
    errors.clear();
    CHECK(ParseShaderHeader("// [Shader] name \"C\" model Clouds covermap\n", flat, errors));
    CHECK(flat.coverMap);
    ShaderHeader surface;
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"S\" model Standard covermap\n", surface, errors));
}

TEST_CASE("Shader header: `switch` on a [Section] line makes a toggle the heading's checkbox")
{
    const char* text =
        "// [Shader] name \"Layered\" model Clouds animated volumetric\n"
        "// [Section] \"Layer 1: Shape\" closed switch ShapeEnabled\n"
        "// [Property] toggle ShapeEnabled = true \"Enabled\"\n"
        "// [Property] float ShapeSize = 1 range(0.1, 4) \"Size\"\n"
        "// [Section] \"Layer 2\" switch Layer2On\n"
        "// [Property] float Layer2Size = 1 \"Size\"\n"
        "// [Property] toggle Layer2On = false \"On\"\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(text, header, errors));
    CHECK(header.properties[0].section == "Layer 1: Shape");
    CHECK(header.properties[0].sectionClosed);
    CHECK(header.properties[0].sectionSwitch == "ShapeEnabled");
    CHECK(header.properties[2].sectionSwitch == "Layer2On");   // (the toggle may come anywhere)
    CHECK(header.IsSectionSwitch("ShapeEnabled"));
    CHECK(header.IsSectionSwitch("Layer2On"));
    CHECK_FALSE(header.IsSectionSwitch("ShapeSize"));
    // Not a toggle, no such property, or no name after `switch`: refused.
    for (const char* bad : {
             "// [Shader] name \"X\" model Standard\n// [Section] \"A\" switch Size\n// [Property] float Size = 1 \"Size\"\n",
             "// [Shader] name \"X\" model Standard\n// [Section] \"A\" switch Nope\n// [Property] float Size = 1 \"Size\"\n",
             "// [Shader] name \"X\" model Standard\n// [Section] \"A\" switch\n// [Property] float Size = 1 \"Size\"\n" })
    {
        ShaderHeader refused;
        errors.clear();
        CHECK_FALSE(ParseShaderHeader(bad, refused, errors));
    }
}

TEST_CASE("Shader header: a [Section] line heads the next property, folded at first with `closed`")
{
    const char* text =
        "// [Shader] name \"Layered\" model Clouds animated volumetric\n"
        "// [Property] float Coverage = 0.5 range(0, 1) \"Coverage\"\n"
        "// [Section] \"Layer 1: Shape\"\n"
        "// [Property] float ShapeSize = 1 range(0.1, 4) \"Size\"\n"
        "// [Property] float ShapeStrength = 1 range(0, 1) \"Strength\"\n"
        "// [Section] \"Layer 2: Wisps\" closed\n"
        "// [Property] float WispsSize = 1 \"Size\"\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(text, header, errors));
    REQUIRE(header.properties.size() == 4);
    CHECK(header.properties[0].section.empty());
    CHECK(header.properties[1].section == "Layer 1: Shape");
    CHECK_FALSE(header.properties[1].sectionClosed);
    CHECK(header.properties[2].section.empty());
    CHECK(header.properties[3].section == "Layer 2: Wisps");
    CHECK(header.properties[3].sectionClosed);
    // Not a label, or something after `closed`: an error, with its line.
    ShaderHeader bad;
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"X\" model Standard\n// [Section] Layer\n", bad, errors));
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].find("line 2") != std::string::npos);
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"X\" model Standard\n// [Section] \"Layer\" open\n", bad, errors));
}

TEST_CASE("Shader header: a property's second text is its tooltip; [Preset] lines add up by label")
{
    const char* text =
        "// [Shader] name \"P\" model Standard\n"
        "// [Property] float Amount = 0.5 range(0, 1) \"Amount\" \"How much of it there is.\"\n"
        "// [Property] color Tint = (1, 1, 1) \"Tint\"\n"
        "// [Property] toggle Shiny = false \"Shiny\"\n"
        "// [Preset] \"Soft\" Amount=0.2 Tint=(0.5, 0.6, 0.7)\n"
        "// [Preset] \"Soft\" Shiny=true\n"
        "// [Preset] \"Hard\" Amount=1\n";
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader(text, header, errors));
    CHECK(header.Find("Amount")->tooltip == "How much of it there is.");
    CHECK(header.Find("Tint")->tooltip.empty());
    REQUIRE(header.presets.size() == 2);
    CHECK(header.presets[0].label == "Soft");
    REQUIRE(header.presets[0].values.size() == 3);
    CHECK(header.presets[0].values[0].first == "Amount");
    CHECK(header.presets[0].values[0].second.x == doctest::Approx(0.2f));
    CHECK(header.presets[0].values[1].second.z == doctest::Approx(0.7f));
    CHECK(header.presets[0].values[2].second.x == 1.f);
    CHECK(header.presets[1].label == "Hard");
    // A preset naming no property of the shader, or a value that isn't one: errors.
    ShaderHeader bad;
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"X\" model Standard\n// [Preset] \"A\" Missing=1\n", bad, errors));
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"X\" model Standard\n// [Property] float A = 1 \"A\"\n// [Preset] \"A\" A=soft\n", bad, errors));
}

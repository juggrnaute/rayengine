// RayEngine tests - a project's own full-screen effects (post shaders, 2026-11-16).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "assets/MaterialAsset.h"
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

    // The guide's sample Post shaders: each ```hlsl block of docs/shaders.md that says `model Post`.
    std::vector<std::string> GuideSamples()
    {
        const std::string guide = ReadText(kSource + "/docs/shaders.md");
        std::vector<std::string> samples;
        size_t at = 0;
        while ((at = guide.find("```hlsl\n", at)) != std::string::npos)
        {
            const size_t start = at + 8, end = guide.find("```", start);
            if (end == std::string::npos)
                break;
            const std::string block = guide.substr(start, end - start);
            if (block.find("model Post") != std::string::npos)
                samples.push_back(block);
            at = end + 3;
        }
        return samples;
    }
}

TEST_CASE("Post shaders: `model Post` is a shader of its own kind, not a surface's")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Old Film\" model Post\n// [Property] float Amount = 0.5 range(0, 1) \"Amount\"\n", header, errors));
    CHECK(header.model == ShadingModel::Post);
    CHECK_FALSE(IsSurfaceModel(header.model));
    CHECK(std::string(ShadingModelName(ShadingModel::Post)) == "Post");
    REQUIRE(header.properties.size() == 1);
    // What only a surface has is refused, and a property can't take the function's name.
    for (const char* line : { "// [Shader] name \"P\" model Post cutout\n", "// [Shader] name \"P\" model Post lean\n",
             "// [Shader] name \"P\" model Post deform\n" })
    {
        CAPTURE(line);
        ShaderHeader refused;
        errors.clear();
        CHECK_FALSE(ParseShaderHeader(line, refused, errors));
    }
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"P\" model Post\n// [Property] float Post = 1 \"Post\"\n", header, errors));
}

TEST_CASE("Post shaders: the engine ships none, and the generated code runs a project's only where the picture is")
{
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(kSource + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    for (const SurfaceShader& shader : library.Shaders())
        CHECK(shader.header.model != ShadingModel::Post);
    const std::string none = GenerateSurfaceShaders(library.Shaders());
    CHECK(none.find("float3 RunPostShader(uint shader, PostInput input)") != std::string::npos);
    CHECK(none.find("return input.color;") != std::string::npos);   // (no such shader: the picture as it is)

    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "ray-post-shader-tests";
    std::filesystem::create_directories(folder);
    const std::filesystem::path file = folder / "Old Film.surface.hlsl";
    {
        std::ofstream out(file, std::ios::binary);
        out << "// [Shader] name \"Old Film\" model Post\n// [Property] float Amount = 0.5 range(0, 1) \"Amount\"\n"
               "float3 Post(PostInput input) { return input.color * Amount; }\n";
    }
    const Guid film = Guid::Generate();
    const size_t engine = library.Shaders().size();
    library.AddProjectShaders({ { "Shaders/Old Film.surface.hlsl", file, film } }, warnings);
    REQUIRE(library.Shaders().size() == engine + 1);
    const std::string number = std::to_string(engine);
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    // Its file is compiled only into the pass that says it runs post shaders, under a name of its own...
    const size_t include = generated.find("#include \"" + file.generic_string() + "\"");
    REQUIRE(include != std::string::npos);
    const size_t guard = generated.rfind("#if defined(RAY_RUNS_POST)", include);
    REQUIRE(guard != std::string::npos);
    CHECK(generated.find("#endif", guard) > include);
    CHECK(generated.find("#define Post Post_" + number) != std::string::npos);
    // ...and run by its number there, never as a surface.
    CHECK(generated.find("return Post_" + number + "(input);") != std::string::npos);
    CHECK(generated.find("Surface_" + number + "(") == std::string::npos);
    CHECK(generated.find("Opacity_" + number + "(") == std::string::npos);
    // Its settings fill a block as a material's do.
    MaterialValues values;
    Json::Value settings(Json::objectValue);
    settings["Amount"] = 0.25;
    std::string error;
    REQUIRE(ReadMaterialValues(settings, values, error));
    const SurfaceBlock block = FillSurfaceBlock(int(engine), library.Shaders()[engine].header, values,
        [](const ShaderProperty&, const MaterialValue&) { return -1; });
    bool found = false;
    for (const uint32_t word : block)
    {
        float value;
        std::memcpy(&value, &word, sizeof(value));
        found = found || value == 0.25f;
    }
    CHECK(found);
    std::filesystem::remove_all(folder);
}

TEST_CASE("Post shaders: the guide's three samples are Post shaders with the settings it describes")
{
    const std::vector<std::string> samples = GuideSamples();
    std::vector<std::string> names;
    for (const std::string& sample : samples)
    {
        ShaderHeader header;
        std::vector<std::string> errors;
        const bool parsed = ParseShaderHeader(sample, header, errors);
        CAPTURE(sample);
        CHECK(parsed);
        CHECK(header.model == ShadingModel::Post);
        CHECK(sample.find("float3 Post(PostInput input)") != std::string::npos);
        names.push_back(header.name);
    }
    for (const char* wanted : { "Pixellate", "Dither", "Kuwahara" })
    {
        CAPTURE(wanted);
        CHECK(std::find(names.begin(), names.end(), std::string(wanted)) != names.end());
    }
}

TEST_CASE("Post Shader: a component with a shader choice of the Post kind, none by default")
{
    const ValueType* type = FindValueType("PostShader");
    REQUIRE(type);
    CHECK(ComponentLabel("PostShader") == "Post Shader");
    bool shaderField = false;
    for (const ValueField& field : type->fields)
        if (std::string(field.name) == "shader")
        {
            shaderField = true;
            CHECK(field.kind == ValueKind::Shader);
            CHECK(std::string(field.choices) == "Post");   // (the dropdown: the project's Post shaders)
        }
    CHECK(shaderField);
    CHECK(ComponentOwnShader("PostShader").IsNull());       // the engine has none: None until one is picked
    bool addable = false;
    for (const auto& entry : AddableComponents())
        addable = addable || entry.first == "PostShader";
    CHECK(addable);
}

TEST_CASE("Post Shader: the first one on counts, with its shader and settings; off or none, nothing")
{
    SceneWorld world;
    SceneDocument document(world);
    PostShader post;
    size_t on = 9;
    CHECK_FALSE(ScenePostShader(world, post, &on));
    CHECK(on == 0);

    const Guid shader = Guid::Generate();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "a1b2c3d4";
    root.name = "Settings";
    ComponentData data{ "PostShader#00a1" };
    data.fields["shader"] = shader.ToString();
    data.fields["shader.PixelSize"] = 12.0;
    root.components = { data };
    prefab.entities.push_back(root);
    const Guid prefabGuid = Guid::Generate();
    document.SetPrefab(prefabGuid, "Settings.prefab", prefab);
    const flecs::entity a = document.AddInstance(prefabGuid, float3(0.f));
    REQUIRE(ScenePostShader(world, post, &on));
    CHECK(on == 1);
    CHECK(post.shader == shader);
    CHECK(post.settings["PixelSize"].asFloat() == 12.f);

    std::string error;
    REQUIRE(document.SetOverride(a, "PostShader#00a1", "enabled", false, error));
    CHECK_FALSE(ScenePostShader(world, post, &on));
    CHECK(on == 0);
}

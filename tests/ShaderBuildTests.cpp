// RayEngine - compiling the passes that run surface shaders while the editor runs
// (src/render/ShaderBuild): which passes, the command, reading the compiler's messages, and a real
// compile of a project shader (and of a broken one) where the build's tools are.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include "render/ShaderBuild.h"
#include "project/Guid.h"

using namespace ray;

namespace
{
    const std::filesystem::path kSource = RAY_SOURCE_DIR;

    bool Has(const std::vector<std::string>& lines, const std::string& start)
    {
        return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) { return line.rfind(start, 0) == 0; });
    }
}

TEST_CASE("Shader build: no pass that runs a project's shader includes RayDenoiser's sources")
{
    // A shared build carries only these passes' sources and what they include
    // (cmake/PackageShaderSources.cmake): RayDenoiser must stay out of that, compiled only.
    const std::filesystem::path shaders = kSource / "shaders";
    const std::regex include(R"re(^\s*#\s*include\s*"([^"]+)")re");
    std::vector<std::filesystem::path> queue;
    for (const std::string& line : SurfaceShaderPasses(shaders))
        queue.push_back(shaders / line.substr(0, line.find(' ')));
    std::set<std::filesystem::path> seen;
    while (!queue.empty())
    {
        const std::filesystem::path file = queue.back().lexically_normal();
        queue.pop_back();
        if (!seen.insert(file).second)
            continue;
        INFO(file.generic_string());
        CHECK(file.generic_string().find("/raydenoiser/") == std::string::npos);
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line))
        {
            std::smatch match;
            if (!std::regex_search(line, match, include))
                continue;
            std::filesystem::path next = file.parent_path() / match[1].str();
            if (!std::filesystem::exists(next))
                next = shaders / match[1].str();
            if (std::filesystem::exists(next))
                queue.push_back(next);
        }
    }
    CHECK(seen.size() > 50);
}

TEST_CASE("Shader build: the passes that run surface shaders are the ones compiled again")
{
    const std::vector<std::string> passes = SurfaceShaderPasses(kSource / "shaders");
    CHECK(Has(passes, "PathTrace.hlsl "));
    CHECK(Has(passes, "PathTraceDxr.hlsl "));
    CHECK(Has(passes, "lighting/GBufferInitial.hlsl "));
    CHECK(Has(passes, "lighting/PrepareLights.hlsl "));
    CHECK(Has(passes, "lighting/PTInitialSampling.hlsl "));
    CHECK(Has(passes, "fog/FogLight.hlsl "));                  // its shadow rays see through Cutout holes (S4a)
    CHECK_FALSE(Has(passes, "fog/FogIntegrate.hlsl "));        // no surfaces there
    CHECK_FALSE(Has(passes, "editor/SelectionOutline.hlsl "));

    // The startup trim (2026-11-01): by default without the compute versions and the reference, which
    // run only when a measurement switch, a GPU without the pipelines, or View > Reference Path Tracer
    // asks (about two thirds of a compile's time).
    const std::vector<std::string> usual = SurfaceShaderPasses(kSource / "shaders", {});
    CHECK_FALSE(Has(usual, "PathTrace.hlsl "));
    CHECK_FALSE(Has(usual, "PathTraceDxr.hlsl "));
    CHECK_FALSE(Has(usual, "lighting/GBufferInitial.hlsl "));
    CHECK_FALSE(Has(usual, "lighting/PTInitialSampling.hlsl "));
    CHECK(Has(usual, "lighting/GBufferDxr.hlsl "));      // (the pipelines that run by default)
    CHECK(Has(usual, "lighting/PTPathsDxr.hlsl "));
    CHECK(Has(usual, "lighting/PrepareLights.hlsl "));
    CHECK_FALSE(Has(usual, "lighting/SkinLight.hlsl "));   // (skin's light: only for a scene with skin)
    CHECK(usual.size() + 6 == passes.size());
    CHECK_FALSE(Has(usual, "lighting/HairLight.hlsl "));
    ShaderPassChoice hair;
    hair.hair = true;
    CHECK(Has(SurfaceShaderPasses(kSource / "shaders", hair), "lighting/HairLight.hlsl "));
    CHECK(GameShaderPasses().hair);
    ShaderPassChoice skin;
    skin.skin = true;
    CHECK(Has(SurfaceShaderPasses(kSource / "shaders", skin), "lighting/SkinLight.hlsl "));
    CHECK(GameShaderPasses().skin);   // (a game carries it: any of its scenes may have skin)
    ShaderPassChoice reference;
    reference.reference = true;
    const std::vector<std::string> withReference = SurfaceShaderPasses(kSource / "shaders", reference);
    CHECK(Has(withReference, "PathTraceDxr.hlsl "));
    CHECK_FALSE(Has(withReference, "PathTrace.hlsl "));   // (its compute version: only with both)
    ShaderPassChoice compute;
    compute.computeVersions = true;
    const std::vector<std::string> withCompute = SurfaceShaderPasses(kSource / "shaders", compute);
    CHECK(Has(withCompute, "lighting/GBufferInitial.hlsl "));
    CHECK(Has(withCompute, "lighting/PTInitialSampling.hlsl "));
    CHECK_FALSE(Has(withCompute, "PathTrace.hlsl "));
    // A game's pack leaves the reference's compiled passes out.
    CHECK(IsEditorOnlyPass("PathTrace.bin"));
    CHECK(IsEditorOnlyPass("PathTraceDxr.bin"));
    CHECK_FALSE(IsEditorOnlyPass("lighting/GBufferDxr.bin"));
    CHECK_FALSE(IsEditorOnlyPass("lighting/GBufferInitial.bin"));
    CHECK(IsEditorOnlyPass("PathTraceDxrBase.bin"));     // (compiled apart: per-shader compiling)
    CHECK(IsEditorOnlyPass("PathTraceDxrHit12.bin"));
    CHECK_FALSE(IsEditorOnlyPass("lighting/GBufferDxrHit3.bin"));
}

TEST_CASE("Shader build: a pass names the kinds of shader it runs")
{
    CHECK(PassKinds("// Sky\n// [Runs] sky clouds\nvoid f();\n", false) == (kRunsSky | kRunsClouds));
    CHECK(PassKinds("// [Runs] particles\n", false) == kRunsParticles);
    CHECK(PassKinds("// [Runs] none\n", false) == 0u);
    // Post shaders (2026-11-16) only where a pass asks for them: no other pass has what they read.
    CHECK(PassKinds("// [Runs] post\n", false) == kRunsPost);
    CHECK((kRunsAll & kRunsPost) == 0u);
    CHECK(PassKinds("void f();\n", false) == kRunsAll);                         // none named: every kind
    CHECK(PassKinds("// [Runs] surfaces\n// [Runs apart] cutouts sky\n", true) == (kRunsCutouts | kRunsSky));
    CHECK(PassKinds("// [Runs] surfaces\n", true) == kRunsAll);                 // (a base's own line)
    CHECK(PassKinds("    x = 1;   // [Runs] sky\n", false) == kRunsAll);       // (only as a line of its own)
    std::string why;
    CHECK(PassKinds("// [Runs] sky skies\n", false, &why) == kRunsAll);
    CHECK(why.find("skies") != std::string::npos);

    // The engine's own passes: each one's line reads.
    for (const std::string& pass : SurfaceShaderPasses(kSource / "shaders"))
    {
        std::ifstream file(kSource / "shaders" / pass.substr(0, pass.find(' ')), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(file)), {});
        std::string problem;
        PassKinds(text, false, &problem);
        PassKinds(text, true, &problem);
        INFO(pass);
        CHECK(problem.empty());
    }
}

TEST_CASE("Shader build: the ray tracing pipelines are compiled apart, a library per surface shader")
{
    const std::vector<ShaderBuildLine> lines = ShaderBuildLines(kSource / "shaders", {}, 3);
    auto find = [&](const std::string& output) -> const ShaderBuildLine* {
        for (const ShaderBuildLine& line : lines)
            if (line.output == output)
                return &line;
        return nullptr;
    };
    const ShaderBuildLine* base = find("lighting/GBufferDxrBase.bin");
    REQUIRE(base);
    CHECK(base->line.find("-s Base") != std::string::npos);
    CHECK(base->line.find("RAY_SURFACE_HITS_APART") != std::string::npos);
    CHECK(base->line.find("-X \"-D RAY_SURFACE_HITS_APART") != std::string::npos);   // (compiler options: ShaderMake's -D would make a permutation)
    CHECK(base->hit == -1);
    for (int i = 0; i < 3; ++i)
    {
        const ShaderBuildLine* hit = find("lighting/GBufferDxrHit" + std::to_string(i) + ".bin");
        REQUIRE(hit);
        CHECK(hit->hit == i);
        CHECK(hit->line.find("-X \"-D RAY_SURFACE_HIT=" + std::to_string(i) + " ") != std::string::npos);
        REQUIRE(find("lighting/PTPathsDxrHit" + std::to_string(i) + ".bin"));
    }
    CHECK_FALSE(find("lighting/GBufferDxrHit3.bin"));
    CHECK_FALSE(find("lighting/GBufferDxr.bin"));             // (not whole)
    CHECK_FALSE(find("PathTraceDxrBase.bin"));               // (the reference: only when it's wanted)
    ShaderPassChoice reference;
    reference.reference = true;
    const std::vector<ShaderBuildLine> withReference = ShaderBuildLines(kSource / "shaders", reference, 3);
    CHECK(std::any_of(withReference.begin(), withReference.end(), [](const ShaderBuildLine& l) { return l.output == "PathTraceDxrHit2.bin"; }));
    // Named as the engine's build names them: an entry point other than main after the name.
    CHECK(find("lighting/DirectShade_ReflectionLayer.bin"));
    CHECK(find("lighting/DirectShade.bin"));
    // The sky's passes run the sky and clouds only.
    const ShaderBuildLine* panorama = find("sky/CloudPanorama.bin");
    REQUIRE(panorama);
    CHECK(panorama->kinds == kRunsClouds);
    CHECK(panorama->line.find("-D RAY_RUNS_ONLY -D RAY_RUNS_CLOUDS") != std::string::npos);
}

TEST_CASE("Shader build: a compiled pass is compiled again only when what it runs changed")
{
    const std::filesystem::path work = std::filesystem::temp_directory_path() / ("ray-shader-keys-" + Guid::Generate().ToString());
    std::filesystem::create_directories(work);
    auto shaderFile = [&](const std::string& name, const std::string& model, const std::string& extra = "") {
        const std::filesystem::path file = work / (name + ".surface.hlsl");
        std::ofstream(file, std::ios::binary) << "// [Shader] name \"" << name << "\" model " << model << "\n" << extra;
        return ProjectShaderFile{ name + ".surface.hlsl", file, Guid::Generate() };
    };
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.AddProjectShaders({ shaderFile("Rock", "Standard"), shaderFile("Leaf", "Standard cutout"), shaderFile("Air", "Sky") }, warnings);
    REQUIRE(warnings.empty());
    const std::vector<SurfaceShader>& shaders = library.Shaders();
    REQUIRE(shaders.size() == 3);
    auto indexOf = [&](const std::string& name) {
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.name == name)
                return int(i);
        return -1;
    };
    const int rock = indexOf("Rock"), leaf = indexOf("Leaf"), air = indexOf("Air");
    REQUIRE(shaders[size_t(leaf)].header.cutout);
    std::vector<std::string> texts;
    for (const SurfaceShader& shader : shaders)
        texts.push_back(ShaderSourceText(shader.include));
    const std::string generated = GenerateSurfaceShaders(shaders);

    ShaderBuildLine sky;
    sky.line = "sky/Sky.hlsl -T cs -E Environment";
    sky.kinds = kRunsSky | kRunsClouds;
    ShaderBuildLine scene;
    scene.line = "lighting/DirectShade.hlsl -T cs -E main";
    ShaderBuildLine rockHit;
    rockHit.line = "lighting/GBufferDxr.hlsl -T lib -s Hit" + std::to_string(rock);
    rockHit.kinds = 0;
    rockHit.hit = rock;
    auto keys = [&](const std::vector<std::string>& t) {
        return std::vector<std::string>{ ShaderLineKey("engine", sky, generated, shaders, t), ShaderLineKey("engine", scene, generated, shaders, t),
            ShaderLineKey("engine", rockHit, generated, shaders, t) };
    };
    const std::vector<std::string> before = keys(texts);

    std::vector<std::string> rockEdited = texts;
    rockEdited[size_t(rock)] += "// edited\n";
    const std::vector<std::string> afterRock = keys(rockEdited);
    CHECK(afterRock[0] == before[0]);      // the sky's pass: not again
    CHECK(afterRock[1] != before[1]);      // a pass running every kind: again
    CHECK(afterRock[2] != before[2]);      // Rock's hit library: again

    std::vector<std::string> airEdited = texts;
    airEdited[size_t(air)] += "// edited\n";
    const std::vector<std::string> afterAir = keys(airEdited);
    CHECK(afterAir[0] != before[0]);
    CHECK(afterAir[2] == before[2]);       // (Rock's hit: no sky in it)

    std::vector<std::string> leafEdited = texts;
    leafEdited[size_t(leaf)] += "// edited\n";
    CHECK(keys(leafEdited)[2] == before[2]);   // (a hit library tests only its own shader's Opacity)

    CHECK(ShaderLineKey("a newer engine", sky, generated, shaders, texts) != before[0]);

    // A shader's key text follows the files it includes beside it.
    std::ofstream(work / "Helpers.hlsli", std::ios::binary) << "float Helper() { return 1; }\n";
    shaderFile("Moss", "Standard", "#include \"Helpers.hlsli\"\n");
    const std::string moss = ShaderSourceText(work / "Moss.surface.hlsl");
    std::ofstream(work / "Helpers.hlsli", std::ios::binary) << "float Helper() { return 2; }\n";
    CHECK(ShaderSourceText(work / "Moss.surface.hlsl") != moss);

    std::error_code ec;
    std::filesystem::remove_all(work, ec);
}

TEST_CASE("Shader build: the compiler's messages, each once, Windows paths included")
{
    const std::string log =
        "( FAIL )  DXIL PathTrace.hlsl {main} {}\n"
        "In file included from C:\\src\\shaders\\PathTrace.hlsl:11:\n"
        "C:\\Users\\you\\FogTest\\Assets\\Shaders\\Rock.surface.hlsl:14:9: error: use of undeclared identifier 'Roughnes'\r\n"
        "    o.roughness = Roughnes;\n"
        "( FAIL )  DXIL lighting/GBufferInitial.hlsl {main} {}\n"
        "C:\\Users\\you\\FogTest\\Assets\\Shaders\\Rock.surface.hlsl:14:9: error: use of undeclared identifier 'Roughnes'\n"
        "/home/a/Rock.surface.hlsl:3:1: warning: something odd\n";
    const std::vector<ShaderMessage> messages = ParseShaderMessages(log);
    REQUIRE(messages.size() == 2);
    CHECK(messages[0].file == "C:\\Users\\you\\FogTest\\Assets\\Shaders\\Rock.surface.hlsl");
    CHECK(messages[0].line == 14);
    CHECK(messages[0].column == 9);
    CHECK(messages[0].error);
    CHECK(messages[0].text == "use of undeclared identifier 'Roughnes'");
    CHECK_FALSE(messages[1].error);
}

TEST_CASE("Shader build: the command matches the engine's build, with the project's generated file")
{
    ShaderBuildSetup setup;
    setup.shaderMake = "/b/ShaderMake";
    setup.compiler = "/b/dxc";
    setup.sourceDir = "/src";
    setup.spirv = true;
    const std::string command = ShaderBuildCommand(setup, "/w/Shaders.cfg", "/w/spirv", "/w/generated");
    CHECK(command.find("--platform SPIRV") != std::string::npos);
    CHECK(command.find("-D RAY_PROJECT_SURFACE_SHADERS") != std::string::npos);
    CHECK(command.find("--tRegShift 0 --sRegShift 128 --bRegShift 256 --uRegShift 384") != std::string::npos);
    CHECK(command.find("-I \"/w/generated\"") < command.find("-I \"/src/shaders\""));
    setup.spirv = false;
    const std::string dxil = ShaderBuildCommand(setup, "/w/Shaders.cfg", "/w/dxil", "/w/generated");
    CHECK(dxil.find("--platform DXIL") != std::string::npos);
    CHECK(dxil.find("RegShift") == std::string::npos);
}

TEST_CASE("Shader build: a packaged editor's own tools and shader sources come first")
{
    const std::filesystem::path exeDir = std::filesystem::temp_directory_path() / ("ray-shader-tools-" + Guid::Generate().ToString());
#if defined(_WIN32)
    const char* exe = ".exe";
#else
    const char* exe = "";
#endif
    auto touch = [](const std::filesystem::path& path) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << "x";
    };
    // Without the package's tools beside it: where the engine was built (or nothing, built without them).
    ShaderBuildSetup built = ShaderBuildSetup::FromBuild(exeDir, exeDir / "shaders/rayengine/dxil", false);
    CHECK(built.shaderMake.parent_path() != exeDir / "tools");
    // With them: those, and the sources beside it.
    touch(exeDir / "tools" / (std::string("ShaderMake") + exe));
    touch(exeDir / "tools" / "dxc" / (std::string("dxc") + exe));
    ShaderBuildSetup half = ShaderBuildSetup::FromBuild(exeDir, exeDir / "shaders/rayengine/dxil", false);
    CHECK(half.shaderMake.parent_path() != exeDir / "tools");   // (no sources yet: not a whole set)
    touch(exeDir / "source" / "shaders" / "Shaders.cfg");
    touch(exeDir / "shaders" / "rayengine" / "dxil" / "x.bin");
    ShaderBuildSetup packaged = ShaderBuildSetup::FromBuild(exeDir, exeDir / "shaders/rayengine/dxil", false);
    CHECK(packaged.shaderMake == exeDir / "tools" / (std::string("ShaderMake") + exe));
    CHECK(packaged.compiler == exeDir / "tools" / "dxc" / (std::string("dxc") + exe));
    CHECK(packaged.sourceDir == exeDir / "source");
    std::string why;
    CHECK(packaged.Available(why));
    std::error_code ec;
    std::filesystem::remove_all(exeDir, ec);
}

TEST_CASE("Shader build: a project's shader compiles into the passes; a mistake is reported with its line")
{
#ifdef RAY_PRECOMPILED_SHADERS
    const std::filesystem::path precompiled = std::filesystem::path(RAY_PRECOMPILED_SHADERS);
    const bool spirv = std::filesystem::exists(precompiled / "spirv");
    ShaderBuildSetup setup = ShaderBuildSetup::FromBuild({}, precompiled / (spirv ? "spirv" : "dxil"), spirv);
    std::string why;
    if (!setup.Available(why))
    {
        MESSAGE("skipped: " << why);
        return;
    }
    const std::filesystem::path work = std::filesystem::temp_directory_path() / ("ray-shader-build-" + Guid::Generate().ToString());
    std::filesystem::create_directories(work / "Assets");
    const std::filesystem::path rock = work / "Assets" / "Rock.surface.hlsl";
    auto write = [&](const std::string& body) {
        std::ofstream out(rock, std::ios::binary);
        out << "// [Shader] name \"Rock\" model Standard\n"
               "// [Property] color Tint = (0.5, 0.4, 0.3) \"Tint\"\n"
               "void Surface(SurfaceInput input, inout SurfaceOutput o)\n"
               "{\n"
            << body << "}\n";
    };

    write("    o.baseColor = Tint;\n");
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(kSource / "shaders" / "library", "library/", warnings);
    // With it, the shader guide's sample sky (Black Hole: a Sky shader with a SkyDetail, compiled into
    // the camera's passes too), so the guide's copy is known to compile as pasted. Before Rock, which
    // stays the last shader.
    const std::filesystem::path hole = work / "Assets" / "BlackHole.surface.hlsl";
    {
        std::ifstream in(kSource / "docs" / "shaders.md", std::ios::binary);
        std::stringstream guide;
        guide << in.rdbuf();
        const std::string text = guide.str();
        const size_t named = text.find("// [Shader] name \"Black Hole\" model Sky detail");
        REQUIRE(named != std::string::npos);
        const size_t start = text.rfind("```hlsl\n", named) + 8;
        const size_t end = text.find("\n```", named);
        REQUIRE(end != std::string::npos);
        std::ofstream out(hole, std::ios::binary);
        out << text.substr(start, end - start) << "\n";
    }
    library.AddProjectShaders({ { "BlackHole.surface.hlsl", hole, Guid::Generate() }, { "Rock.surface.hlsl", rock, Guid::Generate() } }, warnings);
    REQUIRE(warnings.empty());
    ShaderBuildResult result = RunShaderBuild(setup, work / "Cache", library.Shaders());
    INFO(result.log);
    CHECK(result.ok);
    // (Every pass is there, the ones left out of the compile, the startup trim's, as the engine's own.)
    CHECK(std::filesystem::exists(result.output / "PathTrace.bin"));
    CHECK(std::filesystem::exists(result.output / "lighting" / "GBufferInitial.bin"));
    CHECK(std::filesystem::exists(result.output / "PathTraceDxr.bin"));
    CHECK_FALSE(result.passes.computeVersions);
    CHECK_FALSE(result.passes.reference);
    CHECK(result.shaders.size() == library.Shaders().size());
    CHECK(result.hitsApart);
    CHECK(std::filesystem::exists(result.output / "lighting" / "GBufferDxrBase.bin"));
    CHECK(std::filesystem::exists(result.output / "lighting" / ("GBufferDxrHit" + std::to_string(library.Shaders().size() - 1) + ".bin")));
    CHECK(result.compiledLines > 0);
    MESSAGE("first compile: " << result.compiledLines << " lines, " << result.seconds << " s");
    // Again with nothing changed: nothing compiled (per-shader compiling).
    result = RunShaderBuild(setup, work / "Cache", library.Shaders());
    CHECK(result.ok);
    CHECK(result.compiledLines == 0);
    // Rock's colour changed: its hit libraries and the passes running surface shaders, not the sky's.
    write("    o.baseColor = Tint * 0.5;\n");
    result = RunShaderBuild(setup, work / "Cache", library.Shaders());
    CHECK(result.ok);
    CHECK(result.compiledLines > 0);
    CHECK(result.log.find("CloudPanorama") == std::string::npos);
    CHECK(result.log.find("GBufferDxr") != std::string::npos);
    MESSAGE("Rock saved: " << result.compiledLines << " lines, " << result.seconds << " s");
    // Compiled ahead (game builds GB3): found again without compiling, for exactly these shaders.
    const std::optional<ShaderBuildResult> found = FindCompiledShaders(setup, work / "Cache", library.Shaders());
    REQUIRE(found);
    CHECK(found->output == result.output);
    CHECK(found->shaders.size() == library.Shaders().size());
    CHECK_FALSE(found->passes.reference);   // (not asked for: the engine's own reference stands in)
    // Not when the reference is wanted and wasn't compiled with them.
    ShaderPassChoice reference;
    reference.reference = true;
    CHECK_FALSE(FindCompiledShaders(setup, work / "Cache", library.Shaders(), reference));

    write("    o.baseColor = Tnit;\n");   // a typo, on line 5
    result = RunShaderBuild(setup, work / "Cache", library.Shaders());
    CHECK_FALSE(result.ok);
    REQUIRE_FALSE(result.messages.empty());
    CHECK(result.messages[0].file.find("Rock.surface.hlsl") != std::string::npos);
    CHECK(result.messages[0].line == 5);
    CHECK(result.messages[0].text.find("Tnit") != std::string::npos);
    CHECK_FALSE(FindCompiledShaders(setup, work / "Cache", library.Shaders()));   // (a failed compile: nothing to load)

    std::error_code ec;
    std::filesystem::remove_all(work, ec);
#endif
}

TEST_CASE("Shader build: a project's compiled shaders are made again when the compiler changes")
{
    const std::filesystem::path work = std::filesystem::temp_directory_path() / ("ray-shader-toolchain-" + Guid::Generate().ToString());
    ShaderBuildSetup setup;
    setup.shaderMake = work / "no-such-ShaderMake";   // the compile itself fails; only the folder is checked
    setup.compiler = work / "no-such-dxc";
    setup.sourceDir = kSource;
    setup.precompiled = work / "precompiled";
    std::filesystem::create_directories(setup.precompiled);
    const std::filesystem::path old = work / "Cache" / "dxil" / "Old.bin";
    auto makeOld = [&] {
        std::filesystem::create_directories(old.parent_path());
        std::ofstream(old, std::ios::binary) << "made by an older compiler";
    };

    setup.toolchain = "DXC v1.9.2602, Shader Model 6_9";
    makeOld();
    RunShaderBuild(setup, work / "Cache", {});
    CHECK_FALSE(std::filesystem::exists(old));      // nothing said what made it: made again

    makeOld();
    RunShaderBuild(setup, work / "Cache", {});
    CHECK(std::filesystem::exists(old));            // the same compiler: kept

    setup.toolchain = "DXC v2.0, Shader Model 6_10";
    RunShaderBuild(setup, work / "Cache", {});
    CHECK_FALSE(std::filesystem::exists(old));      // another compiler: made again

    std::error_code ec;
    std::filesystem::remove_all(work, ec);
}

TEST_CASE("Shader build: compiled shaders are found again only for exactly what made them (game builds GB3)")
{
    // (The player has no compiler: it loads what the editor, or --compile-shaders, last made.)
    const std::filesystem::path work = std::filesystem::temp_directory_path() / ("ray-shader-stamp-" + Guid::Generate().ToString());
    ShaderBuildSetup setup;
    setup.toolchain = "DXC v1.9.2602, Shader Model 6_9";
    setup.precompiled = work / "shaders" / "rayengine" / "dxil";
    std::filesystem::create_directories(setup.precompiled);
    std::ofstream(setup.precompiled / "PathTrace.bin", std::ios::binary) << "the engine's pass";
    const std::filesystem::path rock = work / "Rock.surface.hlsl";
    std::ofstream(rock, std::ios::binary) << "// [Shader] name \"Rock\" model Standard\nvoid Surface(SurfaceInput input, inout SurfaceOutput o) {}\n";
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.AddProjectShaders({ { "Rock.surface.hlsl", rock, Guid::Generate() } }, warnings);
    REQUIRE(warnings.empty());
    const std::vector<SurfaceShader>& shaders = library.Shaders();

    // Nothing compiled yet.
    CHECK_FALSE(FindCompiledShaders(setup, work / "Cache", shaders));
    // A compile's stamp beside its output: found.
    std::filesystem::create_directories(work / "Cache" / "dxil");
    std::ofstream(work / "Cache" / "dxil" / "compiled.txt", std::ios::binary) << CompiledShadersStamp(setup, shaders);
    REQUIRE(FindCompiledShaders(setup, work / "Cache", shaders));
    CHECK(FindCompiledShaders(setup, work / "Cache", shaders)->output == work / "Cache" / "dxil");
    // For the other API: not this one's.
    ShaderBuildSetup vulkan = setup;
    vulkan.spirv = true;
    CHECK_FALSE(FindCompiledShaders(vulkan, work / "Cache", shaders));
    // Another compiler: not found.
    ShaderBuildSetup newer = setup;
    newer.toolchain = "DXC v2.0, Shader Model 6_10";
    CHECK_FALSE(FindCompiledShaders(newer, work / "Cache", shaders));
    // The project's shader edited since: not found.
    const std::string before = CompiledShadersStamp(setup, shaders);
    std::ofstream(rock, std::ios::binary) << "// [Shader] name \"Rock\" model Standard\nvoid Surface(SurfaceInput input, inout SurfaceOutput o) { o.baseColor = 1; }\n";
    CHECK(CompiledShadersStamp(setup, shaders) != before);
    CHECK_FALSE(FindCompiledShaders(setup, work / "Cache", shaders));
    // The engine's own passes rebuilt (a new engine): a different stamp too.
    const std::string edited = CompiledShadersStamp(setup, shaders);
    std::ofstream(setup.precompiled / "PathTrace.bin", std::ios::binary) << "a newer engine's pass, longer";
    CHECK(CompiledShadersStamp(setup, shaders) != edited);

    std::error_code ec;
    std::filesystem::remove_all(work, ec);
}

TEST_CASE("Shader build: a pass left out this time keeps its key (the reference compiled only while it's on)")
{
    // (The compile itself fails here, no ShaderMake: only what's kept is checked.)
    const std::filesystem::path work = std::filesystem::temp_directory_path() / ("ray-shader-carry-" + Guid::Generate().ToString());
    ShaderBuildSetup setup;
    setup.shaderMake = work / "no-such-ShaderMake";
    setup.compiler = work / "no-such-dxc";
    setup.sourceDir = kSource;
    setup.precompiled = work / "precompiled";
    std::filesystem::create_directories(setup.precompiled);
    std::ofstream(setup.precompiled / "PathTraceDxr.bin", std::ios::binary) << "the engine's whole reference";
    const std::filesystem::path output = work / "Cache" / "dxil";
    std::filesystem::create_directories(output);
    // An earlier compile with the reference on: its base library and its key.
    std::ofstream(output / "PathTraceDxrBase.bin", std::ios::binary) << "the project's reference base";
    std::ofstream(output / "compiledkeys.txt", std::ios::binary) << "PathTraceDxrBase.bin 0123456789abcdef\n"
                                                                    "PathTraceDxr.bin fedcba9876543210\n";
    RunShaderBuild(setup, work / "Cache", {}, {});   // (the reference off)
    std::ifstream in(output / "compiledkeys.txt", std::ios::binary);
    const std::string keys((std::istreambuf_iterator<char>(in)), {});
    CHECK(keys.find("PathTraceDxrBase.bin 0123456789abcdef") != std::string::npos);   // kept for when it's on again
    CHECK(keys.find("PathTraceDxr.bin") == std::string::npos);   // (the engine's copy is back in its place)
    std::ifstream engine(output / "PathTraceDxr.bin", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(engine)), {});
    CHECK(text == "the engine's whole reference");

    std::error_code ec;
    std::filesystem::remove_all(work, ec);
}

TEST_CASE("The engine's shaders use no 64-bit numbers, which a Mac's GPU doesn't have")
{
    // (Easy to do unseen: (a ? 2.0 : 1.0) * (b ? 4.0 : 1.0) is worked out in 64 bits; 2.0f and so on aren't. DXIL's
    // container has a part, SFI0, listing what a shader asks of the GPU; its first bit is 64-bit numbers.)
    const std::filesystem::path folder = std::filesystem::path(RAY_PRECOMPILED_SHADERS) / "dxil";
    if (!std::filesystem::exists(folder))
        return;   // (not built here, or for Vulkan only)
    size_t looked = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
    {
        if (entry.path().extension() != ".bin")
            continue;
        std::ifstream in(entry.path(), std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto number = [&](size_t at) {
            uint32_t value = 0;
            if (at + 4 <= bytes.size())
                std::memcpy(&value, bytes.data() + at, 4);
            return value;
        };
        if (bytes.compare(0, 4, "DXBC") != 0)
            continue;   // (several variants in one file)
        ++looked;
        for (uint32_t i = 0; i < number(28); ++i)
        {
            const size_t part = number(32 + i * 4);
            if (bytes.compare(part, 4, "SFI0") == 0)
                CHECK_MESSAGE((number(part + 8) & 1u) == 0, entry.path().filename().string());
        }
    }
    CHECK(looked > 0);
}

TEST_CASE("Vulkan's reordered bounce light: its instructions are in its own file, and only there")
{
    // (A shader that declares them can't be loaded by a driver without the extension.)
    const std::filesystem::path folder = std::filesystem::path(RAY_PRECOMPILED_SHADERS) / "spirv/lighting";
    auto words = [&](const char* name) {
        std::ifstream in(folder / name, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::vector<uint32_t> out(bytes.size() / 4);
        std::memcpy(out.data(), bytes.data(), out.size() * 4);
        return out;
    };
    const std::vector<uint32_t> reordered = words("PTPathsReorder.bin"), plain = words("PTPathsDxr.bin");
    if (reordered.empty() || plain.empty())
        return;   // (the engine's shaders aren't built here)
    auto count = [](const std::vector<uint32_t>& code, uint32_t opcode, uint32_t capability = 0) {
        size_t found = 0;
        // (SPIR-V: five words of header, then instructions, each starting with its length and number.)
        for (size_t i = 5; i < code.size() && (code[i] >> 16) != 0; i += code[i] >> 16)
            if ((code[i] & 0xffffu) == opcode && (capability == 0 || (i + 1 < code.size() && code[i + 1] == capability)))
                ++found;
        return found;
    };
    REQUIRE(reordered[0] == 0x07230203u);
    constexpr uint32_t kCapability = 17, kReorderNV = 5383;
    CHECK(count(reordered, kCapability, kReorderNV) == 1);
    CHECK(count(reordered, 5260) == 1);   // OpHitObjectTraceRayNV: the path's one ray
    CHECK(count(reordered, 5279) == 1);   // OpReorderThreadWithHitObjectNV
    CHECK(count(reordered, 5264) == 1);   // OpHitObjectExecuteShaderNV
    CHECK(count(plain, kCapability, kReorderNV) == 0);
    CHECK(count(plain, 5279) == 0);
}

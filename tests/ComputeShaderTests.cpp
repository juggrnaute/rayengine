// RayEngine - a project's own compute passes (decision 0024): a Compute shader's header (its
// textures, buffers and kernels), the generated code that declares them for its kernels and names
// them for every other shader (ComputeTexture), the kernels' compile lines, and the shader guide's
// recipe compiling as pasted.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"
#include "project/Guid.h"
#include "render/ShaderBuild.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"
#include "scene/ValueComponents.h"

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace ray;

namespace
{
    const std::filesystem::path kSource = RAY_SOURCE_DIR;

    const char* kRipples =
        "// [Shader] name \"Ripples\" model Compute\n"
        "// [Texture] RippleHeight rg16f 256 128   // now and a frame ago\n"
        "// [Texture] Seen rgba8 screen\n"
        "// [Texture] Counts r32ui 64 64\n"
        "// [Buffer] Points float4 4096\n"
        "// [Kernel] Start over RippleHeight once\n"
        "// [Kernel] Step over RippleHeight threads 16 16\n"
        "// [Kernel] Move over Points\n"
        "// [Kernel] Paint over screen\n"
        "// [Kernel] Sum over 1000\n"
        "// [Kernel] Grid over 32x16\n"
        "// [Property] float Damping = 0.98 \"Damping\"\n";

    ShaderHeader Parse(const std::string& text, std::vector<std::string>* errors = nullptr)
    {
        ShaderHeader header;
        std::vector<std::string> own;
        ParseShaderHeader(text, header, errors ? *errors : own);
        return header;
    }

    std::string FirstError(const std::string& text)
    {
        std::vector<std::string> errors;
        Parse(text, &errors);
        return errors.empty() ? std::string() : errors[0];
    }

    // A code block of the shader guide, from the line that names it to its closing fence.
    std::string GuideBlock(const std::string& named)
    {
        std::ifstream in(kSource / "docs" / "shaders.md", std::ios::binary);
        std::stringstream guide;
        guide << in.rdbuf();
        const std::string text = guide.str();
        const size_t at = text.find(named);
        if (at == std::string::npos)
            return {};
        const size_t start = text.rfind("```hlsl\n", at) + 8;
        const size_t end = text.find("\n```", at);
        return text.substr(start, end - start) + "\n";
    }
}

TEST_CASE("Compute shaders: textures, buffers and kernels read from the header")
{
    std::vector<std::string> errors;
    const ShaderHeader h = Parse(kRipples, &errors);
    const std::string firstError = errors.empty() ? std::string() : errors[0];
    INFO(firstError);
    REQUIRE(errors.empty());
    CHECK(h.model == ShadingModel::Compute);
    CHECK_FALSE(IsSurfaceModel(h.model));
    REQUIRE(h.computeTextures.size() == 3);
    CHECK(h.computeTextures[0].name == "RippleHeight");
    CHECK(h.computeTextures[0].format == ComputeFormat::RG16F);
    CHECK(h.computeTextures[0].width == 256);
    CHECK(h.computeTextures[0].height == 128);
    CHECK(h.computeTextures[1].screen);
    CHECK(h.computeTextures[2].format == ComputeFormat::R32UI);
    REQUIRE(h.computeBuffers.size() == 1);
    CHECK(h.computeBuffers[0].element == ComputeElement::Float4);
    CHECK(h.computeBuffers[0].count == 4096);
    CHECK(ComputeElementBytes(ComputeElement::Float3) == 12);
    CHECK(ComputeElementBytes(ComputeElement::Int2) == 8);
    REQUIRE(h.kernels.size() == 6);
    CHECK(h.kernels[0].once);
    CHECK_FALSE(h.kernels[1].once);
    CHECK(h.properties.size() == 1);

    // Each kernel's grid and thread group.
    uint32_t grid[3], threads[3];
    h.KernelGrid(h.kernels[0], 1920, 1080, grid);
    h.KernelThreads(h.kernels[0], threads);
    CHECK((grid[0] == 256 && grid[1] == 128 && grid[2] == 1));
    CHECK((threads[0] == 8 && threads[1] == 8 && threads[2] == 1));
    h.KernelThreads(h.kernels[1], threads);
    CHECK((threads[0] == 16 && threads[1] == 16 && threads[2] == 1));
    h.KernelGrid(h.kernels[2], 1920, 1080, grid);
    h.KernelThreads(h.kernels[2], threads);
    CHECK((grid[0] == 4096 && grid[1] == 1));
    CHECK((threads[0] == 64 && threads[1] == 1));
    h.KernelGrid(h.kernels[3], 1920, 1080, grid);
    CHECK((grid[0] == 1920 && grid[1] == 1080));
    h.KernelGrid(h.kernels[4], 1920, 1080, grid);
    CHECK((grid[0] == 1000 && grid[1] == 1));
    h.KernelGrid(h.kernels[5], 1920, 1080, grid);
    h.KernelThreads(h.kernels[5], threads);
    CHECK((grid[0] == 32 && grid[1] == 16));
    CHECK((threads[0] == 8 && threads[1] == 8));
}

TEST_CASE("Compute shaders: mistakes in their lines are reported")
{
    const std::string compute = "// [Shader] name \"C\" model Compute\n";
    const std::string kernel = "// [Kernel] Run over 64\n";
    CHECK(FirstError(compute).find("needs a kernel") != std::string::npos);
    CHECK(FirstError("// [Shader] name \"S\" model Standard\n" + kernel).find("for a Compute shader") != std::string::npos);
    CHECK(FirstError(compute + "// [Texture] T rgb9 64 64\n" + kernel).find("unknown texture format") != std::string::npos);
    CHECK(FirstError(compute + "// [Texture] T r32f 64\n" + kernel).find("a [Texture] line is") != std::string::npos);
    CHECK(FirstError(compute + "// [Texture] T r32f 0 64\n" + kernel).find("a [Texture] line is") != std::string::npos);
    CHECK(FirstError(compute + "// [Buffer] B double 64\n" + kernel).find("unknown buffer type") != std::string::npos);
    CHECK(FirstError(compute + "// [Buffer] B float many\n" + kernel).find("whole number") != std::string::npos);
    CHECK(FirstError(compute + "// [Kernel] Run over Nothing\n").find("names no [Texture] or [Buffer]") != std::string::npos);
    CHECK(FirstError(compute + "// [Kernel] Run on 64\n").find("a [Kernel] line is") != std::string::npos);
    CHECK(FirstError(compute + "// [Kernel] Run over 64 threads 64 64\n").find("at most 1024") != std::string::npos);
    CHECK(FirstError(compute + "// [Kernel] Run over 64 threads\n").find("`threads` takes") != std::string::npos);
    CHECK(FirstError(compute + "// [Kernel] Run over 64 fast\n").find("unexpected \"fast\"") != std::string::npos);
    CHECK(FirstError(compute + "// [Kernel] RayRun over 64\n").find("are the engine's") != std::string::npos);
    CHECK(FirstError(compute + "// [Texture] Run r32f 8 8\n" + kernel).find("used twice") != std::string::npos);
    CHECK(FirstError(compute + "// [Property] float Run = 1 \"Run\"\n" + kernel).find("used twice") != std::string::npos);
    std::string many = compute + kernel;
    for (int i = 0; i < 9; ++i)
        many += "// [Texture] T" + std::to_string(i) + " r32f 8 8\n";
    CHECK(FirstError(many).find("at most 8 textures") != std::string::npos);
}

TEST_CASE("Compute shaders: the generated code declares a kernel's resources and names its textures for every shader")
{
    std::vector<SurfaceShader> shaders(3);
    shaders[0].include = "library/Standard.surface.hlsl";
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Standard\" model Standard\n", shaders[0].header, errors));
    shaders[1].include = "/project/Ripples.surface.hlsl";
    shaders[1].header = Parse(kRipples);
    // A second Compute shader with a texture of the same name (not readable by it) and one of its own.
    shaders[2].include = "/project/Other.surface.hlsl";
    REQUIRE(ParseShaderHeader("// [Shader] name \"Other\" model Compute\n// [Texture] RippleHeight r32f 8 8\n"
                              "// [Texture] Mask rgba8 8 8\n// [Kernel] Go over Mask\n",
        shaders[2].header, errors));

    std::vector<std::string> warnings;
    const std::vector<ComputeTextureSlot> slots = ComputeTextureSlots(shaders, &warnings);
    REQUIRE(slots.size() == 3);   // RippleHeight and Seen of Ripples (not its r32ui Counts), Mask of Other
    CHECK((slots[0].shader == 1 && slots[0].texture == 0 && slots[0].name == "RippleHeight"));
    CHECK((slots[1].shader == 1 && slots[1].texture == 1));
    CHECK((slots[2].shader == 2 && slots[2].texture == 1 && slots[2].name == "Mask"));
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find("RippleHeight") != std::string::npos);

    const std::string generated = GenerateSurfaceShaders(shaders);
    CHECK(generated.find("#define RAY_COMPUTE_BUF_Points(index) asfloat(LoadComputeBuffer(96, index, 4096, 16).xyzw)\n") != std::string::npos);
    CHECK(generated.find("#define RAY_COMPUTE_TEX_RippleHeight 0\n") != std::string::npos);
    CHECK(generated.find("#define RAY_COMPUTE_TEX_Mask 2\n") != std::string::npos);
    CHECK(generated.find("#if defined(RAY_RUNS_COMPUTE) && RAY_COMPUTE_SHADER == 1\n") != std::string::npos);
    CHECK(generated.find("#ifdef __spirv__\n[[vk::image_format(\"rg16f\")]]\n#endif\nRWTexture2D<float2> RippleHeight : register(u0);") != std::string::npos);
    CHECK(generated.find("RWTexture2D<float4> Seen : register(u1);") != std::string::npos);
    CHECK(generated.find("[[vk::image_format(\"r32ui\")]]\n#endif\nRWTexture2D<uint> Counts : register(u2);") != std::string::npos);
    CHECK(generated.find("RWStructuredBuffer<float4> Points : register(u3);") != std::string::npos);
    CHECK(generated.find("#if RAY_COMPUTE_KERNEL == 0\n#define RAY_COMPUTE_ENTRY Start\n#define RAY_COMPUTE_THREADS 8, 8, 1\n") != std::string::npos);
    CHECK(generated.find("#elif RAY_COMPUTE_KERNEL == 1\n#define RAY_COMPUTE_ENTRY Step\n#define RAY_COMPUTE_THREADS 16, 16, 1\n") != std::string::npos);
    CHECK(generated.find("#define RAY_COMPUTE_ENTRY Move\n#define RAY_COMPUTE_THREADS 64, 1, 1\n") != std::string::npos);
    // (Not in any other pass: the shader's text is inside its own #if.)
    const size_t include = generated.find("#include \"/project/Ripples.surface.hlsl\"");
    REQUIRE(include != std::string::npos);
    CHECK(generated.rfind("#if defined(RAY_RUNS_COMPUTE) && RAY_COMPUTE_SHADER == 1", include) != std::string::npos);
}

TEST_CASE("Compute shaders: each kernel is a compile line of its own, keyed by its own shader only")
{
    std::vector<SurfaceShader> shaders(2);
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Standard\" model Standard\n", shaders[0].header, errors));
    shaders[1].header = Parse(kRipples);
    const std::vector<ShaderBuildLine> plain = ShaderBuildLines(kSource / "shaders", {}, shaders.size());
    const std::vector<ShaderBuildLine> lines = ShaderBuildLines(kSource / "shaders", {}, shaders);
    REQUIRE(lines.size() == plain.size() + 6);
    const ShaderBuildLine& step = lines[plain.size() + 1];
    CHECK(step.compute == 1);
    CHECK(step.kernel == 1);
    CHECK(step.kinds == kRunsCompute);
    CHECK(step.output == "compute/ComputeShaderC1K1.bin");
    CHECK(step.line.find("compute/ComputeShader.hlsl -T cs -E main") == 0);
    CHECK(step.line.find("-D RAY_COMPUTE_SHADER=1 -D RAY_COMPUTE_KERNEL=1") != std::string::npos);
    CHECK(step.line.find("-D RAY_RUNS_COMPUTE") != std::string::npos);
    CHECK(ComputeKernelPath(1, 1) == "rayengine/compute/ComputeShaderC1K1.hlsl");
    CHECK(PassKinds("// [Runs] compute\n", false) == kRunsCompute);

    // A Compute shader's text changes its kernels' keys and nothing else's (but its own hit libraries').
    const std::vector<std::string> before = { "standard", "ripples 1" }, after = { "standard", "ripples 2" };
    for (const ShaderBuildLine& line : lines)
    {
        const bool changed = ShaderLineKey("e", line, "g", shaders, before) != ShaderLineKey("e", line, "g", shaders, after);
        CHECK(changed == (line.compute == 1 || line.hit == 1));   // (every shader has its hit libraries, as a sky shader has)
    }
}

TEST_CASE("Compute shaders: the shader guide's recipes compile as pasted")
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
    const std::string ripples = GuideBlock("// [Shader] name \"Ripples\" model Compute");
    const std::string pool = GuideBlock("// [Shader] name \"Rippled Pool\" model Standard");
    REQUIRE_FALSE(ripples.empty());
    const std::string scanner = GuideBlock("// [Shader] name \"Scanner Pulse\" model Compute");
    REQUIRE_FALSE(pool.empty());
    REQUIRE_FALSE(scanner.empty());
    const std::string sight = GuideBlock("// [Shader] name \"Line Of Sight\" model Compute");
    REQUIRE_FALSE(sight.empty());
    // (Not the guide's: a Post shader and a surface shader reading buffers, of each kind of element.)
    const std::string reader = "// [Shader] name \"Buffer Reader\" model Post\n"
                               "float3 Post(PostInput input)\n{\n    return input.color + ComputeBuffer(Seen, 3).y + ComputeBuffer(LookFrom, input.pixel.x).x;\n}\n";
    const std::filesystem::path work = std::filesystem::temp_directory_path() / ("ray-compute-" + Guid::Generate().ToString());
    std::filesystem::create_directories(work / "Assets");
    {
        std::ofstream(work / "Assets" / "Ripples.surface.hlsl", std::ios::binary) << ripples;
        std::ofstream(work / "Assets" / "RippledPool.surface.hlsl", std::ios::binary) << pool;
        std::ofstream(work / "Assets" / "ScannerPulse.surface.hlsl", std::ios::binary) << scanner;
        std::ofstream(work / "Assets" / "LineOfSight.surface.hlsl", std::ios::binary) << sight;
        std::ofstream(work / "Assets" / "BufferReader.surface.hlsl", std::ios::binary) << reader;
    }
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(kSource / "shaders" / "library", "library/", warnings);
    library.AddProjectShaders({ { "Ripples.surface.hlsl", work / "Assets" / "Ripples.surface.hlsl", Guid::Generate() },
                                  { "RippledPool.surface.hlsl", work / "Assets" / "RippledPool.surface.hlsl", Guid::Generate() },
                                  { "ScannerPulse.surface.hlsl", work / "Assets" / "ScannerPulse.surface.hlsl", Guid::Generate() },
                                  { "LineOfSight.surface.hlsl", work / "Assets" / "LineOfSight.surface.hlsl", Guid::Generate() },
                                  { "BufferReader.surface.hlsl", work / "Assets" / "BufferReader.surface.hlsl", Guid::Generate() } },
        warnings);
    REQUIRE(warnings.empty());
    int index = -1, scannerIndex = -1, sightIndex = -1;
    for (size_t i = 0; i < library.Shaders().size(); ++i)
        if (library.Shaders()[i].header.model == ShadingModel::Compute)
            (library.Shaders()[i].header.name == "Scanner Pulse" ? scannerIndex : library.Shaders()[i].header.name == "Line Of Sight" ? sightIndex : index) = int(i);
    REQUIRE(index >= 0);
    REQUIRE(scannerIndex >= 0);
    REQUIRE(sightIndex >= 0);
    CHECK(library.Shaders()[size_t(sightIndex)].header.traces);
    CHECK_FALSE(library.Shaders()[size_t(index)].header.traces);
    const ShaderBuildResult result = RunShaderBuild(setup, work / "Cache", library.Shaders());
    INFO(result.log);
    CHECK(result.ok);
    CHECK(std::filesystem::exists(result.output / "compute" / ("ComputeShaderC" + std::to_string(index) + "K0.bin")));
    CHECK(std::filesystem::exists(result.output / "compute" / ("ComputeShaderC" + std::to_string(index) + "K1.bin")));
    // (The scanner calls what the frame gives a kernel: FrameSurfaceAt, TraceScene, ReadPicture, WritePicture.)
    CHECK(std::filesystem::exists(result.output / "compute" / ("ComputeShaderC" + std::to_string(scannerIndex) + "K0.bin")));
    CHECK(std::filesystem::exists(result.output / "compute" / ("ComputeShaderC" + std::to_string(sightIndex) + "K0.bin")));
    std::error_code ec;
    std::filesystem::remove_all(work, ec);
#endif
}

TEST_CASE("Compute shaders: a Compute Pass's When picks its point of the frame, before rendering by default")
{
    const ValueType* type = FindValueType("ComputePass");
    REQUIRE(type);
    const ValueField* when = FindValueField(*type, "when");
    REQUIRE(when);
    CHECK(when->kind == ValueKind::Choice);
    CHECK(std::string(when->choices) == "Before Rendering|Before Post|After Post");
    SceneWorld world;
    flecs::entity entity = world.World().entity();
    type->set(entity, Json::Value(Json::objectValue), true);
    REQUIRE(entity.try_get<ComputePass>());
    CHECK(entity.try_get<ComputePass>()->when == ComputePass::When::BeforeRendering);
    Json::Value fields(Json::objectValue);
    fields["when"] = "Before Post";
    type->set(entity, fields, true);
    CHECK(entity.try_get<ComputePass>()->when == ComputePass::When::BeforePost);
    fields["when"] = "After Post";
    type->set(entity, fields, true);
    CHECK(entity.try_get<ComputePass>()->when == ComputePass::When::AfterPost);
}

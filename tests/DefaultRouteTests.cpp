// RayEngine - none of RTXDI's code is in the engine (docs/plans/nvidia-optional.md, the removal's stage 2): no
// shader and no source file includes its headers or calls its functions, and its submodule is gone. A check on the
// sources (the shaders can't run here): it catches RTXDI creeping back.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>
#include "render/PathTracePass.h"
#include "render/ShaderBuild.h"

namespace
{
    const std::filesystem::path kSource = std::filesystem::path(RAY_SOURCE_DIR);
    const std::filesystem::path kShaders = kSource / "shaders";

    std::string Read(const std::filesystem::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
}

TEST_CASE("No RTXDI: no shader or source file includes RTXDI's headers or uses its names")
{
    // (Comments may still say what RTXDI did: only code counts.)
    const std::regex uses("#include\\s*<Rtxdi/|\\bRTXDI_[A-Za-z0-9_]+|\\brtxdi::");
    size_t files = 0;
    for (const char* folder : { "shaders", "src" })
        for (const auto& entry : std::filesystem::recursive_directory_iterator(kSource / folder))
        {
            const std::string extension = entry.path().extension().string();
            if (!entry.is_regular_file() || (extension != ".hlsl" && extension != ".hlsli" && extension != ".h" && extension != ".cpp"))
                continue;
            ++files;
            const std::string source = std::regex_replace(Read(entry.path()), std::regex("//[^\n]*"), "");
            std::smatch found;
            CHECK_MESSAGE(!std::regex_search(source, found, uses), entry.path().string(), ": ", found.str());
        }
    CHECK(files > 100);
    CHECK(!std::filesystem::exists(kSource / "external" / "rtxdi" / "Include"));
    CHECK(Read(kSource / ".gitmodules").find("rtxdi") == std::string::npos);
}

TEST_CASE("Light picking: by power is the default, and nothing but the two of our own")
{
    const ray::PathTraceSettings settings;
    CHECK(settings.lightPicking == 1);   // (from the power table; 2: the light tree)
}

TEST_CASE("Bounce light: through compute shaders on a Mac, its pipeline elsewhere, and a game's shaders hold what it runs")
{
    const ray::PathTraceSettings settings;
#ifdef __APPLE__
    CHECK_FALSE(settings.ptPipeline);
#else
    CHECK(settings.ptPipeline);
#endif
    CHECK(settings.gbufferPipeline);
    CHECK(ray::GameShaderPasses().computeVersions == !settings.ptPipeline);
    CHECK_FALSE(ray::GameShaderPasses().reference);
}

// NVIDIA's shader compiler crashes on RTX 40 cards when a reordered trace sits in a loop of paths
// around the bounce loop (docs/plans/performance.md, "Shader Execution Reordering"): the pipeline's
// plain bounce light traces one path, until the two loops are made one.
TEST_CASE("Bounce light: through the ray tracing pipeline, one path for each pixel (no loop of paths)")
{
    const std::string source = Read(kShaders / "lighting/BounceLight.hlsli");
    const size_t pipeline = source.find("#ifdef RAY_PT_PIPELINE\n");
    REQUIRE(pipeline != std::string::npos);
    const size_t otherwise = source.find("#else", pipeline);
    REQUIRE(otherwise != std::string::npos);
    CHECK(source.substr(pipeline, otherwise - pipeline).find("const uint paths = 1u;") != std::string::npos);
}

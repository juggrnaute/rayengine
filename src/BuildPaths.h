// RayEngine - where this program was built: the repository and the shader tools, for a development build, which uses
// them where they are. A package carries its own copies (ResourceFolder) and needs none of these.
// On a Mac they're read from build-paths.txt, which CMake writes beside the programs and no package takes, so that a
// downloaded app doesn't name its builder's folders (2026-12-21). Elsewhere they're compiled in.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>

namespace ray
{
    struct BuildPaths
    {
        std::filesystem::path source;       // the repository
        std::filesystem::path shaderMake;   // the build's shader tool
        std::filesystem::path compiler;     // DXC
    };
    // This program's; all empty in a Mac package.
    const BuildPaths& ThisBuild();
    // Read from a file of three lines (tested); empty when it isn't there.
    BuildPaths ReadBuildPaths(const std::filesystem::path& file);
}

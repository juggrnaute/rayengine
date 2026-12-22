// RayEngine - where this program was built.
// Copyright (c) 2026 RayEngine contributors.

#include "BuildPaths.h"

#include "ProgramFolder.h"
#include "project/AssetMeta.h"

#include <fstream>
#include <string>

namespace ray
{
    BuildPaths ReadBuildPaths(const std::filesystem::path& file)
    {
        BuildPaths paths;
        std::ifstream in(file);
        for (std::filesystem::path* path : { &paths.source, &paths.shaderMake, &paths.compiler })
            if (std::string line; std::getline(in, line))
                *path = FromUtf8(line);
        return paths;
    }

    const BuildPaths& ThisBuild()
    {
#ifdef __APPLE__
        static const BuildPaths paths = ReadBuildPaths(ResourceFolder() / "build-paths.txt");
#else
        static const BuildPaths paths = { RAY_SOURCE_DIR, RAY_SHADERMAKE_PATH, RAY_DXC_PATH };
#endif
        return paths;
    }
}

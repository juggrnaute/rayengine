// RayEngine - the engine's version (Version.h): this build's, from the header each build writes.
// Copyright (c) 2026 RayEngine contributors.

#include "Version.h"

#include "EngineVersion.generated.h"

namespace ray
{
    const EngineVersionInfo& EngineVersion()
    {
        static const EngineVersionInfo version = { RAY_VERSION_MAJOR, RAY_VERSION_MINOR, RAY_VERSION_BUILD, RAY_VERSION_BRANCH,
            RAY_VERSION_COMMIT, RAY_VERSION_SHALLOW != 0 };
        return version;
    }
}

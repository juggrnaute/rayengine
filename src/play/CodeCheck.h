// RayEngine - `RayEngine --build-code --project <folder>` (agents plan A1): builds a project's code as
// the editor does and says what it holds, without a window or a GPU, so a coding agent can write,
// build and fix on its own. Builds in its own folder (Cache/Code/Check), so an editor open on the
// same project, building on save, isn't disturbed. No GPU, so it is tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <ostream>

namespace ray
{
    // Builds `projectFolder`'s Code/, writing the build's output to `out`, then loads the library and
    // lists its components and systems (and any problem loading it: a component named like the
    // engine's). 0 if it built and loaded, 1 if not (errors are in the output), 2 if the project
    // has no code.
    int BuildCodeForAgent(const std::filesystem::path& projectFolder, std::ostream& out);
}

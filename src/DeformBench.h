// RayEngine - Deform's measurement (D0, docs/plans/deform.md; --deform-bench <file.json>): what
// moving vertices costs a path tracer on this machine, before Deform is built on guesses. For
// stand-in grass, bush and water meshes, times 1, 8, 64 and 512 copies: updating (refitting) and
// rebuilding their ray tracing structures (BLAS) every frame, and their memory; how much slower
// rays get through a refitted BLAS bent far from the shape it was built in; and rebuilding the
// scene's TLAS every frame at 10,000 and 100,000 leaning instances. Writes a JSON file and prints
// a table; touches no project file.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string>

namespace donut::app { class DeviceManager; }

namespace ray
{
    class Viewer;

    // False (with a message) if ray tracing isn't available or the file couldn't be written.
    bool RunDeformBench(Viewer& viewer, donut::app::DeviceManager& deviceManager, const std::string& path);
}

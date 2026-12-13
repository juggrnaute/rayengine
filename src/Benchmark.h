// RayEngine - step 9's measurement (--benchmark): the responsiveness budgets of the spec
// (docs/spec/03-assets-and-editor.md) timed on the open scene, CPU and GPU together, without a
// window, so the same command gives comparable numbers on every machine. Writes a JSON file and
// prints a summary; the scene file is left as it was.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string>

namespace donut::app { class DeviceManager; }

namespace ray
{
    class Viewer;

    // False (with a message) if there was nothing to measure or the file couldn't be written.
    bool RunBenchmark(Viewer& viewer, donut::app::DeviceManager& deviceManager, const std::string& path);
}

// RayEngine - RayDenoiser's network checked against PyTorch (--raydenoiser-check; docs/plans/raydenoiser-engine.md,
// step 2): a weights file (.rdnn) and one frame's network input with PyTorch's output for it (.rdin), both written by
// tools/denoiser/export_engine.py on the research branch. Runs the network on that input on the GPU and prints how far
// its output is from PyTorch's, and its time. Touches no project file.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string>

namespace ray
{
    class Viewer;

    // False (with a message) if RayDenoiser can't run here, a file is unusable or the outputs differ.
    // half: every layer in half precision; else the layers trained for 8 bits in 8 bits, where the driver can.
    bool RunRayDenoiserCheck(Viewer& viewer, const std::string& networkPath, const std::string& framePath,
                             bool half = false);
}

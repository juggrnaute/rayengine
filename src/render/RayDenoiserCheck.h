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

    // --raydenoiser-kernels: the network (empty: the one beside the program) on a made-up input at 960 x 544 and 1920 x 1088, each 8-bit kernel
    // (RayDenoiserNetwork::Kernel) timed, whole and layer by layer, and its output compared with the older kernel's, byte for byte. False if
    // RayDenoiser can't run here or an output differs.
    bool RunRayDenoiserKernels(Viewer& viewer, const std::string& networkPath);
}

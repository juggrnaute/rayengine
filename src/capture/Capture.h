// RayEngine - the training-data capture's two runs (docs/capture.md; docs/plans/raydenoiser.md, step 0).
//   --capture <folder>: a headless run's frames as a denoiser receives them, one file each
//     (inputs_00000.raycap and on), with the picture the denoiser made of them, for scoring.
//   --capture-targets <folder>: each of those frames again, the camera and the clock held at its
//     moment, many frames added up at native resolution with no denoiser (target_00000.raycap and on):
//     the picture the real-time renderer converges to, the target a denoiser is scored against.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>

namespace ray
{
    class Viewer;
    struct Options;

    // After a headless frame: its inputs saved, numbered from the first frame captured (`frameIndex`
    // counts the run's frames; the first --capture-skip aren't saved). False if writing failed.
    bool CaptureInputsFrame(Viewer& viewer, const Options& options, uint32_t frameIndex);
    // The targets for every inputs file in the folder that has none yet (so a stopped run picks up
    // where it left off). False if there was nothing to do it for or a file couldn't be written.
    bool RunCaptureTargets(Viewer& viewer, const Options& options);
}

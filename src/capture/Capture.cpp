// RayEngine - the training-data capture's two runs (Capture.h).
// Copyright (c) 2026 RayEngine contributors.

#include "capture/Capture.h"
#include "capture/CaptureFile.h"
#include "Options.h"
#include "Viewer.h"

#include <donut/core/log.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <vector>

using namespace donut;

namespace ray
{
    namespace
    {
        // Frames rendered and not added after the camera jumps to a moment: the renderer's history
        // starts again (a new place), and the fog's grid settles over its first frames.
        constexpr uint32_t kTargetWarmup = 32;
    }

    bool CaptureInputsFrame(Viewer& viewer, const Options& options, uint32_t frameIndex)
    {
        if (options.capturePath.empty() || frameIndex < options.captureSkip)
            return true;
        const std::filesystem::path folder(options.capturePath);
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        CaptureFrame frame;
        frame.kind = "inputs";
        frame.frame = frameIndex - options.captureSkip;
        if (!viewer.CaptureFrameImages(frame))
        {
            log::error("Capture: couldn't read frame %u's images back", frame.frame);
            return false;
        }
        const std::filesystem::path path = folder / CaptureFileName("inputs", frame.frame);
        if (!WriteCaptureFile(path, frame, int(options.captureLevel)))
        {
            log::error("Capture: couldn't write %s", path.string().c_str());
            return false;
        }
        return true;
    }

    bool RunCaptureTargets(Viewer& viewer, const Options& options)
    {
        const std::filesystem::path folder(options.captureTargetsPath);
        std::vector<std::filesystem::path> inputs;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        {
            const std::string name = entry.path().filename().string();
            if (name.rfind("inputs_", 0) == 0 && entry.path().extension() == ".raycap")
                inputs.push_back(entry.path());
        }
        std::sort(inputs.begin(), inputs.end());
        if (inputs.empty())
        {
            log::error("Capture targets: no inputs_*.raycap in %s (make them with --capture first)", folder.string().c_str());
            return false;
        }

        uint32_t made = 0, skipped = 0;
        const auto started = std::chrono::steady_clock::now();
        for (size_t n = 0; n < inputs.size(); ++n)
        {
            CaptureFrame moment;
            if (!ReadCaptureFile(inputs[n], moment, false))
            {
                log::error("Capture targets: couldn't read %s", inputs[n].string().c_str());
                return false;
            }
            const std::filesystem::path out = folder / CaptureFileName("target", moment.frame);
            if (std::filesystem::exists(out))
            {
                ++skipped;   // (made by an earlier run)
                continue;
            }

            viewer.HoldMoment(moment.eye, moment.forward, moment.time);
            for (uint32_t i = 0; i < kTargetWarmup; ++i)
                viewer.RenderOffscreenFrame();
            std::vector<double> sum;
            uint32_t width = 0, height = 0;
            for (uint32_t i = 0; i < options.captureAccumulate; ++i)
            {
                viewer.RenderOffscreenFrame();
                if (!viewer.AddOutputTo(sum, width, height))
                {
                    log::error("Capture targets: couldn't read frame %u's picture back", moment.frame);
                    return false;
                }
            }
            if (width != moment.outputSize[0] || height != moment.outputSize[1])
                log::warning("Capture targets: frame %u's target is %ux%u, its inputs' output %ux%u (give both runs the same --width and --height)",
                    moment.frame, width, height, moment.outputSize[0], moment.outputSize[1]);

            CaptureFrame target = moment;
            target.kind = "target";
            target.frames = options.captureAccumulate;
            target.renderSize[0] = target.outputSize[0] = width;
            target.renderSize[1] = target.outputSize[1] = height;
            target.jitter[0] = target.jitter[1] = 0.f;
            target.images.clear();
            CaptureImage image;
            image.name = "target";
            image.width = width;
            image.height = height;
            // RGB as half floats: plenty for a target (the inputs are half floats), and full floats
            // barely compress (the author's first capture, 2026-11-27: 18 MB a target at 1080p).
            image.format = "RGB16_FLOAT";
            image.bytesPerTexel = 6;
            const size_t texels = sum.size() / 4;
            image.data.resize(texels * 6);
            const double scale = 1.0 / double(options.captureAccumulate);
            for (size_t i = 0; i < texels; ++i)
                for (size_t c = 0; c < 3; ++c)
                {
                    const uint16_t h = CaptureFloatToHalf(float(sum[i * 4 + c] * scale));
                    std::memcpy(image.data.data() + (i * 3 + c) * 2, &h, 2);
                }
            target.images.push_back(std::move(image));
            if (!WriteCaptureFile(out, target, int(options.captureLevel)))
            {
                log::error("Capture targets: couldn't write %s", out.string().c_str());
                return false;
            }
            ++made;
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            const double each = seconds / double(made);
            log::info("Capture targets: frame %u done (%u of %zu; about %.0f s each, %.0f min left)", moment.frame,
                made + skipped, inputs.size(), each, each * double(inputs.size() - n - 1) / 60.0);
        }
        log::info("Capture targets: %u made, %u already there, in %s", made, skipped, folder.string().c_str());
        return true;
    }
}

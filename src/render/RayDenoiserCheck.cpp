// RayEngine - RayDenoiser's network checked against PyTorch (--raydenoiser-check).
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserCheck.h"

#include "ProgramFolder.h"
#include "Viewer.h"
#include "capture/CaptureFile.h"
#include "render/RayDenoiserNetwork.h"
#include "render/RayDenoiserSupport.h"
#include "render/RayDenoiserTemporal.h"

#include <donut/core/log.h>
#include <nvrhi/nvrhi.h>

#include <cstring>
#include <vector>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace ray
{
    namespace
    {
        std::vector<uint8_t> ReadAll(const std::string& path)
        {
            std::ifstream in(path, std::ios::binary);
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }

        nvrhi::BufferHandle Readback(nvrhi::IDevice* device, uint64_t bytes, const char* name)
        {
            nvrhi::BufferDesc desc;
            desc.byteSize = bytes;
            desc.cpuAccess = nvrhi::CpuAccessMode::Read;
            desc.debugName = name;
            desc.initialState = nvrhi::ResourceStates::CopyDest;
            desc.keepInitialState = true;
            return device->createBuffer(desc);
        }

        // Step 3: the frames in a row, the engine doing the exposure, the history and the packing itself, compared with
        // run.py frame by frame: the exposure's scale, the network's input (by group of channels: where a difference
        // starts), the picture.
        bool RunClipCheck(Viewer& viewer, const RayDenoiserFile& file, const std::string& clipPath,
                          const std::vector<uint8_t>& bytes, unsigned eightBitK)
        {
            nvrhi::IDevice* device = viewer.GetDevice();
            RayDenoiserClip clip;
            if (const std::string why = ParseRayDenoiserClip(bytes, clip); !why.empty())
            {
                donut::log::error("RayDenoiser check: %s: %s.", clipPath.c_str(), why.c_str());
                return false;
            }
            if (clip.inputChannels != file.inputChannels)
            {
                donut::log::error("RayDenoiser check: the clip's network input has %u channels; the network's %u.",
                                  clip.inputChannels, file.inputChannels);
                return false;
            }
            RayDenoiserNetwork network;
            RayDenoiserTemporal temporal;
            std::string why = network.Load(device, *viewer.GetShaderFactory(), file, eightBitK);
            if (why.empty())
                why = temporal.Load(device, *viewer.GetShaderFactory());
            if (!why.empty())
            {
                donut::log::error("RayDenoiser check: %s.", why.c_str());
                return false;
            }
            temporal.SetSize(network, clip.width, clip.height);
            // (The network's input as halves, as the clip has it, to compare channel by channel: the engine otherwise
            // writes it as bytes, Frame.hlsl's Pack, since 2026-12-17.)
            temporal.SetTests(temporal.Tests() | 67108864u, 0.f);
            if (network.Width() != clip.paddedWidth || network.Height() != clip.paddedHeight)
            {
                donut::log::error("RayDenoiser check: the network's size %u x %u isn't the clip's %u x %u.",
                                  network.Width(), network.Height(), clip.paddedWidth, clip.paddedHeight);
                return false;
            }

            const uint32_t inPadded = network.InputPadded();
            const size_t pixels = size_t(clip.width) * clip.height, padded = size_t(clip.paddedWidth) * clip.paddedHeight;
            nvrhi::BufferHandle pictureBack = Readback(device, pixels * 8, "RayDenoiser check picture");
            std::vector<float> pictureFloats(pixels * 4);   // (the picture is 4 halves a pixel: back to floats to compare)
            nvrhi::BufferHandle inputBack = Readback(device, padded * inPadded * 2, "RayDenoiser check input");
            nvrhi::BufferHandle exposureBack = Readback(device, 16, "RayDenoiser check exposure");
            nvrhi::TimerQueryHandle timer = device->createTimerQuery();

            // The groups of the network's input (net7, oidn_unet.py's forward): where a difference starts.
            struct Group { const char* name; uint32_t from, to; };
            const Group groups[] = { { "noisy", 0, 3 }, { "albedo", 3, 9 }, { "normal", 9, 12 }, { "history", 12, 15 },
                                     { "trust", 15, 16 }, { "memory", 16, file.inputChannels } };

            bool allMatch = true;
            std::vector<float> times;
            float lastJitterX = 0, lastJitterY = 0;
            for (const RayDenoiserClipFrame& frame : clip.frames)
            {
                nvrhi::CommandListHandle list = device->createCommandList();
                list->open();
                // (The engine keeps eight float4s a pixel; a clip from before demod has four or five: the rest zero.)
                const uint8_t* raw = clip.data.data() + frame.inputs;
                std::vector<uint8_t> eight;
                if (clip.inputParts != 8)
                {
                    const size_t from = size_t(clip.inputParts) * 16;
                    eight.assign(size_t(clip.width) * clip.height * 128, 0);
                    for (size_t i = 0; i < size_t(clip.width) * clip.height; ++i)
                        std::memcpy(eight.data() + i * 128, raw + i * from, from);
                    raw = eight.data();
                }
                list->writeBuffer(temporal.Inputs(), raw, size_t(clip.width) * clip.height * 128);
                list->beginTimerQuery(timer);
                temporal.Run(list, network, frame.fresh, frame.jitterX - lastJitterX, frame.jitterY - lastJitterY);
                list->endTimerQuery(timer);
                list->copyBuffer(pictureBack, 0, temporal.Picture(), 0, pixels * 8);
                list->copyBuffer(inputBack, 0, network.Input(), 0, padded * inPadded * 2);
                list->copyBuffer(exposureBack, 0, temporal.Exposure(), 0, 16);
                list->close();
                device->executeCommandList(list);
                device->waitForIdle();
                device->runGarbageCollection();
                times.push_back(device->getTimerQueryTime(timer) * 1000.f);
                lastJitterX = frame.jitterX;
                lastJitterY = frame.jitterY;

                const float* exposure = static_cast<const float*>(device->mapBuffer(exposureBack, nvrhi::CpuAccessMode::Read));
                const float scale = exposure[1];
                device->unmapBuffer(exposureBack);
                const double scaleOff = std::abs(double(scale) / std::max(double(frame.scale), 1e-30) - 1.0);

                // The network's input, group by group (both in half precision).
                const uint16_t* engineInput = static_cast<const uint16_t*>(device->mapBuffer(inputBack, nvrhi::CpuAccessMode::Read));
                const uint16_t* clipInput = reinterpret_cast<const uint16_t*>(clip.data.data() + frame.networkInput);
                std::string inputLine;
                size_t trustDiffers = 0;
                for (const Group& g : groups)
                {
                    double largest = 0, sum = 0;
                    for (size_t p = 0; p < padded; ++p)
                        for (uint32_t c = g.from; c < g.to; ++c)
                        {
                            const double d = std::abs(double(CaptureHalfToFloat(engineInput[p * inPadded + c])) -
                                                      double(CaptureHalfToFloat(clipInput[p * clip.inputChannels + c])));
                            largest = std::max(largest, d);
                            sum += d;
                            if (c == 15 && d > 0.5)
                                ++trustDiffers;
                        }
                    char part[96];
                    std::snprintf(part, sizeof(part), "%s%s %.4f/%.5f", inputLine.empty() ? "" : ", ", g.name, largest,
                                  sum / double(padded * (g.to - g.from)));
                    inputLine += part;
                }
                device->unmapBuffer(inputBack);

                const uint16_t* halves = static_cast<const uint16_t*>(device->mapBuffer(pictureBack, nvrhi::CpuAccessMode::Read));
                for (size_t i = 0; i < pixels * 4; ++i)
                    pictureFloats[i] = CaptureHalfToFloat(halves[i]);
                device->unmapBuffer(pictureBack);
                const RayDenoiserPictureDifference d = CompareRayDenoiserPictures(
                    reinterpret_cast<const float*>(clip.data.data() + frame.picture), pictureFloats.data(), 4, pixels);

                const bool matches = d.Matches() && scaleOff <= 1e-3;
                allMatch = allMatch && matches;
                donut::log::info("RayDenoiser check: frame %d%s: %.2f ms; exposure scale %.4g (run.py %.4g); input "
                                 "largest/average by part: %s; trust differs on %.3f%% of pixels; picture (as log(1 + "
                                 "light)) largest %.4f, average %.5f%s -> %s.", frame.number, frame.fresh ? " (start)" : "",
                                 times.back(), scale, frame.scale, inputLine.c_str(), 100.0 * double(trustDiffers) / double(padded),
                                 d.largest, d.mean, d.notNumbers ? ", some not numbers" : "", matches ? "matches" : "MISMATCH");
            }
            std::vector<float> sorted = times;
            std::sort(sorted.begin(), sorted.end());
            donut::log::info("RayDenoiser check: %zu frames at %u x %u, %u layers in 8 bits: %.3f ms a frame on the GPU "
                             "(median; the network and the work around it) -> %s.", clip.frames.size(), clip.width, clip.height,
                             network.EightBitLayers(),
                             sorted[sorted.size() / 2], allMatch ? "every frame matches run.py" : "MISMATCH");
            return allMatch;
        }
    }

    bool RunRayDenoiserCheck(Viewer& viewer, const std::string& networkPath, const std::string& framePath, bool half)
    {
        nvrhi::IDevice* device = viewer.GetDevice();
        const RayDenoiserSupport support = QueryRayDenoiserSupport(device);
        if (!support.CanRun())
        {
            donut::log::error("RayDenoiser check: RayDenoiser %s.", support.Describe().c_str());
            return false;
        }
        RayDenoiserFile file;
        if (const std::string why = ParseRayDenoiserFile(ReadAll(networkPath), file); !why.empty())
        {
            donut::log::error("RayDenoiser check: %s: %s.", networkPath.c_str(), why.c_str());
            return false;
        }
        // (8 bits where the network was trained for them and the driver lists the tiles, unless --raydenoiser-half.)
        const unsigned eightBitK = support.int8 && !half ? support.int8K : 0;
        const std::vector<uint8_t> second = ReadAll(framePath);
        if (second.size() >= 4 && std::memcmp(second.data(), "RDCL", 4) == 0)
            return RunClipCheck(viewer, file, framePath, second, eightBitK);
        RayDenoiserFrame frame;
        if (const std::string why = ParseRayDenoiserFrame(second, frame); !why.empty())
        {
            donut::log::error("RayDenoiser check: %s: %s.", framePath.c_str(), why.c_str());
            return false;
        }
        if (frame.inChannels != file.inputChannels || frame.outChannels != file.layers.back().out)
        {
            donut::log::error("RayDenoiser check: the frame has %u channels in and %u out; the network %u and %u.",
                              frame.inChannels, frame.outChannels, file.inputChannels, file.layers.back().out);
            return false;
        }

        // (With 8 bits: the kernel's group shapes timed first, each the whole network the best of 6 runs.)
        if (eightBitK)
            for (unsigned rows : { 2u, 4u, 8u })
            {
                RayDenoiserNetwork trial;
                if (!trial.Load(device, *viewer.GetShaderFactory(), file, eightBitK, rows).empty())
                    continue;
                trial.SetSize(frame.width, frame.height);
                nvrhi::TimerQueryHandle t = device->createTimerQuery();
                float fastest = 1e9f;
                for (int run = 0; run < 8; ++run)
                {
                    nvrhi::CommandListHandle list = device->createCommandList();
                    list->open();
                    list->beginTimerQuery(t);
                    trial.Run(list);
                    list->endTimerQuery(t);
                    list->close();
                    device->executeCommandList(list);
                    device->waitForIdle();
                    device->runGarbageCollection();
                    if (run >= 2)
                        fastest = std::min(fastest, device->getTimerQueryTime(t) * 1000.f);
                }
                donut::log::info("RayDenoiser check: 8-bit groups of %u rows x %u strips: %.3f ms", rows, 8 / rows, fastest);
            }
        RayDenoiserNetwork network;
        if (const std::string why = network.Load(device, *viewer.GetShaderFactory(), file, eightBitK); !why.empty())
        {
            donut::log::error("RayDenoiser check: %s.", why.c_str());
            return false;
        }
        network.SetSize(frame.width, frame.height);

        // The input, in half precision with its channels padded (the frame's size is already a multiple of 16).
        const uint32_t pitch = network.Pitch(0), inPadded = network.InputPadded();
        std::vector<uint16_t> input(size_t(pitch) * frame.height * inPadded, 0);
        for (uint32_t y = 0; y < frame.height; ++y)
            for (uint32_t x = 0; x < frame.width; ++x)
                for (uint32_t c = 0; c < frame.inChannels; ++c)
                    input[(size_t(y) * pitch + x) * inPadded + c] =
                        CaptureFloatToHalf(frame.input[(size_t(y) * frame.width + x) * frame.inChannels + c]);

        const uint32_t outPadded = network.OutputPadded();
        const uint64_t outBytes = uint64_t(pitch) * frame.height * outPadded * 2;
        nvrhi::BufferDesc readDesc;
        readDesc.byteSize = outBytes;
        readDesc.cpuAccess = nvrhi::CpuAccessMode::Read;
        readDesc.debugName = "RayDenoiser check readback";
        readDesc.initialState = nvrhi::ResourceStates::CopyDest;
        readDesc.keepInitialState = true;
        nvrhi::BufferHandle readback = device->createBuffer(readDesc);
        nvrhi::TimerQueryHandle timer = device->createTimerQuery();

        float best = 1e9f;
        std::vector<nvrhi::TimerQueryHandle> layerTimers;
        for (size_t l = 0; l < file.layers.size(); ++l)
            layerTimers.push_back(device->createTimerQuery());
        std::vector<float> layerBest(file.layers.size(), 1e9f);
        for (int run = 0; run < 12; ++run)   // (the first runs warm up; the time is the best of them)
        {
            // (Every other run timed layer by layer: the timers between dispatches cost a little, so the whole is timed
            // on the runs without them.)
            const bool byLayer = run % 2 == 1;
            nvrhi::CommandListHandle list = device->createCommandList();
            list->open();
            list->writeBuffer(network.Input(), input.data(), input.size() * 2);
            list->beginTimerQuery(timer);
            network.Run(list, byLayer ? &layerTimers : nullptr);
            list->endTimerQuery(timer);
            list->copyBuffer(readback, 0, network.Output(), 0, outBytes);
            list->close();
            device->executeCommandList(list);
            device->waitForIdle();
            device->runGarbageCollection();
            if (run >= 2 && !byLayer)
                best = std::min(best, device->getTimerQueryTime(timer) * 1000.f);
            if (run >= 2 && byLayer)
                for (size_t l = 0; l < layerTimers.size(); ++l)
                    layerBest[l] = std::min(layerBest[l], device->getTimerQueryTime(layerTimers[l]) * 1000.f);
        }
        // Where the time goes, layer by layer (the best of the timed runs).
        for (size_t l = 0; l < file.layers.size(); ++l)
        {
            const RayDenoiserLayer& layer = file.layers[l];
            donut::log::info("RayDenoiser check:   %-11s 1/%-2u %3u -> %3u channels  %s%s  %.3f ms", layer.name.c_str(),
                             1u << layer.level, layer.InPadded(), layer.outPadded,
                             network.LayerEightBit(l) ? "8-bit" : "half ",
                             network.LayerStoresEightBit(l) ? ", stores 8-bit" : "               ", layerBest[l]);
        }

        const uint16_t* mapped = static_cast<const uint16_t*>(device->mapBuffer(readback, nvrhi::CpuAccessMode::Read));
        std::vector<float> output(size_t(frame.width) * frame.height * outPadded);
        for (uint32_t y = 0; y < frame.height; ++y)
            for (uint32_t x = 0; x < frame.width; ++x)
                for (uint32_t c = 0; c < outPadded; ++c)
                    output[(size_t(y) * frame.width + x) * outPadded + c] =
                        CaptureHalfToFloat(mapped[(size_t(y) * pitch + x) * outPadded + c]);
        device->unmapBuffer(readback);

        const RayDenoiserDifference d = CompareRayDenoiserOutputs(frame.output, frame.outChannels, output, outPadded,
                                                                  frame.width * frame.height, frame.outChannels);
        donut::log::info("RayDenoiser check: %s (step %d), %u x %u, %zu layers (%u in 8 bits, %u storing 8 bits): %.3f ms "
                         "on the GPU.", file.source.c_str(), file.step, frame.width, frame.height, file.layers.size(),
                         network.EightBitLayers(), network.EightBitOutputs(), best);
        donut::log::info("RayDenoiser check: against PyTorch, largest difference %.4f, average %.5f (its values up to "
                         "%.3f)%s -> %s.", d.largest, d.mean, d.largestValue,
                         d.notNumbers ? ", and some not numbers" : "",
                         d.Matches() ? "the engine's network matches" : "MISMATCH");
        return d.Matches();
    }

    bool RunRayDenoiserKernels(Viewer& viewer, const std::string& networkPath)
    {
        using Kernel = RayDenoiserNetwork::Kernel;
        nvrhi::IDevice* device = viewer.GetDevice();
        const RayDenoiserSupport support = QueryRayDenoiserSupport(device);
        if (!support.CanRun() || !support.int8)
        {
            donut::log::error("RayDenoiser kernels: %s.", support.CanRun() ? "this driver has no 8-bit matrices" : support.Describe().c_str());
            return false;
        }
        const std::string path = networkPath.empty() ? (ResourceFolder() / "raydenoiser.rdnn").string() : networkPath;
        RayDenoiserFile file;
        std::string why = ParseRayDenoiserFile(ReadAll(path), file);
        RayDenoiserNetwork network;
        if (why.empty())
            why = network.Load(device, *viewer.GetShaderFactory(), file, support.int8K);
        if (why.empty() && !network.FastKernelReady())
            why = "the faster kernel didn't load";
        if (!why.empty())
        {
            donut::log::error("RayDenoiser kernels: %s: %s.", path.c_str(), why.c_str());
            return false;
        }

        // (The older one first: the others' outputs are compared with its.)
        constexpr Kernel kOrder[] = { Kernel::Older, Kernel::Rows8, Kernel::Rows4, Kernel::Rows8Wide, Kernel::PerLayer,
                                      Kernel::Rows8Registers, Kernel::Rows4Registers, Kernel::Rows8WideRegisters };
        constexpr int kKernels = int(Kernel::Count), kRounds = 24;
        static_assert(std::size(kOrder) == size_t(Kernel::Count));
        bool same = true;
        const uint32_t sizes[2][2] = { { 960, 544 }, { 1920, 1088 } };   // (Performance and Native at 1080p)
        for (const auto& size : sizes)
        {
            network.SetSize(size[0], size[1]);
            const size_t values = size_t(network.Pitch(0)) * network.Height() * network.InputPadded();
            std::vector<uint16_t> input(values);
            uint32_t seed = 1;
            for (uint16_t& v : input)   // (0 to 1, mostly dark, as the network's input is)
            {
                seed = seed * 1664525u + 1013904223u;
                const float r = float(seed >> 8) / float(1u << 24);
                v = CaptureFloatToHalf(r * r);
            }
            const uint64_t outBytes = uint64_t(network.Pitch(0)) * network.Height() * network.OutputPadded() * 2;
            nvrhi::BufferHandle back = Readback(device, outBytes, "RayDenoiser kernels readback");
            nvrhi::TimerQueryHandle timer = device->createTimerQuery();
            std::vector<nvrhi::TimerQueryHandle> layerTimers;
            for (size_t l = 0; l < file.layers.size(); ++l)
                layerTimers.push_back(device->createTimerQuery());
            {
                nvrhi::CommandListHandle list = device->createCommandList();
                list->open();
                list->writeBuffer(network.Input(), input.data(), input.size() * 2);
                list->close();
                device->executeCommandList(list);
                device->waitForIdle();
            }
            std::vector<float> whole[kKernels];
            std::vector<std::vector<float>> byLayer[kKernels];
            std::vector<uint8_t> expected;
            size_t differing[kKernels] = {};
            double largest[kKernels] = {}, summed[kKernels] = {}, typical = 0.0;   // (how far apart, and the values' own size)
            // (The kernels in turn, round after round, so a card warming up or slowing down reaches each alike; every other round layer by
            // layer, as the timers between the layers cost a little.)
            for (int round = -2; round < kRounds; ++round)
                for (int k = 0; k < kKernels; ++k)
                {
                    if (!network.KernelReady(kOrder[k]))
                        continue;
                    network.SetKernel(kOrder[k]);
                    if (byLayer[k].empty())
                        byLayer[k].resize(file.layers.size());
                    const bool layers = (round & 1) != 0;
                    nvrhi::CommandListHandle list = device->createCommandList();
                    list->open();
                    list->beginTimerQuery(timer);
                    network.Run(list, layers ? &layerTimers : nullptr);
                    list->endTimerQuery(timer);
                    if (round == -2)
                        list->copyBuffer(back, 0, network.Output(), 0, outBytes);
                    list->close();
                    device->executeCommandList(list);
                    device->waitForIdle();
                    device->runGarbageCollection();
                    if (round == -2)
                    {
                        const uint8_t* got = static_cast<const uint8_t*>(device->mapBuffer(back, nvrhi::CpuAccessMode::Read));
                        if (k == 0)
                            expected.assign(got, got + outBytes);
                        for (uint64_t b = 0; b < outBytes; b += 2)
                        {
                            uint16_t now, before;
                            std::memcpy(&now, got + b, 2);
                            std::memcpy(&before, expected.data() + b, 2);
                            if (k == 0)
                                typical += std::fabs(double(CaptureHalfToFloat(now))) / double(outBytes / 2);
                            if (now == before)
                                continue;
                            const double apart = std::fabs(double(CaptureHalfToFloat(now)) - double(CaptureHalfToFloat(before)));
                            ++differing[k];
                            largest[k] = std::max(largest[k], apart);
                            summed[k] += apart;
                        }
                        device->unmapBuffer(back);
                    }
                    if (round < 0)
                        continue;
                    if (!layers)
                        whole[k].push_back(device->getTimerQueryTime(timer) * 1000.f);
                    for (size_t l = 0; layers && l < layerTimers.size(); ++l)
                        byLayer[k][l].push_back(device->getTimerQueryTime(layerTimers[l]) * 1000.f);
                }
            auto median = [](std::vector<float> v) {
                std::sort(v.begin(), v.end());
                return v.empty() ? 0.f : v[v.size() / 2];
            };
            donut::log::info("RayDenoiser kernels: %u x %u (median of %d):", size[0], size[1], kRounds / 2);
            const float older = median(whole[0]);
            for (int k = 0; k < kKernels; ++k)
            {
                if (!network.KernelReady(kOrder[k]))
                {
                    donut::log::info("RayDenoiser kernels:   %-33s can't run here (why: above, at the start)", RayDenoiserNetwork::KernelName(kOrder[k]));
                    continue;
                }
                const float ms = median(whole[k]);
                char outputs[192] = "";
                if (k > 0 && differing[k])
                    std::snprintf(outputs, sizeof(outputs), "; OUTPUT DIFFERS in %zu of %zu values, by %.5f on average and %.5f at most (a value: %.3f)",
                                  differing[k], size_t(outBytes / 2), summed[k] / double(differing[k]), largest[k], typical);
                else if (k > 0)
                    std::snprintf(outputs, sizeof(outputs), "; the same output");
                donut::log::info("RayDenoiser kernels:   %-33s %7.3f ms  %+5.1f%%%s", RayDenoiserNetwork::KernelName(kOrder[k]), ms,
                                 older > 0.f ? (ms / older - 1.f) * 100.f : 0.f, outputs);
                same = same && differing[k] == 0;
            }
            for (size_t l = 0; l < file.layers.size(); ++l)
            {
                // (The columns in the order of the lines above.)
                std::string times;
                for (int k = 0; k < kKernels; ++k)
                {
                    char one[24];
                    std::snprintf(one, sizeof(one), "  %.3f", byLayer[k].empty() ? 0.f : median(byLayer[k][l]));
                    times += one;
                }
                donut::log::info("RayDenoiser kernels:   %-11s 1/%-2u %3u -> %3u%s ms", file.layers[l].name.c_str(), 1u << file.layers[l].level,
                                 file.layers[l].InPadded(), file.layers[l].outPadded, times.c_str());
            }
        }
        donut::log::info("RayDenoiser kernels: %s.", same ? "every kernel makes the same output" : "AN OUTPUT DIFFERS");
        return same;
    }
}

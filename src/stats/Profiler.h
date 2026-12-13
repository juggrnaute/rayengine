// RayEngine - frame timings for the stats panel: CPU time per engine system and GPU time per
// render pass, by name, smoothed so the numbers are readable, plus a whole-run average for the
// stats file.
//
// GPU times come from timer queries, which finish a few frames after they're recorded. Each
// section keeps a small ring of queries and reads whichever have finished, so measuring never
// makes the CPU wait for the GPU.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "stats/Stopwatch.h"

#include <nvrhi/nvrhi.h>
#include <string>
#include <vector>

namespace ray
{
    class Profiler
    {
    public:
        explicit Profiler(nvrhi::IDevice* device) : m_device(device) {}

        // Call once per frame, before recording it: reads finished GPU timings, times the frame.
        void BeginFrame();
        // Reads GPU timings that have finished (BeginFrame does this; call it after waiting for
        // the GPU at the end of a run, so the last frames count).
        void Collect();

        void AddCpuTime(const char* section, double milliseconds);
        // The whole frame's work (2026-11-03: "add total CPU frametime and GPU frametime"): the
        // GPU's from the first command recorded to the last (BeginGpuFrame, EndGpuFrame on the frame's
        // command list), the CPU's from BeginFrame to EndCpuFrame (the frame recorded and submitted).
        // Not in CpuTimes and GpuTimes (their sections are inside them).
        void BeginGpuFrame(nvrhi::ICommandList* commandList);
        void EndGpuFrame(nvrhi::ICommandList* commandList);
        void EndCpuFrame();
        void BeginGpu(nvrhi::ICommandList* commandList, const char* section);
        void EndGpu(nvrhi::ICommandList* commandList, const char* section);

        struct Timing
        {
            std::string name;
            double smoothed = 0.0;      // milliseconds, averaged over the last second or so
            double latest = 0.0;        // milliseconds, the last measurement
            double total = 0.0;         // sum since the averages were last reset
            uint32_t totalSamples = 0;
            uint32_t samples = 0;       // ever
            uint32_t lastFrame = 0;     // last frame it was measured in (sections can come and go)
            [[nodiscard]] double Average() const { return totalSamples ? total / totalSamples : 0.0; }
        };
        // Every section measured so far, in the order they first ran. Some run only now and then
        // (a TLAS rebuild after an edit); IsRecent tells them apart from every-frame work.
        [[nodiscard]] std::vector<const Timing*> CpuTimes() const;
        [[nodiscard]] std::vector<const Timing*> GpuTimes() const;
        // A GPU section's timing by name, or null if it hasn't been measured.
        [[nodiscard]] const Timing* FindGpuTiming(const char* name) const;
        [[nodiscard]] const Timing& Frame() const { return m_frame; }
        [[nodiscard]] const Timing& GpuFrame() const { return m_gpuFrame.timing; }
        [[nodiscard]] const Timing& CpuFrame() const { return m_cpuFrame; }
        [[nodiscard]] bool IsRecent(const Timing& timing) const { return m_frameIndex - timing.lastFrame <= kRing * 2; }

        // Forgets the run averages (e.g. after loading, so they cover only steady frames).
        void ResetAverages();

    private:
        static constexpr uint32_t kRing = 4;   // frames a GPU timing may take to come back
        static constexpr double kMaxFrameMs = 500.0;   // longer gaps between frames aren't frames
        struct GpuSection
        {
            Timing timing;
            nvrhi::TimerQueryHandle queries[kRing];
            bool pending[kRing] = {};
        };

        Timing& CpuSection(const char* name);
        GpuSection& FindGpu(const char* name);
        static void Add(Timing& timing, double milliseconds, uint32_t frame);

        nvrhi::DeviceHandle m_device;
        std::vector<Timing> m_cpu;
        std::vector<GpuSection> m_gpu;            // in the order they run (FindGpu)
        std::string m_lastBegun;                  // the section begun last this frame
        Timing m_frame{ "Frame" };
        Stopwatch m_frameTimer;
        GpuSection m_gpuFrame;               // (its queries made at its first use)
        Timing m_cpuFrame{ "CPU" };
        bool m_cpuFrameOpen = false;
        uint32_t m_frameIndex = 0;
    };

    // Times a block of CPU work: { CpuScope scope(profiler, "Transforms"); ... }
    class CpuScope
    {
    public:
        CpuScope(Profiler* profiler, const char* section) : m_profiler(profiler), m_section(section) {}
        ~CpuScope() { if (m_profiler) m_profiler->AddCpuTime(m_section, m_timer.Milliseconds()); }
        CpuScope(const CpuScope&) = delete;
        CpuScope& operator=(const CpuScope&) = delete;

    private:
        Profiler* m_profiler;
        const char* m_section;
        Stopwatch m_timer;
    };

    // Times the GPU work recorded in a block.
    class GpuScope
    {
    public:
        GpuScope(Profiler* profiler, nvrhi::ICommandList* commandList, const char* section)
            : m_profiler(profiler), m_commandList(commandList), m_section(section)
        {
            if (m_profiler)
                m_profiler->BeginGpu(commandList, section);
        }
        ~GpuScope() { if (m_profiler) m_profiler->EndGpu(m_commandList, m_section); }
        GpuScope(const GpuScope&) = delete;
        GpuScope& operator=(const GpuScope&) = delete;

    private:
        Profiler* m_profiler;
        nvrhi::ICommandList* m_commandList;
        const char* m_section;
    };
}

// RayEngine - frame timings.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/Profiler.h"

#include <cstring>
#include <utility>

namespace ray
{
    void Profiler::Add(Timing& timing, double milliseconds, uint32_t frame)
    {
        // About a second of history at typical frame rates; the first sample sets the value.
        timing.smoothed = timing.samples ? timing.smoothed + (milliseconds - timing.smoothed) * 0.05 : milliseconds;
        timing.latest = milliseconds;
        timing.total += milliseconds;
        ++timing.totalSamples;
        ++timing.samples;
        timing.lastFrame = frame;
    }

    void Profiler::BeginFrame()
    {
        // A gap of over half a second isn't a frame: the window was in the background (nothing is
        // drawn then) or a scene was reloading (timed separately). Counting it would swamp the average.
        const double frameMs = m_frameTimer.Milliseconds();
        if (m_frameIndex > 0 && frameMs < kMaxFrameMs)
            Add(m_frame, frameMs, m_frameIndex);
        m_frameTimer.Restart();
        m_cpuFrameOpen = true;
        ++m_frameIndex;
        Collect();
    }

    void Profiler::BeginGpuFrame(nvrhi::ICommandList* commandList)
    {
        m_lastBegun.clear();
        if (!m_gpuFrame.queries[0])
        {
            m_gpuFrame.timing.name = "GPU";
            for (nvrhi::TimerQueryHandle& query : m_gpuFrame.queries)
                query = m_device->createTimerQuery();
        }
        const uint32_t slot = m_frameIndex % kRing;
        if (!m_gpuFrame.pending[slot])
            commandList->beginTimerQuery(m_gpuFrame.queries[slot]);
    }

    void Profiler::EndGpuFrame(nvrhi::ICommandList* commandList)
    {
        const uint32_t slot = m_frameIndex % kRing;
        if (!m_gpuFrame.queries[0] || m_gpuFrame.pending[slot])
            return;
        commandList->endTimerQuery(m_gpuFrame.queries[slot]);
        m_gpuFrame.pending[slot] = true;
    }

    void Profiler::EndCpuFrame()
    {
        // (The CPU's part of the frame: from BeginFrame to here, before waiting for the GPU or the display.)
        if (std::exchange(m_cpuFrameOpen, false))
            Add(m_cpuFrame, m_frameTimer.Milliseconds(), m_frameIndex);
    }

    void Profiler::Collect()
    {
        for (uint32_t i = 0; i < kRing; ++i)
            if (m_gpuFrame.pending[i] && m_device->pollTimerQuery(m_gpuFrame.queries[i]))
            {
                Add(m_gpuFrame.timing, double(m_device->getTimerQueryTime(m_gpuFrame.queries[i])) * 1000.0, m_frameIndex);
                m_device->resetTimerQuery(m_gpuFrame.queries[i]);
                m_gpuFrame.pending[i] = false;
            }
        for (GpuSection& section : m_gpu)
            for (uint32_t i = 0; i < kRing; ++i)
                if (section.pending[i] && m_device->pollTimerQuery(section.queries[i]))
                {
                    Add(section.timing, double(m_device->getTimerQueryTime(section.queries[i])) * 1000.0, m_frameIndex);
                    m_device->resetTimerQuery(section.queries[i]);
                    section.pending[i] = false;
                }
    }

    Profiler::Timing& Profiler::CpuSection(const char* name)
    {
        for (Timing& timing : m_cpu)
            if (timing.name == name)
                return timing;
        m_cpu.push_back(Timing{ name });
        return m_cpu.back();
    }

    Profiler::GpuSection& Profiler::FindGpu(const char* name)
    {
        for (GpuSection& section : m_gpu)
            if (section.timing.name == name)
                return section;
        // A section first seen after others (a pass switched on later: bounce light's reuse, the author
        // 2026-11-05) goes right after the one begun before it this frame, so it's listed where it runs
        // (and a part, "  PT: ...", stays under its whole in the Stats panel), not at the end.
        auto at = m_gpu.end();
        if (!m_lastBegun.empty())
            for (auto it = m_gpu.begin(); it != m_gpu.end(); ++it)
                if (it->timing.name == m_lastBegun)
                {
                    at = std::next(it);
                    break;
                }
        GpuSection& section = *m_gpu.emplace(at);
        section.timing.name = name;
        for (nvrhi::TimerQueryHandle& query : section.queries)
            query = m_device->createTimerQuery();
        return section;
    }

    void Profiler::AddCpuTime(const char* section, double milliseconds)
    {
        Add(CpuSection(section), milliseconds, m_frameIndex);
    }

    void Profiler::BeginGpu(nvrhi::ICommandList* commandList, const char* name)
    {
        GpuSection& section = FindGpu(name);
        m_lastBegun = name;
        const uint32_t slot = m_frameIndex % kRing;
        if (section.pending[slot])
            return;   // the GPU is more than kRing frames behind: skip this sample rather than wait
        commandList->beginTimerQuery(section.queries[slot]);
    }

    void Profiler::EndGpu(nvrhi::ICommandList* commandList, const char* name)
    {
        GpuSection& section = FindGpu(name);
        const uint32_t slot = m_frameIndex % kRing;
        if (section.pending[slot])
            return;
        commandList->endTimerQuery(section.queries[slot]);
        section.pending[slot] = true;
    }

    std::vector<const Profiler::Timing*> Profiler::CpuTimes() const
    {
        std::vector<const Timing*> result;
        for (const Timing& timing : m_cpu)
            if (timing.samples)
                result.push_back(&timing);
        return result;
    }

    std::vector<const Profiler::Timing*> Profiler::GpuTimes() const
    {
        std::vector<const Timing*> result;
        for (const GpuSection& section : m_gpu)
            if (section.timing.samples)
                result.push_back(&section.timing);
        return result;
    }

    const Profiler::Timing* Profiler::FindGpuTiming(const char* name) const
    {
        for (const GpuSection& section : m_gpu)
            if (section.timing.samples && section.timing.name == name)
                return &section.timing;
        return nullptr;
    }

    void Profiler::ResetAverages()
    {
        auto reset = [](Timing& timing) { timing.total = 0.0; timing.totalSamples = 0; };
        reset(m_frame);
        reset(m_gpuFrame.timing);
        reset(m_cpuFrame);
        for (Timing& timing : m_cpu)
            reset(timing);
        for (GpuSection& section : m_gpu)
            reset(section.timing);
    }
}

// RayEngine - the bad pixel finder (View > Debug > Find Bad Pixels): after each pass worth watching,
// a look through its texture for values a picture should never hold (not a number, infinite, or
// brighter than BAD_VALUE_BRIGHTEST), read back a few frames later and reported in the Console:
// which texture first had them, how many, where, and its brightest value. A few such pixels are
// enough to turn the screen white (bloom spreads them, the lighting passes them on), and nothing
// says which pass made them (2026-10-24: the sky white after sunset). Off unless asked for;
// costs a read of each texture checked (about 0.1 ms in all).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/BadValueReport.h"

#include <nvrhi/nvrhi.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace donut::engine
{
    class ShaderFactory;
}

namespace ray
{
    class GpuMemoryTally;
    class BadValueCheck
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        BadValueCheck(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);
        bool CreatePipeline();

        // A new frame: reads back an earlier frame's findings when the GPU has them, then starts
        // this frame's (Check after each pass worth watching, AfterSubmit once the frame is sent).
        void BeginFrame(nvrhi::ICommandList* commandList);
        void Check(nvrhi::ICommandList* commandList, nvrhi::ITexture* texture, const char* name);
        // A pass's own small record (at most kProbeBytes) read back with the findings: Probe() for it.
        static constexpr uint32_t kProbeBytes = 128;
        void Probe(nvrhi::ICommandList* commandList, nvrhi::IBuffer* buffer, uint32_t bytes);
        void EndFrame(nvrhi::ICommandList* commandList);
        void AfterSubmit();

        // The latest frame read back (empty until one is), and how many have been read.
        [[nodiscard]] const std::vector<BadValueFinding>& Latest() const { return m_latest; }
        [[nodiscard]] uint64_t Serial() const { return m_serial; }
        // The probe's words as last read back (empty if none was given).
        [[nodiscard]] const std::vector<uint32_t>& LatestProbe() const { return m_latestProbe; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_pipeline;
        nvrhi::BufferHandle m_result;
        nvrhi::BufferHandle m_readback;
        nvrhi::EventQueryHandle m_done;
        bool m_waiting = false;   // a copy is on its way back
        bool m_queued = false;    // this frame copies (AfterSubmit marks it)
        bool m_frameOpen = false;
        struct Checked
        {
            std::string name;
            uint32_t width = 0, height = 0;
        };
        std::vector<Checked> m_thisFrame;   // what this frame checks, slot by slot
        std::vector<Checked> m_inFlight;    // what the copy on its way back holds
        std::vector<nvrhi::BindingSetHandle> m_sets;   // kept alive until the frame is recorded
        std::vector<BadValueFinding> m_latest;
        std::vector<uint32_t> m_latestProbe;
        uint32_t m_probeBytes = 0, m_probeInFlight = 0;
        uint64_t m_serial = 0;
    };
}

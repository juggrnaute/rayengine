// RayEngine - the noise meter (View > Debug > Noise Meter): the real-time renderer's signal to noise, live, for a still view: one
// of these on the raw diffuse light, one on the picture the denoiser is handed and one on the picture it gives back, all linear, each
// frame against the one before it. Made so a change can be judged in the editor in seconds, not by saving captures (the author,
// 2026-12-29). A few numbers, no more (2026-12-30: "It's way too confusing"). Off unless shown.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/NoiseReport.h"

#include <nvrhi/nvrhi.h>

#include <memory>

namespace donut::engine
{
    class ShaderFactory;
}

namespace ray
{
    class GpuMemoryTally;
    class NoiseMeter
    {
    public:
        NoiseMeter(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);
        bool CreatePipelines();
        void TallyMemory(GpuMemoryTally& tally) const;

        // A frame's picture added, `width` x `height` of it. `key`: anything that changes the picture (the view, the scene, a
        // setting); a new one starts again.
        void Add(nvrhi::ICommandList* commandList, nvrhi::ITexture* picture, uint32_t width, uint32_t height, nvrhi::ITexture* depth, uint64_t key);
        void AfterSubmit();
        void StartAgain() { m_frames = 0; m_settling = kSettle; m_latest = {}; }

        // The latest sums read back, a few frames behind (empty until two frames are in).
        [[nodiscard]] const NoiseTiles& Latest() const { return m_latest; }

    private:
        // Frames left out after a change: RayDenoiser's longest memory, so the picture has settled.
        static constexpr uint32_t kSettle = 32;
        void MakeImages(uint32_t width, uint32_t height);
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_add, m_reduce;
        nvrhi::TextureHandle m_light, m_noise;
        nvrhi::BufferHandle m_tiles, m_readback;
        nvrhi::BindingSetHandle m_set;
        nvrhi::ITexture* m_boundPicture = nullptr;
        nvrhi::ITexture* m_boundDepth = nullptr;
        nvrhi::EventQueryHandle m_done;
        uint32_t m_width = 0, m_height = 0;
        uint32_t m_frames = 0;
        uint32_t m_settling = 0;
        uint64_t m_key = 0;
        uint32_t m_inFlightFrames = 0;
        uint64_t m_inFlightKey = 0;
        bool m_waiting = false, m_queued = false;
        NoiseTiles m_latest;
    };
}

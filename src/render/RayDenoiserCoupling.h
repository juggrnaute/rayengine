// RayEngine - RayDenoiser's light coupling (docs/plans/raydenoiser-light-coupling.md): the light's broad level taken from the
// raw light, its detail from the network. shaders/raydenoiser/Couple.hlsl's three small passes, run between the network and
// RayDenoiserTemporal::Finish: they make the gain Finish multiplies the network's light by, from the raw light Pack added up
// over 4 x 4 cells. Off unless the network was trained with it (option couple) or the check asks.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

#include <cstdint>
#include <string>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class RayDenoiserCoupling
    {
    public:
        // Empty on success, else why not.
        std::string Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders);
        // Its buffers for the network's size (padded), made on first use and when it changes. False where the shaders aren't there
        // or the graphics card has no memory for them.
        bool SetSize(uint32_t paddedWidth, uint32_t paddedHeight);
        // For RayDenoiserTemporal: where Pack adds up the raw light, and the gain Finish reads.
        [[nodiscard]] nvrhi::IBuffer* RawCells() const { return m_rawCells.Get(); }
        [[nodiscard]] nvrhi::IBuffer* Gain() const { return m_gain.Get(); }
        // After Pack and the network. output: the network's (RayDenoiserNetwork::Output), only read.
        void Run(nvrhi::ICommandList* commandList, nvrhi::IBuffer* output, uint32_t outChannels);

    private:
        struct Constants
        {
            uint32_t paddedWidth, paddedHeight, outChannels;
        };
        enum { Shrink, WideX, WideY, PassCount };
        nvrhi::IDevice* m_device = nullptr;
        bool m_ready = false;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_passes[PassCount];
        nvrhi::BufferHandle m_rawCells, m_small[2], m_gain;
        uint32_t m_paddedWidth = 0, m_paddedHeight = 0;
        nvrhi::BindingSetHandle m_set;
        nvrhi::IBuffer* m_setOutput = nullptr;   // (the network's buffer m_set was made with)
    };
}

// RayEngine - RayDenoiser's light coupling.
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserCoupling.h"

#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>

namespace ray
{
    std::string RayDenoiserCoupling::Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders)
    {
        m_device = device;
        m_ready = false;
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Constants)) };
        for (uint32_t i = 0; i < 2; ++i)
            layout.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_SRV(i));
        for (uint32_t i = 0; i < 3; ++i)
            layout.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_UAV(i));
        m_layout = device->createBindingLayout(layout);
        const char* const entries[PassCount] = { "Shrink_main", "WideX_main", "WideY_main" };
        for (uint32_t i = 0; i < PassCount; ++i)
        {
            nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Couple.hlsl", entries[i], nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return "its light coupling's shaders aren't there (shaders/raydenoiser/Couple.hlsl)";
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            m_passes[i] = device->createComputePipeline(desc);
            if (!m_passes[i])
                return "its light coupling's passes couldn't be made";
        }
        m_ready = true;
        return {};
    }

    bool RayDenoiserCoupling::SetSize(uint32_t paddedWidth, uint32_t paddedHeight)
    {
        if (!m_ready)
            return false;
        if (paddedWidth != m_paddedWidth || paddedHeight != m_paddedHeight)
        {
            auto makeBuffer = [&](uint64_t bytes, const char* name) {
                nvrhi::BufferDesc desc;
                desc.byteSize = bytes > 16 ? bytes : 16;
                desc.canHaveRawViews = true;
                desc.canHaveUAVs = true;
                desc.debugName = name;
                desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
                desc.keepInitialState = true;
                return m_device->createBuffer(desc);
            };
            const uint64_t cells = uint64_t(paddedWidth / 4) * (paddedHeight / 4);
            m_rawCells = makeBuffer(cells * 16, "RayDenoiser coupling raw light");
            m_small[0] = makeBuffer(cells * 32, "RayDenoiser coupling cells A");
            m_small[1] = makeBuffer(cells * 32, "RayDenoiser coupling cells B");
            m_gain = makeBuffer(cells * 8, "RayDenoiser coupling gain");
            m_paddedWidth = paddedWidth;
            m_paddedHeight = paddedHeight;
            m_set = nullptr;
        }
        return m_rawCells && m_small[0] && m_small[1] && m_gain;
    }

    void RayDenoiserCoupling::Run(nvrhi::ICommandList* commandList, nvrhi::IBuffer* output, uint32_t outChannels)
    {
        if (!m_set || m_setOutput != output)
        {
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(Constants)),
                nvrhi::BindingSetItem::RawBuffer_SRV(0, m_rawCells),
                nvrhi::BindingSetItem::RawBuffer_SRV(1, output),
                nvrhi::BindingSetItem::RawBuffer_UAV(0, m_small[0]),
                nvrhi::BindingSetItem::RawBuffer_UAV(1, m_small[1]),
                nvrhi::BindingSetItem::RawBuffer_UAV(2, m_gain),
            };
            m_set = m_device->createBindingSet(desc, m_layout);
            m_setOutput = output;
        }
        if (!m_set)
            return;
        const Constants constants{ m_paddedWidth, m_paddedHeight, outChannels };
        const uint32_t across = m_paddedWidth / 4, down = m_paddedHeight / 4;
        const uint32_t groups[PassCount][2] = { { (across + 7) / 8, (down + 7) / 8 }, { (across + 63) / 64, down }, { across, (down + 63) / 64 } };
        for (uint32_t i = 0; i < PassCount; ++i)
        {
            // (Each pass reads what the one before wrote, through the one set they share, which nvrhi doesn't track by itself.)
            nvrhi::utils::BufferUavBarrier(commandList, m_small[0]);
            nvrhi::utils::BufferUavBarrier(commandList, m_small[1]);
            nvrhi::ComputeState state;
            state.pipeline = m_passes[i];
            state.bindings = { m_set };
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->dispatch(groups[i][0], groups[i][1], 1);
        }
    }
}

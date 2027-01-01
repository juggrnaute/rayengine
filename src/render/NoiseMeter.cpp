// RayEngine - the noise meter (NoiseMeter.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/NoiseMeter.h"
#include "debug/NoiseMeterParameters.h"
#include "render/Zeroed.h"
#include "stats/GpuMemoryTally.h"

#include <donut/engine/ShaderFactory.h>

#include <cstring>

namespace ray
{
    NoiseMeter::NoiseMeter(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::NoiseMeterConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2),
        };
        m_layout = m_device->createBindingLayout(layout);
        m_done = m_device->createEventQuery();
    }

    bool NoiseMeter::CreatePipelines()
    {
        const auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/debug/NoiseMeter.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            return m_device->createComputePipeline(desc);
        };
        m_add = create("Add");
        m_reduce = create("Reduce");
        return m_add && m_reduce;
    }

    void NoiseMeter::MakeImages(uint32_t width, uint32_t height)
    {
        m_width = width;
        m_height = height;
        m_frames = 0;
        m_waiting = false;   // (a copy on its way back is of the old size)
        nvrhi::TextureDesc image;
        image.width = width;
        image.height = height;
        image.format = nvrhi::Format::RGBA32_FLOAT;
        image.isUAV = true;
        image.initialState = nvrhi::ResourceStates::UnorderedAccess;
        image.keepInitialState = true;
        image.debugName = "NoiseMeterLight";
        m_light = m_device->createTexture(image);
        image.debugName = "NoiseMeterNoise";
        m_noise = m_device->createTexture(image);
        const uint32_t tiles = ((width + NOISE_TILE - 1) / NOISE_TILE) * ((height + NOISE_TILE - 1) / NOISE_TILE);
        nvrhi::BufferDesc buffer;
        buffer.byteSize = uint64_t(tiles) * 8 * sizeof(float);
        buffer.structStride = 4 * sizeof(float);
        buffer.canHaveUAVs = true;
        buffer.initialState = nvrhi::ResourceStates::UnorderedAccess;
        buffer.keepInitialState = true;
        buffer.debugName = "NoiseMeterTiles";
        m_tiles = m_device->createBuffer(buffer);
        nvrhi::BufferDesc readback;
        readback.byteSize = buffer.byteSize;
        readback.cpuAccess = nvrhi::CpuAccessMode::Read;
        readback.initialState = nvrhi::ResourceStates::CopyDest;
        readback.keepInitialState = true;
        readback.debugName = "NoiseMeterReadback";
        m_readback = m_device->createBuffer(readback);
        m_set = nullptr;
    }

    void NoiseMeter::Add(nvrhi::ICommandList* commandList, nvrhi::ITexture* picture, uint32_t width, uint32_t height, nvrhi::ITexture* depth,
        uint64_t key)
    {
        if (!m_add || !m_reduce || !picture || !depth)
            return;
        if (m_waiting && m_device->pollEventQuery(m_done))
        {
            // (Of a view or a setting since left: thrown away.)
            if (m_inFlightKey == key && m_frames >= m_inFlightFrames)
                if (const auto* values = static_cast<const float*>(m_device->mapBuffer(m_readback, nvrhi::CpuAccessMode::Read)))
                {
                    m_latest.frames = m_inFlightFrames;
                    m_latest.values.assign(values, values + m_readback->getDesc().byteSize / sizeof(float));
                    m_device->unmapBuffer(m_readback);
                }
            m_waiting = false;
        }
        if (width != m_width || height != m_height)
        {
            MakeImages(width, height);
            m_latest = {};
        }
        if (key != m_key)
        {
            m_key = key;
            StartAgain();
        }
        if (m_settling > 0)
        {
            --m_settling;
            return;
        }
        if (!m_set || picture != m_boundPicture || depth != m_boundDepth)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::NoiseMeterConstants)),
                nvrhi::BindingSetItem::Texture_SRV(0, picture),
                nvrhi::BindingSetItem::Texture_SRV(1, depth),
                nvrhi::BindingSetItem::Texture_UAV(0, m_light),
                nvrhi::BindingSetItem::Texture_UAV(1, m_noise),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_tiles),
            };
            m_set = m_device->createBindingSet(set, m_layout);
            m_boundPicture = picture;
            m_boundDepth = depth;
        }
        if (!m_set)
            return;
        shader::NoiseMeterConstants constants = Zeroed<shader::NoiseMeterConstants>();
        constants.size = shader::uint2(m_width, m_height);
        constants.frame = m_frames;
        nvrhi::ComputeState state;
        state.bindings = { m_set };
        state.pipeline = m_add;
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((m_width + 7) / 8, (m_height + 7) / 8);
        ++m_frames;
        // (One result on its way back at a time.)
        if (m_waiting || m_queued || m_frames < 2)
            return;
        constants.frame = m_frames;
        state.pipeline = m_reduce;
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        const uint32_t across = (m_width + NOISE_TILE - 1) / NOISE_TILE, down = (m_height + NOISE_TILE - 1) / NOISE_TILE;
        commandList->dispatch((across + 7) / 8, (down + 7) / 8);
        commandList->copyBuffer(m_readback, 0, m_tiles, 0, m_readback->getDesc().byteSize);
        m_inFlightFrames = m_frames;
        m_inFlightKey = m_key;
        m_queued = true;
    }

    void NoiseMeter::AfterSubmit()
    {
        if (!m_queued)
            return;
        m_device->resetEventQuery(m_done);
        m_device->setEventQuery(m_done, nvrhi::CommandQueue::Graphics);
        m_queued = false;
        m_waiting = true;
    }

    void NoiseMeter::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kEditor, m_light, m_noise, m_tiles);
    }
}

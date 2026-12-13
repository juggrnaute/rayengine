// RayEngine - the bad pixel finder (BadValueCheck.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/BadValueCheck.h"
#include "stats/GpuMemoryTally.h"
#include "render/Zeroed.h"

#include <donut/engine/ShaderFactory.h>

#include <algorithm>


namespace ray
{
    BadValueCheck::BadValueCheck(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::BadValueConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        m_layout = m_device->createBindingLayout(layout);

        const uint32_t bytes = BAD_VALUE_SLOTS * BAD_VALUE_SLOT_WORDS * sizeof(uint32_t);
        nvrhi::BufferDesc result;
        result.byteSize = bytes;
        result.structStride = sizeof(uint32_t);
        result.canHaveUAVs = true;
        result.initialState = nvrhi::ResourceStates::UnorderedAccess;
        result.keepInitialState = true;
        result.debugName = "BadValueResult";
        m_result = m_device->createBuffer(result);
        nvrhi::BufferDesc readback;
        readback.byteSize = bytes + kProbeBytes;
        readback.cpuAccess = nvrhi::CpuAccessMode::Read;
        readback.initialState = nvrhi::ResourceStates::CopyDest;
        readback.keepInitialState = true;
        readback.debugName = "BadValueReadback";
        m_readback = m_device->createBuffer(readback);
        m_done = m_device->createEventQuery();
    }

    bool BadValueCheck::CreatePipeline()
    {
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/debug/BadValues.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        m_pipeline = nullptr;
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    void BadValueCheck::BeginFrame(nvrhi::ICommandList* commandList)
    {
        m_frameOpen = false;
        m_sets.clear();
        m_thisFrame.clear();
        m_probeBytes = 0;
        if (m_waiting && m_device->pollEventQuery(m_done))
        {
            if (const auto* words = static_cast<const uint32_t*>(m_device->mapBuffer(m_readback, nvrhi::CpuAccessMode::Read)))
            {
                m_latest.clear();
                for (size_t slot = 0; slot < m_inFlight.size(); ++slot)
                    m_latest.push_back(ReadBadValueSlot(words + slot * BAD_VALUE_SLOT_WORDS, m_inFlight[slot].name,
                        m_inFlight[slot].width, m_inFlight[slot].height));
                const uint32_t slotWords = BAD_VALUE_SLOTS * BAD_VALUE_SLOT_WORDS;
                m_latestProbe.assign(words + slotWords, words + slotWords + m_probeInFlight / sizeof(uint32_t));
                m_device->unmapBuffer(m_readback);
                ++m_serial;
            }
            m_waiting = false;
        }
        if (m_waiting || !m_pipeline)
            return;   // (one frame's findings on their way back at a time: the others aren't checked)
        // Every slot to nothing found: count, kinds, the largest 0; the first bad one past the end.
        uint32_t empty[BAD_VALUE_SLOTS * BAD_VALUE_SLOT_WORDS] = {};
        for (uint32_t slot = 0; slot < BAD_VALUE_SLOTS; ++slot)
            empty[slot * BAD_VALUE_SLOT_WORDS + BAD_VALUE_FIRST_AT] = 0xFFFFFFFFu;
        commandList->writeBuffer(m_result, empty, sizeof(empty));
        m_frameOpen = true;
    }

    void BadValueCheck::Check(nvrhi::ICommandList* commandList, nvrhi::ITexture* texture, const char* name)
    {
        if (!m_frameOpen || !texture || m_thisFrame.size() >= BAD_VALUE_SLOTS)
            return;
        const nvrhi::TextureDesc& desc = texture->getDesc();
        if (desc.dimension != nvrhi::TextureDimension::Texture2D)
            return;
        nvrhi::BindingSetDesc set;
        set.bindings = {
            nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::BadValueConstants)),
            nvrhi::BindingSetItem::Texture_SRV(0, texture, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet(0, 1, 0, 1)),
            nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_result),
        };
        nvrhi::BindingSetHandle handle = m_device->createBindingSet(set, m_layout);
        if (!handle)
            return;
        m_sets.push_back(handle);
        shader::BadValueConstants constants = Zeroed<shader::BadValueConstants>();
        constants.size = shader::uint2(desc.width, desc.height);
        constants.slot = uint32_t(m_thisFrame.size());
        nvrhi::ComputeState state;
        state.pipeline = m_pipeline;
        state.bindings = { handle };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((desc.width + 7) / 8, (desc.height + 7) / 8);
        m_thisFrame.push_back({ name, desc.width, desc.height });
    }

    void BadValueCheck::Probe(nvrhi::ICommandList* commandList, nvrhi::IBuffer* buffer, uint32_t bytes)
    {
        if (!m_frameOpen || !buffer)
            return;
        m_probeBytes = std::min(bytes, kProbeBytes);
        commandList->copyBuffer(m_readback, BAD_VALUE_SLOTS * BAD_VALUE_SLOT_WORDS * sizeof(uint32_t), buffer, 0, m_probeBytes);
    }

    void BadValueCheck::EndFrame(nvrhi::ICommandList* commandList)
    {
        if (!m_frameOpen || m_thisFrame.empty())
            return;
        commandList->copyBuffer(m_readback, 0, m_result, 0, uint32_t(m_thisFrame.size()) * BAD_VALUE_SLOT_WORDS * sizeof(uint32_t));
        m_inFlight = m_thisFrame;
        m_probeInFlight = m_probeBytes;
        m_queued = true;
        m_frameOpen = false;
    }

    void BadValueCheck::AfterSubmit()
    {
        if (!m_queued)
            return;
        m_device->resetEventQuery(m_done);
        m_device->setEventQuery(m_done, nvrhi::CommandQueue::Graphics);
        m_queued = false;
        m_waiting = true;
    }

    void BadValueCheck::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kEditor, m_result);
    }
}

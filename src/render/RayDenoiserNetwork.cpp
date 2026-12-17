// RayEngine - RayDenoiser's network on the GPU: the weights file read and checked, the layers run.
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserNetwork.h"
#include "render/Zeroed.h"

#include <donut/engine/ShaderFactory.h>

#include <algorithm>
#include <cstring>
#include <tuple>
#include <utility>

namespace ray
{
    namespace
    {
        // As shaders/raydenoiser/Conv3x3.hlsl's LayerConstants.
        struct LayerConstants
        {
            uint32_t width, height, pitch;
            uint32_t inChannels, inChannels0;
            uint32_t mode0, mode1;
            uint32_t pitch0, pitch1;
            uint32_t outChannels;
            uint32_t relu;
            float inScale;
            uint32_t inChannels8;
            uint32_t format0, format1;
            float step0, step1;
            uint32_t outFormat;
            float outStep;
            float inScaleInv, outStepInv;
        };

        uint32_t RoundUp(uint32_t v, uint32_t m) { return (v + m - 1) / m * m; }
    }

    uint32_t RayDenoiserNetwork::Pitch(uint32_t level) const { return RoundUp(std::max(m_width >> level, 1u), 16); }

    uint32_t RayDenoiserNetwork::EightBitLayers() const
    {
        return uint32_t(std::count(m_eightBit.begin(), m_eightBit.end(), true));
    }

    uint32_t RayDenoiserNetwork::EightBitOutputs() const
    {
        return uint32_t(std::count(m_out8.begin(), m_out8.end(), true));
    }

    std::string RayDenoiserNetwork::Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders,
                                         const RayDenoiserFile& file, unsigned eightBitK, unsigned eightBitRows)
    {
        m_rows8 = eightBitRows == 4 || eightBitRows == 8 ? eightBitRows : 2;
        m_device = device;
        m_file = file;
        m_outputs.clear();
        m_sets.clear();
        m_width = m_height = 0;

        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(LayerConstants)),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(1),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(2),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(3),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(4),
            nvrhi::BindingLayoutItem::RawBuffer_UAV(0),
        };
        m_layout = device->createBindingLayout(layout);
        for (int i = 0; i < 3; ++i)
        {
            const std::vector<donut::engine::ShaderMacro> defines = { { "WAVES", std::to_string(1 << i) } };
            m_shaders[i] = shaders.CreateShader("raydenoiser/Conv3x3.hlsl", "main", &defines, nvrhi::ShaderType::Compute);
            if (!m_shaders[i])
                return "its shaders aren't there (shaders/raydenoiser: built only with DXC 1.10 on Windows)";
            nvrhi::ComputePipelineDesc pipeline;
            pipeline.CS = m_shaders[i];
            pipeline.bindingLayouts = { m_layout };
            m_pipelines[i] = device->createComputePipeline(pipeline);
            if (!m_pipelines[i])
                return "its shaders wouldn't make a pipeline (the driver needs Shader Model 6.10)";
        }
        m_eightBit.assign(m_file.layers.size(), false);
        bool any8 = false;
        for (size_t l = 0; l < m_file.layers.size(); ++l)
        {
            // (Assigned on its own line: inside `any8 || (...)` it stopped being evaluated after the first 8-bit layer,
            // and only enc_conv0 ran in 8 bits: the laptop's first check, 2026-12-04, "16 layers (1 in 8 bits)".)
            m_eightBit[l] = eightBitK != 0 && m_file.layers[l].EightBit();
            any8 = any8 || m_eightBit[l];
        }
        // Outputs stored in 8 bits where every layer reading them runs in 8 bits (not the last: Frame.hlsl reads it), at
        // the first reader's input step: that reader's rounding then happens once, here, exactly as it would on loading;
        // a second reader with another step rounds the bytes again (Conv3x3_8.hlsl's Restep).
        std::vector<std::vector<size_t>> readers(m_file.layers.size());
        for (size_t l = 0; l < m_file.layers.size(); ++l)
            for (size_t p = 0; p < m_file.layers[l].parts.size(); ++p)
                if (m_file.layers[l].source[p] >= 0)
                    readers[size_t(m_file.layers[l].source[p])].push_back(l);
        m_out8.assign(m_file.layers.size(), false);
        m_outStep.assign(m_file.layers.size(), 0.f);
        for (size_t l = 0; l < m_file.layers.size(); ++l)
        {
            bool all8 = m_eightBit[l] && !readers[l].empty();
            for (size_t r : readers[l])
                all8 = all8 && m_eightBit[r];
            m_out8[l] = all8;
            if (all8)
                m_outStep[l] = m_file.layers[readers[l][0]].actTop / 127.f;
        }
        // The input, likewise: as signed bytes at its first reader's step where every reader runs in 8 bits.
        m_inputStep = m_inputStepInv = 0.f;
        m_inputBytes = false;
        {
            bool all8 = true, any = false;
            size_t first = 0;
            for (size_t l = 0; l < m_file.layers.size(); ++l)
                for (size_t p = 0; p < m_file.layers[l].parts.size(); ++p)
                    if (m_file.layers[l].source[p] < 0)
                    {
                        if (!any)
                            first = l;
                        any = true;
                        all8 = all8 && m_eightBit[l];
                    }
            if (any && all8)
            {
                m_inputStep = m_file.layers[first].actTop / 127.f;   // (as the layer's own InScale and InScaleInv, below)
                m_inputStepInv = m_inputStep > 0.f ? 1.f / m_inputStep : 0.f;
            }
        }
        if (any8)
        {
            for (int i = 0; i < 3; ++i)
            {
                const std::vector<donut::engine::ShaderMacro> defines = { { "WAVES", std::to_string(1 << i) },
                                                                          { "TILE_K", std::to_string(eightBitK) },
                                                                          { "ROWS", std::to_string(m_rows8) } };
                nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Conv3x3_8.hlsl", "main", &defines,
                                                                  nvrhi::ShaderType::Compute);
                nvrhi::ComputePipelineDesc pipeline;
                pipeline.CS = shader;
                pipeline.bindingLayouts = { m_layout };
                m_pipelines8[i] = shader ? device->createComputePipeline(pipeline) : nullptr;
                if (!m_pipelines8[i])
                    return "its 8-bit shaders wouldn't load or make a pipeline (Conv3x3_8.hlsl)";
            }
        }

        nvrhi::BufferDesc weights;
        weights.byteSize = std::max<uint64_t>(m_file.data.size(), 16);
        weights.canHaveRawViews = true;
        weights.debugName = "RayDenoiser weights";
        weights.initialState = nvrhi::ResourceStates::ShaderResource;
        weights.keepInitialState = true;
        m_weights = device->createBuffer(weights);
        nvrhi::CommandListHandle upload = device->createCommandList();
        upload->open();
        upload->writeBuffer(m_weights, m_file.data.data(), m_file.data.size());
        upload->close();
        device->executeCommandList(upload);
        return {};
    }

    void RayDenoiserNetwork::SetSize(uint32_t width, uint32_t height)
    {
        width = RoundUp(std::max(width, 16u), 16);
        height = RoundUp(std::max(height, 16u), 16);
        if (width == m_width && height == m_height && m_input)
            return;
        m_width = width;
        m_height = height;

        auto makeBuffer = [&](uint32_t level, uint32_t channels, const char* name, uint32_t bytes = 2) {
            nvrhi::BufferDesc desc;
            desc.byteSize = uint64_t(Pitch(level)) * Height(level) * channels * bytes;
            desc.canHaveRawViews = true;
            desc.canHaveUAVs = true;
            desc.debugName = name;
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.keepInitialState = true;
            return m_device->createBuffer(desc);
        };
        m_input = makeBuffer(0, m_file.inputPadded, "RayDenoiser input");
        m_outputs.clear();
        for (size_t l = 0; l < m_file.layers.size(); ++l)
        {
            const RayDenoiserLayer& layer = m_file.layers[l];
            m_outputs.push_back(makeBuffer(layer.level, layer.outPadded, layer.name.c_str(),
                                           l < m_out8.size() && m_out8[l] ? 1u : 2u));
        }

        m_sets.clear();
        for (size_t i = 0; i < m_file.layers.size(); ++i)
        {
            const RayDenoiserLayer& layer = m_file.layers[i];
            auto sourceOf = [&](int part) -> nvrhi::IBuffer* {
                const int s = layer.source[part];
                return s < 0 ? m_input.Get() : m_outputs[size_t(s)].Get();
            };
            nvrhi::IBuffer* source0 = sourceOf(0);
            nvrhi::IBuffer* source1 = layer.parts.size() > 1 ? sourceOf(1) : source0;
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(LayerConstants)),
                nvrhi::BindingSetItem::RawBuffer_SRV(0, source0),
                nvrhi::BindingSetItem::RawBuffer_SRV(1, source1),
                nvrhi::BindingSetItem::RawBuffer_SRV(2, m_weights, m_eightBit[i]
                    ? nvrhi::BufferRange(layer.weights8Offset, layer.weights8Bytes)
                    : nvrhi::BufferRange(layer.weightsOffset, layer.weightsBytes)),
                nvrhi::BindingSetItem::RawBuffer_SRV(3, m_weights, nvrhi::BufferRange(layer.biasesOffset, layer.biasesBytes)),
                nvrhi::BindingSetItem::RawBuffer_SRV(4, m_weights, m_eightBit[i]
                    ? nvrhi::BufferRange(layer.scalesOffset, layer.scalesBytes)
                    : nvrhi::BufferRange(layer.biasesOffset, layer.biasesBytes)),   // (unused by the half kernel)
                nvrhi::BindingSetItem::RawBuffer_UAV(0, m_outputs[i]),
            };
            m_sets.push_back(m_device->createBindingSet(set, m_layout));
        }
    }

    void RayDenoiserNetwork::Run(nvrhi::ICommandList* commandList, const std::vector<nvrhi::TimerQueryHandle>* layerTimers)
    {
        for (size_t i = 0; i < m_file.layers.size(); ++i)
        {
            const RayDenoiserLayer& layer = m_file.layers[i];
            auto modeOf = [](RayDenoiserPart::Mode m) {
                return m == RayDenoiserPart::Mode::Pool ? 1u : m == RayDenoiserPart::Mode::Up ? 2u : 0u;
            };
            auto pitchOf = [&](const RayDenoiserPart& p) {
                const uint32_t level = p.mode == RayDenoiserPart::Mode::Pool ? layer.level - 1
                                     : p.mode == RayDenoiserPart::Mode::Up   ? layer.level + 1
                                     : layer.level;
                return Pitch(level);
            };
            auto c = Zeroed<LayerConstants>();
            c.width = Width(layer.level);
            c.height = Height(layer.level);
            c.pitch = Pitch(layer.level);
            c.inChannels = layer.InPadded();
            c.inChannels0 = layer.parts[0].padded;
            c.mode0 = modeOf(layer.parts[0].mode);
            c.pitch0 = pitchOf(layer.parts[0]);
            c.mode1 = layer.parts.size() > 1 ? modeOf(layer.parts[1].mode) : 0;
            c.pitch1 = layer.parts.size() > 1 ? pitchOf(layer.parts[1]) : c.pitch0;
            c.outChannels = layer.outPadded;
            c.relu = layer.relu ? 1 : 0;
            c.inScale = layer.actTop / 127.f;   // (oidn_unet.py's QuantConv: its range / 127)
            c.inChannels8 = layer.in8;
            auto formatOf = [&](int part) -> std::pair<uint32_t, float> {
                if (size_t(part) >= layer.parts.size())
                    return { 0u, 0.f };
                const int source = layer.source[part];
                if (source < 0)   // (the input: bytes while SetInputBytes(true) is in force)
                    return m_inputBytes ? std::pair<uint32_t, float>{ 1u, m_inputStep } : std::pair<uint32_t, float>{ 0u, 0.f };
                if (!m_out8[size_t(source)])
                    return { 0u, 0.f };
                return { 1u, m_outStep[size_t(source)] };
            };
            std::tie(c.format0, c.step0) = formatOf(0);
            std::tie(c.format1, c.step1) = formatOf(1);
            c.outFormat = m_out8[i] ? 1 : 0;
            c.outStep = m_outStep[i];
            c.inScaleInv = c.inScale > 0.f ? 1.f / c.inScale : 0.f;
            c.outStepInv = c.outStep > 0.f ? 1.f / c.outStep : 0.f;

            // As many waves a group as the layer has output tiles of 16, up to 4, so none sits idle.
            const uint32_t tiles = layer.outPadded / 16;
            const int pick = tiles >= 4 ? 2 : tiles >= 2 ? 1 : 0;
            const uint32_t waves = 1u << pick;
            nvrhi::ComputeState state;
            state.pipeline = m_eightBit[i] ? m_pipelines8[pick] : m_pipelines[pick];
            state.bindings = { m_sets[i] };
            commandList->setComputeState(state);
            commandList->setPushConstants(&c, sizeof(c));
            const bool timed = layerTimers && i < layerTimers->size();
            if (timed)
                commandList->beginTimerQuery((*layerTimers)[i]);
            // (8-bit layers: m_rows8 rows x 8 / m_rows8 strips of 16 pixels a group; half: 2 rows x 4 strips.)
            const uint32_t rows = m_eightBit[i] ? m_rows8 : 2u, strip = 16u * (8u / rows);
            commandList->dispatch((c.width + strip - 1) / strip, (c.height + rows - 1) / rows, (tiles + waves - 1) / waves);
            if (timed)
                commandList->endTimerQuery((*layerTimers)[i]);
        }
    }
}

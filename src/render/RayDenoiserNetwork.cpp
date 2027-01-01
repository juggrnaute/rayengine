// RayEngine - RayDenoiser's network on the GPU: the weights file read and checked, the layers run.
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserNetwork.h"
#include "render/RayDenoiserElements.h"
#include "render/DeviceFeatures.h"
#include "render/VulkanLanes.h"
#include "render/Zeroed.h"

#include <donut/core/log.h>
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
        struct WatchConstants   // (Watch.hlsl's)
        {
            uint32_t width, height, pitch, channels;
            float top, halfStep;
            uint32_t format;
            float step;
        };
        constexpr uint32_t kWatchEvery = 60, kWatchReadAfter = 10;   // frames

        uint32_t RoundUp(uint32_t v, uint32_t m) { return (v + m - 1) / m * m; }
    }

    uint32_t RayDenoiserNetwork::Pitch(uint32_t level) const { return RoundUp(std::max(m_width >> level, 1u), 16); }

    const char* RayDenoiserNetwork::KernelName(Kernel kernel)
    {
        switch (kernel)
        {
        case Kernel::Rows8: return "faster, 8 rows x 16 channels";
        case Kernel::Rows4: return "faster, 4 rows x 16 channels";
        case Kernel::Rows8Wide: return "faster, 8 rows x 32 channels";
        case Kernel::PerLayer: return "the quickest for each layer";
        case Kernel::Rows8Registers: return "registers, 8 rows x 16 channels";
        case Kernel::Rows4Registers: return "registers, 4 rows x 16 channels";
        case Kernel::Rows8WideRegisters: return "registers, 8 rows x 32 channels";
        default: return "older";
        }
    }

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
        const Vulkan32Lanes lanes(device);   // (for every pipeline made here: the matrix tiles' lanes)
        if (!lanes.Ok())
            return "its shaders need 32 lanes a subgroup, which this Vulkan device can't be asked for";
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
        m_fastReady = m_registersReady = false;
        m_kernel = Kernel::Older;
        m_eightBit.assign(m_file.layers.size(), false);
        bool any8 = false;
        for (size_t l = 0; l < m_file.layers.size(); ++l)
        {
            // (Assigned on its own line: inside `any8 || (...)` it stopped being evaluated after the first 8-bit layer,
            // and only enc_conv0 ran in 8 bits: the laptop's first check, 2026-12-04, "16 layers (1 in 8 bits)".)
            m_eightBit[l] = eightBitK != 0 && m_file.layers[l].EightBit() &&
                            std::find(m_halfLayers.begin(), m_halfLayers.end(), m_file.layers[l].name) == m_halfLayers.end();
            any8 = any8 || m_eightBit[l];
        }
        for (const std::string& name : m_halfLayers)
            if (std::none_of(m_file.layers.begin(), m_file.layers.end(), [&](const RayDenoiserLayer& layer) { return layer.name == name; }))
                donut::log::warning("RayDenoiser: no layer named %s (--raydenoiser-half-layers)", name.c_str());
        m_watches.clear();
        m_watchPipeline = nullptr;
        m_watchPending = false;
        if (!m_watch.empty())
        {
            // (Each part of a watched 8-bit layer that reads another layer; "all": every such layer.)
            bool known = m_watch == "all", inputWatched = false;
            for (size_t l = 0; l < m_file.layers.size(); ++l)
            {
                if (m_watch != "all" && m_file.layers[l].name != m_watch)
                    continue;
                known = true;
                // (The network's input, source -1, once: at its first reader, whose range the input's bytes are in.)
                for (size_t p = 0; m_eightBit[l] && p < m_file.layers[l].parts.size(); ++p)
                    if (m_file.layers[l].source[p] >= 0 || !inputWatched)
                    {
                        inputWatched = inputWatched || m_file.layers[l].source[p] < 0;
                        m_watches.push_back({ int(l), int(p), m_file.layers[l].source[p], nullptr, nullptr, nullptr });
                    }
            }
            if (!known || m_watches.empty())
                donut::log::warning("--raydenoiser-watch: %s isn't an 8-bit layer reading another layer (or \"all\")",
                                    m_watch.c_str());
            if (!m_watches.empty())
            {
                nvrhi::BindingLayoutDesc watchLayout;
                watchLayout.visibility = nvrhi::ShaderType::Compute;
                watchLayout.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(WatchConstants)),
                                         nvrhi::BindingLayoutItem::RawBuffer_SRV(0), nvrhi::BindingLayoutItem::RawBuffer_UAV(0) };
                m_watchLayout = device->createBindingLayout(watchLayout);
                nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Watch.hlsl", "main", nullptr,
                                                                  nvrhi::ShaderType::Compute);
                nvrhi::ComputePipelineDesc pipeline;
                pipeline.CS = shader;
                pipeline.bindingLayouts = { m_watchLayout };
                m_watchPipeline = shader ? device->createComputePipeline(pipeline) : nullptr;
                if (!m_watchPipeline)
                {
                    donut::log::warning("--raydenoiser-watch: its shader isn't there (raydenoiser/Watch.hlsl)");
                    m_watches.clear();
                }
                for (Watch& watch : m_watches)
                {
                    const uint64_t bytes = uint64_t(WatchChannels(watch.source)) * 16;
                    nvrhi::BufferDesc counts;
                    counts.byteSize = bytes;
                    counts.canHaveRawViews = true;
                    counts.canHaveUAVs = true;
                    counts.debugName = "RayDenoiser watch";
                    counts.initialState = nvrhi::ResourceStates::UnorderedAccess;
                    counts.keepInitialState = true;
                    watch.counts = device->createBuffer(counts);
                    nvrhi::BufferDesc back;
                    back.byteSize = bytes;
                    back.cpuAccess = nvrhi::CpuAccessMode::Read;
                    back.debugName = "RayDenoiser watch readback";
                    watch.back = device->createBuffer(back);
                }
                nvrhi::BufferDesc exposure;
                exposure.byteSize = 32;
                exposure.cpuAccess = nvrhi::CpuAccessMode::Read;
                exposure.debugName = "RayDenoiser watch exposure";
                m_watchExposureBack = device->createBuffer(exposure);
            }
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
            // (Watched: its first source stays in half precision, the values before rounding.)
            for (const Watch& watch : m_watches)
                if (watch.source == int(l))
                    all8 = false;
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
        // An 8-bit layer of two parts whose second is the network's input, after the input's first reader (whose step
        // the input's bytes are stored at): its 8-bit weights made again with the two steps' ratio folded in, kept
        // after the file's own (used while the input is in bytes: Run).
        m_split.assign(m_file.layers.size(), false);
        m_foldWeights.assign(m_file.layers.size(), 0);
        m_foldScales.assign(m_file.layers.size(), 0);
        for (size_t l = 0; l < m_file.layers.size(); ++l)
        {
            const RayDenoiserLayer& layer = m_file.layers[l];
            if (!(m_splitInput && m_eightBit[l] && m_inputStep > 0.f && layer.parts.size() == 2 && layer.source[1] < 0 &&
                  layer.source[0] >= 0 && layer.actTop / 127.f != m_inputStep))
                continue;
            std::vector<int8_t> weights8;
            std::vector<float> scales;
            if (!FoldInputStep(m_file, l, m_inputStep, weights8, scales))
                continue;
            auto append = [&](const void* bytes, size_t size) {
                m_file.data.resize((m_file.data.size() + 15) / 16 * 16);
                const uint64_t at = m_file.data.size();
                m_file.data.insert(m_file.data.end(), static_cast<const uint8_t*>(bytes),
                                   static_cast<const uint8_t*>(bytes) + size);
                return at;
            };
            m_foldWeights[l] = append(weights8.data(), weights8.size());
            m_foldScales[l] = append(scales.data(), scales.size() * sizeof(float));
            m_split[l] = true;
        }
        {
            // (Each layer, its picture's size and whether it runs in 8 bits: the names --raydenoiser-half-layers takes.)
            std::string list;
            for (size_t l = 0; l < m_file.layers.size(); ++l)
                list += (l ? ", " : "") + m_file.layers[l].name + " (1/" + std::to_string(1u << m_file.layers[l].level) +
                        (m_split[l] ? ", 8-bit, the input at its own step)" : m_eightBit[l] ? ", 8-bit)" : ", half)");
            donut::log::info("RayDenoiser's layers: %s", list.c_str());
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
            // (The faster kernel's shapes. Without them the network still runs, on the kernel above.)
            // (Then the same shapes reading their sums from the registers, if the card holds them in the order these expect.)
            auto makeShape = [&](int shape) {
                const int of = shape % 3;   // (8 rows x 16 channels a wave, 4 x 16, 8 x 32)
                for (int i = 0; i < (of == 2 ? 2 : 3); ++i)
                {
                    const std::vector<donut::engine::ShaderMacro> defines = { { "WAVES", std::to_string(1 << i) },
                                                                              { "TILE_K", std::to_string(eightBitK) },
                                                                              { "ROWS", of == 1 ? "4" : "8" },
                                                                              { "OUTS", of == 2 ? "2" : "1" },
                                                                              { "REGISTERS", shape >= 3 ? "1" : "0" } };
                    nvrhi::ComputePipelineDesc pipeline;
                    pipeline.CS = shaders.CreateShader("raydenoiser/Conv3x3_8Fast.hlsl", "main", &defines, nvrhi::ShaderType::Compute);
                    pipeline.bindingLayouts = { m_layout };
                    m_pipelinesFast[shape][i] = pipeline.CS ? device->createComputePipeline(pipeline) : nullptr;
                    if (!m_pipelinesFast[shape][i])
                        return false;
                }
                return true;
            };
            m_fastReady = makeShape(0) && makeShape(1) && makeShape(2);
            if (m_fastReady)
            {
                std::string why = ReadElements(shaders);
                if (why.empty() && !(makeShape(3) && makeShape(4) && makeShape(5)))
                    why = "their shaders wouldn't load or make a pipeline";
                m_registersReady = why.empty();
                if (!why.empty())
                    donut::log::info("RayDenoiser: the kernels that read their sums from the registers are off: %s", why.c_str());
            }
            if (m_fastReady)
                m_kernel = Kernel::PerLayer;
            else
                donut::log::warning("RayDenoiser: the faster kernel wouldn't load or make a pipeline (Conv3x3_8Fast.hlsl); the older one runs");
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

    std::string RayDenoiserNetwork::ReadElements(donut::engine::ShaderFactory& shaders)
    {
        if (m_device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN && !VulkanSwapsQuads(m_device))
            return "this Vulkan driver can't swap values between neighbouring threads (subgroup quads in compute shaders)";
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.bindings = { nvrhi::BindingLayoutItem::RawBuffer_UAV(0) };
        nvrhi::BindingLayoutHandle layout = m_device->createBindingLayout(layoutDesc);
        nvrhi::ComputePipelineDesc pipelineDesc;
        pipelineDesc.CS = shaders.CreateShader("raydenoiser/Elements.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        pipelineDesc.bindingLayouts = { layout };
        nvrhi::ComputePipelineHandle pipeline = pipelineDesc.CS ? m_device->createComputePipeline(pipelineDesc) : nullptr;
        if (!pipeline)
            return "the shader that asks wouldn't load or make a pipeline (Elements.hlsl)";
        std::vector<uint32_t> answers(size_t(kRayDenoiserElementThreads) * kRayDenoiserElementAnswers, 0xffffffffu);
        nvrhi::BufferDesc desc;
        desc.byteSize = answers.size() * sizeof(uint32_t);
        desc.canHaveRawViews = true;
        desc.canHaveUAVs = true;
        desc.debugName = "RayDenoiser elements";
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
        desc.keepInitialState = true;
        nvrhi::BufferHandle buffer = m_device->createBuffer(desc);
        nvrhi::BufferDesc backDesc;
        backDesc.byteSize = desc.byteSize;
        backDesc.cpuAccess = nvrhi::CpuAccessMode::Read;
        backDesc.debugName = "RayDenoiser elements readback";
        backDesc.initialState = nvrhi::ResourceStates::CopyDest;
        backDesc.keepInitialState = true;
        nvrhi::BufferHandle back = m_device->createBuffer(backDesc);
        nvrhi::BindingSetDesc setDesc;
        setDesc.bindings = { nvrhi::BindingSetItem::RawBuffer_UAV(0, buffer) };
        nvrhi::BindingSetHandle set = m_device->createBindingSet(setDesc, layout);
        nvrhi::CommandListHandle list = m_device->createCommandList();
        list->open();
        list->writeBuffer(buffer, answers.data(), desc.byteSize);   // (a thread that never answers fits nothing)
        nvrhi::ComputeState state;
        state.pipeline = pipeline;
        state.bindings = { set };
        list->setComputeState(state);
        list->dispatch(1, 1, 1);
        list->copyBuffer(back, 0, buffer, 0, desc.byteSize);
        list->close();
        m_device->executeCommandList(list);
        m_device->waitForIdle();
        const void* mapped = m_device->mapBuffer(back, nvrhi::CpuAccessMode::Read);
        if (!mapped)
            return "its answer couldn't be read back";
        std::memcpy(answers.data(), mapped, desc.byteSize);
        m_device->unmapBuffer(back);
        if (RayDenoiserElementsFit(answers))
            return {};
        // (In the log, so the kernels can be fitted to it: a wave's threads, each its elements as row.column and its neighbour.)
        for (uint32_t thread = 0; thread < 32; thread += 2)
            donut::log::info("RayDenoiser elements: %s   %s", DescribeRayDenoiserElements(answers, thread).c_str(),
                             DescribeRayDenoiserElements(answers, thread + 1).c_str());
        return "this card holds a tile's sums in another order (above)";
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
        m_setsFold.assign(m_file.layers.size(), nullptr);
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
            if (m_split[i])
            {
                // (The same with the folded weights and their scales: Run's choice while the input is in bytes.)
                set.bindings[3] = nvrhi::BindingSetItem::RawBuffer_SRV(2, m_weights,
                                                                       nvrhi::BufferRange(m_foldWeights[i], layer.weights8Bytes));
                set.bindings[5] = nvrhi::BindingSetItem::RawBuffer_SRV(4, m_weights,
                                                                       nvrhi::BufferRange(m_foldScales[i], layer.scalesBytes));
                m_setsFold[i] = m_device->createBindingSet(set, m_layout);
            }
        }
        m_watchPending = false;
        for (Watch& watch : m_watches)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = { nvrhi::BindingSetItem::PushConstants(0, sizeof(WatchConstants)),
                             nvrhi::BindingSetItem::RawBuffer_SRV(0, watch.source < 0 ? m_input : m_outputs[size_t(watch.source)]),
                             nvrhi::BindingSetItem::RawBuffer_UAV(0, watch.counts) };
            watch.set = m_device->createBindingSet(set, m_watchLayout);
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
            // (Folded: the input's bytes read as they are, the layer's weights holding the two steps' ratio. The
            // kernel takes bytes as stored where their step is the layer's own, so it is told so.)
            const bool folded = m_split[i] && m_inputBytes && c.format1 == 1;
            if (folded)
                c.step1 = c.inScale;
            c.outFormat = m_out8[i] ? 1 : 0;
            c.outStep = m_outStep[i];
            c.inScaleInv = c.inScale > 0.f ? 1.f / c.inScale : 0.f;
            c.outStepInv = c.outStep > 0.f ? 1.f / c.outStep : 0.f;

            // As many waves a group as the layer has output tiles of 16, up to 4, so none sits idle.
            const uint32_t tiles = layer.outPadded / 16;
            // (The faster kernel's wide shape makes two of them a wave.)
            const Kernel kernel = m_eightBit[i] ? LayerKernel(m_kernel, layer.outPadded, c.width * c.height, m_registersReady) : Kernel::Older;
            const bool fast = kernel != Kernel::Older;
            const uint32_t shape = fast ? uint32_t(kernel) - uint32_t(Kernel::Rows8) : 0u;
            const uint32_t outs = shape % 3 == 2 ? 2u : 1u;
            const int pick = tiles / outs >= 4 && outs == 1 ? 2 : tiles / outs >= 2 ? 1 : 0;
            const uint32_t waves = (1u << pick) * outs;
            nvrhi::ComputeState state;
            state.pipeline = fast ? m_pipelinesFast[shape][pick] : m_eightBit[i] ? m_pipelines8[pick] : m_pipelines[pick];
            state.bindings = { folded ? m_setsFold[i] : m_sets[i] };
            commandList->setComputeState(state);
            commandList->setPushConstants(&c, sizeof(c));
            const bool timed = layerTimers && i < layerTimers->size();
            if (timed)
                commandList->beginTimerQuery((*layerTimers)[i]);
            // (8-bit layers: m_rows8 rows x 8 / m_rows8 strips of 16 pixels a group; half: 2 rows x 4 strips.)
            // (The faster one: its shape's rows x 16 pixels.)
            const uint32_t rows = fast ? (shape % 3 == 1 ? 4u : 8u) : m_eightBit[i] ? m_rows8 : 2u, strip = fast ? 16u : 16u * (8u / rows);
            commandList->dispatch((c.width + strip - 1) / strip, (c.height + rows - 1) / rows, (tiles + waves - 1) / waves);
            if (timed)
                commandList->endTimerQuery((*layerTimers)[i]);
        }
        if (!m_watches.empty())
            RunWatch(commandList);
    }

    uint32_t RayDenoiserNetwork::WatchChannels(int source) const
    {
        return source < 0 ? m_file.inputPadded : m_file.layers[size_t(source)].outPadded;
    }

    void RayDenoiserNetwork::RunWatch(nvrhi::ICommandList* commandList)
    {
        const uint32_t frame = m_watchFrame++ % kWatchEvery;
        if (frame == kWatchReadAfter && m_watchPending)
        {
            // (Counted ten frames ago: long done.)
            if (m_watchExposureRead)
                if (const void* mapped = m_device->mapBuffer(m_watchExposureBack, nvrhi::CpuAccessMode::Read))
                {
                    float e[5];   // (Frame.hlsl's Exposure: the steadied brightness, the scale, last frame's; the median, the mean)
                    std::memcpy(e, mapped, sizeof(e));
                    m_device->unmapBuffer(m_watchExposureBack);
                    donut::log::info("RayDenoiser watch: exposure: the blocks' median %.5g, their mean %.5g (the median %.3f of "
                                     "the mean); brightness used %.5g, scale %.4g",
                                     e[3], e[4], e[4] > 0.f ? e[3] / e[4] : 0.f, e[0], e[1]);
                }
            for (const Watch& watch : m_watches)
            {
                const RayDenoiserLayer& layer = m_file.layers[size_t(watch.layer)];
                const uint32_t level = watch.source < 0 ? 0u : m_file.layers[size_t(watch.source)].level;
                if (const void* mapped = m_device->mapBuffer(watch.back, nvrhi::CpuAccessMode::Read))
                {
                    std::vector<uint32_t> counts(size_t(WatchChannels(watch.source)) * 4);
                    std::memcpy(counts.data(), mapped, counts.size() * 4);
                    m_device->unmapBuffer(watch.back);
                    const std::string from = watch.source < 0
                        ? std::string(m_inputBytes ? "the input, as stored in 8 bits" : "the input")
                        : m_file.layers[size_t(watch.source)].name;
                    donut::log::info("%s", DescribeRayDenoiserWatch(
                        layer.name + " (from " + from + ")", layer.actTop, counts.data(),
                        watch.source < 0 ? m_file.inputChannels : m_file.layers[size_t(watch.source)].out,
                        uint64_t(Width(level)) * Height(level), watch.source < 0 ? 12u : 0u).c_str());
                }
            }
            m_watchPending = false;
        }
        if (frame != 0)
            return;
        m_watchExposureRead = m_watchExposure != nullptr;
        if (m_watchExposure)
            commandList->copyBuffer(m_watchExposureBack, 0, m_watchExposure, 0, 20);
        for (const Watch& watch : m_watches)
        {
            if (!watch.set)
                continue;
            const RayDenoiserLayer& layer = m_file.layers[size_t(watch.layer)];
            const uint32_t level = watch.source < 0 ? 0u : m_file.layers[size_t(watch.source)].level;
            const uint32_t channels = WatchChannels(watch.source);
            WatchConstants c{};
            c.width = Width(level);
            c.height = Height(level);
            c.pitch = Pitch(level);
            c.channels = channels;
            c.top = layer.actTop;
            c.halfStep = layer.actTop / 127.f / 2.f;
            c.format = watch.source < 0 && m_inputBytes ? 1u : 0u;
            c.step = m_inputStep;
            commandList->clearBufferUInt(watch.counts, 0);
            nvrhi::ComputeState state;
            state.pipeline = m_watchPipeline;
            state.bindings = { watch.set };
            commandList->setComputeState(state);
            commandList->setPushConstants(&c, sizeof(c));
            commandList->dispatch((c.width + 15) / 16, (c.height + 15) / 16, (channels + 31) / 32);
            commandList->copyBuffer(watch.back, 0, watch.counts, 0, uint64_t(channels) * 16);
            m_watchPending = true;
        }
    }
}

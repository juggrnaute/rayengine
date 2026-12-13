// RayEngine - the simulated ocean on the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/OceanPass.h"
#include "stats/GpuMemoryTally.h"

#include "stats/Profiler.h"

#include <donut/engine/ShaderFactory.h>

#include <algorithm>
#include <cmath>

namespace ray
{
    namespace
    {
        struct PassConstants
        {
            float size;
            float cycle;
            float choppiness;
            uint32_t pad;
        };
    }

    OceanPass::OceanPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PassConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(2),
            nvrhi::BindingLayoutItem::Texture_UAV(3),
        };
        m_layout = m_device->createBindingLayout(layout);
        nvrhi::BindingLayoutDesc startLayout;
        startLayout.visibility = nvrhi::ShaderType::Compute;
        startLayout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::OceanSpectrumParameters)),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(2),
        };
        m_startLayout = m_device->createBindingLayout(startLayout);

        nvrhi::TextureDesc desc;
        desc.width = OCEAN_N;
        desc.height = OCEAN_N;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        for (int c = 0; c < OCEAN_CASCADES; ++c)
        {
            desc.isUAV = true;   // (made on the GPU: OceanStart.hlsl)
            desc.format = nvrhi::Format::RGBA32_FLOAT;
            desc.mipLevels = 1;
            desc.debugName = "OceanStartingWaves";
            m_startWaves[c] = m_device->createTexture(desc);
            desc.debugName = "OceanPacked";
            m_packed0[c] = m_device->createTexture(desc);
            m_packed1[c] = m_device->createTexture(desc);
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.mipLevels = kLevels;
            for (int set = 0; set < 2; ++set)
            {
                desc.debugName = "OceanDisplacement";
                m_displacement[set][c] = m_device->createTexture(desc);
                desc.debugName = "OceanSlopes";
                m_slopes[set][c] = m_device->createTexture(desc);
            }
        }
        {
            nvrhi::TextureDesc small;
            small.width = kLevels + 1;   // (the glitter table's last column: the measured sea's slopes)
            small.height = OCEAN_N;
            small.format = nvrhi::Format::RGBA32_FLOAT;
            small.isUAV = true;
            small.initialState = nvrhi::ResourceStates::ShaderResource;
            small.keepInitialState = true;
            small.debugName = "OceanSlopeRowSums";
            m_slopeRowSums = m_device->createTexture(small);
            small.height = OCEAN_CASCADES;
            small.debugName = "OceanGlitterTable";
            m_table = m_device->createTexture(small);
            for (int c = 0; c < OCEAN_CASCADES; ++c)
            {
                nvrhi::BindingSetDesc start;
                start.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::OceanSpectrumParameters)),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_startWaves[c]),
                    nvrhi::BindingSetItem::Texture_UAV(1, m_slopeRowSums),
                    nvrhi::BindingSetItem::Texture_UAV(2, m_table),
                };
                m_startSets[c] = m_device->createBindingSet(start, m_startLayout);
            }
        }
        for (int set = 0; set < 2; ++set)
            for (int c = 0; c < OCEAN_CASCADES; ++c)
            {
                const nvrhi::TextureSubresourceSet top(0, 1, 0, 1);
                nvrhi::BindingSetDesc main;
                main.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                    nvrhi::BindingSetItem::Texture_SRV(0, m_startWaves[c]),
                    nvrhi::BindingSetItem::Texture_SRV(1, m_startWaves[c]),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_packed0[c]),
                    nvrhi::BindingSetItem::Texture_UAV(1, m_packed1[c]),
                    nvrhi::BindingSetItem::Texture_UAV(2, m_displacement[set][c], nvrhi::Format::UNKNOWN, top),
                    nvrhi::BindingSetItem::Texture_UAV(3, m_slopes[set][c], nvrhi::Format::UNKNOWN, top),
                };
                m_mainSets[set][c] = m_device->createBindingSet(main, m_layout);
                for (uint32_t level = 1; level < kLevels; ++level)
                {
                    const nvrhi::TextureSubresourceSet above(level - 1, 1, 0, 1), here(level, 1, 0, 1);
                    nvrhi::BindingSetDesc down;
                    down.bindings = {
                        nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                        nvrhi::BindingSetItem::Texture_SRV(0, m_displacement[set][c], nvrhi::Format::UNKNOWN, above),
                        nvrhi::BindingSetItem::Texture_SRV(1, m_slopes[set][c], nvrhi::Format::UNKNOWN, above),
                        nvrhi::BindingSetItem::Texture_UAV(0, m_packed0[c]),
                        nvrhi::BindingSetItem::Texture_UAV(1, m_packed1[c]),
                        nvrhi::BindingSetItem::Texture_UAV(2, m_displacement[set][c], nvrhi::Format::UNKNOWN, here),
                        nvrhi::BindingSetItem::Texture_UAV(3, m_slopes[set][c], nvrhi::Format::UNKNOWN, here),
                    };
                    m_levelSets[set][c][level] = m_device->createBindingSet(down, m_layout);
                }
            }
    }

    bool OceanPass::CreatePipelines()
    {
        auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/Ocean.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            return m_device->createComputePipeline(desc);
        };
        m_evolve = create("Evolve");
        m_rows = create("FftRows");
        m_columns = create("FftColumns");
        m_assemble = create("Assemble");
        m_downsample = create("Downsample");
        auto createStart = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/OceanStart.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_startLayout };
            return m_device->createComputePipeline(desc);
        };
        m_start = createStart("Start");
        m_slopeRows = createStart("SlopeRows");
        m_slopeTable = createStart("SlopeTable");
        return m_evolve && m_rows && m_columns && m_assemble && m_downsample && m_start && m_slopeRows && m_slopeTable;
    }

    void OceanPass::SetSpectrum(const std::array<shader::OceanSpectrumParameters, OCEAN_CASCADES>& spectrum, bool continuous)
    {
        m_spectrum = spectrum;
        m_spectrumChanged = true;
        if (!m_hasWaves || !continuous)
            ForgetHistory();   // (the first sea, or another one: nothing before it to move from)
        m_hasWaves = true;
    }

    void OceanPass::Update(nvrhi::ICommandList* commandList, double time, float choppiness, Profiler* profiler)
    {
        if (!m_hasWaves || !m_evolve || !m_rows || !m_columns || !m_assemble || !m_downsample)
            return;
        GpuScope timing(profiler, commandList, "Ocean waves");
        // New starting waves and the glitter table, when the spectrum changed (every frame while the
        // wind changes: all of it in parallel, to keep it small; its time is in this row).
        if (m_spectrumChanged && m_start && m_slopeRows && m_slopeTable)
        {
            for (int c = 0; c < OCEAN_CASCADES; ++c)
            {
                auto run = [&](nvrhi::IComputePipeline* pipeline, uint32_t x, uint32_t y) {
                    nvrhi::ComputeState state;
                    state.pipeline = pipeline;
                    state.bindings = { m_startSets[c] };
                    commandList->setComputeState(state);
                    commandList->setPushConstants(&m_spectrum[c], sizeof(m_spectrum[c]));
                    commandList->dispatch(x, y);
                };
                // (The row sums are written then read through the same bindings: a barrier between,
                // and before the next cascade writes them again.)
                auto waitForRows = [&] {
                    commandList->setTextureState(m_slopeRowSums, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
                    commandList->commitBarriers();
                };
                run(m_start, OCEAN_N / 16, OCEAN_N / 16);
                run(m_slopeRows, OCEAN_N, 1);
                waitForRows();
                run(m_slopeTable, 1, 1);
                waitForRows();
            }
            // (The table is read through the bindless table, which nvrhi doesn't track.)
            commandList->setTextureState(m_table, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            commandList->commitBarriers();
            m_spectrumChanged = false;
        }
        const int set = m_next;
        // (In double: a float's seconds lose their fine part after hours in the editor.)
        const float cycle = float(std::fmod(std::max(time, 0.0), double(OCEAN_REPEAT)) / double(OCEAN_REPEAT));
        for (int c = 0; c < OCEAN_CASCADES; ++c)
        {
            PassConstants constants = { shader::OceanCascadeSize(c), cycle, choppiness, 0u };
            auto run = [&](nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* bindings, uint32_t x, uint32_t y) {
                nvrhi::ComputeState state;
                state.pipeline = pipeline;
                state.bindings = { bindings };
                commandList->setComputeState(state);
                commandList->setPushConstants(&constants, sizeof(constants));
                commandList->dispatch(x, y);
            };
            // Each step reads what the one before wrote. nvrhi places the barrier that waits for it
            // only when the bindings change, and these four share theirs, so without these the steps
            // ran over each other on the GPU: waves a fraction of their size, different every frame
            // (2026-10-21; each step alone matched the CPU).
            auto waitForWrites = [&] {
                commandList->setTextureState(m_packed0[c], nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
                commandList->setTextureState(m_packed1[c], nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
                commandList->commitBarriers();
            };
            run(m_evolve, m_mainSets[set][c], OCEAN_N / 16, OCEAN_N / 16);
            waitForWrites();
            run(m_rows, m_mainSets[set][c], OCEAN_N, 1);
            waitForWrites();
            run(m_columns, m_mainSets[set][c], OCEAN_N, 1);
            waitForWrites();
            run(m_assemble, m_mainSets[set][c], OCEAN_N / 16, OCEAN_N / 16);
            for (uint32_t level = 1; level < kLevels; ++level)
            {
                const uint32_t size = std::max(uint32_t(OCEAN_N) >> level, 1u);
                run(m_downsample, m_levelSets[set][c][level], (size + 7) / 8, (size + 7) / 8);
            }
            // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
            commandList->setTextureState(m_displacement[set][c], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            commandList->setTextureState(m_slopes[set][c], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        }
        commandList->commitBarriers();
        m_written[set] = true;
        m_next = 1 - set;
    }

    void OceanPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kWater, m_startWaves, m_packed0, m_packed1, m_slopeRowSums, m_table, m_displacement, m_slopes);
    }
}

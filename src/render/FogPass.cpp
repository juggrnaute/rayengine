// RayEngine - the froxel fog.
// Copyright (c) 2026 RayEngine contributors.

#include "render/FogPass.h"
#include "stats/GpuMemoryTally.h"
#include "render/Zeroed.h"
#include "VolumeBoxes.h"
#include "particles/Particles.h"

#include <utility>
#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cstddef>
#include <cstring>

using namespace donut::math;

namespace ray
{
    // The constants as the shaders see them (dxc's layout, checked with -Fc).
    static_assert(sizeof(shader::FogPassConstants) == 240 + sizeof(shader::SunConstants) + 64);   // (+16: the spray; +16: the sky light, 2026-10-24; +32: the smoke's volume, P3)
    static_assert(offsetof(shader::FogPassConstants, samples) == 224);
    static_assert(sizeof(shader::FogSpike) == 64);

    // How much of each frame goes into the running result: about the last 16 frames count, so a
    // moving light's shaft follows in a fraction of a second while the few rays per cell per frame
    // average out. (RTX Volumetrics keeps longer histories; to tune in step F4.)
    static constexpr float kTemporalAlpha = 0.06f;
    // Samples per cell per frame come from Height Fog's Rays per Cell (Medium: 4; 2026-10-13:
    // one per cell was blotchy and noisy, at 0.05 ms there was room for more).
    // Lights tried per sample before one is shadow-tested (resampling: one kept by what it would
    // bring). Close to a light, which point of it a sample gets matters a lot, and 4 left the fog
    // there flickering (2026-10-13, both lights). Measured in fogsim, close to the panel at
    // High: average flicker 0.116 with 4, 0.096 with 8, 0.085 with 16 (worst pixels 0.64, 0.38,
    // 0.30). Candidates cost no rays, only a light lookup each.
    static constexpr uint32_t kCandidates = 8;

    FogPass::FogPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device), m_shaderFactory(std::move(shaderFactory)), m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BindingLayoutDesc light;
        light.visibility = nvrhi::ShaderType::Compute;
        light.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4),
            nvrhi::BindingLayoutItem::Texture_SRV(7),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(4),
            // The scene, for Cutout surfaces (SceneAccess.hlsli, moved to these registers).
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(10),
            nvrhi::BindingLayoutItem::Sampler(1),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            // The spray (R5): cells holding it are lit.
            nvrhi::BindingLayoutItem::Texture_SRV(11),
            nvrhi::BindingLayoutItem::Texture_SRV(12),   // the sky (FogLight's SampleSky)
            nvrhi::BindingLayoutItem::Texture_SRV(13),   // the cells lit particles are in (P2a)
            nvrhi::BindingLayoutItem::Texture_SRV(16),  // the smoke's volume (P3)
            nvrhi::BindingLayoutItem::Texture_SRV(19),   // the Fog's own Shader's shape (decision 0025)
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(21),   // the Volumes: their boxes and their texture
            nvrhi::BindingLayoutItem::Texture_SRV(22),
            nvrhi::BindingLayoutItem::Sampler(0),
        };
        m_lightLayout = m_device->createBindingLayout(light);
        // The Fog's own Shader (decision 0025): its settings and textures the scene's.
        nvrhi::BindingLayoutDesc volume;
        volume.visibility = nvrhi::ShaderType::Compute;
        volume.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(7),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Sampler(1),
            nvrhi::BindingLayoutItem::Texture_UAV(10),
            nvrhi::BindingLayoutItem::Texture_UAV(11),
        };
        m_volumeLayout = m_device->createBindingLayout(volume);
        nvrhi::BindingLayoutDesc smoke;
        smoke.visibility = nvrhi::ShaderType::Compute;
        smoke.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(14),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(15),
            nvrhi::BindingLayoutItem::RawBuffer_UAV(7),
            nvrhi::BindingLayoutItem::Texture_UAV(8),
            nvrhi::BindingLayoutItem::RawBuffer_UAV(9),
        };
        m_smokeLayout = m_device->createBindingLayout(smoke);
        nvrhi::BindingLayoutDesc particles;
        particles.visibility = nvrhi::ShaderType::Compute;
        particles.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(14),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(15),
            nvrhi::BindingLayoutItem::Texture_UAV(6),
        };
        m_particleLayout = m_device->createBindingLayout(particles);
        nvrhi::BindingLayoutDesc tileDepth;
        tileDepth.visibility = nvrhi::ShaderType::Compute;
        tileDepth.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(7),   // (the second step's: the first step's columns)
            nvrhi::BindingLayoutItem::Texture_SRV(8),
            nvrhi::BindingLayoutItem::Texture_UAV(5),
        };
        m_tileDepthLayout = m_device->createBindingLayout(tileDepth);
        nvrhi::BindingLayoutDesc accumulate;
        accumulate.visibility = nvrhi::ShaderType::Compute;
        accumulate.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(2),
            nvrhi::BindingLayoutItem::Texture_SRV(3),
            nvrhi::BindingLayoutItem::Texture_SRV(5),
            nvrhi::BindingLayoutItem::Texture_SRV(6),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(4),
        };
        m_accumulateLayout = m_device->createBindingLayout(accumulate);
        nvrhi::BindingLayoutDesc integrate;
        integrate.visibility = nvrhi::ShaderType::Compute;
        integrate.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(3),
            nvrhi::BindingLayoutItem::Texture_SRV(6),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2),
            // The spray (R5): added to the fog along each column.
            nvrhi::BindingLayoutItem::Texture_SRV(11),
            nvrhi::BindingLayoutItem::Texture_SRV(16),   // the smoke's volume (P3): the same
            // The sky's average and lean: the sky's light, worked out per column (fog/FogSky.hlsli).
            nvrhi::BindingLayoutItem::Texture_SRV(19),   // (the Fog's own Shader's: decision 0025)
            nvrhi::BindingLayoutItem::Texture_SRV(20),
            nvrhi::BindingLayoutItem::Texture_SRV(18),
            nvrhi::BindingLayoutItem::Sampler(0),
        };
        m_integrateLayout = m_device->createBindingLayout(integrate);
        nvrhi::BindingLayoutDesc reduce;
        reduce.visibility = nvrhi::ShaderType::Compute;
        reduce.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(3),
        };
        m_reduceLayout = m_device->createBindingLayout(reduce);

        nvrhi::BufferDesc result;
        result.byteSize = sizeof(shader::FogSpike);
        result.structStride = sizeof(shader::FogSpike);
        result.canHaveUAVs = true;
        result.initialState = nvrhi::ResourceStates::UnorderedAccess;
        result.keepInitialState = true;
        result.debugName = "FogSpikeResult";
        m_spikeResult = m_device->createBuffer(result);
        nvrhi::BufferDesc readback;
        readback.byteSize = sizeof(shader::FogSpike);
        readback.cpuAccess = nvrhi::CpuAccessMode::Read;
        readback.initialState = nvrhi::ResourceStates::CopyDest;
        readback.keepInitialState = true;
        readback.debugName = "FogSpikeReadback";
        m_spikeReadback = m_device->createBuffer(readback);
        m_spikeDone = m_device->createEventQuery();
        m_constants = m_device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::FogPassConstants), "FogConstants", 16));

        nvrhi::SamplerDesc sampler;
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        sampler.setAllFilters(true);
        m_sampler = m_device->createSampler(sampler);

        // No spray until SetSpray gives its grid: an empty one bound in its place.
        nvrhi::TextureDesc none;
        none.dimension = nvrhi::TextureDimension::Texture3D;
        none.width = none.height = none.depth = 1;
        none.format = nvrhi::Format::R16_FLOAT;
        none.initialState = nvrhi::ResourceStates::ShaderResource;
        none.keepInitialState = true;
        none.debugName = "NoSpray";
        m_noSpray = m_device->createTexture(none);
        // No sky given: a 1 x 1 one bound in its place (never read: skyLight is then 0).
        nvrhi::TextureDesc noSky;
        noSky.width = noSky.height = 1;
        noSky.format = nvrhi::Format::RGBA16_FLOAT;
        noSky.initialState = nvrhi::ResourceStates::ShaderResource;
        noSky.keepInitialState = true;
        noSky.debugName = "FogNoSky";
        m_noSky = m_device->createTexture(noSky);
        // No smoke yet: an empty volume bound in its place (never read: smokeOn is then 0).
        nvrhi::TextureDesc noSmoke;
        noSmoke.dimension = nvrhi::TextureDimension::Texture3D;
        noSmoke.width = noSmoke.height = noSmoke.depth = 1;
        noSmoke.format = nvrhi::Format::RGBA16_FLOAT;
        noSmoke.initialState = nvrhi::ResourceStates::ShaderResource;
        noSmoke.keepInitialState = true;
        noSmoke.debugName = "FogNoSmoke";
        m_noSmoke = m_device->createTexture(noSmoke);
        nvrhi::BufferDesc noVolumes;
        noVolumes.byteSize = sizeof(shader::VolumeBox);
        noVolumes.structStride = sizeof(shader::VolumeBox);
        noVolumes.initialState = nvrhi::ResourceStates::ShaderResource;
        noVolumes.keepInitialState = true;
        noVolumes.debugName = "FogNoVolumes";
        m_noVolumeBoxes = m_device->createBuffer(noVolumes);
    }

    void FogPass::SetSpray(nvrhi::ITexture* spray)
    {
        m_spray = spray;
        m_lightSet = nullptr;   // (made again with it)
    }

    bool FogPass::CreatePipelines()
    {
        auto create = [&](const char* path, nvrhi::IBindingLayout* layout, const char* entry = "main") -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader(path, entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { layout };
            if (layout == m_lightLayout || layout == m_volumeLayout)
                desc.bindingLayouts.push_back(m_bindlessLayout);   // (the scene's buffers and textures)
            return m_device->createComputePipeline(desc);
        };
        m_lightPipeline = create("rayengine/fog/FogLight.hlsl", m_lightLayout);
        m_accumulatePipeline = create("rayengine/fog/FogAccumulate.hlsl", m_accumulateLayout);
        m_integratePipeline = create("rayengine/fog/FogIntegrate.hlsl", m_integrateLayout);
        m_volumePipeline = create("rayengine/fog/FogVolume.hlsl", m_volumeLayout);   // optional: without it a Fog's Shader does nothing
        m_reducePipeline = create("rayengine/fog/FogSpikeReduce.hlsl", m_reduceLayout);   // optional: only the spikes view needs it
        m_tileDepthPipeline = create("rayengine/fog/FogTileDepth.hlsl", m_tileDepthLayout);   // optional: without it every cell is lit
        m_tileWidenPipeline = create("rayengine/fog/FogTileDepth.hlsl", m_tileDepthLayout, "Widen");   // (its second step)
        if (!m_tileWidenPipeline)
            m_tileDepthPipeline = nullptr;
        m_particlePipeline = create("rayengine/fog/FogParticles.hlsl", m_particleLayout);   // optional: without it lit particles take the fog's light only where there's fog
        m_smokePipeline = create("rayengine/fog/FogSmoke.hlsl", m_smokeLayout);   // optional: without it soft particles show nothing
        m_smokeResolvePipeline = nullptr;
        if (nvrhi::ShaderHandle resolve = m_shaderFactory->CreateShader("rayengine/fog/FogSmoke.hlsl", "Resolve", nullptr, nvrhi::ShaderType::Compute))
        {
            nvrhi::ComputePipelineDesc desc;
            desc.CS = resolve;
            desc.bindingLayouts = { m_smokeLayout };
            m_smokeResolvePipeline = m_device->createComputePipeline(desc);
        }
        if (!m_smokeResolvePipeline)
            m_smokePipeline = nullptr;
        return m_lightPipeline && m_accumulatePipeline && m_integratePipeline;
    }

    FogPass::ShaderPipelines FogPass::PrepareShaderPipelines(donut::engine::ShaderFactory& factory) const
    {
        auto create = [&](const char* path, nvrhi::IBindingLayout* layout) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = factory.CreateShader(path, "main", nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { layout, m_bindlessLayout };
            return m_device->createComputePipeline(desc);
        };
        return { create("rayengine/fog/FogLight.hlsl", m_lightLayout), create("rayengine/fog/FogVolume.hlsl", m_volumeLayout) };
    }

    void FogPass::ReloadShaders()
    {
        ShaderPipelines made = std::exchange(m_offered, {});
        if (!made.light || !made.volume)
            made = PrepareShaderPipelines(*m_shaderFactory);
        if (made.light)
            m_lightPipeline = made.light;
        if (made.volume)
            m_volumePipeline = made.volume;
    }

    void FogPass::Resize(uint32_t width, uint32_t height)
    {
        m_width = width;
        m_height = height;
        Regrid();
    }

    void FogPass::SetQuality(uint32_t cellSize, uint32_t sliceCount)
    {
        m_cellSize = cellSize ? std::clamp(cellSize, 1u, 64u) : 8u;
        m_sliceCount = sliceCount ? std::clamp(sliceCount, 2u, 512u) : 64u;
        if (m_width && m_height)
            Regrid();
    }

    void FogPass::Regrid()
    {
        const uint3 grid((m_width + m_cellSize - 1) / m_cellSize, (m_height + m_cellSize - 1) / m_cellSize, m_sliceCount);
        if (all(grid == m_grid) && m_integrated)
            return;
        m_grid = grid;
        nvrhi::TextureDesc desc;
        desc.dimension = nvrhi::TextureDimension::Texture3D;
        desc.width = grid.x;
        desc.height = grid.y;
        desc.depth = grid.z;
        desc.format = nvrhi::Format::RGBA16_FLOAT;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "FogRaw";
        m_raw = m_device->createTexture(desc);
        desc.debugName = "FogRawDirection";
        m_raw1 = m_device->createTexture(desc);
        desc.debugName = "FogScatterA";
        m_scatter[0] = m_device->createTexture(desc);
        desc.debugName = "FogScatterB";
        m_scatter[1] = m_device->createTexture(desc);
        desc.debugName = "FogDirectionA";
        m_scatter1[0] = m_device->createTexture(desc);
        desc.debugName = "FogDirectionB";
        m_scatter1[1] = m_device->createTexture(desc);
        desc.debugName = "FogIntegrated";
        m_integrated = m_device->createTexture(desc);
        m_volumeShape = nullptr;   // (made again at the grid's size by the next Render that wants them)
        m_volumeGlow = nullptr;
        m_volumeSet = nullptr;
        desc.format = nvrhi::Format::R8_UINT;
        desc.debugName = "FogParticleCells";
        m_particleCells = m_device->createTexture(desc);
        m_particleSet = nullptr;
        nvrhi::TextureDesc tile;
        tile.width = grid.x;
        tile.height = grid.y;
        tile.format = nvrhi::Format::RG32_FLOAT;
        tile.isUAV = true;
        tile.initialState = nvrhi::ResourceStates::ShaderResource;
        tile.keepInitialState = true;
        tile.debugName = "FogTileDepth";
        m_tileDepth = m_device->createTexture(tile);
        tile.debugName = "FogTileOwn";   // (each column's own farthest: the first of the two steps)
        m_tileOwn = m_device->createTexture(tile);
        m_tileDepthSet = nullptr;
        m_tileWidenSet = nullptr;
        nvrhi::BufferDesc spikes;
        spikes.byteSize = uint64_t(grid.x) * grid.y * sizeof(shader::FogSpike);
        spikes.structStride = sizeof(shader::FogSpike);
        spikes.canHaveUAVs = true;
        spikes.initialState = nvrhi::ResourceStates::UnorderedAccess;
        spikes.keepInitialState = true;
        spikes.debugName = "FogSpikes";
        m_spikes = m_device->createBuffer(spikes);
        m_reduceSet = nullptr;
        m_lightSet = nullptr;
        m_accumulateSets[0] = m_accumulateSets[1] = nullptr;
        m_integrateSets[0] = m_integrateSets[1] = nullptr;
        m_historyValid = false;
    }

    void FogPass::MakeVolume(bool on)
    {
        if (on == (m_volumeShape != nullptr))
            return;
        m_volumeShape = nullptr;
        m_volumeGlow = nullptr;
        if (on)
        {
            nvrhi::TextureDesc desc;
            desc.dimension = nvrhi::TextureDimension::Texture3D;
            desc.width = m_grid.x;
            desc.height = m_grid.y;
            desc.depth = m_grid.z;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.isUAV = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "FogShaderShape";
            m_volumeShape = m_device->createTexture(desc);
            desc.debugName = "FogShaderGlow";
            m_volumeGlow = m_device->createTexture(desc);
        }
        m_volumeSet = nullptr;
        m_lightSet = nullptr;   // (the light and integrate sets bind them)
    }

    void FogPass::MakeSmoke(uint32_t side)
    {
        m_smokeCells = side;
        const uint64_t cells = uint64_t(side) * side * side;
        nvrhi::BufferDesc desc;
        desc.byteSize = cells * 16;
        desc.canHaveRawViews = true;
        desc.canHaveUAVs = true;
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
        desc.keepInitialState = true;
        desc.debugName = "FogSmokeSums";
        m_smoke = m_device->createBuffer(desc);
        nvrhi::TextureDesc volume;
        volume.dimension = nvrhi::TextureDimension::Texture3D;
        volume.width = volume.height = volume.depth = side;
        volume.format = nvrhi::Format::RGBA16_FLOAT;
        volume.isUAV = true;
        volume.initialState = nvrhi::ResourceStates::ShaderResource;
        volume.keepInitialState = true;
        volume.debugName = "FogSmokeVolume";
        m_smokeVolume = m_device->createTexture(volume);
        if (!m_smokeMost)
        {
            nvrhi::BufferDesc most;
            most.byteSize = 4;
            most.canHaveRawViews = true;
            most.canHaveUAVs = true;
            most.initialState = nvrhi::ResourceStates::UnorderedAccess;
            most.keepInitialState = true;
            most.debugName = "FogSmokeMost";
            m_smokeMost = m_device->createBuffer(most);
        }
        m_smokeSet = nullptr;
        m_lightSet = nullptr;   // (they bind it)
    }

    void FogPass::ReleaseIdleSmoke(bool smokeThisFrame)
    {
        m_smokeIdle = smokeThisFrame ? 0u : m_smokeIdle + 1u;
        if (!m_smoke || m_smokeIdle < kSmokeIdleFrames)
            return;
        // (The sets that bind it are made again with the stand-in; NVRHI frees it once the GPU is done.)
        m_smoke = nullptr;
        m_smokeVolume = nullptr;
        m_smokeCells = 0;
        m_smokeSet = nullptr;
        m_lightSet = nullptr;
    }

    uint64_t FogPass::MemoryBytes() const
    {
        const uint64_t smoke = SmokeBytes();   // (its sums and its volume)
        return uint64_t(m_grid.x) * m_grid.y * m_grid.z * (8 * 7 + 1 + (m_volumeShape ? 16 : 0)) + uint64_t(m_grid.x) * m_grid.y * 8 + smoke;   // seven grids of four 16-bit values, the particles' cells, the tile depths
    }

    bool FogPass::FillSmoke(nvrhi::ICommandList* commandList, const Particles& particles, uint32_t frameIndex, Profiler* profiler)
    {
        if (!m_smokePipeline || !m_smokeResolvePipeline || !particles.smoke || !particles.pool || !particles.chunks || particles.chunkCount == 0)
            return false;
        const uint32_t smokeCells = std::clamp(particles.smokeCells, 4u, FOG_SMOKE_CELLS) / 4u * 4u;   // (whole groups of the resolve)
        if (!m_smoke || m_smokeCells != smokeCells)
            MakeSmoke(smokeCells);   // (made at first smoke; the old one let go)
        if (!m_smokeSet || m_smokePool != particles.pool || m_smokeChunks != particles.chunks)
        {
            m_smokePool = particles.pool;
            m_smokeChunks = particles.chunks;
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(14, particles.pool),
                nvrhi::BindingSetItem::RawBuffer_SRV(15, particles.chunks),
                nvrhi::BindingSetItem::RawBuffer_UAV(7, m_smoke),
                nvrhi::BindingSetItem::Texture_UAV(8, m_smokeVolume),
                nvrhi::BindingSetItem::RawBuffer_UAV(9, m_smokeMost),
            };
            m_smokeSet = m_device->createBindingSet(set, m_smokeLayout);
        }
        // (Only the smoke's constants: the fog's own are written when it's lit, after.)
        shader::FogPassConstants constants = Zeroed<shader::FogPassConstants>();
        constants.particleChunks = particles.chunkCount;
        constants.smokeOn = 1u;
        constants.smokeOrigin = particles.smokeOrigin;
        constants.smokeCells = m_smokeCells;
        constants.smokeCell = max(particles.smokeCell, donut::math::float3(1e-3f));
        commandList->writeBuffer(m_constants, &constants, sizeof(constants));

        GpuScope timing(profiler, commandList, "Particles (smoke into fog)");
        commandList->clearBufferUInt(m_smoke, 0u);
        commandList->clearBufferUInt(m_smokeMost, 0u);
        nvrhi::ComputeState state;
        state.bindings = { m_smokeSet };
        state.pipeline = m_smokePipeline;
        commandList->setComputeState(state);
        commandList->dispatch(PARTICLE_CHUNK, particles.chunkCount);   // (a group a particle: its slot in the chunk, the chunk)
        // (The adds must land before they're read.)
        commandList->setBufferState(m_smoke, nvrhi::ResourceStates::UnorderedAccess);
        commandList->commitBarriers();
        state.pipeline = m_smokeResolvePipeline;
        commandList->setComputeState(state);
        commandList->dispatch(m_smokeCells / 4, m_smokeCells / 4, m_smokeCells / 4);
        m_smokeFilledFrame = frameIndex;
        return true;
    }

    bool FogPass::Render(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const FogSceneAccess& scene, nvrhi::IBuffer* lights, nvrhi::IBuffer* lightPower,
        nvrhi::ITexture* viewZ, uint32_t lightCount,
        const shader::CameraConstants& camera, const shader::CameraConstants& prevCamera, const shader::FogConstants& fog,
        const shader::SunConstants& sun, const Spray& spray, const Particles& particles,
        uint32_t frameIndex, uint32_t debugMode, bool sceneMoving, Profiler* profiler, const Volumes& volumes)
    {
        // The spikes view's last answer, once the GPU has finished with it.
        if (m_spikeWaiting && m_device->pollEventQuery(m_spikeDone))
        {
            if (const void* data = m_device->mapBuffer(m_spikeReadback, nvrhi::CpuAccessMode::Read))
            {
                std::memcpy(&m_spike, data, sizeof(m_spike));
                m_device->unmapBuffer(m_spikeReadback);
                ++m_spikeSerial;
            }
            m_spikeWaiting = false;
        }
        if (!m_lightPipeline || !m_accumulatePipeline || !m_integratePipeline || !m_integrated || !tlas || !lights || !lightPower
            || !scene.instances || !scene.geometry || !scene.surfaceProperties || !scene.sampler || !scene.bindless)
            return false;
        const bool smokeOn = m_smokePipeline && particles.smoke && particles.pool && particles.chunks && particles.chunkCount > 0;
        // (Filled earlier this frame, before the surfaces' light, for their shadows: P3b. Else now.)
        if (smokeOn && m_smokeFilledFrame != frameIndex)
            FillSmoke(commandList, particles, frameIndex, profiler);
        // The Fog's own Shader (decision 0025): its grids made when it first has one, let go when it hasn't.
        const bool shaded = fog.shaded != 0 && m_volumePipeline;
        MakeVolume(shaded);
        nvrhi::ITexture* volumeShape = m_volumeShape ? m_volumeShape.Get() : m_noSmoke.Get();
        nvrhi::ITexture* smokeVolume = m_smokeVolume ? m_smokeVolume.Get() : m_noSmoke.Get();
        nvrhi::ITexture* sky = scene.skyEnvironment ? scene.skyEnvironment : m_noSky.Get();
        nvrhi::ITexture* skyAverage = scene.skyAverage ? scene.skyAverage : m_noSky.Get();
        nvrhi::IBuffer* volumeBoxes = volumes.boxes ? volumes.boxes : m_noVolumeBoxes.Get();
        nvrhi::ITexture* volumesShape = volumes.shape ? volumes.shape : m_noSmoke.Get();
        if (!m_lightSet || m_boundVolumeBoxes != volumeBoxes || m_boundVolumeShape != volumesShape || m_boundTlas != tlas || m_boundLights != lights || m_boundLightPower != lightPower || m_boundInstances != scene.instances
            || m_boundSky != sky || m_boundSkyAverage != skyAverage)
        {
            nvrhi::BindingSetDesc light;
            light.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::RayTracingAccelStruct(0, tlas),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, lights),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(4, lightPower),
                nvrhi::BindingSetItem::Texture_SRV(7, m_tileDepth),
                nvrhi::BindingSetItem::Texture_UAV(0, m_raw),
                nvrhi::BindingSetItem::Texture_UAV(4, m_raw1),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(9, scene.instances),
                nvrhi::BindingSetItem::RawBuffer_SRV(10, scene.geometry),
                nvrhi::BindingSetItem::Sampler(1, scene.sampler),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, scene.surfaceProperties),
                nvrhi::BindingSetItem::Texture_SRV(11, m_spray ? m_spray.Get() : m_noSpray.Get()),
                nvrhi::BindingSetItem::Texture_SRV(12, sky),
                nvrhi::BindingSetItem::Texture_SRV(13, m_particleCells),
                nvrhi::BindingSetItem::Texture_SRV(16, smokeVolume),
                nvrhi::BindingSetItem::Texture_SRV(19, volumeShape),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(21, volumeBoxes),
                nvrhi::BindingSetItem::Texture_SRV(22, volumesShape),
                nvrhi::BindingSetItem::Sampler(0, m_sampler),
            };
            m_lightSet = m_device->createBindingSet(light, m_lightLayout);
            m_volumeSet = nullptr;   // (it binds the scene's property buffer too)
            m_boundInstances = scene.instances;
            m_boundVolumeBoxes = volumeBoxes;
            m_boundVolumeShape = volumesShape;
            m_boundSky = sky;
            m_boundSkyAverage = skyAverage;
            for (uint32_t i = 0; i < 2; ++i)
            {
                nvrhi::BindingSetDesc accumulate;
                accumulate.bindings = {
                    nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                    nvrhi::BindingSetItem::Texture_SRV(2, m_scatter[1 - i]),
                    nvrhi::BindingSetItem::Texture_SRV(3, m_raw),
                    nvrhi::BindingSetItem::Texture_SRV(5, m_scatter1[1 - i]),
                    nvrhi::BindingSetItem::Texture_SRV(6, m_raw1),
                    nvrhi::BindingSetItem::Sampler(0, m_sampler),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_scatter[i]),
                    nvrhi::BindingSetItem::Texture_UAV(4, m_scatter1[i]),
                };
                m_accumulateSets[i] = m_device->createBindingSet(accumulate, m_accumulateLayout);
                nvrhi::BindingSetDesc integrate;
                integrate.bindings = {
                    nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                    nvrhi::BindingSetItem::Texture_SRV(3, m_scatter[i]),
                    nvrhi::BindingSetItem::Texture_SRV(6, m_scatter1[i]),
                    nvrhi::BindingSetItem::Texture_UAV(1, m_integrated),
                    nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_spikes),
                    nvrhi::BindingSetItem::Texture_SRV(11, m_spray ? m_spray.Get() : m_noSpray.Get()),
                    nvrhi::BindingSetItem::Texture_SRV(16, smokeVolume),
                    nvrhi::BindingSetItem::Texture_SRV(18, skyAverage),
                    nvrhi::BindingSetItem::Texture_SRV(19, volumeShape),
                    nvrhi::BindingSetItem::Texture_SRV(20, m_volumeGlow ? m_volumeGlow.Get() : m_noSmoke.Get()),
                    nvrhi::BindingSetItem::Sampler(0, m_sampler),
                };
                m_integrateSets[i] = m_device->createBindingSet(integrate, m_integrateLayout);
            }
            m_boundTlas = tlas;
            m_boundLights = lights;
            m_boundLightPower = lightPower;
        }
        // The grids keep the light arriving. Albedo and Anisotropy aren't in it (FogIntegrate
        // applies them) and take effect at once; the fog's thickness and heights are (the light is
        // dimmed on its way to each cell), and changing them keeps the history, which catches up
        // within a fraction of a second, smoothly rather than in a burst of noise. Max Distance
        // starts over: it moves the slices, and last frame's grid is read with this frame's.
        // Leaving or entering a debug view starts over too (they keep this frame's light only).
        if (fog.maxDistance != m_lastFog.maxDistance || fog.enabled != m_lastFog.enabled || debugMode != m_lastDebugMode)
            m_historyValid = false;
        m_lastFog = fog;
        m_lastDebugMode = debugMode;
        if (debugMode == FOG_DEBUG_SPIKES && !m_reduceSet && m_reducePipeline)
        {
            nvrhi::BindingSetDesc reduce;
            reduce.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_spikes),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(3, m_spikeResult),
            };
            m_reduceSet = m_device->createBindingSet(reduce, m_reduceLayout);
        }

        // The farthest surfaces per column (F4e), from this frame's G-buffer depth.
        const bool skipHidden = m_tileDepthPipeline && viewZ && !scene.lightHidden;
        if (skipHidden && (!m_tileDepthSet || m_boundViewZ != viewZ))
        {
            nvrhi::BindingSetDesc tile;
            tile.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::Texture_SRV(7, m_tileDepth),   // (not read by this step)
                nvrhi::BindingSetItem::Texture_SRV(8, viewZ),
                nvrhi::BindingSetItem::Texture_UAV(5, m_tileOwn),
            };
            m_tileDepthSet = m_device->createBindingSet(tile, m_tileDepthLayout);
            tile.bindings[1] = nvrhi::BindingSetItem::Texture_SRV(7, m_tileOwn);
            tile.bindings[3] = nvrhi::BindingSetItem::Texture_UAV(5, m_tileDepth);
            m_tileWidenSet = m_device->createBindingSet(tile, m_tileDepthLayout);
            m_boundViewZ = viewZ;
        }

        // Lit particles (P2a): their cells marked before the grid is lit.
        const bool particlesOn = m_particlePipeline && particles.pool && particles.chunks && particles.chunkCount > 0;
        if (particlesOn && (!m_particleSet || m_boundPool != particles.pool || m_boundChunks != particles.chunks))
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(14, particles.pool),
                nvrhi::BindingSetItem::RawBuffer_SRV(15, particles.chunks),
                nvrhi::BindingSetItem::Texture_UAV(6, m_particleCells),
            };
            m_particleSet = m_device->createBindingSet(set, m_particleLayout);
            m_boundPool = particles.pool;
            m_boundChunks = particles.chunks;
        }

        shader::FogPassConstants constants = Zeroed<shader::FogPassConstants>();
        constants.camera = camera;
        constants.prevCamera = prevCamera;
        constants.fog = fog;
        constants.fog.shaded = shaded ? 1u : 0u;
        constants.gridSize = m_grid;
        constants.frameIndex = frameIndex;
        constants.lightCount = lightCount;
        constants.historyValid = m_historyValid ? 1u : 0u;
        constants.temporalAlpha = kTemporalAlpha;
        constants.candidates = kCandidates;
        constants.samples = std::max(fog.raysPerCell, 1u);
        constants.debugMode = debugMode;
        constants.sceneMoving = sceneMoving ? 1u : 0u;
        constants.skipHidden = skipHidden ? 1u : 0u;
        constants.sun = sun;
        constants.sprayOn = spray.on && m_spray ? 1u : 0u;
        constants.skyLight = scene.skyLight && scene.skyEnvironment ? (scene.skySingleBounce || !scene.skyAverage ? 2u : scene.skyPerRay ? 3u : 1u) : 0u;
        constants.sprayOrigin = spray.origin;
        constants.particlesOn = particlesOn ? 1u : 0u;
        constants.particleChunks = particlesOn || smokeOn ? particles.chunkCount : 0u;
        constants.smokeOn = smokeOn ? 1u : 0u;
        constants.volumeCount = volumes.boxes && volumes.shape ? volumes.count : 0u;
        constants.smokeOrigin = particles.smokeOrigin;
        constants.smokeCells = m_smokeCells;
        constants.smokeCell = max(particles.smokeCell, donut::math::float3(1e-3f));
        commandList->writeBuffer(m_constants, &constants, sizeof(constants));
        m_gridCamera = camera;

        // The write is to a 3D texture used as a UAV here and read as a texture next: in state
        // ShaderResource at rest, so NVRHI moves it to UnorderedAccess for the pass and back.
        nvrhi::ComputeState state;
        if (skipHidden)
        {
            GpuScope timing(profiler, commandList, "Fog: tile depths");
            // (Two steps: each column's own farthest, then the farthest of it and its neighbours.)
            state.bindings = { m_tileDepthSet };
            state.pipeline = m_tileDepthPipeline;
            commandList->setComputeState(state);
            commandList->dispatch((m_grid.x + FOG_GROUP_XY - 1) / FOG_GROUP_XY, (m_grid.y + FOG_GROUP_XY - 1) / FOG_GROUP_XY, 1);
            state.bindings = { m_tileWidenSet };
            state.pipeline = m_tileWidenPipeline;
            commandList->setComputeState(state);
            commandList->dispatch((m_grid.x + FOG_GROUP_XY - 1) / FOG_GROUP_XY, (m_grid.y + FOG_GROUP_XY - 1) / FOG_GROUP_XY, 1);
        }
        if (particlesOn)
        {
            GpuScope timing(profiler, commandList, "Particles (mark fog cells)");
            commandList->clearTextureUInt(m_particleCells, nvrhi::AllSubresources, 0u);
            state.bindings = { m_particleSet };
            state.pipeline = m_particlePipeline;
            commandList->setComputeState(state);
            commandList->dispatch(particles.chunkCount);
        }
        if (shaded)
        {
            if (!m_volumeSet)
            {
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                    nvrhi::BindingSetItem::Texture_SRV(7, m_tileDepth),
                    nvrhi::BindingSetItem::RawBuffer_SRV(17, scene.surfaceProperties),
                    nvrhi::BindingSetItem::Sampler(1, scene.sampler),
                    nvrhi::BindingSetItem::Texture_UAV(10, m_volumeShape),
                    nvrhi::BindingSetItem::Texture_UAV(11, m_volumeGlow),
                };
                m_volumeSet = m_device->createBindingSet(set, m_volumeLayout);
            }
            GpuScope timing(profiler, commandList, "Fog: its shader");
            state.bindings = { m_volumeSet, scene.bindless };
            state.pipeline = m_volumePipeline;
            commandList->setComputeState(state);
            commandList->dispatch((m_grid.x + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ, (m_grid.y + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ,
                (m_grid.z + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ);
        }
        {
            GpuScope timing(profiler, commandList, "Fog: light (froxel grid)");
            state.bindings = { m_lightSet, scene.bindless };
            state.pipeline = m_lightPipeline;
            commandList->setComputeState(state);
            commandList->dispatch((m_grid.x + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ, (m_grid.y + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ,
                (m_grid.z + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ);
        }
        {
            GpuScope timing(profiler, commandList, "Fog: soften and blend");
            state.bindings = { m_accumulateSets[m_current] };
            state.pipeline = m_accumulatePipeline;
            commandList->setComputeState(state);
            commandList->dispatch((m_grid.x + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ, (m_grid.y + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ,
                (m_grid.z + FOG_GROUP_XYZ - 1) / FOG_GROUP_XYZ);
        }
        {
            GpuScope timing(profiler, commandList, "Fog: integrate");
            state.bindings = { m_integrateSets[m_current] };
            state.pipeline = m_integratePipeline;
            commandList->setComputeState(state);
            commandList->dispatch((m_grid.x + FOG_GROUP_XY - 1) / FOG_GROUP_XY, (m_grid.y + FOG_GROUP_XY - 1) / FOG_GROUP_XY, 1);
        }
        if (debugMode == FOG_DEBUG_SPIKES && m_reduceSet)
        {
            // Integrate's per-column writes must land before the reduction reads them.
            commandList->setBufferState(m_spikes, nvrhi::ResourceStates::UnorderedAccess);
            commandList->commitBarriers();
            state.bindings = { m_reduceSet };
            state.pipeline = m_reducePipeline;
            commandList->setComputeState(state);
            commandList->dispatch(1, 1, 1);
            if (!m_spikeWaiting)
            {
                commandList->copyBuffer(m_spikeReadback, 0, m_spikeResult, 0, sizeof(shader::FogSpike));
                m_spikeQueued = true;
            }
        }
        m_current = 1 - m_current;
        m_historyValid = true;
        return true;
    }

    void FogPass::AfterSubmit()
    {
        if (!m_spikeQueued)
            return;
        m_device->resetEventQuery(m_spikeDone);
        m_device->setEventQuery(m_spikeDone, nvrhi::CommandQueue::Graphics);
        m_spikeQueued = false;
        m_spikeWaiting = true;
    }

    void FogPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kFog, m_raw, m_raw1, m_scatter, m_scatter1, m_integrated, m_tileDepth, m_tileOwn, m_particleCells, m_volumeShape, m_volumeGlow, m_smokeVolume,
            m_smoke, m_smokeMost, m_noSmoke, m_spikes, m_spikeResult, m_constants, m_noSpray, m_noSky);
    }
}

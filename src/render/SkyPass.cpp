// RayEngine - the sky pass.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SkyPass.h"
#include "stats/GpuMemoryTally.h"
#include "render/Zeroed.h"
#include "render/SceneClouds.h"
#include "render/SceneSky.h"
#include "sky/CloudVolume.h"
#include "surface/EngineBlock.h"

#include <donut/core/log.h>
#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <cstring>

namespace ray
{
    using donut::math::float3;
    static_assert(sizeof(shader::SkyPassConstants) % 16 == 0, "SkyPassConstants: whole 16-byte rows, as HLSL lays them out");

    SkyPass::SkyPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
        nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
        , m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Sampler(1),
        };
        m_layout = m_device->createBindingLayout(layoutDesc);

        // Sky shaders (lights and sky K3) read their material as surface shaders do: block 0 the
        // engine's (word 0: Time), then the Surface Effect's place, then the Sky's (SKY_BLOCK, SurfaceProperties.hlsli).
        nvrhi::BufferDesc propertiesDesc;
        propertiesDesc.byteSize = SurfaceBlockOffset(0);   // (the engine's, the Surface Effect's place, the Sky's: kSkyBlockOffset)
        propertiesDesc.canHaveRawViews = true;
        propertiesDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        propertiesDesc.keepInitialState = true;
        propertiesDesc.debugName = "SkyMaterialProperties";
        m_properties = m_device->createBuffer(propertiesDesc);
        nvrhi::SamplerDesc materialSamplerDesc;
        materialSamplerDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        materialSamplerDesc.setAllFilters(true);
        m_materialSampler = m_device->createSampler(materialSamplerDesc);
        m_constants = m_device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::SkyPassConstants), "SkyPassConstants", 16));

        nvrhi::SamplerDesc samplerDesc;
        samplerDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        samplerDesc.setAllFilters(true);
        m_sampler = m_device->createSampler(samplerDesc);

        nvrhi::TextureDesc desc;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        auto make = [&](uint32_t width, uint32_t height, nvrhi::Format format, const char* name) {
            desc.width = width;
            desc.height = height;
            desc.format = format;
            desc.debugName = name;
            return m_device->createTexture(desc);
        };
        m_transmittance = make(ATMOSPHERE_TRANSMITTANCE_WIDTH, ATMOSPHERE_TRANSMITTANCE_HEIGHT, nvrhi::Format::RGBA32_FLOAT, "SkyTransmittance");
        m_multiScattering = make(ATMOSPHERE_MULTISCATTER_SIZE, ATMOSPHERE_MULTISCATTER_SIZE, nvrhi::Format::RGBA32_FLOAT, "SkyMultiScattering");
        m_environment = make(SKY_ENVIRONMENT_WIDTH, SKY_ENVIRONMENT_HEIGHT, nvrhi::Format::RGBA16_FLOAT, "SkyEnvironment");
        m_clearSky = make(SKY_ENVIRONMENT_WIDTH, SKY_ENVIRONMENT_HEIGHT, nvrhi::Format::RGBA16_FLOAT, "SkyWithoutClouds");
        m_cloudShadow = make(kCloudShadowSize, kCloudShadowSize, nvrhi::Format::R32_FLOAT, "CloudShadows");
        m_cloudPanorama = make(CLOUD_PANORAMA_WIDTH, CLOUD_PANORAMA_HEIGHT, nvrhi::Format::RGBA16_FLOAT, "CloudPanorama");
        {
            // The clouds' baked noise: 3D, every level (made once: MakeCloudNoise).
            nvrhi::TextureDesc volume;
            volume.dimension = nvrhi::TextureDimension::Texture3D;
            volume.isUAV = true;
            volume.initialState = nvrhi::ResourceStates::ShaderResource;
            volume.keepInitialState = true;
            volume.format = nvrhi::Format::RGBA8_UNORM;
            volume.width = volume.height = volume.depth = kCloudShapeTexels;
            volume.mipLevels = 1;
            volume.debugName = "CloudShapeNoise";
            m_cloudShape = m_device->createTexture(volume);
            volume.width = volume.height = volume.depth = kCloudDetailTexels;
            volume.mipLevels = 1;
            volume.debugName = "CloudDetailNoise";
            m_cloudDetail = m_device->createTexture(volume);
            nvrhi::BindingLayoutDesc noiseLayout;
            noiseLayout.visibility = nvrhi::ShaderType::Compute;
            noiseLayout.bindings = {
                nvrhi::BindingLayoutItem::PushConstants(0, 16),
                nvrhi::BindingLayoutItem::Texture_UAV(0),
                nvrhi::BindingLayoutItem::Texture_SRV(0),
            };
            m_cloudNoiseLayout = m_device->createBindingLayout(noiseLayout);
        }
        m_average = make(4, 1, nvrhi::Format::RGBA16_FLOAT, "SkyAverage");   // (texel 0 the average, 1 to 3 its lean: Sky.hlsl Average)
        desc.mipLevels = SKY_PDF_MIPS;
        m_pdf = make(SKY_PDF_SIZE, SKY_PDF_SIZE, nvrhi::Format::R32_FLOAT, "SkyBrightnessTable");

        // Each pass reads the tables the earlier ones wrote (unused slots get another table: a
        // texture can't be read and written in one pass).
        auto set = [&](nvrhi::ITexture* read0, nvrhi::ITexture* read1, nvrhi::ITexture* write) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::Texture_SRV(0, read0),
                nvrhi::BindingSetItem::Texture_SRV(1, read1),
                nvrhi::BindingSetItem::Texture_UAV(0, write),
                nvrhi::BindingSetItem::Sampler(0, m_sampler),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, m_properties),
                nvrhi::BindingSetItem::Sampler(1, m_materialSampler),
            };
            return m_device->createBindingSet(setDesc, m_layout);
        };
        m_transmittanceSet = set(m_multiScattering, m_environment, m_transmittance);
        m_multiScatteringSet = set(m_transmittance, m_environment, m_multiScattering);
        m_environmentSet = set(m_transmittance, m_multiScattering, m_clearSky);
        m_cloudsSet = set(m_clearSky, m_multiScattering, m_environment);
        m_cloudShadowSet = set(m_clearSky, m_multiScattering, m_cloudShadow);
        m_averageSet = set(m_environment, m_multiScattering, m_average);
        {
            // The cover map's two copies (RGBA8: a layer's cover a channel), and its pass's bindings.
            nvrhi::TextureDesc cover;
            cover.width = cover.height = CLOUD_COVER_SIZE;
            cover.format = nvrhi::Format::RGBA8_UNORM;
            cover.isUAV = true;
            cover.initialState = nvrhi::ResourceStates::ShaderResource;
            cover.keepInitialState = true;
            cover.debugName = "CloudCover";
            for (auto& texture : m_cloudCover)
                texture = m_device->createTexture(cover);
            nvrhi::BindingLayoutDesc coverLayout;
            coverLayout.visibility = nvrhi::ShaderType::Compute;
            coverLayout.bindings = {
                nvrhi::BindingLayoutItem::PushConstants(0, 16),
                nvrhi::BindingLayoutItem::Texture_UAV(0),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
                nvrhi::BindingLayoutItem::Sampler(1),
            };
            m_cloudCoverLayout = m_device->createBindingLayout(coverLayout);
            for (int i = 0; i < 2; ++i)
            {
                nvrhi::BindingSetDesc coverSet;
                coverSet.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, 16),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_cloudCover[i]),
                    nvrhi::BindingSetItem::RawBuffer_SRV(17, m_properties),
                    nvrhi::BindingSetItem::Sampler(1, m_materialSampler),
                };
                m_cloudCoverSets[i] = m_device->createBindingSet(coverSet, m_cloudCoverLayout);
            }
            nvrhi::BufferDesc probe;
            probe.byteSize = kCloudPanoramaProbeBytes;
            probe.canHaveUAVs = true;
            probe.canHaveRawViews = true;
            probe.initialState = nvrhi::ResourceStates::UnorderedAccess;
            probe.keepInitialState = true;
            probe.debugName = "CloudPanoramaProbe";
            m_cloudPanoramaProbe = m_device->createBuffer(probe);
            nvrhi::BufferDesc fill;
            fill.byteSize = kPanoramaFillWords * sizeof(uint32_t);
            fill.canHaveRawViews = true;
            fill.initialState = nvrhi::ResourceStates::ShaderResource;
            fill.keepInitialState = true;
            fill.debugName = "CloudPanoramaFillTable";
            m_cloudPanoramaFillTable = m_device->createBuffer(fill);
            // The panorama's own: its constants pushed (where the camera and the sun are), the engine's
            // block, the panorama itself, the clouds' shader's sampler.
            nvrhi::BindingLayoutDesc panoramaLayout;
            panoramaLayout.visibility = nvrhi::ShaderType::Compute;
            panoramaLayout.bindings = {
                nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PanoramaConstants)),
                nvrhi::BindingLayoutItem::Texture_UAV(0),
                nvrhi::BindingLayoutItem::RawBuffer_UAV(1),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(2),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
                nvrhi::BindingLayoutItem::Sampler(1),
            };
            m_cloudPanoramaLayout = m_device->createBindingLayout(panoramaLayout);
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(PanoramaConstants)),
                nvrhi::BindingSetItem::Texture_UAV(0, m_cloudPanorama),
                nvrhi::BindingSetItem::RawBuffer_UAV(1, m_cloudPanoramaProbe),
                nvrhi::BindingSetItem::RawBuffer_SRV(2, m_cloudPanoramaFillTable),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, m_properties),
                nvrhi::BindingSetItem::Sampler(1, m_materialSampler),
            };
            m_cloudPanoramaSet = m_device->createBindingSet(setDesc, m_cloudPanoramaLayout);
        }
        for (uint32_t level = 0; level < SKY_PDF_MIPS; ++level)
        {
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                level == 0 ? nvrhi::BindingSetItem::Texture_SRV(0, m_environment)
                           : nvrhi::BindingSetItem::Texture_SRV(0, m_pdf, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet(level - 1, 1, 0, 1)),
                nvrhi::BindingSetItem::Texture_SRV(1, m_multiScattering),
                nvrhi::BindingSetItem::Texture_UAV(0, m_pdf, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet(level, 1, 0, 1)),
                nvrhi::BindingSetItem::Sampler(0, m_sampler),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, m_properties),
                nvrhi::BindingSetItem::Sampler(1, m_materialSampler),
            };
            m_pdfSets[level] = m_device->createBindingSet(setDesc, m_layout);
        }
    }

    bool SkyPass::CreatePipelines()
    {
        auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/sky/Sky.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc pipelineDesc;
            pipelineDesc.CS = shader;
            pipelineDesc.bindingLayouts = { m_layout, m_bindlessLayout };
            return m_device->createComputePipeline(pipelineDesc);
        };
        m_transmittancePipeline = create("Transmittance");
        m_multiScatteringPipeline = create("MultiScattering");
        m_environmentPipeline = create("Environment");
        m_cloudsPipeline = create("CloudsOver");
        m_cloudShadowPipeline = create("CloudShadows");
        {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/sky/CloudPanorama.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
            m_cloudPanoramaPipeline = nullptr;
            if (shader)
            {
                nvrhi::ComputePipelineDesc pipelineDesc;
                pipelineDesc.CS = shader;
                pipelineDesc.bindingLayouts = { m_cloudPanoramaLayout, m_bindlessLayout };
                m_cloudPanoramaPipeline = m_device->createComputePipeline(pipelineDesc);
            }
            nvrhi::ShaderHandle fill = m_shaderFactory->CreateShader("rayengine/sky/CloudPanorama.hlsl", "Fill", nullptr, nvrhi::ShaderType::Compute);
            m_cloudPanoramaFillPipeline = nullptr;
            if (fill)
            {
                nvrhi::ComputePipelineDesc pipelineDesc;
                pipelineDesc.CS = fill;
                pipelineDesc.bindingLayouts = { m_cloudPanoramaLayout, m_bindlessLayout };
                m_cloudPanoramaFillPipeline = m_device->createComputePipeline(pipelineDesc);
            }
            m_cloudPanoramaFrame = 0;
            m_panoramaFresh = 0;
        }
        {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/sky/CloudCover.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
            m_cloudCoverPipeline = nullptr;
            if (shader)
            {
                nvrhi::ComputePipelineDesc pipelineDesc;
                pipelineDesc.CS = shader;
                pipelineDesc.bindingLayouts = { m_cloudCoverLayout, m_bindlessLayout };
                m_cloudCoverPipeline = m_device->createComputePipeline(pipelineDesc);
            }
            m_coverReady = m_coverMaking = -1;   // (the shaders changed: made again)
        }
        {
            auto noise = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
                nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/sky/CloudNoise.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
                if (!shader)
                    return nullptr;
                nvrhi::ComputePipelineDesc pipelineDesc;
                pipelineDesc.CS = shader;
                pipelineDesc.bindingLayouts = { m_cloudNoiseLayout };
                return m_device->createComputePipeline(pipelineDesc);
            };
            m_cloudNoiseMake = noise("MakeNoise");
        }
        m_pdfBasePipeline = create("PdfBase");
        m_pdfDownPipeline = create("PdfDown");
        m_averagePipeline = create("Average");
        m_tablesValid = false;
        m_environmentValid = false;
        return m_transmittancePipeline && m_multiScatteringPipeline && m_environmentPipeline && m_cloudsPipeline && m_pdfBasePipeline
            && m_pdfDownPipeline;
    }

    void SkyPass::Update(nvrhi::ICommandList* commandList, const shader::SkyPassConstants& constants, const SurfaceBlock& engine,
        const SurfaceBlock* material, nvrhi::IDescriptorTable* textures)
    {
        const SkyRedraw redraw = DecideSkyRedraw(constants, m_environmentValid ? &m_last : nullptr, m_tablesValid ? &m_tablesAtmosphere : nullptr);
        if (!redraw.anything)
            return;
        m_last = constants;
        m_environmentValid = true;
        ++m_version;
        const bool wasSunLit = m_sunLit;
        m_sunLit = redraw.sunLit;
        m_lit = redraw.lit && m_transmittancePipeline && m_multiScatteringPipeline && m_environmentPipeline && m_cloudsPipeline
            && m_pdfBasePipeline && m_pdfDownPipeline && m_averagePipeline;
        if (!m_lit)
        {
            commandList->clearTextureFloat(m_environment, nvrhi::AllSubresources, nvrhi::Color(0.f));   // no sun: a black sky
            commandList->clearTextureFloat(m_clearSky, nvrhi::AllSubresources, nvrhi::Color(0.f));
            // (Read through the bindless table by the passes after, which nvrhi doesn't track: back to
            // a readable state now, not at the end of the command list.)
            commandList->setTextureState(m_clearSky, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            commandList->commitBarriers();
            m_clearSkyValid = false;
            commandList->clearTextureFloat(m_pdf, nvrhi::AllSubresources, nvrhi::Color(0.f));
            commandList->clearTextureFloat(m_average, nvrhi::AllSubresources, nvrhi::Color(0.f));
            return;
        }
        commandList->writeBuffer(m_constants, &constants, sizeof(constants));
        {
            // The engine's block as the scene's passes have it: the time (the clouds drift with it; a Sky
            // shader has its own, SkyInput.time), the clouds and their shader's values.
            commandList->writeBuffer(m_properties, &engine, sizeof(engine), 0);
            const SurfaceBlock noEffect = NoSurfaceEffectBlock();   // (the Surface Effect's block's place: nothing here reads it)
            commandList->writeBuffer(m_properties, &noEffect, sizeof(noEffect), kSurfaceEffectOffset);
            const SurfaceBlock none = {};
            commandList->writeBuffer(m_properties, material ? material : &none, sizeof(SurfaceBlock), kSkyBlockOffset);
            commandList->writeBuffer(m_properties, &m_computeBlock, sizeof(m_computeBlock), kComputeBlockOffset);
        }
        static_assert(ATMOSPHERE_GROUP_SIZE == SKY_GROUP_SIZE, "one group size for every sky pass");
        auto run = [&](nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* set, uint32_t width, uint32_t height) {
            nvrhi::ComputeState state;
            state.pipeline = pipeline;
            state.bindings = { set, textures };
            commandList->setComputeState(state);
            commandList->dispatch((width + SKY_GROUP_SIZE - 1) / SKY_GROUP_SIZE, (height + SKY_GROUP_SIZE - 1) / SKY_GROUP_SIZE);
        };
        if (redraw.sunLit && (redraw.tables || !m_tablesValid || !wasSunLit))   // (the sun back: everything again, it's cheap)
        {
            run(m_transmittancePipeline, m_transmittanceSet, ATMOSPHERE_TRANSMITTANCE_WIDTH, ATMOSPHERE_TRANSMITTANCE_HEIGHT);
            run(m_multiScatteringPipeline, m_multiScatteringSet, ATMOSPHERE_MULTISCATTER_SIZE, ATMOSPHERE_MULTISCATTER_SIZE);
            m_tablesAtmosphere = constants.atmosphere;
            m_tablesValid = true;
        }
        // The sky without clouds only when the sky changed: drifting clouds alone (every frame) put
        // themselves in front of the same sky again.
        if (!m_clearSkyValid || redraw.tables || std::memcmp(&constants, &m_clearSkyFor, offsetof(shader::SkyPassConstants, cloudShader)) != 0)
        {
            run(m_environmentPipeline, m_environmentSet, SKY_ENVIRONMENT_WIDTH, SKY_ENVIRONMENT_HEIGHT);
            m_clearSkyFor = constants;
            m_clearSkyValid = true;
        }
        run(m_cloudsPipeline, m_cloudsSet, SKY_ENVIRONMENT_WIDTH, SKY_ENVIRONMENT_HEIGHT);   // (the clouds in front: K4a)
        // Its average (one group), then where it is bright: the table, then each halving down to one cell.
        {
            nvrhi::ComputeState state;
            state.pipeline = m_averagePipeline;
            state.bindings = { m_averageSet, textures };
            commandList->setComputeState(state);
            commandList->dispatch(1, 1);
        }
        run(m_pdfBasePipeline, m_pdfSets[0], SKY_PDF_SIZE, SKY_PDF_SIZE);
        for (uint32_t level = 1; level < SKY_PDF_MIPS; ++level)
        {
            const uint32_t size = std::max(uint32_t(SKY_PDF_SIZE) >> level, 1u);
            run(m_pdfDownPipeline, m_pdfSets[level], size, size);
        }
    }

    void SkyPass::UpdateCloudShadows(nvrhi::ICommandList* commandList, const SurfaceBlock& engine, bool moving, nvrhi::IDescriptorTable* textures)
    {
        shader::EngineBlock clouds;
        std::memcpy(&clouds, engine.data(), sizeof(clouds));
        if (clouds.cloudShader == CLOUD_SHADER_NONE || !(clouds.cloudShadows > 0.f) || clouds.cloudShadowTexture < 0 || !m_cloudShadowPipeline)
            return;
        // Still clouds: only when something about them (or where the map lies) changed.
        // (The clouds' own words and their shader's block: not the sea's after them, which change every
        // frame while there is one.)
        const size_t from = offsetof(shader::EngineBlock, cloudShader) / 4, to = offsetof(shader::EngineBlock, oceanCascades) / 4;
        const size_t block = CLOUD_BLOCK_OFFSET / 4;
        const size_t volume = offsetof(shader::EngineBlock, cloudThickness) / 4;   // (the slab and the panorama: K4b-2)
        const bool same = m_cloudShadowValid && std::equal(engine.begin() + from, engine.begin() + to, m_cloudShadowFor.begin() + from)
            && std::equal(engine.begin() + volume, engine.begin() + block, m_cloudShadowFor.begin() + volume)
            && std::equal(engine.begin() + block, engine.end(), m_cloudShadowFor.begin() + block)
            && (clouds.cloudThickness <= 0.f || all(m_last.sunDirection == m_cloudShadowSun));
        if (!moving && same)
            return;
        m_cloudShadowFor = engine;
        m_cloudShadowSun = m_last.sunDirection;
        m_cloudShadowValid = true;
        // (The constants as last drawn: a volatile buffer is written in each command list it's used in.)
        commandList->writeBuffer(m_constants, &m_last, sizeof(m_last));
        commandList->writeBuffer(m_properties, &engine, sizeof(engine), 0);
        nvrhi::ComputeState state;
        state.pipeline = m_cloudShadowPipeline;
        state.bindings = { m_cloudShadowSet, textures };
        commandList->setComputeState(state);
        commandList->dispatch((kCloudShadowSize + SKY_GROUP_SIZE - 1) / SKY_GROUP_SIZE, (kCloudShadowSize + SKY_GROUP_SIZE - 1) / SKY_GROUP_SIZE);
        // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
        commandList->setTextureState(m_cloudShadow, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
    }

    void SkyPass::MakeCloudNoise(nvrhi::ICommandList* commandList)
    {
        if (m_cloudNoiseMade || !m_cloudNoiseMake)
            return;
        struct { uint32_t size, kind, pad0, pad1; } constants = {};
        auto run = [&](nvrhi::IComputePipeline* pipeline, nvrhi::ITexture* texture, uint32_t level, nvrhi::ITexture* read,
                       uint32_t readLevel, uint32_t size, uint32_t kind) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, 16),
                nvrhi::BindingSetItem::Texture_UAV(0, texture, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet(level, 1, 0, 1)),
                nvrhi::BindingSetItem::Texture_SRV(0, read, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet(readLevel, 1, 0, 1)),
            };
            // (Kept: the compute state holds a plain pointer to the set, which must outlive this frame's
            // command list; a temporary handle here was freed before the dispatch read it.)
            m_cloudNoiseSets.push_back(m_device->createBindingSet(setDesc, m_cloudNoiseLayout));
            nvrhi::ComputeState state;
            state.pipeline = pipeline;
            state.bindings = { m_cloudNoiseSets.back() };
            commandList->setComputeState(state);
            constants.size = size;
            constants.kind = kind;
            commandList->setPushConstants(&constants, sizeof(constants));
            const uint32_t groups = (size + 3) / 4;
            commandList->dispatch(groups, groups, groups);
        };
        // Each texture (one level; the SRV slot gets the other texture, unused).
        run(m_cloudNoiseMake, m_cloudShape, 0, m_cloudDetail, 0, kCloudShapeTexels, 0);
        run(m_cloudNoiseMake, m_cloudDetail, 0, m_cloudShape, 0, kCloudDetailTexels, 1);
        // (Read through the bindless table by every pass after, which nvrhi doesn't track.)
        commandList->setTextureState(m_cloudShape, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(m_cloudDetail, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
        m_cloudNoiseMade = true;
    }

    void SkyPass::UpdateCloudPanorama(nvrhi::ICommandList* commandList, const SurfaceBlock& engine, bool moving, const float3& camera,
        const float3& sunDir, const float3& sunIrradiance, nvrhi::IDescriptorTable* textures)
    {
        shader::EngineBlock clouds;
        std::memcpy(&clouds, engine.data(), sizeof(clouds));
        m_cloudPanoramaMarched = false;
        if (!m_cloudPanoramaPipeline || !CloudPanoramaDrawn(clouds))
            return;
        if (!m_cloudPanoramaCleared)
        {
            commandList->clearTextureFloat(m_cloudPanorama, nvrhi::AllSubresources, nvrhi::Color(0.f, 0.f, 0.f, 1.f));   // (clear sky)
            m_cloudPanoramaCleared = true;
        }
        const uint32_t framesPerTurn = m_panoramaHalfRate ? 2u : 1u;
        // The sun (SceneClouds.h, kPanoramaSunFastDegrees): moving fast, set or risen, it starts the
        // panorama over (its key's sun follows it); moving slowly, the key keeps the sun of the last
        // start and the march blends the new one in.
        const bool sunFast = PanoramaSunChanged(sunDir, sunIrradiance, m_panoramaLastSun, m_panoramaLastSunLight,
            kPanoramaSunFastDegrees, kPanoramaSunFastLight);
        const bool sunMoved = sunDir.x != m_panoramaLastSun.x || sunDir.y != m_panoramaLastSun.y || sunDir.z != m_panoramaLastSun.z
            || sunIrradiance.x != m_panoramaLastSunLight.x || sunIrradiance.y != m_panoramaLastSunLight.y
            || sunIrradiance.z != m_panoramaLastSunLight.z;
        m_panoramaLastSun = sunDir;
        m_panoramaLastSunLight = sunIrradiance;
        if (sunFast)
        {
            m_panoramaSun = sunDir;
            m_panoramaSunLight = sunIrradiance;
        }
        const PanoramaPlan plan = PlanCloudPanorama(PanoramaKey(engine, m_panoramaSun, m_panoramaSunLight), m_cloudPanoramaKey, m_cloudPanoramaFrame,
            moving || sunMoved, length(camera - m_cloudPanoramaCamera) > kPanoramaMoveMetres, kPanoramaSettledRounds, framesPerTurn);
        // The clouds' own settings changed (an edit, not the sun or the camera): the whole sky again in
        // a sixteenth of the frames, so a slider answers at once (four times the cost, for 16 frames).
        const uint32_t settings = CloudVersion(engine);
        struct LastEngine
        {
            SkyPass& pass;
            const SurfaceBlock& now;
            ~LastEngine() { pass.m_panoramaLastEngine = now; }
        } keepLast{ *this, engine };
        const bool edited = settings != m_cloudSettingsFor;
        if (edited)
        {
            m_cloudSettingsFor = settings;
            m_cloudPanoramaQuick = kPanoramaQuickStep * kPanoramaQuickStep;
            m_panoramaQuickSun = sunDir;
        }
        // The sun moved far (dragged in the editor): quick too, so the sky catches up in a quarter of a
        // second (2026-10-26). Moved slowly, as a day goes by, it stays at the usual rate.
        else if (!m_panoramaNoFill && sunFast && PanoramaSunMovedFar(sunDir, m_panoramaQuickSun))
        {
            m_cloudPanoramaQuick = kPanoramaQuickStep * kPanoramaQuickStep;
            m_panoramaQuickSun = sunDir;
        }
        if (plan.startOver)
        {
            // Why, in the log (the first few times, then every hundredth): the player's clouds kept
            // flickering between sharp and soft, a restart the editor didn't have (2026-10-26).
            ++m_panoramaRestarts;
            if (m_panoramaRestarts <= 12 || m_panoramaRestarts % 100 == 0)
            {
                std::string why;
                if (edited)
                {
                    // (The first byte of the clouds' values that changed: which setting.)
                    size_t at = 0;
                    for (size_t i = 0; i < engine.size() * 4 && at == 0; ++i)
                        if (reinterpret_cast<const uint8_t*>(engine.data())[i] != reinterpret_cast<const uint8_t*>(m_panoramaLastEngine.data())[i]
                            && (i >= CLOUD_BLOCK_OFFSET || (i >= offsetof(shader::EngineBlock, cloudShader) && i < offsetof(shader::EngineBlock, cloudShadowTexture))
                                || i >= offsetof(shader::EngineBlock, cloudThickness)))
                            at = i;
                    why = "the clouds' values changed (byte " + std::to_string(at) + ")";
                }
                else if (length(camera - m_cloudPanoramaCamera) > kPanoramaMoveMetres)
                    why = "the camera moved more than " + std::to_string(int(kPanoramaMoveMetres)) + " m";
                else
                    why = "the sun changed";
                donut::log::debug("Cloud panorama: drawn again from the start (%s; %u times so far)", why.c_str(), m_panoramaRestarts);
            }
            m_cloudPanoramaKey = PanoramaKey(engine, m_panoramaSun, m_panoramaSunLight);
            m_cloudPanoramaCamera = camera;
            m_cloudPanoramaFrame = 0;
            // (An edit's shapes not all redrawn yet when the sun moves on: still filled in.)
            m_panoramaFillShape = edited || (m_panoramaFillShape && m_panoramaFresh != ~uint64_t(0));
            m_panoramaFresh = 0;
        }
        if (!plan.march && m_cloudPanoramaQuick == 0)
            return;
        m_cloudPanoramaMarched = true;
        const bool quick = m_cloudPanoramaQuick > 0;
        const uint32_t step = quick ? kPanoramaQuickStep : CLOUD_PANORAMA_STEP;
        PanoramaConstants constants = Zeroed<PanoramaConstants>();
        constants.camera = camera;
        // (The quick turns go on across edits too: a slider dragged every frame would otherwise redraw
        // only the same first sixteenth, the dots a moving sun once drew.)
        // (At half the rate, each turn takes two frames: the even rows of blocks, then the odd.)
        const bool half = !quick && m_panoramaHalfRate;
        constants.turn = quick ? m_cloudPanoramaQuickTurn % (kPanoramaQuickStep * kPanoramaQuickStep)
                               : (half ? m_cloudPanoramaTurn / 2u : m_cloudPanoramaTurn) % (CLOUD_PANORAMA_STEP * CLOUD_PANORAMA_STEP);
        constants.step = step;
        constants.flags = (half ? CLOUD_PANORAMA_HALF | ((m_cloudPanoramaTurn & 1u) != 0u ? CLOUD_PANORAMA_ODD : 0u) : 0u)
            | (m_panoramaLightEveryStep ? CLOUD_PANORAMA_LIGHT_EVERY_STEP : 0u) | (m_panoramaCoarseNear ? CLOUD_PANORAMA_COARSE_NEAR : 0u);
        const uint64_t fresh = m_panoramaFresh | PanoramaCellsMarched(constants.turn, step);
        constants.freshLow = uint32_t(fresh);
        constants.freshHigh = uint32_t(fresh >> 32);
        constants.flags |= m_panoramaFillShape ? CLOUD_PANORAMA_FILL_SHAPE : 0u;
        const bool filling = !m_panoramaNoFill && m_cloudPanoramaFillPipeline && fresh != ~uint64_t(0);
        if (filling && fresh != m_panoramaFillTableFor)
        {
            uint32_t table[kPanoramaFillWords];
            PanoramaFillTable(fresh, table);
            commandList->writeBuffer(m_cloudPanoramaFillTable, table, sizeof(table));
            m_panoramaFillTableFor = fresh;
        }
        m_panoramaFresh = fresh;
        if (quick)
        {
            --m_cloudPanoramaQuick;
            ++m_cloudPanoramaQuickTurn;
        }
        else
            ++m_cloudPanoramaTurn;
        constants.sunDirection = sunDir;   // (the sun now: a slowly moving one is blended in)
        constants.replace = plan.replace || quick ? 1u : 0u;
        constants.sunIrradiance = sunIrradiance;
        constants.frame = m_cloudPanoramaFrame;
        ++m_cloudPanoramaFrame;
        commandList->writeBuffer(m_properties, &engine, sizeof(engine), 0);
        const uint32_t noBrightest = 0;
        commandList->writeBuffer(m_cloudPanoramaProbe, &noBrightest, sizeof(noBrightest), 64);
        nvrhi::ComputeState state;
        state.pipeline = m_cloudPanoramaPipeline;
        state.bindings = { m_cloudPanoramaSet, textures };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        const uint32_t blocksWide = CLOUD_PANORAMA_WIDTH / step, blocksHigh = CLOUD_PANORAMA_HEIGHT / step / (half ? 2u : 1u);
        commandList->dispatch((blocksWide + 7) / 8, (blocksHigh + 7) / 8);
        // The texels not redrawn since the change, filled in from the nearest that are (a UAV barrier
        // between: nvrhi puts one between dispatches writing the same texture).
        if (filling)
        {
            state.pipeline = m_cloudPanoramaFillPipeline;
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->dispatch(CLOUD_PANORAMA_WIDTH / 8, CLOUD_PANORAMA_HEIGHT / 8);
        }
        // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
        commandList->setTextureState(m_cloudPanorama, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
    }

    void SkyPass::PrepareCloudCover(bool wanted, uint32_t key, const donut::math::float2& camera, float time)
    {
        wanted = wanted && m_cloudCoverPipeline;
        static const CloudCoverCopy none;
        const CloudCoverPlan plan = PlanCloudCover(wanted, key, camera, time, m_coverReady >= 0 ? m_coverCopies[m_coverReady] : none,
            m_coverMaking >= 0, m_coverMaking >= 0 ? m_coverCopies[m_coverMaking] : none);
        if (plan.dropReady)
            m_coverReady = -1;
        if (!wanted)
            m_coverMaking = -1;
        if (plan.start)
        {
            m_coverMaking = m_coverReady == 0 ? 1 : 0;
            CloudCoverCopy& copy = m_coverCopies[m_coverMaking];
            copy.made = false;
            copy.centre = camera;
            copy.time = time;
            copy.key = key;
            m_coverRow = 0;
        }
    }

    void SkyPass::RecordCloudCover(nvrhi::ICommandList* commandList, const SurfaceBlock& engine, nvrhi::IDescriptorTable* textures)
    {
        if (m_coverMaking < 0 || !m_cloudCoverPipeline)
            return;
        const CloudCoverCopy& copy = m_coverCopies[m_coverMaking];
        commandList->writeBuffer(m_properties, &engine, sizeof(engine), 0);
        struct
        {
            donut::math::float2 centre;
            float time;
            uint32_t firstRow;
        } constants = { copy.centre, copy.time, m_coverRow };
        static_assert(sizeof(constants) == 16, "CloudCoverConstants: as sky/CloudCover.hlsl lays them out");
        nvrhi::ComputeState state;
        state.pipeline = m_cloudCoverPipeline;
        state.bindings = { m_cloudCoverSets[m_coverMaking], textures };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch(CLOUD_COVER_SIZE / 8, CLOUD_COVER_ROWS / 8);
        // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
        commandList->setTextureState(m_cloudCover[m_coverMaking], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
        m_coverRow += CLOUD_COVER_ROWS;
        if (m_coverRow >= CLOUD_COVER_SIZE)
        {
            // Finished: read from the next frame on.
            m_coverCopies[m_coverMaking].made = true;
            m_coverReady = m_coverMaking;
            m_coverMaking = -1;
        }
    }

    void SkyPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kSky, m_constants, m_properties, m_transmittance, m_multiScattering, m_environment, m_clearSky,
            m_cloudShadow, m_cloudPanorama, m_cloudPanoramaProbe, m_cloudPanoramaFillTable, m_cloudCover, m_cloudShape, m_cloudDetail,
            m_average, m_pdf);
    }
}

// RayEngine - fills the scene's Volumes (VolumePass.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/VolumePass.h"

#include "stats/GpuMemoryTally.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <donut/core/log.h>
#include <donut/engine/ShaderFactory.h>

using namespace donut;
using namespace donut::math;

namespace ray
{
    static constexpr uint32_t kIdleFrames = 120;   // (their memory given back after this many without any, or with half the room unused)

    VolumePass::VolumePass(nvrhi::IDevice* device, std::shared_ptr<engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device), m_shaderFactory(std::move(shaderFactory)), m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::VolumeFillConstants)),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Sampler(1),
            nvrhi::BindingLayoutItem::RawBuffer_UAV(9),
            nvrhi::BindingLayoutItem::Texture_UAV(10),
            nvrhi::BindingLayoutItem::Texture_UAV(11),
        };
        m_layout = m_device->createBindingLayout(layout);

        // (Laid out as the scene's property buffer: the engine's blocks, then theirs where materials' would be.)
        nvrhi::BufferDesc properties;
        properties.byteSize = SurfaceBlockOffset(0) + VOLUMES_MOST * sizeof(SurfaceBlock);
        properties.canHaveRawViews = true;
        properties.initialState = nvrhi::ResourceStates::ShaderResource;
        properties.keepInitialState = true;
        properties.debugName = "VolumeProperties";
        m_properties = m_device->createBuffer(properties);
        nvrhi::BufferDesc boxes;
        boxes.byteSize = VOLUMES_MOST * sizeof(shader::VolumeBox);
        boxes.structStride = sizeof(shader::VolumeBox);
        boxes.initialState = nvrhi::ResourceStates::ShaderResource;
        boxes.keepInitialState = true;
        boxes.debugName = "VolumeBoxes";
        m_boxes = m_device->createBuffer(boxes);
        nvrhi::BufferDesc most;
        most.byteSize = VOLUMES_MOST * 4;
        most.canHaveRawViews = true;
        most.canHaveUAVs = true;
        most.initialState = nvrhi::ResourceStates::ShaderResource;
        most.keepInitialState = true;
        most.debugName = "VolumeMost";
        m_most = m_device->createBuffer(most);

        nvrhi::SamplerDesc sampler;
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        sampler.setAllFilters(true);
        m_sampler = m_device->createSampler(sampler);

        nvrhi::TextureDesc none;
        none.dimension = nvrhi::TextureDimension::Texture3D;
        none.width = none.height = none.depth = 1;
        none.format = nvrhi::Format::RGBA16_FLOAT;
        none.isUAV = true;
        none.initialState = nvrhi::ResourceStates::ShaderResource;
        none.keepInitialState = true;
        none.debugName = "NoVolumes";
        m_none = m_device->createTexture(none);
        none.debugName = "VolumeNoGlow";
        m_noGlowOut = m_device->createTexture(none);
    }

    bool VolumePass::Ready(bool wait)
    {
        if (!m_tried)
        {
            m_tried = true;
            std::erase_if(m_dropped, [](const auto& old) { return old.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/fog/VolumeFill.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
            {
                log::warning("Volumes: their shader didn't load, so none are drawn.");
                return false;
            }
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout, m_bindlessLayout };
            m_making = std::async(std::launch::async, [device = m_device, desc] { return device->createComputePipeline(desc); });
        }
        if (m_making.valid() && (wait || m_making.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
        {
            m_pipeline = m_making.get();
            if (!m_pipeline)
                log::warning("Volumes: their shader can't run on this graphics card, so none are drawn.");
        }
        return m_pipeline != nullptr;
    }

    void VolumePass::ReloadShaders()
    {
        m_pipeline = nullptr;
        if (m_making.valid())
            m_dropped.push_back(std::move(m_making));
        m_tried = false;
        m_filled.clear();
    }

    void VolumePass::MakeTextures(const uint3& size, bool glow)
    {
        nvrhi::TextureDesc desc;
        desc.dimension = nvrhi::TextureDimension::Texture3D;
        desc.width = size.x;
        desc.height = size.y;
        desc.depth = size.z;
        desc.format = nvrhi::Format::RGBA16_FLOAT;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "VolumeShape";
        m_shape = m_device->createTexture(desc);
        desc.debugName = "VolumeGlow";
        m_glow = glow ? m_device->createTexture(desc) : nullptr;
        m_size = size;
        m_set = nullptr;
        m_lightsSet = nullptr;
        m_filled.clear();
    }

    bool VolumePass::Update(nvrhi::ICommandList* commandList, const std::vector<VolumeSeen>& volumes, const std::vector<Look>& looks,
        const SurfaceBlock& engine, const SurfaceBlock& compute, bool everyFrame, bool wait, nvrhi::IDescriptorTable* bindless, Profiler* profiler)
    {
        const uint32_t before = m_count;
        m_count = 0;
        m_glowLights.clear();
        m_lightFills.clear();
        if (volumes.empty() || looks.size() != volumes.size() || volumes.size() > VOLUMES_MOST || !Ready(wait))
        {
            if (before != 0)
                ++m_version;
            if (m_shape && ++m_idle >= kIdleFrames)
            {
                // (NVRHI frees them once the graphics card is done; the passes bind the stand-in.)
                m_shape = nullptr;
                m_glow = nullptr;
                m_set = nullptr;
                m_lightsSet = nullptr;
                m_lightsSetFor = nullptr;
                m_size = uint3(0u);
                m_filled.clear();
            }
            return false;
        }
        m_idle = 0;
        uint3 needed;
        const std::vector<uint3> places = VolumeAtlasPlaces(volumes, needed);
        const bool glow = std::any_of(looks.begin(), looks.end(), [](const Look& look) { return look.glows; });
        // (Made again when they don't fit, or fit twice over for a while.)
        const uint64_t cells = uint64_t(needed.x) * needed.y * needed.z;
        m_roomy = cells * 2 <= uint64_t(m_size.x) * m_size.y * m_size.z ? m_roomy + 1 : 0;
        if (!m_shape || any(needed > m_size) || (glow && !m_glow) || m_roomy >= kIdleFrames)
        {
            MakeTextures(!m_shape || m_roomy >= kIdleFrames ? needed : max(needed, m_size), glow || (m_glow && m_roomy < kIdleFrames));
            m_roomy = 0;
        }
        if (!m_set)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::VolumeFillConstants)),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, m_properties),
                nvrhi::BindingSetItem::Sampler(1, m_sampler),
                nvrhi::BindingSetItem::RawBuffer_UAV(9, m_most),
                nvrhi::BindingSetItem::Texture_UAV(10, m_shape),
                nvrhi::BindingSetItem::Texture_UAV(11, m_glow ? m_glow : m_noGlowOut),
            };
            m_set = m_device->createBindingSet(set, m_layout);
        }

        std::vector<shader::VolumeBox> boxes;
        std::vector<uint32_t> toFill;
        std::vector<shader::VolumeFillConstants> fills;
        m_filled.resize(volumes.size(), 0);
        for (uint32_t i = 0; i < uint32_t(volumes.size()); ++i)
        {
            boxes.push_back(VolumeBoxFrom(volumes[i], places[i], m_size));
            fills.push_back(VolumeFillFrom(volumes[i], places[i], i, uint32_t(SurfaceBlockOffset(i) / sizeof(SurfaceBlock))));
            // What its cells depend on (FNV-1a): never 0, which is "not filled".
            uint64_t hash = 1469598103934665603ull;
            const auto add = [&](const void* data, size_t size) {
                const unsigned char* bytes = static_cast<const unsigned char*>(data);
                for (size_t b = 0; b < size; ++b)
                    hash = (hash ^ bytes[b]) * 1099511628211ull;
            };
            add(&fills.back(), sizeof(fills.back()));
            add(looks[i].block.data(), sizeof(SurfaceBlock));
            if (looks[i].animated)
                add(engine.data(), sizeof(SurfaceBlock));   // (the time and the wind: frozen while the Reference gathers its picture)
            hash |= 1u;
            if (m_filled[i] != hash || everyFrame)
            {
                if (m_filled[i] != hash)
                    ++m_version;
                m_filled[i] = hash;
                toFill.push_back(i);
            }
        }
        if (boxes.size() != m_boxesWritten.size() || std::memcmp(boxes.data(), m_boxesWritten.data(), boxes.size() * sizeof(boxes[0])) != 0)
        {
            commandList->writeBuffer(m_boxes, boxes.data(), boxes.size() * sizeof(boxes[0]));
            m_boxesWritten = boxes;
            ++m_version;
        }
        if (!toFill.empty())
        {
            GpuScope timing(profiler, commandList, "Volumes (their shaders)");
            std::vector<SurfaceBlock> blocks(size_t(SurfaceBlockOffset(0) / sizeof(SurfaceBlock)) + volumes.size());
            blocks[0] = engine;
            blocks[size_t(kSurfaceEffectOffset / sizeof(SurfaceBlock))] = NoSurfaceEffectBlock();
            blocks[size_t(kSkyBlockOffset / sizeof(SurfaceBlock))] = NoSkyDetailBlock();
            blocks[size_t(kComputeBlockOffset / sizeof(SurfaceBlock))] = compute;
            for (size_t i = 0; i < looks.size(); ++i)
                blocks[size_t(SurfaceBlockOffset(uint32_t(i)) / sizeof(SurfaceBlock))] = looks[i].block;
            commandList->writeBuffer(m_properties, blocks.data(), blocks.size() * sizeof(SurfaceBlock));
            if (toFill.size() == volumes.size())
                commandList->clearBufferUInt(m_most, 0u);
            else
                for (const uint32_t i : toFill)
                {
                    const uint32_t zero = 0;
                    commandList->writeBuffer(m_most, &zero, sizeof(zero), uint64_t(i) * 4);
                }
            for (const uint32_t i : toFill)
            {
                nvrhi::ComputeState state;
                state.pipeline = m_pipeline;
                state.bindings = { m_set, bindless };
                commandList->setComputeState(state);
                commandList->setPushConstants(&fills[i], sizeof(fills[i]));
                commandList->dispatch(fills[i].cells.x / VOLUME_GROUP, fills[i].cells.y / VOLUME_GROUP, fills[i].cells.z / VOLUME_GROUP);
            }
        }
        uint32_t lights = 0;
        for (size_t i = 0; i < volumes.size(); ++i)
            if (looks[i].glows && volumes[i].lights)
            {
                const uint3 chunks = VolumeLightChunks(volumes[i].cells);
                m_glowLights.push_back({ volumes[i].entity, chunks.x * chunks.y * chunks.z });
                m_lightFills.push_back(VolumeLightsFrom(volumes[i], places[i], lights));
                lights += m_glowLights.back().count;
            }
        m_count = uint32_t(volumes.size());
        if (m_count != before)
            ++m_version;
        return true;
    }

    void VolumePass::WriteLights(nvrhi::ICommandList* commandList, nvrhi::IBuffer* lights, uint32_t firstLight)
    {
        if (!lights || !m_glow || m_lightFills.empty())
            return;
        if (!m_lightsTried)
        {
            m_lightsTried = true;
            nvrhi::BindingLayoutDesc layout;
            layout.visibility = nvrhi::ShaderType::Compute;
            layout.bindings = {
                nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::VolumeLightConstants)),
                nvrhi::BindingLayoutItem::Texture_SRV(0),
                nvrhi::BindingLayoutItem::Sampler(0),
                nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
            };
            m_lightsLayout = m_device->createBindingLayout(layout);
            nvrhi::SamplerDesc sampler;
            sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
            sampler.setAllFilters(true);
            m_lightsSampler = m_device->createSampler(sampler);
            nvrhi::ComputePipelineDesc desc;
            desc.CS = m_shaderFactory->CreateShader("rayengine/fog/VolumeLights.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
            desc.bindingLayouts = { m_lightsLayout };
            if (desc.CS)
                m_lightsPipeline = m_device->createComputePipeline(desc);
            if (!m_lightsPipeline)
                log::warning("Volumes: the shader that makes their glow into lights didn't load, so they glow without lighting the scene.");
        }
        if (!m_lightsPipeline)
            return;
        if (!m_lightsSet || m_lightsSetFor != lights)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::VolumeLightConstants)),
                nvrhi::BindingSetItem::Texture_SRV(0, m_glow),
                nvrhi::BindingSetItem::Sampler(0, m_lightsSampler),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, lights),
            };
            m_lightsSet = m_device->createBindingSet(set, m_lightsLayout);
            m_lightsSetFor = lights;
        }
        nvrhi::ComputeState state;
        state.pipeline = m_lightsPipeline;
        state.bindings = { m_lightsSet };
        commandList->setEnableUavBarriersForBuffer(lights, false);   // (each writes its own)
        for (shader::VolumeLightConstants fill : m_lightFills)
        {
            fill.firstLight += firstLight;
            commandList->setComputeState(state);
            commandList->setPushConstants(&fill, sizeof(fill));
            commandList->dispatch(fill.chunks.x, fill.chunks.y, fill.chunks.z);
        }
        commandList->setEnableUavBarriersForBuffer(lights, true);
    }

    uint64_t VolumePass::MemoryBytes() const
    {
        return m_shape ? uint64_t(m_size.x) * m_size.y * m_size.z * (m_glow ? 16 : 8) : 0;
    }

    void VolumePass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kFog, m_shape, m_glow, m_properties, m_boxes, m_most, m_none, m_noGlowOut);
    }
}

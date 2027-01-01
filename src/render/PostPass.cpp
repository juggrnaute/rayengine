// RayEngine - the post pass.
// Copyright (c) 2026 RayEngine contributors.

#include "render/PostPass.h"
#include "render/SunFlare.h"
#include "stats/GpuMemoryTally.h"
#include "render/Zeroed.h"
#include "post/AutoExposure.h"
#include "post/DepthOfField.h"
#include "post/Grading.h"
#include "post/PostParameters.h"
#include "stats/Profiler.h"

#include <donut/engine/ShaderFactory.h>
#include <donut/core/log.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

using namespace donut;
using namespace donut::math;

namespace ray
{
    static_assert(sizeof(shader::PostConstants) <= 128, "PostConstants must fit in 128 bytes of push constants");
    // (HLSL packing: the float3 tint then toneMapper share one 16-byte row; a change here must keep that.)
    static_assert(sizeof(shader::PostConstants) == 64, "PostConstants must match Post.hlsl's layout");
    static_assert(offsetof(shader::PostConstants, toneMapper) == 44, "PostConstants must match Post.hlsl's layout");
    static_assert(sizeof(shader::PostFinalConstants) == 176, "PostFinalConstants must match Post.hlsl's layout");
    static_assert(sizeof(shader::GradingConstants) == 208, "GradingConstants must match GradingLut.hlsl's layout");
    static_assert(sizeof(shader::ExposureConstants) <= 128, "ExposureConstants must fit in push constants");

    PostPass::PostPass(nvrhi::IDevice* device, std::shared_ptr<engine::ShaderFactory> shaderFactory)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::PostConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(2),
            nvrhi::BindingLayoutItem::Texture_SRV(3),
            nvrhi::BindingLayoutItem::Texture_SRV(4),
            nvrhi::BindingLayoutItem::Texture_SRV(5),
            nvrhi::BindingLayoutItem::Texture_SRV(6),
            nvrhi::BindingLayoutItem::Texture_SRV(7),
        };
        m_layout = m_device->createBindingLayout(layoutDesc);
        nvrhi::TextureDesc far;
        far.width = far.height = 1;
        far.format = nvrhi::Format::R32_FLOAT;
        far.isRenderTarget = true;   // (so it can be cleared)
        far.initialState = nvrhi::ResourceStates::ShaderResource;
        far.keepInitialState = true;
        far.debugName = "PostNoDepth";
        m_noDepth = m_device->createTexture(far);
        m_finalConstants = m_device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::PostFinalConstants), "PostFinal", 16));

        // The grading table, its settings and its step's bindings.
        nvrhi::BindingLayoutDesc gradingDesc;
        gradingDesc.visibility = nvrhi::ShaderType::Compute;
        gradingDesc.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
        };
        m_gradingLayout = m_device->createBindingLayout(gradingDesc);
        m_gradingConstants = m_device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::GradingConstants), "GradingConstants", 16));
        nvrhi::TextureDesc table;
        table.dimension = nvrhi::TextureDimension::Texture3D;
        table.width = table.height = table.depth = GRADING_LUT_SIZE;
        table.format = nvrhi::Format::RGBA16_FLOAT;
        table.isUAV = true;
        table.initialState = nvrhi::ResourceStates::ShaderResource;
        table.keepInitialState = true;
        table.debugName = "GradingTable";
        m_gradingTable = m_device->createTexture(table);
        nvrhi::TextureDesc none;
        none.dimension = nvrhi::TextureDimension::Texture3D;
        none.width = none.height = none.depth = 2;
        none.format = nvrhi::Format::RGBA32_FLOAT;
        none.initialState = nvrhi::ResourceStates::ShaderResource;
        none.keepInitialState = true;
        none.debugName = "NoColourLookup";
        m_noLookup = m_device->createTexture(none);

        // Automatic exposure: [0] the stops, [1] the average measured, [2] 1 once measured, [3] unused.
        nvrhi::BindingLayoutDesc exposureDesc;
        exposureDesc.visibility = nvrhi::ShaderType::Compute;
        exposureDesc.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::ExposureConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        m_exposureLayout = m_device->createBindingLayout(exposureDesc);
        nvrhi::BufferDesc exposure;
        exposure.byteSize = 4 * sizeof(float);
        exposure.structStride = sizeof(float);
        exposure.canHaveUAVs = true;
        exposure.initialState = nvrhi::ResourceStates::ShaderResource;
        exposure.keepInitialState = true;
        exposure.debugName = "AutoExposure";
        m_exposure = m_device->createBuffer(exposure);
        nvrhi::BufferDesc copy;
        copy.byteSize = exposure.byteSize;
        copy.cpuAccess = nvrhi::CpuAccessMode::Read;
        copy.initialState = nvrhi::ResourceStates::CopyDest;
        copy.keepInitialState = true;
        copy.debugName = "AutoExposureCopy";
        for (nvrhi::BufferHandle& buffer : m_exposureCopies)
            buffer = m_device->createBuffer(copy);

        nvrhi::SamplerDesc sampler;
        sampler.setAllFilters(true);
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_linear = m_device->createSampler(sampler);

        nvrhi::TextureDesc black;
        black.width = black.height = 1;
        black.format = nvrhi::Format::RGBA16_FLOAT;
        black.isRenderTarget = true;   // (so it can be cleared)
        black.initialState = nvrhi::ResourceStates::ShaderResource;
        black.keepInitialState = true;
        black.debugName = "PostNoBloom";
        m_black = m_device->createTexture(black);
    }

    bool PostPass::CreatePipelines()
    {
        auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/post/Post.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            return m_device->createComputePipeline(desc);
        };
        m_downsample = create("Downsample");
        m_upsample = create("Upsample");
        m_final = create("Final");
        m_sunVisibilityPipeline = create("SunVisibility");
        if (!m_sunVisibilityPipeline)
            log::warning("Post effects: the sun flare's shader didn't load (Lens Flare won't apply).");
        if (!m_sunVisibility)
        {
            // How much of the sun shows, kept from frame to frame (1 x 1).
            nvrhi::TextureDesc desc;
            desc.isUAV = true;
            desc.keepInitialState = true;
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.debugName = "SunVisibility";
            m_sunVisibility = m_device->createTexture(desc);
        }
        m_setsFor = nullptr;
        if (!CreateDepthOfFieldPipelines())
            log::warning("Post effects: the depth of field's shaders didn't load (Depth of Field won't apply).");
        if (!CreateGradingPipelines())
            log::warning("Post effects: the colour grading's or automatic exposure's shaders didn't load (grading and Automatic "
                         "exposure won't apply).");
        return m_downsample && m_upsample && m_final;
    }

    bool PostPass::CreateGradingPipelines()
    {
        nvrhi::ShaderHandle grading = m_shaderFactory->CreateShader("rayengine/post/GradingLut.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        nvrhi::ShaderHandle exposure = m_shaderFactory->CreateShader("rayengine/post/Exposure.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (grading)
        {
            nvrhi::ComputePipelineDesc desc;
            desc.CS = grading;
            desc.bindingLayouts = { m_gradingLayout };
            m_gradingPipeline = m_device->createComputePipeline(desc);
        }
        if (exposure)
        {
            nvrhi::ComputePipelineDesc desc;
            desc.CS = exposure;
            desc.bindingLayouts = { m_exposureLayout };
            m_exposurePipeline = m_device->createComputePipeline(desc);
        }
        return m_gradingPipeline && m_exposurePipeline;
    }

    bool PostPass::CreateDepthOfFieldPipelines()
    {
        if (!m_dofLayout)
        {
            nvrhi::BindingLayoutDesc desc;
            desc.visibility = nvrhi::ShaderType::Compute;
            desc.bindings = {
                nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::DofConstants)),
                nvrhi::BindingLayoutItem::Texture_SRV(0),
                nvrhi::BindingLayoutItem::Texture_SRV(1),
                nvrhi::BindingLayoutItem::Texture_SRV(2),
                nvrhi::BindingLayoutItem::Texture_SRV(3),
                nvrhi::BindingLayoutItem::Sampler(0),
                nvrhi::BindingLayoutItem::Texture_UAV(0),
                nvrhi::BindingLayoutItem::Texture_UAV(1),
                nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2),
            };
            m_dofLayout = m_device->createBindingLayout(desc);
            nvrhi::BufferDesc focus;
            focus.byteSize = 2 * sizeof(float);
            focus.structStride = sizeof(float);
            focus.canHaveUAVs = true;
            focus.initialState = nvrhi::ResourceStates::UnorderedAccess;
            focus.keepInitialState = true;
            focus.debugName = "DofFocus";
            m_focus = m_device->createBuffer(focus);
            nvrhi::TextureDesc spare;
            spare.width = spare.height = 1;
            spare.isUAV = true;
            spare.initialState = nvrhi::ResourceStates::UnorderedAccess;
            spare.keepInitialState = true;
            spare.format = nvrhi::Format::RGBA16_FLOAT;
            spare.debugName = "DofSpare";
            m_dofSpare = m_device->createTexture(spare);
            spare.format = nvrhi::Format::R16_FLOAT;
            spare.debugName = "DofSpareR";
            m_dofSpareR = m_device->createTexture(spare);
        }
        auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/post/DepthOfField.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_dofLayout };
            return m_device->createComputePipeline(desc);
        };
        m_dofFocus = create("Focus");
        m_dofPrepare = create("Prepare");
        m_dofTileMax = create("TileMax");
        m_dofGather = create("Gather");
        m_dofCombine = create("Combine");
        m_dofSetsFor[0] = m_dofSetsFor[1] = nullptr;
        return m_dofFocus && m_dofPrepare && m_dofTileMax && m_dofGather && m_dofCombine;
    }

    nvrhi::ITexture* PostPass::DepthOfField(nvrhi::ICommandList* commandList, nvrhi::ITexture* light, uint32_t width, uint32_t height,
        const PostSettings& settings, const Frame& frame, Profiler* profiler)
    {
        const uint32_t halfWidth = (width + 1) / 2, halfHeight = (height + 1) / 2;
        const uint32_t tilesX = (halfWidth + DOF_TILE - 1) / DOF_TILE, tilesY = (halfHeight + DOF_TILE - 1) / DOF_TILE;
        if (width != m_dofWidth || height != m_dofHeight || !m_dofOutput)
        {
            m_dofWidth = width;
            m_dofHeight = height;
            nvrhi::TextureDesc desc;
            desc.isUAV = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.width = halfWidth;
            desc.height = halfHeight;
            desc.debugName = "DofPrepared";
            m_dofHalf[0] = m_device->createTexture(desc);
            desc.debugName = "DofBlurred";
            m_dofHalf[1] = m_device->createTexture(desc);
            desc.width = width;
            desc.height = height;
            desc.debugName = "DofOutput";
            m_dofOutput = m_device->createTexture(desc);
            desc.format = nvrhi::Format::R16_FLOAT;
            desc.width = tilesX;
            desc.height = tilesY;
            desc.debugName = "DofTiles";
            m_dofTiles = m_device->createTexture(desc);
            m_dofSetsFor[0] = m_dofSetsFor[1] = nullptr;
        }
        if (!m_focusCleared)
        {
            const float zeros[2] = {};
            commandList->writeBuffer(m_focus, zeros, sizeof(zeros));
            m_focusCleared = true;
        }
        if (m_dofSetsFor[0] != light || m_dofSetsFor[1] != frame.depth)
        {
            // Each step's bindings: what it reads and writes, stand-ins in the rest (an image can't be
            // read and written in one step).
            auto make = [&](nvrhi::ITexture* t0, nvrhi::ITexture* t2, nvrhi::ITexture* t3, nvrhi::ITexture* u0, nvrhi::ITexture* u1) {
                nvrhi::BindingSetDesc desc;
                desc.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::DofConstants)),
                    nvrhi::BindingSetItem::Texture_SRV(0, t0),
                    nvrhi::BindingSetItem::Texture_SRV(1, frame.depth),
                    nvrhi::BindingSetItem::Texture_SRV(2, t2),
                    nvrhi::BindingSetItem::Texture_SRV(3, t3),
                    nvrhi::BindingSetItem::Sampler(0, m_linear),
                    nvrhi::BindingSetItem::Texture_UAV(0, u0),
                    nvrhi::BindingSetItem::Texture_UAV(1, u1),
                    nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_focus),
                };
                return m_device->createBindingSet(desc, m_dofLayout);
            };
            m_dofSets[0] = make(light, m_dofHalf[1], m_dofTiles, m_dofSpare, m_dofSpareR);              // Focus
            m_dofSets[1] = make(light, m_dofHalf[1], m_dofTiles, m_dofHalf[0], m_dofSpareR);            // Prepare
            m_dofSets[2] = make(light, m_dofHalf[0], m_dofSpareR, m_dofSpare, m_dofTiles);              // TileMax
            m_dofSets[3] = make(light, m_dofHalf[0], m_dofTiles, m_dofHalf[1], m_dofSpareR);            // Gather
            m_dofSets[4] = make(light, m_dofHalf[1], m_dofTiles, m_dofOutput, m_dofSpareR);             // Combine
            m_dofSetsFor[0] = light;
            m_dofSetsFor[1] = frame.depth;
        }

        const nvrhi::TextureDesc& depthDesc = frame.depth->getDesc();
        shader::DofConstants c = Zeroed<shader::DofConstants>();
        c.fullSize = { width, height };
        c.halfSize = { halfWidth, halfHeight };
        c.depthSize = { depthDesc.width, depthDesc.height };
        c.tiles = { tilesX, tilesY };
        c.focusDistance = settings.focusDistance;
        c.lens = settings.focalLength / settings.aperture;
        c.focalLength = settings.focalLength;
        const float fov = std::clamp(frame.verticalFovDegrees, 1.f, 170.f) * 3.14159265f / 180.f;
        c.pixelsPerUnit = float(height) / (2.f * std::tan(0.5f * fov));
        c.maxRadius = std::max(0.5f * settings.maxBlur * float(height), 1.f);
        c.samples = settings.dofSamples;
        c.autoFocus = settings.autoFocus ? 1u : 0u;
        c.focusBlend = 1.f - std::exp2(-std::clamp(frame.deltaTime, 0.f, 0.25f) * settings.focusSpeed);

        GpuScope timing(profiler, commandList, "Post effects: depth of field");
        nvrhi::ComputeState state;
        auto dispatch = [&](nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* set, uint32_t x, uint32_t y) {
            state.pipeline = pipeline;
            state.bindings = { set };
            commandList->setComputeState(state);
            commandList->setPushConstants(&c, sizeof(c));
            commandList->dispatch(x, y);
        };
        const auto groups = [](uint32_t n) { return (n + DOF_GROUP - 1) / DOF_GROUP; };
        if (settings.autoFocus)
            dispatch(m_dofFocus, m_dofSets[0], 1, 1);
        dispatch(m_dofPrepare, m_dofSets[1], groups(halfWidth), groups(halfHeight));
        dispatch(m_dofTileMax, m_dofSets[2], groups(tilesX), groups(tilesY));
        dispatch(m_dofGather, m_dofSets[3], groups(halfWidth), groups(halfHeight));
        dispatch(m_dofCombine, m_dofSets[4], groups(width), groups(height));
        return m_dofOutput;
    }

    void PostPass::SetDirt(nvrhi::ITexture* dirt)
    {
        m_dirt = dirt;
    }

    void PostPass::SetLookup(uint32_t size, std::vector<float> rgb)
    {
        if (size < 2 || rgb.size() != size_t(size) * size * size * 3)
        {
            size = 0;
            rgb.clear();
        }
        m_lookupSize = size;
        m_lookupPending = std::move(rgb);
        m_lookupChanged = true;
    }

    void PostPass::BakeGrading(nvrhi::ICommandList* commandList, const PostSettings& settings, Profiler* profiler)
    {
        if (m_lookupChanged)
        {
            // The Colour Lookup's table to the GPU (as RGBA: the GPU has no three-channel 32-bit format to filter).
            m_lookupChanged = false;
            m_lookup = nullptr;
            if (m_lookupSize >= 2)
            {
                nvrhi::TextureDesc desc;
                desc.dimension = nvrhi::TextureDimension::Texture3D;
                desc.width = desc.height = desc.depth = m_lookupSize;
                desc.format = nvrhi::Format::RGBA32_FLOAT;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "ColourLookup";
                m_lookup = m_device->createTexture(desc);
                std::vector<float> rgba(m_lookupPending.size() / 3 * 4);
                for (size_t i = 0, j = 0; i < m_lookupPending.size(); i += 3, j += 4)
                {
                    rgba[j] = m_lookupPending[i];
                    rgba[j + 1] = m_lookupPending[i + 1];
                    rgba[j + 2] = m_lookupPending[i + 2];
                    rgba[j + 3] = 1.f;
                }
                commandList->writeTexture(m_lookup, 0, 0, rgba.data(), size_t(m_lookupSize) * 16, size_t(m_lookupSize) * m_lookupSize * 16);
            }
            m_lookupPending.clear();
            m_gradingSet = nullptr;
            m_gradingBaked.clear();   // (made again with it)
        }
        if (!m_gradingSet)
        {
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_gradingConstants),
                nvrhi::BindingSetItem::Texture_SRV(0, m_lookup ? m_lookup.Get() : m_noLookup.Get()),
                nvrhi::BindingSetItem::Sampler(0, m_linear),
                nvrhi::BindingSetItem::Texture_UAV(0, m_gradingTable),
            };
            m_gradingSet = m_device->createBindingSet(desc, m_gradingLayout);
        }
        shader::GradingConstants g = Zeroed<shader::GradingConstants>();
        g.whiteBalance = settings.whiteBalance;
        g.contrast = settings.contrast;
        g.colourFilter = settings.colourFilter;
        g.hueShift = settings.hueShift;
        g.mixRed = settings.mixRed;
        g.saturation = settings.saturation;
        g.mixGreen = settings.mixGreen;
        g.toneMapper = settings.toneMapper;
        g.mixBlue = settings.mixBlue;
        g.userLut = m_lookup && !settings.lookup.empty() && settings.lookupContribution > 0.f ? 1u : 0u;
        g.lift = settings.lift;
        g.userLutAmount = settings.lookupContribution;
        g.gamma = settings.gamma;
        g.splitBalance = settings.splitBalance;
        g.gain = settings.gain;
        g.userLutSize = float(std::max(m_lookupSize, 2u));
        g.shadows = settings.shadows;
        g.userLutLog = g.userLut && settings.lookupFilmLog ? 1u : 0u;
        g.midtones = settings.midtones;
        g.highlights = settings.highlights;
        g.splitShadows = settings.splitShadows;
        g.splitHighlights = settings.splitHighlights;
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&g);
        if (m_gradingBaked.size() == sizeof(g) && std::memcmp(m_gradingBaked.data(), bytes, sizeof(g)) == 0)
            return;   // (as it was: the table stands)
        m_gradingBaked.assign(bytes, bytes + sizeof(g));
        GpuScope timing(profiler, commandList, "Post effects: grading table");
        commandList->writeBuffer(m_gradingConstants, &g, sizeof(g));
        nvrhi::ComputeState state;
        state.pipeline = m_gradingPipeline;
        state.bindings = { m_gradingSet };
        commandList->setComputeState(state);
        commandList->dispatch(GRADING_LUT_SIZE / 4, GRADING_LUT_SIZE / 4, GRADING_LUT_SIZE / 4);
    }

    float PostPass::Exposure(const PostSettings& settings) const
    {
        return settings.autoExposure && m_measured ? std::exp2(m_measuredStops) : settings.exposure;
    }

    void PostPass::MeasureExposure(nvrhi::ICommandList* commandList, nvrhi::ITexture* light, uint32_t width, uint32_t height,
        const PostSettings& settings, const Frame& frame, Profiler* profiler)
    {
        if (!m_exposureCleared)
        {
            const float zeros[4] = {};
            commandList->writeBuffer(m_exposure, zeros, sizeof(zeros));   // (nothing measured yet)
            m_exposureCleared = true;
        }
        if (m_exposureSetFor != light)
        {
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::ExposureConstants)),
                nvrhi::BindingSetItem::Texture_SRV(0, light),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_exposure),
            };
            m_exposureSet = m_device->createBindingSet(desc, m_exposureLayout);
            m_exposureSetFor = light;
        }
        shader::ExposureConstants c = Zeroed<shader::ExposureConstants>();
        c.sourceSize = { width, height };
        c.deltaTime = std::clamp(frame.deltaTime, 0.f, 0.25f);   // (a long hitch doesn't jump it all the way)
        c.compensation = settings.exposureStops;
        c.minimum = settings.exposureMinimum;
        c.maximum = settings.exposureMaximum;
        c.adaptToLight = settings.adaptToLight;
        c.adaptToDark = settings.adaptToDark;
        c.reset = frame.resetExposure ? 1u : 0u;
        c.lowPercent = 0.4f;    // (the darkest 40% and the brightest 5% left out: what's looked at, not the shadows or the sun)
        c.highPercent = 0.95f;
        c.fixedExposure = settings.exposureStops;
        GpuScope timing(profiler, commandList, "Post effects: exposure");
        nvrhi::ComputeState state;
        state.pipeline = m_exposurePipeline;
        state.bindings = { m_exposureSet };
        commandList->setComputeState(state);
        commandList->setPushConstants(&c, sizeof(c));
        commandList->dispatch(1, 1, 1);
        // (A copy to read, and the oldest one read: made kExposureCopies frames ago, so the graphics card is done with it.)
        const uint32_t slot = m_exposureCopied % kExposureCopies;
        if (m_exposureCopied >= kExposureCopies)
            if (const auto* values = static_cast<const float*>(m_device->mapBuffer(m_exposureCopies[slot], nvrhi::CpuAccessMode::Read)))
            {
                m_measured = values[2] > 0.5f && std::isfinite(values[0]);
                m_measuredStops = m_measured ? values[0] : 0.f;
                m_device->unmapBuffer(m_exposureCopies[slot]);
            }
        commandList->copyBuffer(m_exposureCopies[slot], 0, m_exposure, 0, 4 * sizeof(float));
        ++m_exposureCopied;
    }

    void PostPass::Resize(uint32_t width, uint32_t height)
    {
        if (width == m_width && height == m_height && m_output)
            return;
        m_width = width;
        m_height = height;
        nvrhi::TextureDesc desc;
        desc.isUAV = true;
        desc.keepInitialState = true;
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
        desc.width = width;
        desc.height = height;
        desc.format = nvrhi::Format::RGBA8_UNORM;   // holds sRGB-encoded values
        desc.debugName = "PostOutput";
        m_output = m_device->createTexture(desc);

        // The bloom's levels: half size, a quarter, ... while both sides stay at least 4 pixels.
        m_down.clear();
        m_up.clear();
        desc.format = nvrhi::Format::RGBA16_FLOAT;
        uint32_t w = width, h = height;
        while (m_down.size() < POST_BLOOM_LEVELS_MAX && std::min(w / 2, h / 2) >= 4)
        {
            w /= 2;
            h /= 2;
            desc.width = w;
            desc.height = h;
            desc.debugName = "BloomDown";
            m_down.push_back(m_device->createTexture(desc));
            desc.debugName = "BloomUp";
            m_up.push_back(m_device->createTexture(desc));
        }
        if (!m_up.empty())
            m_up.pop_back();   // (the smallest level's glow is its downsample itself)
        m_setsFor = nullptr;
    }

    nvrhi::BindingSetHandle PostPass::MakeSet(nvrhi::ITexture* source, nvrhi::ITexture* second, nvrhi::ITexture* target)
    {
        nvrhi::BindingSetDesc desc;
        desc.bindings = {
            nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::PostConstants)),
            nvrhi::BindingSetItem::Texture_SRV(0, source),
            nvrhi::BindingSetItem::Texture_SRV(1, second),
            nvrhi::BindingSetItem::Sampler(0, m_linear),
            nvrhi::BindingSetItem::Texture_UAV(0, target),
            nvrhi::BindingSetItem::ConstantBuffer(1, m_finalConstants),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(2, m_exposure),
            nvrhi::BindingSetItem::Texture_SRV(3, m_gradingTable),
            nvrhi::BindingSetItem::Texture_SRV(4, m_dirt ? m_dirt : m_black.Get()),
            // (Not while that level is what's being written: read and written by one step breaks Vulkan's rules.
            // Only the last step reads it.)
            nvrhi::BindingSetItem::Texture_SRV(5, m_down.size() >= 2 && target != m_down[1] ? m_down[1].Get() : m_black.Get()),
            nvrhi::BindingSetItem::Texture_SRV(6, m_depth ? m_depth : m_noDepth.Get()),
            nvrhi::BindingSetItem::Texture_SRV(7, m_sunVisibility && target != m_sunVisibility ? m_sunVisibility.Get() : m_black.Get()),
        };
        return m_device->createBindingSet(desc, m_layout);
    }

    void PostPass::Render(nvrhi::ICommandList* commandList, nvrhi::ITexture* light, uint32_t width, uint32_t height,
        const PostSettings& settings, const Frame& frame, Profiler* profiler)
    {
        if (!m_final || !light || width == 0 || height == 0)
            return;
        Resize(width, height);
        if (!m_blackCleared)
        {
            commandList->clearTextureFloat(m_noDepth, nvrhi::AllSubresources, nvrhi::Color(1.0e7f));   // (the sky: no haze)
            commandList->clearTextureFloat(m_black, nvrhi::AllSubresources, nvrhi::Color(0.f));
            m_blackCleared = true;
        }

        // Depth of field first, on the light itself (the bloom then spreads the blurred light).
        if (settings.depthOfField && frame.depth && m_dofCombine)
            light = DepthOfField(commandList, light, width, height, settings, frame, profiler);

        // Automatic exposure measured, and the grading table made (when its settings changed), before
        // anything reads them.
        const bool autoExposure = settings.autoExposure && m_exposurePipeline;
        if (autoExposure)
            MeasureExposure(commandList, light, width, height, settings, frame, profiler);
        const bool grading = settings.grading && m_gradingPipeline;
        if (grading || m_lookupChanged)
            BakeGrading(commandList, settings, profiler);

        // (Timed apart from the steps above, which have rows of their own: the Stats panel adds rows up.)
        GpuScope timing(profiler, commandList, "Post effects");

        // Heat haze reads the renderer's distances; halation, the bloom's second level (the bloom runs for it).
        const bool haze = settings.hazeIntensity > 0.f && frame.depth;
        const bool halation = settings.halation > 0.f && m_down.size() >= 2 && m_downsample;
        // (The sun's flare reads them too: what covers the sun.)
        m_depth = haze || (settings.flareIntensity > 0.f && frame.depth) ? frame.depth : nullptr;

        // The last step's settings.
        shader::PostFinalConstants f = Zeroed<shader::PostFinalConstants>();
        f.vignetteColour = settings.vignetteColour;
        f.vignetteIntensity = settings.vignetteIntensity;
        f.vignetteSmoothness = settings.vignetteSmoothness;
        f.chromatic = settings.chromatic;
        f.distortion = settings.distortion;
        f.distortionScale = settings.distortionScale;
        f.grainIntensity = settings.grainIntensity;
        f.grainSize = settings.grainSize;
        f.grainResponse = settings.grainResponse;
        f.frame = frame.index;
        f.dirtIntensity = settings.bloomDirtIntensity;
        f.halationColour = settings.halationColour;
        f.halation = settings.halation;
        f.hazeIntensity = settings.hazeIntensity;
        f.hazeStart = settings.hazeStart;
        f.hazeFull = settings.hazeFull;
        f.hazeSize = settings.hazeSize;
        f.hazeSpeed = settings.hazeSpeed;
        f.time = float(std::fmod(frame.time, 3600.0));
        f.aspect = float(width) / float(std::max(height, 1u));
        // The sun's lens flare: only with the real-time renderer's distances (what covers the sun), the sun
        // in front of the camera and above the night's dimness, within a tenth of the picture of its edges.
        float2 sunUv(0.f);
        bool sunFlare = settings.flareIntensity > 0.f && m_depth && m_sunVisibilityPipeline && m_sunVisibility
            && SunScreenPosition(frame.toSun, frame.cameraForward, frame.cameraUp, frame.verticalFovDegrees, f.aspect, sunUv)
            && SunFlareEdgeFade(sunUv) > 0.f;
        const float sunLuma = dot(frame.sunIrradiance, float3(0.2126f, 0.7152f, 0.0722f));
        const float sunStrength = std::clamp(sunLuma / 2.f, 0.f, 1.f);   // (a sun at Intensity 2 and up: full)
        sunFlare = sunFlare && sunStrength > 0.f;
        const float3 sunColour = sunLuma > 0.f ? frame.sunIrradiance / sunLuma : float3(1.f);
        if (!sunFlare)
            m_sunFresh = true;
        f.flags = (grading ? POST_FLAG_GRADING : 0u) | (autoExposure ? POST_FLAG_AUTO_EXPOSURE : 0u)
            | (m_dirt && settings.bloomDirtIntensity > 0.f ? POST_FLAG_DIRT : 0u)
            | (settings.distortion != 0.f || settings.chromatic > 0.f || haze ? POST_FLAG_LENS : 0u)
            | (haze ? POST_FLAG_HAZE : 0u) | (halation ? POST_FLAG_HALATION : 0u) | (sunFlare ? POST_FLAG_SUN_FLARE : 0u);
        if (sunFlare)
        {
            f.flareSunUv = sunUv;
            f.flareIntensity = settings.flareIntensity * sunStrength * SunFlareEdgeFade(sunUv);
            f.flareGhosts = settings.flareGhosts;
            f.flareColour = sunColour * settings.flareTint;
            f.flareGhostSize = settings.flareGhostSize;
            f.flareBlades = settings.flareBlades;
            f.flareCoating = settings.flareCoating;
            f.flareFringe = settings.flareFringe;
            f.flareGlow = settings.flareGlow;
            f.flareStarburst = settings.flareStarburst;
            const float tanHalf = std::tan(frame.verticalFovDegrees * 3.14159265f / 360.f);
            f.flareSunRadius = std::tan(std::acos(std::clamp(frame.sunDrawnCosRadius, -1.f, 1.f))) / (2.f * std::max(tanHalf, 1e-4f));
            // (Cover follows over about a tenth of a second: trees passing in front, not flickering; at
            // once after a jump.)
            f.flareSmoothing = std::exchange(m_sunFresh, false) ? 0.f : std::exp(-frame.deltaTime * 12.f);
        }
        commandList->writeBuffer(m_finalConstants, &f, sizeof(f));

        if (m_setsFor != light || m_setsDirt != m_dirt || m_setsDepth != m_depth)
        {
            m_downSets.clear();
            m_upSets.clear();
            for (size_t i = 0; i < m_down.size(); ++i)
                m_downSets.push_back(MakeSet(i == 0 ? light : m_down[i - 1].Get(), m_black, m_down[i]));
            // Each level up from the next one's result (the smallest level is its own downsample).
            for (size_t i = 0; i + 1 < m_down.size(); ++i)
            {
                nvrhi::ITexture* wider = i + 2 == m_down.size() ? m_down[i + 1].Get() : m_up[i + 1].Get();
                m_upSets.push_back(MakeSet(wider, m_down[i], m_up[i]));
            }
            nvrhi::ITexture* glow = m_down.size() >= 2 ? m_up[0].Get() : (m_down.empty() ? m_black.Get() : m_down[0].Get());
            m_finalSet = MakeSet(light, glow, m_output);
            m_finalNoBloomSet = MakeSet(light, m_black, m_output);
            m_sunVisibilitySet = m_sunVisibility ? MakeSet(m_black, m_black, m_sunVisibility) : nullptr;
            m_setsFor = light;
            m_setsDirt = m_dirt;
            m_setsDepth = m_depth;
        }

        shader::PostConstants c = Zeroed<shader::PostConstants>();
        c.exposure = settings.exposure;
        c.bloomIntensity = settings.bloomIntensity;
        // Scatter's 0 to 1 as each upsampling step's share of the wider level, as HDRP's: never all of
        // one or the other.
        c.bloomBlend = 0.05f + 0.9f * std::clamp(settings.bloomScatter, 0.f, 1.f);
        c.bloomThreshold = settings.bloomThreshold;
        c.bloomTint = settings.bloomTint;
        c.toneMapper = settings.toneMapper;

        nvrhi::ComputeState state;
        auto dispatch = [&](nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* set, uint32_t w, uint32_t h) {
            state.pipeline = pipeline;
            state.bindings = { set };
            commandList->setComputeState(state);
            c.targetSize = { w, h };
            commandList->setPushConstants(&c, sizeof(c));
            commandList->dispatch((w + POST_GROUP_SIZE - 1) / POST_GROUP_SIZE, (h + POST_GROUP_SIZE - 1) / POST_GROUP_SIZE);
        };

        const bool bloom = (settings.bloomIntensity > 0.f || halation) && !m_down.empty() && m_downsample && m_upsample;
        if (bloom)
        {
            // Down: from the image (exposed, its fireflies tamed), then each level from the last.
            for (size_t i = 0; i < m_down.size(); ++i)
            {
                const nvrhi::TextureDesc& source = i == 0 ? light->getDesc() : m_down[i - 1]->getDesc();
                c.sourceTexel = { 1.f / float(source.width), 1.f / float(source.height) };
                c.firstLevel = i == 0 ? 1u : 0u;
                const nvrhi::TextureDesc& target = m_down[i]->getDesc();
                dispatch(m_downsample, m_downSets[i], target.width, target.height);
            }
            c.firstLevel = 0;
            // Up: from the smallest, each level blended with the wider result below it.
            for (size_t k = m_upSets.size(); k-- > 0;)
            {
                const nvrhi::TextureDesc& wider = (k + 2 == m_down.size() ? m_down[k + 1] : m_up[k + 1])->getDesc();
                c.sourceTexel = { 1.f / float(wider.width), 1.f / float(wider.height) };
                const nvrhi::TextureDesc& target = m_up[k]->getDesc();
                dispatch(m_upsample, m_upSets[k], target.width, target.height);
            }
        }
        else
            c.bloomIntensity = 0.f;
        if (sunFlare)
        {
            // How much of the sun the scene covers: its disc in the renderer's distances, a sample a thread.
            GpuScope flareTiming(profiler, commandList, "Post effects: sun flare");
            state.pipeline = m_sunVisibilityPipeline;
            state.bindings = { m_sunVisibilitySet };
            commandList->setComputeState(state);
            commandList->setPushConstants(&c, sizeof(c));
            commandList->dispatch(1, 1, 1);
        }
        dispatch(m_final, bloom ? m_finalSet : m_finalNoBloomSet, width, height);
    }

    void PostPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kPost, m_output, m_dofHalf, m_dofTiles, m_dofOutput, m_dofSpare, m_dofSpareR, m_down, m_up, m_gradingTable,
            m_gradingConstants, m_lookup, m_noLookup, m_exposure, m_focus, m_finalConstants, m_noDepth, m_black, m_sunVisibility);
    }
}

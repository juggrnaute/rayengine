// RayEngine - a project's own compute passes (render/ComputePasses.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/ComputePasses.h"
#include "render/GpuScene.h"
#include "render/ShaderBuild.h"
#include "render/Zeroed.h"
#include "stats/GpuMemoryTally.h"
#include "stats/Profiler.h"

#include <donut/core/log.h>
#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <sstream>

using namespace donut::math;

namespace ray
{
    namespace shader
    {
#include "compute/ComputeParameters.h"
    }
    static_assert(sizeof(shader::ComputeConstants) % 16 == 0, "ComputeConstants: whole 16-byte rows, as HLSL lays them out");

    // What a component's pass made and runs: its textures and buffers (kept from frame to frame while
    // its shader's lines for them don't change), its settings' buffer, its kernels' pipelines.
    struct ComputePasses::Pass
    {
        int shader = -1;
        std::string resourcesKey;           // its shader's [Texture] and [Buffer] lines, as made
        std::string kernelsKey;             // and its [Kernel] lines
        uint32_t screenWidth = 0, screenHeight = 0;   // the picture's size its `screen` textures were made at
        std::vector<nvrhi::TextureHandle> textures;
        std::vector<donut::engine::DescriptorHandle> readable;   // each texture's bindless index (none for r32ui)
        std::vector<nvrhi::BufferHandle> buffers;
        std::vector<donut::engine::DescriptorHandle> readableBuffers;   // each buffer's bindless index (ComputeBuffer)
        nvrhi::BufferHandle properties;
        nvrhi::BindingLayoutHandle layout;
        nvrhi::BindingSetDesc own;          // its own bindings; each stage's frame adds its own (FrameSet)
        struct FrameBinding
        {
            std::array<const void*, 8> key{};
            nvrhi::BindingSetHandle set;
        };
        std::vector<FrameBinding> frameSets;   // (a few: the G-buffer's two halves take turns)
        std::vector<nvrhi::ComputePipelineHandle> kernels;
        bool failed = false;                // its pipelines couldn't be made (said once)
        uint32_t frame = 0;
        bool onceDone = false;
        SurfaceBlock lastSettings{};
        bool restart = false;               // cleared at the next Prepare (the game's code, Play, Stop)
        // A resource the game's code reads (ReadBack): copies on their way, and the newest arrived.
        struct Reading
        {
            bool texture = false;
            size_t index = 0;               // among the shader's textures, or its buffers
            detail::ComputeReadData shape;  // (its data: `latest`)
            uint32_t texelBytes = 0;
            bool wanted = false;            // asked for since it was last copied
            struct Copy
            {
                nvrhi::StagingTextureHandle texture;
                nvrhi::BufferHandle buffer;
                nvrhi::EventQueryHandle done;
                enum class State { Free, Recorded, Waiting } state = State::Free;
                uint64_t order = 0;
            };
            std::array<Copy, 3> copies;     // (the GPU is up to two frames behind)
            uint64_t copied = 0;
            std::vector<uint8_t> latest;
        };
        std::map<std::string, Reading> readings;
        std::string row;                    // its Stats row
        bool used = false;                  // named by this frame's runs
    };

    namespace
    {
        nvrhi::Format TextureFormat(ComputeFormat format)
        {
            switch (format)
            {
            case ComputeFormat::R32F: return nvrhi::Format::R32_FLOAT;
            case ComputeFormat::RG32F: return nvrhi::Format::RG32_FLOAT;
            case ComputeFormat::RGBA32F: return nvrhi::Format::RGBA32_FLOAT;
            case ComputeFormat::R16F: return nvrhi::Format::R16_FLOAT;
            case ComputeFormat::RG16F: return nvrhi::Format::RG16_FLOAT;
            case ComputeFormat::RGBA8: return nvrhi::Format::RGBA8_UNORM;
            case ComputeFormat::R32UI: return nvrhi::Format::R32_UINT;
            case ComputeFormat::RGBA16F:
            default: return nvrhi::Format::RGBA16_FLOAT;
            }
        }

        std::string ResourcesKey(const ShaderHeader& header)
        {
            std::ostringstream key;
            for (const ComputeTexture& t : header.computeTextures)
                key << "T " << t.name << ' ' << int(t.format) << ' ' << t.screen << ' ' << t.width << ' ' << t.height << '\n';
            for (const ComputeBuffer& b : header.computeBuffers)
                key << "B " << b.name << ' ' << int(b.element) << ' ' << b.count << '\n';
            return key.str();
        }

        std::string KernelsKey(const ShaderHeader& header)
        {
            std::ostringstream key;
            for (const ComputeKernel& k : header.kernels)
                key << k.name << ' ' << k.over << ' ' << k.sizeX << ' ' << k.sizeY << ' ' << k.threads[0] << ' ' << k.threads[1] << ' '
                    << k.threads[2] << ' ' << k.once << '\n';
            return key.str();
        }

        bool UsesScreen(const ShaderHeader& header)
        {
            for (const ComputeTexture& t : header.computeTextures)
                if (t.screen)
                    return true;
            return false;
        }
    }

    namespace
    {
        detail::ComputeKind TextureKind(ComputeFormat format)
        {
            switch (format)
            {
            case ComputeFormat::R32F:
            case ComputeFormat::RG32F:
            case ComputeFormat::RGBA32F: return detail::kComputeFloat;
            case ComputeFormat::RGBA8: return detail::kComputeByte;
            case ComputeFormat::R32UI: return detail::kComputeUint;
            default: return detail::kComputeHalf;
            }
        }

        uint32_t KindBytes(uint32_t kind)
        {
            return kind == detail::kComputeByte ? 1u : kind == detail::kComputeHalf ? 2u : 4u;
        }

        detail::ComputeKind ElementKind(ComputeElement element)
        {
            return element <= ComputeElement::Float4 ? detail::kComputeFloat : element <= ComputeElement::Uint4 ? detail::kComputeUint : detail::kComputeInt;
        }
    }

    ComputePasses::ComputePasses(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
        nvrhi::IBindingLayout* bindlessLayout, std::shared_ptr<donut::engine::DescriptorTableManager> descriptors)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
        , m_bindlessLayout(bindlessLayout)
        , m_descriptors(std::move(descriptors))
    {
        m_constants = m_device->createBuffer(
            nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::ComputeConstants), "ComputeConstants", 64));
        nvrhi::SamplerDesc material;
        material.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        material.setAllFilters(true);
        m_materialSampler = m_device->createSampler(material);
    }

    ComputePasses::~ComputePasses() = default;

    bool ComputePasses::AnyAt(const std::vector<ComputeRun>& runs, ComputeStage stage)
    {
        return std::any_of(runs.begin(), runs.end(), [&](const ComputeRun& r) { return r.on && r.stage == stage; });
    }

    void ComputePasses::MakeStandIns(nvrhi::ICommandList* commandList)
    {
        if (m_noScene)
            return;
        nvrhi::rt::AccelStructDesc scene;
        scene.isTopLevel = true;
        scene.topLevelMaxInstances = 1;
        scene.debugName = "ComputeNoScene";
        m_noScene = m_device->createAccelStruct(scene);
        nvrhi::rt::InstanceDesc nothing = {};
        nothing.instanceMask = 0;
        commandList->buildTopLevelAccelStruct(m_noScene, &nothing, 1, nvrhi::rt::AccelStructBuildFlags::AllowEmptyInstances);
        nvrhi::BufferDesc instances;
        instances.byteSize = sizeof(shader::GpuInstance);
        instances.structStride = sizeof(shader::GpuInstance);
        instances.initialState = nvrhi::ResourceStates::ShaderResource;
        instances.keepInitialState = true;
        instances.debugName = "ComputeNoInstances";
        m_noInstances = m_device->createBuffer(instances);
        nvrhi::BufferDesc objects;
        objects.byteSize = sizeof(uint32_t) * 2;
        objects.structStride = sizeof(uint32_t) * 2;
        objects.initialState = nvrhi::ResourceStates::ShaderResource;
        objects.keepInitialState = true;
        objects.debugName = "ComputeNoObjects";
        m_noObjects = m_device->createBuffer(objects);
        nvrhi::BufferDesc geometry;
        geometry.byteSize = 256;
        geometry.canHaveRawViews = true;
        geometry.initialState = nvrhi::ResourceStates::ShaderResource;
        geometry.keepInitialState = true;
        geometry.debugName = "ComputeNoGeometry";
        m_noGeometry = m_device->createBuffer(geometry);
        auto texture = [&](nvrhi::Format format, bool uav, const char* name) {
            nvrhi::TextureDesc desc;
            desc.width = desc.height = 1;
            desc.format = format;
            desc.isUAV = uav;
            desc.initialState = uav ? nvrhi::ResourceStates::UnorderedAccess : nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = name;
            nvrhi::TextureHandle t = m_device->createTexture(desc);
            if (t)
                commandList->clearTextureFloat(t, nvrhi::AllSubresources, nvrhi::Color(0.f));
            return t;
        };
        m_noPosition = texture(nvrhi::Format::RGBA32_FLOAT, true, "ComputeNoPosition");
        m_noNormal = texture(nvrhi::Format::RGBA16_FLOAT, true, "ComputeNoNormal");
        m_noLight = texture(nvrhi::Format::RGBA16_FLOAT, true, "ComputeNoLight");
        m_noFinal = texture(nvrhi::Format::RGBA8_UNORM, true, "ComputeNoFinal");
    }

    nvrhi::IBindingSet* ComputePasses::FrameSet(Pass& pass, const ComputeFrame& frame)
    {
        const bool scene = frame.tlas && frame.instances && frame.geometry && frame.objects;
        nvrhi::rt::IAccelStruct* tlas = scene ? frame.tlas : m_noScene.Get();
        nvrhi::IBuffer* instances = scene ? frame.instances : m_noInstances.Get();
        nvrhi::IBuffer* geometry = scene ? frame.geometry : m_noGeometry.Get();
        nvrhi::IBuffer* objects = scene ? frame.objects : m_noObjects.Get();
        const bool surfaces = frame.position && frame.normal;
        nvrhi::ITexture* position = surfaces ? frame.position : m_noPosition.Get();
        nvrhi::ITexture* normal = surfaces ? frame.normal : m_noNormal.Get();
        nvrhi::ITexture* light = frame.stage == ComputeStage::BeforePost && frame.picture ? frame.picture : m_noLight.Get();
        nvrhi::ITexture* finished = frame.stage == ComputeStage::AfterPost && frame.picture ? frame.picture : m_noFinal.Get();
        const std::array<const void*, 8> key{ tlas, instances, geometry, objects, position, normal, light, finished };
        for (const Pass::FrameBinding& made : pass.frameSets)
            if (made.key == key)
                return made.set;
        nvrhi::BindingSetDesc desc = pass.own;
        desc.bindings.push_back(nvrhi::BindingSetItem::Texture_SRV(0, position));
        desc.bindings.push_back(nvrhi::BindingSetItem::Texture_SRV(1, normal));
        desc.bindings.push_back(nvrhi::BindingSetItem::Texture_UAV(16, light));
        desc.bindings.push_back(nvrhi::BindingSetItem::Texture_UAV(17, finished));
        desc.bindings.push_back(nvrhi::BindingSetItem::RayTracingAccelStruct(8, tlas));
        desc.bindings.push_back(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, instances));
        desc.bindings.push_back(nvrhi::BindingSetItem::RawBuffer_SRV(10, geometry));
        desc.bindings.push_back(nvrhi::BindingSetItem::StructuredBuffer_SRV(11, objects));
        nvrhi::BindingSetHandle set = m_device->createBindingSet(desc, pass.layout);
        if (!set)
            return nullptr;
        if (pass.frameSets.size() >= 4)
            pass.frameSets.erase(pass.frameSets.begin());
        pass.frameSets.push_back({ key, set });
        return set;
    }

    void ComputePasses::ShadersChanged()
    {
        // (What they made stays, so a simulation carries on through a save of its shader when its
        // textures and buffers are declared the same; its pipelines are made again from the new code,
        // and its `once` kernels run again.)
        for (auto& [key, pass] : m_passes)
        {
            pass->shader = -1;
            pass->kernels.clear();
            pass->layout = nullptr;
            pass->frameSets.clear();
            pass->failed = false;
            pass->onceDone = false;
        }
    }

    ComputePasses::Pass* ComputePasses::Find(uint64_t key)
    {
        auto found = m_passes.find(key);
        return found == m_passes.end() ? nullptr : found->second.get();
    }

    bool ComputePasses::Make(nvrhi::ICommandList* commandList, Pass& pass, const SurfaceShader& surfaceShader, int number,
        uint32_t screenWidth, uint32_t screenHeight)
    {
        const ShaderHeader& header = surfaceShader.header;
        const std::string resourcesKey = ResourcesKey(header);
        const std::string kernelsKey = KernelsKey(header);
        const bool screenChanged = UsesScreen(header) && (pass.screenWidth != screenWidth || pass.screenHeight != screenHeight);
        const bool remake = pass.resourcesKey != resourcesKey || screenChanged || pass.properties == nullptr;
        if (!remake && pass.shader == number && pass.kernelsKey == kernelsKey && !pass.kernels.empty())
            return true;
        if (pass.failed && pass.shader == number && pass.resourcesKey == resourcesKey && pass.kernelsKey == kernelsKey && !screenChanged)
            return false;   // (tried and failed for exactly this: said once, not every frame)

        if (remake)
        {
            pass.textures.clear();
            pass.readable.clear();
            pass.buffers.clear();
            pass.readableBuffers.clear();
            pass.readings.clear();
            pass.restart = false;
            pass.onceDone = false;
            pass.frame = 0;
            for (const ComputeTexture& t : header.computeTextures)
            {
                nvrhi::TextureDesc desc;
                desc.width = std::max(1u, t.screen ? screenWidth : t.width);
                desc.height = std::max(1u, t.screen ? screenHeight : t.height);
                desc.format = TextureFormat(t.format);
                desc.isUAV = true;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = header.name + "." + t.name;
                nvrhi::TextureHandle texture = m_device->createTexture(desc);
                if (!texture)
                {
                    donut::log::warning("Compute Pass %s: couldn't make its texture %s (%ux%u).", header.name.c_str(), t.name.c_str(),
                        desc.width, desc.height);
                    pass.failed = true;
                    pass.shader = number;
                    pass.resourcesKey = resourcesKey;
                    pass.kernelsKey = kernelsKey;
                    return false;
                }
                // (Made empty: zeros, as the docs say.)
                if (t.format == ComputeFormat::R32UI)
                    commandList->clearTextureUInt(texture, nvrhi::AllSubresources, 0u);
                else
                    commandList->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(0.f));
                pass.textures.push_back(texture);
                pass.readable.push_back(t.format == ComputeFormat::R32UI
                        ? donut::engine::DescriptorHandle()
                        : m_descriptors->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, texture)));
            }
            for (const ComputeBuffer& b : header.computeBuffers)
            {
                nvrhi::BufferDesc desc;
                desc.structStride = ComputeElementBytes(b.element);
                desc.byteSize = uint64_t(desc.structStride) * b.count;
                desc.canHaveUAVs = true;
                desc.canHaveRawViews = true;   // (every shader reads it by its bytes: ComputeBuffer)
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = header.name + "." + b.name;
                nvrhi::BufferHandle buffer = m_device->createBuffer(desc);
                if (!buffer)
                {
                    donut::log::warning("Compute Pass %s: couldn't make its buffer %s.", header.name.c_str(), b.name.c_str());
                    pass.failed = true;
                    pass.shader = number;
                    pass.resourcesKey = resourcesKey;
                    pass.kernelsKey = kernelsKey;
                    return false;
                }
                commandList->clearBufferUInt(buffer, 0u);
                pass.buffers.push_back(buffer);
                pass.readableBuffers.push_back(m_descriptors->CreateDescriptorHandle(nvrhi::BindingSetItem::RawBuffer_SRV(0, buffer)));
            }
            if (!pass.properties)
            {
                nvrhi::BufferDesc desc;
                desc.byteSize = SurfaceBlockOffset(0) + sizeof(SurfaceBlock);   // (the engine's five blocks, then its settings)
                desc.canHaveRawViews = true;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "ComputePassProperties";
                pass.properties = m_device->createBuffer(desc);
            }
            pass.resourcesKey = resourcesKey;
            pass.screenWidth = screenWidth;
            pass.screenHeight = screenHeight;
            pass.layout = nullptr;
            pass.frameSets.clear();
        }

        // Its bindings: the constants, its settings, the scene's texture sampler, then its textures (u0..)
        // and buffers (after them), as the generated file declares them; then the frame's
        // (compute/ComputeShader.hlsl: its surfaces t0 and t1, the picture u16 and u17, the scene t8 to
        // t11), bound for each stage (FrameSet).
        if (!pass.layout)
        {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.bindings = {
                nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
                nvrhi::BindingLayoutItem::Sampler(1),
            };
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, pass.properties),
                nvrhi::BindingSetItem::Sampler(1, m_materialSampler),
            };
            for (size_t t = 0; t < pass.textures.size(); ++t)
            {
                layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::Texture_UAV(uint32_t(t)));
                setDesc.bindings.push_back(nvrhi::BindingSetItem::Texture_UAV(uint32_t(t), pass.textures[t]));
            }
            for (size_t b = 0; b < pass.buffers.size(); ++b)
            {
                const uint32_t slot = uint32_t(pass.textures.size() + b);
                layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(slot));
                setDesc.bindings.push_back(nvrhi::BindingSetItem::StructuredBuffer_UAV(slot, pass.buffers[b]));
            }
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::Texture_UAV(16));
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::Texture_UAV(17));
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::RayTracingAccelStruct(8));
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9));
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_SRV(10));
            layoutDesc.bindings.push_back(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(11));
            pass.layout = m_device->createBindingLayout(layoutDesc);
            pass.own = setDesc;
            pass.frameSets.clear();
            pass.kernels.clear();
        }

        // Its kernels, each its own program (compute/ComputeShaderC<i>K<k>.bin).
        pass.kernels.clear();
        pass.shader = number;
        pass.kernelsKey = kernelsKey;
        pass.row = "Compute: " + header.name;
        for (size_t k = 0; k < header.kernels.size(); ++k)
        {
            nvrhi::ShaderHandle program = m_shaderFactory->CreateShader(ComputeKernelPath(size_t(number), k).c_str(), "main", nullptr,
                nvrhi::ShaderType::Compute);
            nvrhi::ComputePipelineHandle pipeline;
            if (program && pass.layout)
            {
                nvrhi::ComputePipelineDesc desc;
                desc.CS = program;
                desc.bindingLayouts = { pass.layout, m_bindlessLayout };
                pipeline = m_device->createComputePipeline(desc);
            }
            if (!pipeline)
            {
                if (!pass.failed)
                    donut::log::warning("Compute Pass %s: its kernel %s didn't load (is the shader compiled? the Console's shader "
                                        "messages say why); the pass does nothing.",
                        header.name.c_str(), header.kernels[k].name.c_str());
                pass.kernels.clear();
                pass.failed = true;
                return false;
            }
            pass.kernels.push_back(pipeline);
        }
        pass.failed = false;
        return true;
    }

    void ComputePasses::Prepare(nvrhi::ICommandList* commandList, const std::vector<SurfaceShader>& shaders, const std::vector<ComputeRun>& runs,
        uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight)
    {
        MakeStandIns(commandList);
        for (auto& [key, pass] : m_passes)
            pass->used = false;
        for (const ComputeRun& run : runs)
        {
            if (run.shader < 0 || size_t(run.shader) >= shaders.size() || shaders[size_t(run.shader)].header.model != ShadingModel::Compute)
                continue;
            if (!run.on && !Find(run.key))
                continue;   // (never on: nothing to keep)
            std::unique_ptr<Pass>& pass = m_passes[run.key];
            if (!pass)
                pass = std::make_unique<Pass>();
            pass->used = true;
            if (!run.on)
                pass->onceDone = false;   // (on again, its `once` kernels run again)
            if (pass->restart)
                Clear(commandList, *pass);
            const bool before = run.stage == ComputeStage::BeforeRendering;
            Make(commandList, *pass, shaders[size_t(run.shader)], run.shader, before ? renderWidth : outputWidth,
                before ? renderHeight : outputHeight);
        }
        // (A component removed or given another kind of shader: what it made goes.)
        for (auto it = m_passes.begin(); it != m_passes.end();)
            it = it->second->used ? std::next(it) : m_passes.erase(it);
        for (auto it = m_writes.begin(); it != m_writes.end();)
            it = Find(it->first) ? std::next(it) : m_writes.erase(it);
        // (Just made or cleared, some may be read before their pass runs: Before Post's and After Post's.)
        for (auto& [key, pass] : m_passes)
            ReadableByAll(commandList, *pass);
        commandList->commitBarriers();
    }

    SurfaceBlock ComputePasses::ComputeBlock(const std::vector<SurfaceShader>& shaders) const
    {
        SurfaceBlock block = NoComputeTexturesBlock();
        const std::vector<ComputeTextureSlot> slots = ComputeTextureSlots(shaders);
        for (size_t s = 0; s < slots.size(); ++s)
            for (const auto& [key, pass] : m_passes)
                if (pass->shader == int(slots[s].shader) && slots[s].texture < pass->readable.size() && pass->readable[slots[s].texture].IsValid())
                {
                    // (Two passes with the same shader: the first one's.)
                    block[s] = uint32_t(pass->readable[slots[s].texture].Get());
                    break;
                }
        const std::vector<ComputeTextureSlot> buffers = ComputeBufferSlots(shaders);
        for (size_t s = 0; s < buffers.size(); ++s)
            for (const auto& [key, pass] : m_passes)
                if (pass->shader == int(buffers[s].shader) && buffers[s].texture < pass->readableBuffers.size()
                    && pass->readableBuffers[buffers[s].texture].IsValid())
                {
                    block[kComputeBufferWord + s] = uint32_t(pass->readableBuffers[buffers[s].texture].Get());
                    break;
                }
        return block;
    }

    void ComputePasses::Run(nvrhi::ICommandList* commandList, const std::vector<SurfaceShader>& shaders, const std::vector<ComputeRun>& runs,
        const ComputeFrame& frame, float time, float deltaTime, const SurfaceBlock& engine,
        const SurfaceBlock& computeBlock, nvrhi::IDescriptorTable* textures, Profiler* profiler)
    {
        if (!textures || !m_noScene)
            return;
        const uint32_t screenWidth = frame.screenWidth, screenHeight = frame.screenHeight;
        for (const ComputeRun& run : runs)
        {
            if (!run.on || run.stage != frame.stage)
                continue;
            Pass* pass = Find(run.key);
            if (!pass || pass->shader != run.shader || pass->kernels.empty() || !pass->layout)
                continue;
            nvrhi::IBindingSet* set = FrameSet(*pass, frame);
            if (!set)
                continue;
            const ShaderHeader& header = shaders[size_t(run.shader)].header;
            if (pass->kernels.size() != header.kernels.size())
                continue;
            GpuScope timing(profiler, commandList, pass->row.c_str());
            // Its settings as a material's, after the engine's blocks (as a Post shader's).
            commandList->writeBuffer(pass->properties, &engine, sizeof(engine), 0);
            const SurfaceBlock noEffect = NoSurfaceEffectBlock();
            commandList->writeBuffer(pass->properties, &noEffect, sizeof(noEffect), kSurfaceEffectOffset);
            const SurfaceBlock noSky = NoSkyDetailBlock();
            commandList->writeBuffer(pass->properties, &noSky, sizeof(noSky), kSkyBlockOffset);
            commandList->writeBuffer(pass->properties, &computeBlock, sizeof(computeBlock), kComputeBlockOffset);
            commandList->writeBuffer(pass->properties, &run.settings, sizeof(run.settings), SurfaceBlockOffset(0));
            if (run.settings != pass->lastSettings)
            {
                pass->lastSettings = run.settings;
                pass->onceDone = pass->onceDone && run.keepOnSettings;   // (new settings: its `once` kernels run again)
            }
            // What the game's code wrote, before anything reads it.
            if (const auto writes = m_writes.find(run.key); writes != m_writes.end())
            {
                for (const auto& [name, bytes] : writes->second)
                    for (size_t b = 0; b < header.computeBuffers.size() && b < pass->buffers.size(); ++b)
                        if (header.computeBuffers[b].name == name && bytes.size() <= pass->buffers[b]->getDesc().byteSize)
                            commandList->writeBuffer(pass->buffers[b], bytes.data(), bytes.size());
                m_writes.erase(writes);
            }
            for (const nvrhi::TextureHandle& texture : pass->textures)
                commandList->setTextureState(texture, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
            commandList->commitBarriers();
            for (size_t k = 0; k < header.kernels.size(); ++k)
            {
                const ComputeKernel& kernel = header.kernels[k];
                if (kernel.once && pass->onceDone)
                    continue;
                uint32_t grid[3], threads[3];
                header.KernelGrid(kernel, screenWidth, screenHeight, grid);
                header.KernelThreads(kernel, threads);
                shader::ComputeConstants constants = Zeroed<shader::ComputeConstants>();
                constants.sizeX = grid[0];
                constants.sizeY = grid[1];
                constants.sizeZ = grid[2];
                constants.frame = pass->frame;
                constants.position = run.position;
                constants.time = time;
                constants.deltaTime = deltaTime;
                constants.stage = uint32_t(frame.stage);
                constants.hasScene = frame.tlas && frame.instances && frame.geometry && frame.objects ? 1u : 0u;
                constants.hasFrame = frame.stage != ComputeStage::BeforeRendering && frame.position && frame.normal ? 1u : 0u;
                if (frame.position)
                    constants.renderSize = uint2(frame.position->getDesc().width, frame.position->getDesc().height);
                if (frame.picture && frame.stage != ComputeStage::BeforeRendering)
                    constants.pictureSize = uint2(frame.picture->getDesc().width, frame.picture->getDesc().height);
                constants.camera = frame.camera;
                commandList->writeBuffer(m_constants, &constants, sizeof(constants));
                nvrhi::ComputeState state;
                state.pipeline = pass->kernels[k];
                state.bindings = { set, textures };
                commandList->setComputeState(state);   // (NVRHI puts a barrier between dispatches that write the same resource)
                commandList->dispatch((grid[0] + threads[0] - 1) / threads[0], (grid[1] + threads[1] - 1) / threads[1],
                    (grid[2] + threads[2] - 1) / threads[2]);
            }
            pass->onceDone = true;
            ++pass->frame;
            CopyForReading(commandList, *pass);
            ReadableByAll(commandList, *pass);
            commandList->commitBarriers();
        }
    }

    void ComputePasses::ReadableByAll(nvrhi::ICommandList* commandList, const Pass& pass)
    {
        // Read by every other shader from here on (ComputeTexture, ComputeBuffer).
        for (const nvrhi::TextureHandle& texture : pass.textures)
            commandList->setTextureState(texture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        for (const nvrhi::BufferHandle& buffer : pass.buffers)
            commandList->setBufferState(buffer, nvrhi::ResourceStates::ShaderResource);
    }

    bool ComputePasses::Write(uint64_t key, const ShaderHeader& header, const std::string& name, const void* data, uint32_t count,
        uint32_t elementBytes, std::string& error)
    {
        const ComputeBuffer* buffer = header.FindComputeBuffer(name);
        if (!buffer)
        {
            error = "the shader " + header.name + " has no [Buffer] named \"" + name + "\".";
            return false;
        }
        if (elementBytes != ComputeElementBytes(buffer->element))
        {
            error = header.name + "'s " + name + " holds " + ComputeElementName(buffer->element) + " (" + std::to_string(ComputeElementBytes(buffer->element))
                + " bytes each); these are " + std::to_string(elementBytes) + " bytes each.";
            return false;
        }
        if (count > buffer->count)
        {
            error = header.name + "'s " + name + " holds " + std::to_string(buffer->count) + "; " + std::to_string(count) + " don't fit.";
            return false;
        }
        const uint8_t* bytes = static_cast<const uint8_t*>(data);
        if (count > 0 && bytes)
            m_writes[key][name].assign(bytes, bytes + size_t(count) * elementBytes);
        return true;
    }

    bool ComputePasses::AnyTraces(const std::vector<SurfaceShader>& shaders, const std::vector<ComputeRun>& runs)
    {
        return std::any_of(runs.begin(), runs.end(), [&](const ComputeRun& run) {
            return run.on && run.shader >= 0 && size_t(run.shader) < shaders.size() && shaders[size_t(run.shader)].header.traces;
        });
    }

    nvrhi::IBuffer* ComputePasses::SetObjects(nvrhi::ICommandList* commandList, const std::vector<std::array<uint32_t, 2>>& objects)
    {
        const uint64_t bytes = std::max<uint64_t>(objects.size(), 1) * sizeof(objects[0]);
        if (!m_objects || m_objects->getDesc().byteSize < bytes)
        {
            nvrhi::BufferDesc desc;
            desc.byteSize = bytes + bytes / 4 / 16 * 16;   // (room for a few more: spawning doesn't make it again each time)
            desc.structStride = sizeof(objects[0]);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "ComputeInstanceObjects";
            m_objects = m_device->createBuffer(desc);
        }
        if (m_objects && !objects.empty())
            commandList->writeBuffer(m_objects, objects.data(), objects.size() * sizeof(objects[0]));
        return m_objects;
    }

    void ComputePasses::Clear(nvrhi::ICommandList* commandList, Pass& pass)
    {
        for (const nvrhi::TextureHandle& texture : pass.textures)
            if (texture->getDesc().format == nvrhi::Format::R32_UINT)
                commandList->clearTextureUInt(texture, nvrhi::AllSubresources, 0u);
            else
                commandList->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(0.f));
        for (const nvrhi::BufferHandle& buffer : pass.buffers)
            commandList->clearBufferUInt(buffer, 0u);
        pass.readings.clear();   // (what was on its way is of before)
        pass.onceDone = false;
        pass.frame = 0;
        pass.restart = false;
    }

    void ComputePasses::Restart(uint64_t key)
    {
        if (Pass* pass = Find(key))
            pass->restart = true;
    }

    void ComputePasses::RestartAll()
    {
        m_writes.clear();   // (Play's last ones aren't the next's)
        for (auto& [key, pass] : m_passes)
            pass->restart = true;
    }

    bool ComputePasses::Read(uint64_t key, const ShaderHeader& header, const std::string& resource, detail::ComputeReadData& out, std::string& error)
    {
        size_t texture = 0, buffer = 0;
        while (texture < header.computeTextures.size() && header.computeTextures[texture].name != resource)
            ++texture;
        while (buffer < header.computeBuffers.size() && header.computeBuffers[buffer].name != resource)
            ++buffer;
        const bool isTexture = texture < header.computeTextures.size();
        if (!isTexture && buffer >= header.computeBuffers.size())
        {
            error = "the shader " + header.name + " has no [Texture] or [Buffer] named \"" + resource + "\".";
            return false;
        }
        Pass* pass = Find(key);
        // (Not made yet, about to start afresh, or its shader just changed: later.)
        if (!pass || pass->restart || pass->resourcesKey != ResourcesKey(header) || pass->textures.size() != header.computeTextures.size()
            || pass->buffers.size() != header.computeBuffers.size())
            return false;
        auto found = pass->readings.find(resource);
        if (found == pass->readings.end())
        {
            Pass::Reading reading;
            reading.texture = isTexture;
            reading.index = isTexture ? texture : buffer;
            if (isTexture)
            {
                const nvrhi::TextureDesc& desc = pass->textures[texture]->getDesc();
                reading.shape.width = desc.width;
                reading.shape.height = desc.height;
                reading.shape.kind = TextureKind(header.computeTextures[texture].format);
                reading.shape.channels = ComputeFormatChannels(header.computeTextures[texture].format);
            }
            else
            {
                const ComputeBuffer& b = header.computeBuffers[buffer];
                reading.shape.width = b.count;
                reading.shape.height = 1;
                reading.shape.kind = ElementKind(b.element);
                reading.shape.channels = ComputeElementBytes(b.element) / 4;
            }
            reading.texelBytes = reading.shape.channels * KindBytes(reading.shape.kind);
            const uint64_t bytes = uint64_t(reading.texelBytes) * reading.shape.width * reading.shape.height;
            if (bytes > kMostReadBytes)
            {
                error = header.name + "'s " + resource + " is " + std::to_string(bytes >> 20) + " MB; at most " +
                    std::to_string(kMostReadBytes >> 20) + " MB can be read. Have a kernel gather what's needed into a small buffer.";
                return false;
            }
            found = pass->readings.emplace(resource, std::move(reading)).first;
        }
        Pass::Reading& reading = found->second;
        reading.wanted = true;
        if (reading.latest.empty())
            return false;
        out = reading.shape;
        out.data = reading.latest.data();
        return true;
    }

    void ComputePasses::CopyForReading(nvrhi::ICommandList* commandList, Pass& pass)
    {
        for (auto& [name, reading] : pass.readings)
        {
            if (!reading.wanted)
                continue;
            auto copy = std::find_if(reading.copies.begin(), reading.copies.end(),
                [](const Pass::Reading::Copy& c) { return c.state == Pass::Reading::Copy::State::Free; });
            if (copy == reading.copies.end())
                continue;   // (all still on their way: the next frame's)
            if (!copy->done)
                copy->done = m_device->createEventQuery();
            if (reading.texture)
            {
                nvrhi::ITexture* source = pass.textures[reading.index];
                if (!copy->texture)
                {
                    nvrhi::TextureDesc desc;
                    desc.width = reading.shape.width;
                    desc.height = reading.shape.height;
                    desc.format = source->getDesc().format;
                    desc.initialState = nvrhi::ResourceStates::CopyDest;
                    desc.keepInitialState = true;
                    desc.debugName = "ComputeReadBack";
                    copy->texture = m_device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
                }
                if (!copy->texture || !copy->done)
                    continue;
                const nvrhi::TextureSlice all = nvrhi::TextureSlice().setWidth(reading.shape.width).setHeight(reading.shape.height);
                commandList->copyTexture(copy->texture, all, source, all);
            }
            else
            {
                const uint64_t bytes = uint64_t(reading.texelBytes) * reading.shape.width;
                if (!copy->buffer)
                {
                    nvrhi::BufferDesc desc;
                    desc.byteSize = bytes;
                    desc.cpuAccess = nvrhi::CpuAccessMode::Read;
                    desc.initialState = nvrhi::ResourceStates::CopyDest;
                    desc.keepInitialState = true;
                    desc.debugName = "ComputeReadBack";
                    copy->buffer = m_device->createBuffer(desc);
                }
                if (!copy->buffer || !copy->done)
                    continue;
                commandList->copyBuffer(copy->buffer, 0, pass.buffers[reading.index], 0, bytes);
            }
            copy->state = Pass::Reading::Copy::State::Recorded;
            copy->order = ++reading.copied;
            reading.wanted = false;
        }
    }

    void ComputePasses::Submitted()
    {
        for (auto& [key, pass] : m_passes)
            for (auto& [name, reading] : pass->readings)
                for (Pass::Reading::Copy& copy : reading.copies)
                    if (copy.state == Pass::Reading::Copy::State::Recorded)
                    {
                        m_device->resetEventQuery(copy.done);
                        m_device->setEventQuery(copy.done, nvrhi::CommandQueue::Graphics);
                        copy.state = Pass::Reading::Copy::State::Waiting;
                    }
    }

    void ComputePasses::Poll()
    {
        for (auto& [key, pass] : m_passes)
            for (auto& [name, reading] : pass->readings)
            {
                Pass::Reading::Copy* newest = nullptr;
                for (Pass::Reading::Copy& copy : reading.copies)
                    if (copy.state == Pass::Reading::Copy::State::Waiting && m_device->pollEventQuery(copy.done))
                    {
                        copy.state = Pass::Reading::Copy::State::Free;
                        if (!newest || copy.order > newest->order)
                            newest = &copy;
                    }
                if (!newest)
                    continue;
                const size_t row = size_t(reading.texelBytes) * reading.shape.width;
                size_t pitch = row;
                const uint8_t* data = static_cast<const uint8_t*>(reading.texture
                        ? m_device->mapStagingTexture(newest->texture, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch)
                        : m_device->mapBuffer(newest->buffer, nvrhi::CpuAccessMode::Read));
                if (!data)
                    continue;
                reading.latest.resize(row * reading.shape.height);
                for (uint32_t y = 0; y < reading.shape.height; ++y)
                    std::memcpy(reading.latest.data() + row * y, data + pitch * y, row);
                if (reading.texture)
                    m_device->unmapStagingTexture(newest->texture);
                else
                    m_device->unmapBuffer(newest->buffer);
            }
    }

    void ComputePasses::TallyMemory(GpuMemoryTally& tally) const
    {
        for (const auto& [key, pass] : m_passes)
        {
            for (const nvrhi::TextureHandle& texture : pass->textures)
                tally.Add(memory::kCompute, texture.Get());
            for (const nvrhi::BufferHandle& buffer : pass->buffers)
                tally.Add(memory::kCompute, buffer.Get());
        }
    }
}

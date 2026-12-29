// RayEngine - reference path tracer pass.
// Copyright (c) 2026 RayEngine contributors.

#include "render/PathTracePass.h"
#include "VolumeBoxes.h"
#include "stats/GpuMemoryTally.h"

#include <chrono>
#include "render/Zeroed.h"
#include "render/GpuScene.h"

#include <cstdint>
#include "LightingParameters.h"   // TriangleLight
#include "particles/Particles.h"   // Particle (P5d)

#include <donut/engine/ShaderFactory.h>
#include <donut/engine/Scene.h>
#include <donut/core/log.h>
#include <nvrhi/utils.h>
#include <cstring>

using namespace donut;
using namespace donut::math;

namespace ray
{
    // Push constants: nvrhi (and many Vulkan devices) allow 128 bytes at most.
    static_assert(sizeof(shader::PathTraceConstants) <= 128, "PathTraceConstants must fit in 128 bytes of push constants");

    PathTracePass::PathTracePass(nvrhi::IDevice* device, std::shared_ptr<engine::ShaderFactory> shaderFactory,
        nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
        , m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::PathTraceConstants)),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(2),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(5),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Texture_SRV(6),
            nvrhi::BindingLayoutItem::Sampler(1),
            // Sharp particles (P5d: pathtrace/ReferenceParticles.hlsli).
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(31),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(32),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(33),
            // Smoke (P5d: pathtrace/ReferenceSmoke.hlsli): its volume, its thickest cell, a clamping sampler.
            nvrhi::BindingLayoutItem::Texture_SRV(34),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(35),
            nvrhi::BindingLayoutItem::Sampler(2),
            // The Volumes (decision 0025, step 2): their boxes, their texture, their glow's, each one's thickest cell.
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(36),
            nvrhi::BindingLayoutItem::Texture_SRV(37),
            nvrhi::BindingLayoutItem::Texture_SRV(38),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(39),
        };
        m_bindingLayout = m_device->createBindingLayout(layoutDesc);
        // The ray tracing pipeline's: the same bindings, seen by its shaders.
        layoutDesc.visibility = nvrhi::ShaderType::AllRayTracing;
        m_rtBindingLayout = m_device->createBindingLayout(layoutDesc);
        // The fog, the sun and the Point and Spot lights don't fit beside the camera in push constants
        // (128 bytes on Vulkan): PathTraceSceneConstants.
        m_fogConstants = m_device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::PathTraceSceneConstants), "PathTraceScene", 16));
        nvrhi::BufferDesc noLights;
        noLights.byteSize = sizeof(shader::TriangleLight);
        noLights.structStride = sizeof(shader::TriangleLight);
        noLights.initialState = nvrhi::ResourceStates::ShaderResource;
        noLights.keepInitialState = true;
        noLights.debugName = "PathTraceNoLights";
        m_noLights = m_device->createBuffer(noLights);
        noLights.byteSize = sizeof(float);
        noLights.structStride = sizeof(float);
        noLights.debugName = "PathTraceNoLightPower";
        m_noLightPower = m_device->createBuffer(noLights);
        noLights.byteSize = sizeof(shader::Particle);
        noLights.structStride = sizeof(shader::Particle);
        noLights.debugName = "PathTraceNoParticles";
        m_noParticles = m_device->createBuffer(noLights);
        noLights.byteSize = 4;
        noLights.structStride = 0;
        noLights.canHaveRawViews = true;
        noLights.debugName = "PathTraceNoParticleChunks";
        m_noParticleChunks = m_device->createBuffer(noLights);

        nvrhi::BufferDesc noVolumes;
        noVolumes.byteSize = sizeof(shader::VolumeBox);
        noVolumes.structStride = sizeof(shader::VolumeBox);
        noVolumes.initialState = nvrhi::ResourceStates::ShaderResource;
        noVolumes.keepInitialState = true;
        noVolumes.debugName = "PathTraceNoVolumes";
        m_noVolumeBoxes = m_device->createBuffer(noVolumes);

        // No smoke: an empty volume of one cell.
        nvrhi::TextureDesc noSmoke;
        noSmoke.dimension = nvrhi::TextureDimension::Texture3D;
        noSmoke.width = noSmoke.height = noSmoke.depth = 1;
        noSmoke.format = nvrhi::Format::RGBA16_FLOAT;
        noSmoke.isUAV = true;   // (so it can be cleared)
        noSmoke.initialState = nvrhi::ResourceStates::ShaderResource;
        noSmoke.keepInitialState = true;
        noSmoke.debugName = "PathTraceNoSmoke";
        m_noSmoke = m_device->createTexture(noSmoke);

        // No sky: a black one.
        nvrhi::TextureDesc black;
        black.width = black.height = 1;
        black.format = nvrhi::Format::RGBA16_FLOAT;
        black.isRenderTarget = true;   // (so it can be cleared)
        black.initialState = nvrhi::ResourceStates::ShaderResource;
        black.keepInitialState = true;
        black.debugName = "PathTraceNoSky";
        m_noEnvironment = m_device->createTexture(black);

        nvrhi::SamplerDesc samplerDesc;
        samplerDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        samplerDesc.setAllFilters(true);
        // Anisotropic, for the reads that give their footprint's two axes (SampleGrad: the sea's waves,
        // Ocean.hlsli's OceanRead; 2026-11-13); a read at a given level (SampleLevel) is as before.
        samplerDesc.setMaxAnisotropy(16.f);
        m_sampler = m_device->createSampler(samplerDesc);
        samplerDesc.setAddressV(nvrhi::SamplerAddressMode::Clamp);   // (the sky's map: clamped at the poles)
        m_skySampler = m_device->createSampler(samplerDesc);
        samplerDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);   // (the smoke's volume, as the fog's passes read it)
        m_smokeSampler = m_device->createSampler(samplerDesc);
    }

    bool PathTracePass::CreatePipeline()
    {
        m_shader = m_shaderFactory->CreateShader("rayengine/PathTrace.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!m_shader)
            return false;

        nvrhi::ComputePipelineDesc pipelineDesc;
        pipelineDesc.CS = m_shader;
        pipelineDesc.bindingLayouts = { m_bindingLayout, m_bindlessLayout };
        m_pipeline = m_device->createComputePipeline(pipelineDesc);
        return m_pipeline != nullptr;
    }

    PreparedPipeline PathTracePass::PrepareRayTracingPipeline(donut::engine::ShaderFactory& factory, uint32_t surfaceShaders, bool apart) const
    {
        // (Touches nothing of the pass's but its layouts and device: safe on another thread.)
        PreparedPipeline prepared;
        prepared.surfaceShaders = surfaceShaders;
        prepared.apart = apart;
        if (!m_device->queryFeatureSupport(nvrhi::Feature::RayTracingPipeline) || surfaceShaders == 0)
            return prepared;
        if (!prepared.libraries.Load(factory, "rayengine/PathTraceDxr", surfaceShaders, apart))
            return prepared;
        const PipelineLibraries& libraries = prepared.libraries;
        nvrhi::rt::PipelineDesc desc;
        desc.globalBindingLayouts = { m_rtBindingLayout, m_bindlessLayout };
        // (Cutout surfaces' holes: one any-hit shader for every hit group, run only for geometry not
        // marked opaque, as RAY_QUERY_PROCEED's check in the compute version.)
        nvrhi::ShaderHandle anyHit = libraries.Shader("AnyHit", nvrhi::ShaderType::AnyHit);
        desc.shaders = {
            { "RayGen", libraries.Shader("RayGen", nvrhi::ShaderType::RayGeneration), nullptr },
            { "Miss", libraries.Shader("Miss", nvrhi::ShaderType::Miss), nullptr },
        };
        for (uint32_t i = 0; i < surfaceShaders; ++i)
        {
            nvrhi::rt::PipelineHitGroupDesc group;
            group.exportName = "Hit" + std::to_string(i);
            group.closestHitShader = libraries.Hit(i, "ClosestHit", nvrhi::ShaderType::ClosestHit);
            group.anyHitShader = anyHit;
            desc.hitGroups.push_back(group);
        }
        // SurfacePayload in PathTraceDxr.hlsl: 31 four-byte numbers (the shadow terminator added two,
        // water's scattering three: R2).
        desc.maxPayloadSize = 31 * sizeof(float);
        desc.maxAttributeSize = 2 * sizeof(float);
        desc.maxRecursionDepth = 1;
        // (Cutouts' opacity micromaps, where the GPU has them: performance P4.)
        desc.allowOpacityMicromaps = m_device->queryFeatureSupport(nvrhi::Feature::RayTracingOpacityMicromap);
        const auto started = std::chrono::steady_clock::now();
        prepared.pipeline = m_device->createRayTracingPipeline(desc);
        prepared.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return prepared;
    }

    bool PathTracePass::CreateRayTracingPipeline(uint32_t surfaceShaders)
    {
        m_rtPipeline = nullptr;
        m_rtShaderTable = nullptr;
        PreparedPipeline prepared = std::move(m_offeredRt);
        m_offeredRt = PreparedPipeline();
        const bool ahead = prepared.Matches(surfaceShaders, m_hitsApart);
        if (!ahead)
            prepared = PrepareRayTracingPipeline(*m_shaderFactory, surfaceShaders, m_hitsApart);
        if (prepared.seconds >= 2.0 || !prepared.pipeline)
            log::info("Shaders: the reference's ray tracing pipeline took %.1f s%s%s (%u surface shaders%s)", prepared.seconds,
                ahead ? " in the background" : "", prepared.pipeline ? "" : " and failed", surfaceShaders, m_hitsApart ? ", apart" : "");
        m_rtLibraries = std::move(prepared.libraries);
        m_rtPipeline = prepared.pipeline;
        m_rtSurfaceShaders = m_rtPipeline ? surfaceShaders : 0;
        if (m_rtPipeline)
            SetGeometryShaders(m_geometryShaders);   // (made later than the scene's geometry: its table now)
        return m_rtPipeline != nullptr;
    }

    void PathTracePass::SetGeometryShaders(const std::vector<uint32_t>& shaderOfGeometry)
    {
        if (&shaderOfGeometry != &m_geometryShaders)
            m_geometryShaders = shaderOfGeometry;   // (kept for a pipeline made later)
        if (!m_rtPipeline)
            return;
        m_rtShaderTable = m_rtPipeline->createShaderTable();
        m_rtShaderTable->setRayGenerationShader("RayGen");
        m_rtShaderTable->addMissShader("Miss");
        // One record per geometry, in global geometry order (an empty scene still gets one).
        for (uint32_t shader : shaderOfGeometry)
            m_rtShaderTable->addHitGroup(("Hit" + std::to_string(shader < m_rtSurfaceShaders ? shader : 0)).c_str());
        if (shaderOfGeometry.empty())
            m_rtShaderTable->addHitGroup("Hit0");
        m_accumulatedFrames = 0;
    }

    void PathTracePass::Resize(uint32_t width, uint32_t height)
    {
        if (width == m_width && height == m_height && m_output)
            return;

        m_width = width;
        m_height = height;

        nvrhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
        desc.keepInitialState = true;

        desc.format = nvrhi::Format::RGBA32_FLOAT;
        desc.debugName = "PathTraceAccumulation";
        m_accumulation = m_device->createTexture(desc);

        desc.format = nvrhi::Format::RGBA8_UNORM;   // holds sRGB-encoded values
        desc.debugName = "PathTraceOutput";
        m_output = m_device->createTexture(desc);

        m_bindingSet = nullptr;
        m_accumulatedFrames = 0;
    }

    void PathTracePass::Render(nvrhi::ICommandList* commandList, const engine::Scene& scene,
        const GpuScene& gpuScene, const CameraState& camera, const PathTraceSettings& settings,
        uint32_t frameIndex, nvrhi::IBuffer* lights, nvrhi::IBuffer* lightPower, uint32_t lightCount, uint32_t localLightCount)
    {
        nvrhi::rt::IAccelStruct* tlas = gpuScene.GetTlas();
        // (The ray tracing pipeline, or the compute version: Viewer::SetRayTracingPipeline makes it when wanted.)
        if ((!m_pipeline && !(settings.rayTracingPipeline && m_rtPipeline && m_rtShaderTable)) || !m_output || !tlas)
            return;
        if (!lights || !lightPower)
        {
            lights = m_noLights;
            lightPower = m_noLightPower;
            lightCount = 0;
            localLightCount = 0;
        }
        const uint32_t addedBefore = m_accumulatedFrames;   // (KeepAdding: what follows doesn't start it over)
        // New fog settings, or a different set of lights for it: the picture starts over.
        if (std::memcmp(&settings.fog, &m_lastFog, sizeof(m_lastFog)) != 0 || lightCount != m_lastLightCount
            || std::memcmp(&settings.sun, &m_lastSun, sizeof(m_lastSun)) != 0
            || settings.environmentVersion != m_lastEnvironmentVersion
            || settings.localLights.size() != m_lastLocalLights.size()
            || (!m_lastLocalLights.empty() && std::memcmp(settings.localLights.data(), m_lastLocalLights.data(),
                   m_lastLocalLights.size() * sizeof(shader::TriangleLight)) != 0))
            m_accumulatedFrames = 0;
        m_lastFog = settings.fog;
        m_lastSun = settings.sun;
        m_lastEnvironmentVersion = settings.environmentVersion;
        nvrhi::ITexture* environment = settings.environment ? settings.environment : m_noEnvironment.Get();
        if (!m_noEnvironmentCleared)
        {
            commandList->clearTextureFloat(m_noSmoke, nvrhi::AllSubresources, nvrhi::Color(0.f));
            commandList->clearTextureFloat(m_noEnvironment, nvrhi::AllSubresources, nvrhi::Color(0.f));
            m_noEnvironmentCleared = true;
        }
        m_lastLocalLights = settings.localLights;
        m_lastLightCount = lightCount;

        // Sharp particles (P5d): the picture starts over when they come or go (they don't move while
        // the reference runs: the simulation stands still, Viewer).
        const bool particles = settings.particleShapes && settings.particlePool && settings.particleChunks;
        nvrhi::rt::IAccelStruct* particleShapes = particles ? settings.particleShapes : tlas;
        nvrhi::IBuffer* particlePool = particles ? settings.particlePool : m_noParticles.Get();
        nvrhi::IBuffer* particleChunks = particles ? settings.particleChunks : m_noParticleChunks.Get();
        if (particles != m_lastParticles)
            m_accumulatedFrames = 0;
        m_lastParticles = particles;
        // Smoke (P5d): the picture starts over when it comes, goes or its volume moves.
        const bool smoke = settings.smokeVolume && settings.smokeMost && settings.particleSmoke && settings.particleSmokeCells > 0;
        nvrhi::ITexture* smokeVolume = smoke ? settings.smokeVolume : m_noSmoke.Get();
        nvrhi::IBuffer* smokeMost = smoke ? settings.smokeMost : m_noParticleChunks.Get();
        // The Volumes: the same. (Bound whenever they're given, so the set isn't made again as they come and go.)
        nvrhi::IBuffer* volumeBoxes = settings.volumeBoxes ? settings.volumeBoxes : m_noVolumeBoxes.Get();
        nvrhi::ITexture* volumeShape = settings.volumeShape ? settings.volumeShape : m_noSmoke.Get();
        nvrhi::ITexture* volumeGlow = settings.volumeGlow ? settings.volumeGlow : m_noSmoke.Get();
        nvrhi::IBuffer* volumeMost = settings.volumeMost ? settings.volumeMost : m_noParticleChunks.Get();
        const bool volumes = settings.volumeCount > 0 && settings.volumeBoxes && settings.volumeShape && settings.volumeGlow && settings.volumeMost;
        if (settings.volumesVersion != m_lastVolumesVersion)
            m_accumulatedFrames = 0;
        m_lastVolumesVersion = settings.volumesVersion;
        if (smoke != m_lastSmoke || (smoke && (any(settings.particleSmokeOrigin != m_lastSmokeOrigin) || any(settings.particleSmokeCell != m_lastSmokeCell))))
            m_accumulatedFrames = 0;
        m_lastSmoke = smoke;
        m_lastSmokeOrigin = settings.particleSmokeOrigin;
        m_lastSmokeCell = settings.particleSmokeCell;

        // The scene's buffers can be reallocated when it changes; rebind when they do.
        // Switching between the two versions starts the picture over (so each is timed on its own).
        const bool usePipeline = (settings.rayTracingPipeline || !m_pipeline) && m_rtPipeline && m_rtShaderTable;
        if (usePipeline != m_lastUsedPipeline)
            m_accumulatedFrames = 0;
        m_lastUsedPipeline = usePipeline;

        if (!m_bindingSet || (m_rtPipeline && !m_rtBindingSet) || m_boundTlas != tlas || m_boundInstances != gpuScene.GetInstanceBuffer() || m_boundLights != lights
            || m_boundLightPower != lightPower || m_boundEnvironment != environment || m_boundParticleShapes != particleShapes
            || m_boundParticlePool != particlePool || m_boundParticleChunks != particleChunks || m_boundSmokeVolume != smokeVolume
            || m_boundSmokeMost != smokeMost || m_boundVolumeShape != volumeShape || m_boundVolumeGlow != volumeGlow)
        {
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::PathTraceConstants)),
                nvrhi::BindingSetItem::RayTracingAccelStruct(0, tlas),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, gpuScene.GetInstanceBuffer()),
                nvrhi::BindingSetItem::RawBuffer_SRV(2, scene.GetGeometryBuffer()),
                nvrhi::BindingSetItem::Sampler(0, m_sampler),
                nvrhi::BindingSetItem::Texture_UAV(0, m_accumulation),
                nvrhi::BindingSetItem::Texture_UAV(1, m_output),
                nvrhi::BindingSetItem::ConstantBuffer(1, m_fogConstants),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(4, lights),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(5, lightPower),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, gpuScene.GetSurfaceProperties()),
                nvrhi::BindingSetItem::Texture_SRV(6, environment),
                nvrhi::BindingSetItem::Sampler(1, m_skySampler),
                nvrhi::BindingSetItem::RayTracingAccelStruct(31, particleShapes),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(32, particlePool),
                nvrhi::BindingSetItem::RawBuffer_SRV(33, particleChunks),
                nvrhi::BindingSetItem::Texture_SRV(34, smokeVolume),
                nvrhi::BindingSetItem::RawBuffer_SRV(35, smokeMost),
                nvrhi::BindingSetItem::Sampler(2, m_smokeSampler),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(36, volumeBoxes),
                nvrhi::BindingSetItem::Texture_SRV(37, volumeShape),
                nvrhi::BindingSetItem::Texture_SRV(38, volumeGlow),
                nvrhi::BindingSetItem::RawBuffer_SRV(39, volumeMost),
            };
            m_bindingSet = m_device->createBindingSet(setDesc, m_bindingLayout);
            m_rtBindingSet = m_rtPipeline ? m_device->createBindingSet(setDesc, m_rtBindingLayout) : nullptr;
            m_boundTlas = tlas;
            m_boundInstances = gpuScene.GetInstanceBuffer();
            m_boundLights = lights;
            m_boundLightPower = lightPower;
            m_boundEnvironment = environment;
            m_boundParticleShapes = particleShapes;
            m_boundParticlePool = particlePool;
            m_boundParticleChunks = particleChunks;
            m_boundSmokeVolume = smokeVolume;
            m_boundSmokeMost = smokeMost;
            m_boundVolumeShape = volumeShape;
            m_boundVolumeGlow = volumeGlow;
            m_accumulatedFrames = 0;
        }

        if (m_keepAdding)
            m_accumulatedFrames = addedBefore;

        const float aspect = float(m_width) / float(m_height);
        const float tanHalfFov = tanf(radians(settings.verticalFovDegrees) * 0.5f);
        const float3 forward = normalize(camera.forward);
        const float3 right = normalize(cross(forward, camera.up));
        const float3 up = cross(right, forward);

        shader::PathTraceConstants constants = Zeroed<shader::PathTraceConstants>();
        constants.cameraPosition = camera.position;
        constants.cameraForward = forward;
        constants.cameraRight = right * (tanHalfFov * aspect);
        constants.cameraUp = up * tanHalfFov;
        constants.frameIndex = frameIndex;
        // Starting over: every pixel back to no samples (each counts its own, in its alpha).
        if (m_accumulatedFrames == 0)
            commandList->clearTextureFloat(m_accumulation, nvrhi::AllSubresources, nvrhi::Color(0.f));
        // With a step, each frame traces one cell of every block, in turn: a round is step^2 frames.
        const uint32_t turns = m_step * m_step;
        constants.accumulatedFrames = m_accumulatedFrames / turns;
        constants.step = m_step;
        constants.turn = m_accumulatedFrames % turns;
        // (Its loop's last surface is one it only finds lights at by chance, none sampled from it: one
        // more than Bounces, so that N is light having bounced N times, as in real time. 0: direct only.)
        constants.maxBounces = settings.maxBounces + 1;
        constants.exposure = settings.exposure;
        constants.viewportSize = float2(float(m_width), float(m_height));
        constants.jitter = 1;
        constants.lightCount = lightCount;
        shader::PathTraceSceneConstants sceneConstants = Zeroed<shader::PathTraceSceneConstants>();
        sceneConstants.fog = settings.fog;
        sceneConstants.sun = settings.sun;
        sceneConstants.localLightCount = localLightCount <= lightCount ? localLightCount : 0;
        sceneConstants.particleShapes = particles ? 1u : 0u;
        sceneConstants.volumeCount = volumes ? settings.volumeCount : 0u;
        sceneConstants.smokeOn = smoke ? 1u : 0u;
        sceneConstants.smokeOrigin = settings.particleSmokeOrigin;
        sceneConstants.smokeCell = max(settings.particleSmokeCell, float3(1e-3f));
        sceneConstants.smokeCells = settings.particleSmokeCells;
        commandList->writeBuffer(m_fogConstants, &sceneConstants, sizeof(sceneConstants));

        if (usePipeline)
        {
            nvrhi::rt::State state;
            state.shaderTable = m_rtShaderTable;
            state.bindings = { m_rtBindingSet, scene.GetDescriptorTable() };
            commandList->setRayTracingState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            nvrhi::rt::DispatchRaysArguments args;
            args.width = (m_width + m_step - 1) / m_step;
            args.height = (m_height + m_step - 1) / m_step;
            commandList->dispatchRays(args);
        }
        else
        {
            nvrhi::ComputeState state;
            state.pipeline = m_pipeline;
            state.bindings = { m_bindingSet, scene.GetDescriptorTable() };
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            const uint32_t blocksWide = (m_width + m_step - 1) / m_step;
            const uint32_t blocksHigh = (m_height + m_step - 1) / m_step;
            commandList->dispatch(
                (blocksWide + PATH_TRACE_GROUP_SIZE - 1) / PATH_TRACE_GROUP_SIZE,
                (blocksHigh + PATH_TRACE_GROUP_SIZE - 1) / PATH_TRACE_GROUP_SIZE);
        }

        ++m_accumulatedFrames;
    }

    void PathTracePass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kReference, m_accumulation, m_output, m_noLightPower, m_noEnvironment, m_fogConstants, m_noLights,
            m_noParticles, m_noParticleChunks, m_noSmoke, m_noVolumeBoxes);
    }
}

// RayEngine - ReSTIR DI and PT passes.
// Copyright (c) 2026 RayEngine contributors.

#include "render/LightingPass.h"
#include "VolumeBoxes.h"
#include "render/RayDenoiserStage.h"
#include "render/DeviceFeatures.h"
#include "stats/GpuMemoryTally.h"

#include <chrono>
#include "render/Zeroed.h"

#include <algorithm>
#include "render/DlssMath.h"
#include "DenoiserParameters.h"
#include "SkyParameters.h"
#include "LightTree.h"
#include "render/GpuScene.h"
#include "render/MeshLibrary.h"
#include "particles/Particles.h"
#include "Options.h"

#include <donut/core/log.h>
#include <cstring>
#include <donut/engine/Scene.h>
#include <donut/engine/SceneGraph.h>
#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>

#include <vector>

using namespace donut;
using namespace donut::math;

namespace ray
{

    // HLSL constant buffers pack in 16-byte rows; the C++ mirror must match it exactly.
    static_assert(sizeof(shader::LightingConstants) % 16 == 0, "LightingConstants must be a multiple of 16 bytes");
    static_assert(sizeof(shader::TriangleLight) == 64, "TriangleLight layout changed; update the shaders");

    LightingPass::LightingPass(nvrhi::IDevice* device, std::shared_ptr<engine::ShaderFactory> shaderFactory,
        nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
        , m_bindlessLayout(bindlessLayout)
    {
        nvrhi::SamplerDesc samplerDesc;
        samplerDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        samplerDesc.setAllFilters(true);
        // Anisotropic, for the reads that give their footprint's two axes (SampleGrad: the sea's waves,
        // Ocean.hlsli's OceanRead; 2026-11-13); a read at a given level (SampleLevel) is as before.
        samplerDesc.setMaxAnisotropy(16.f);
        m_sampler = m_device->createSampler(samplerDesc);
        // The sky's map: around wraps, up and down stop at the poles (K2).
        samplerDesc.setAddressV(nvrhi::SamplerAddressMode::Clamp);
        m_skySampler = m_device->createSampler(samplerDesc);
        m_fog = std::make_unique<FogPass>(m_device, m_shaderFactory, m_bindlessLayout);

        // Light preparation: scene buffers in, light buffer out.
        nvrhi::BindingLayoutDesc prepareDesc;
        prepareDesc.visibility = nvrhi::ShaderType::Compute;
        prepareDesc.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::PrepareLightsConstants)),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(2),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
        };
        m_prepareLayout = m_device->createBindingLayout(prepareDesc);
        // The light list's power table (LightPower.hlsl): lights in, running totals out.
        nvrhi::BindingLayoutDesc powerDesc;
        powerDesc.visibility = nvrhi::ShaderType::Compute;
        powerDesc.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::PrepareLightsConstants)),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        m_powerLayout = m_device->createBindingLayout(powerDesc);
        // The light tree's build (LightTreeBuild.hlsl): lights and their slots in, nodes out.
        nvrhi::BindingLayoutDesc treeDesc;
        treeDesc.visibility = nvrhi::ShaderType::Compute;
        treeDesc.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::LightTreeBuildConstants)),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        m_lightTreeLayout = m_device->createBindingLayout(treeDesc);

        // The three resampling passes share one layout (see shaders/lighting/Bridge.hlsli). (Every
        // stage, not only compute: the new paths' ray tracing pipeline binds it too.)
        nvrhi::BindingLayoutDesc desc;
        desc.visibility = nvrhi::ShaderType::All;
        desc.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(2),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(6),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(13),
            nvrhi::BindingLayoutItem::Texture_SRV(7),
            nvrhi::BindingLayoutItem::Texture_SRV(8),
            nvrhi::BindingLayoutItem::Texture_SRV(9),
            nvrhi::BindingLayoutItem::Texture_SRV(10),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(2),
            nvrhi::BindingLayoutItem::Texture_UAV(3),
            nvrhi::BindingLayoutItem::Texture_UAV(4),
            nvrhi::BindingLayoutItem::Texture_UAV(5),
            nvrhi::BindingLayoutItem::Texture_UAV(6),
            nvrhi::BindingLayoutItem::Texture_UAV(7),
            nvrhi::BindingLayoutItem::Texture_UAV(9),
            nvrhi::BindingLayoutItem::Texture_UAV(11),
            nvrhi::BindingLayoutItem::Texture_UAV(12),
            nvrhi::BindingLayoutItem::Texture_SRV(14),
            nvrhi::BindingLayoutItem::Sampler(1),
            nvrhi::BindingLayoutItem::Texture_UAV(13),
            nvrhi::BindingLayoutItem::Texture_UAV(14),
            nvrhi::BindingLayoutItem::Texture_UAV(15),
            nvrhi::BindingLayoutItem::Texture_UAV(16),
            nvrhi::BindingLayoutItem::Texture_UAV(17),
            nvrhi::BindingLayoutItem::Texture_UAV(18),
            nvrhi::BindingLayoutItem::Texture_UAV(19),
            nvrhi::BindingLayoutItem::Texture_SRV(15),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Texture_UAV(23),
            nvrhi::BindingLayoutItem::Texture_UAV(24),
            nvrhi::BindingLayoutItem::Texture_UAV(25),
            nvrhi::BindingLayoutItem::Texture_UAV(26),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(18),
            nvrhi::BindingLayoutItem::Texture_SRV(19),
            nvrhi::BindingLayoutItem::Texture_SRV(20),
            nvrhi::BindingLayoutItem::Sampler(2),
            nvrhi::BindingLayoutItem::Texture_SRV(21),
            nvrhi::BindingLayoutItem::Texture_UAV(28),
            // The reflection layer (ReflectionLayer.hlsl): what its mirror shows, what's on the way, its
            // G-buffer, motion and light; last frame's G-buffer.
            nvrhi::BindingLayoutItem::Texture_UAV(29),
            nvrhi::BindingLayoutItem::Texture_UAV(30),
            nvrhi::BindingLayoutItem::Texture_UAV(31),
            nvrhi::BindingLayoutItem::Texture_UAV(32),
            nvrhi::BindingLayoutItem::Texture_UAV(33),
            nvrhi::BindingLayoutItem::Texture_UAV(34),
            nvrhi::BindingLayoutItem::Texture_UAV(35),
            nvrhi::BindingLayoutItem::Texture_UAV(36),
            nvrhi::BindingLayoutItem::Texture_SRV(22),
            nvrhi::BindingLayoutItem::Texture_SRV(23),
            nvrhi::BindingLayoutItem::Texture_SRV(24),
            nvrhi::BindingLayoutItem::Texture_SRV(25),
            nvrhi::BindingLayoutItem::Texture_UAV(37),   // DLSS-RR's specular motion vectors
            nvrhi::BindingLayoutItem::Texture_UAV(38),   // what glass and water in front reflect (u_GlassReflection)
            nvrhi::BindingLayoutItem::Texture_UAV(39),   // the sun through frosted glass (u_FrostSun)
            nvrhi::BindingLayoutItem::Texture_UAV(40),   // the first glass or water: its mirror (u_GlassMirror)
            nvrhi::BindingLayoutItem::Texture_UAV(41),   // water seen in a mirror: where it is (u_MirrorWater)
            nvrhi::BindingLayoutItem::Texture_UAV(42),   // the far fog's sun weights for the sky (u_FogFarWeights)
            nvrhi::BindingLayoutItem::Texture_UAV(43),   // each pixel's chosen light, on its way to DirectShade (u_DirectChoice)
            nvrhi::BindingLayoutItem::Texture_UAV(44),   // the reflection layer's (u_LayerChoice)
            nvrhi::BindingLayoutItem::Texture_UAV(45),   // frosted glass's width over the frames held (u_FrostHistory)
            nvrhi::BindingLayoutItem::Texture_UAV(47),   // the light factors, for RayDenoiser's demod (u_CaptureDiffuseFactor)
            nvrhi::BindingLayoutItem::Texture_UAV(48),   // (u_CaptureSpecularFactor)
            nvrhi::BindingLayoutItem::Texture_UAV(49),   // the reflections' motion, for RayDenoiser (u_SpecularMotion)
            nvrhi::BindingLayoutItem::Texture_SRV(26),   // smoke (P3): its volume, the fog's light arriving
            nvrhi::BindingLayoutItem::Texture_SRV(27),
            nvrhi::BindingLayoutItem::Texture_SRV(28),
            nvrhi::BindingLayoutItem::Texture_SRV(29),
            nvrhi::BindingLayoutItem::Texture_SRV(30),
            // Sharp particles in mirrors and through glass and water (particles P6, ParticleShapes.hlsli):
            // their shapes, the pool and the chunk list.
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(31),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(32),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(33),
            // The light tree and its slot table (research: OwnLights.hlsli).
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(36),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(37),
            // The scene's Volumes (decision 0025, step 2): their boxes, their texture and their glow's.
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(38),
            nvrhi::BindingLayoutItem::Texture_SRV(39),
            nvrhi::BindingLayoutItem::Texture_SRV(40),
        };
        m_layout = m_device->createBindingLayout(desc);

        // No sky: a black one (lights and sky K2).
        nvrhi::TextureDesc black;
        black.width = black.height = 1;
        black.format = nvrhi::Format::RGBA16_FLOAT;
        black.isRenderTarget = true;   // (so it can be cleared)
        black.initialState = nvrhi::ResourceStates::ShaderResource;
        black.keepInitialState = true;
        black.debugName = "LightingNoSky";
        m_noEnvironment = m_device->createTexture(black);
        black.format = nvrhi::Format::R32_FLOAT;
        black.mipLevels = SKY_PDF_MIPS;   // (the shaders read its last level)
        black.width = black.height = SKY_PDF_SIZE;
        black.debugName = "LightingNoSkyBrightness";
        m_noEnvironmentPdf = m_device->createTexture(black);

        m_constantBuffer = m_device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(
            sizeof(shader::LightingConstants), "LightingConstants", 16));

        // No particles in mirrors (P6): stand-ins never read (particleShapes 0), the scene's own
        // structure standing in for theirs.
        nvrhi::BufferDesc noParticles;
        noParticles.byteSize = sizeof(shader::Particle);
        noParticles.structStride = sizeof(shader::Particle);
        noParticles.canHaveRawViews = true;
        noParticles.initialState = nvrhi::ResourceStates::ShaderResource;
        noParticles.keepInitialState = true;
        noParticles.debugName = "LightingNoParticles";
        m_noParticlePool = m_device->createBuffer(noParticles);
        noParticles.byteSize = sizeof(shader::VolumeBox);
        noParticles.structStride = sizeof(shader::VolumeBox);
        noParticles.debugName = "LightingNoVolumes";
        m_noVolumeBoxes = m_device->createBuffer(noParticles);
        noParticles.byteSize = 16;
        noParticles.structStride = 0;
        noParticles.debugName = "LightingNoParticleChunks";
        m_noParticleChunks = m_device->createBuffer(noParticles);
    }

    LightingPass::~LightingPass() = default;

    bool LightingPass::CreatePipelines()
    {
        const bool shaders = CreateShaderPipelines();

        // Without the froxel fog the fog still dims the image (F1's way), unlit.
        m_fogReady = m_fog->CreatePipelines();
        if (!m_fogReady)
            log::warning("The fog's shaders didn't load: fog will only dim the image, without light shafts.");

        return shaders;
    }

    PreparedPipeline LightingPass::PreparePathPipeline(donut::engine::ShaderFactory& factory, uint32_t surfaceShaders, bool apart) const
    {
        // (Touches nothing of the pass's but its layouts and device: safe on another thread.)
        PreparedPipeline prepared;
        prepared.surfaceShaders = surfaceShaders;
        prepared.apart = apart;
        if (!m_device->queryFeatureSupport(nvrhi::Feature::RayTracingPipeline) || surfaceShaders == 0)
            return prepared;
        if (!prepared.libraries.Load(factory, "rayengine/lighting/PTPathsDxr", surfaceShaders, apart))
            return prepared;
        // Vulkan: the ray generation shader that regroups rays by what they hit, where the driver can (DirectX 12's does
        // it itself). Not there (a project's shaders compiled by an engine before it): the plain one.
        nvrhi::ShaderHandle rayGen;
        if (VulkanRayReordering(m_device))
        {
            prepared.libraries.reordered = factory.CreateShaderLibrary("rayengine/lighting/PTPathsReorder.hlsl", nullptr);
            if (prepared.libraries.reordered)
                rayGen = prepared.libraries.reordered->getShader("RayGenInitial", nvrhi::ShaderType::RayGeneration);
        }
        const PipelineLibraries& libraries = prepared.libraries;
        if (!rayGen)
            rayGen = libraries.Shader("RayGenInitial", nvrhi::ShaderType::RayGeneration);
        nvrhi::rt::PipelineDesc desc;
        desc.globalBindingLayouts = { m_layout, m_bindlessLayout };
        desc.shaders = {
            { "RayGenInitial", rayGen, nullptr },
            { "Miss", libraries.Shader("Miss", nvrhi::ShaderType::Miss), nullptr },
        };
        for (uint32_t i = 0; i < surfaceShaders; ++i)
        {
            nvrhi::rt::PipelineHitGroupDesc group;
            group.exportName = "Hit" + std::to_string(i);
            group.closestHitShader = libraries.Hit(i, "ClosestHit", nvrhi::ShaderType::ClosestHit);
            group.anyHitShader = libraries.Hit(i, "AnyHit", nvrhi::ShaderType::AnyHit);
            desc.hitGroups.push_back(group);
        }
        // PathPayload in lighting/PathPipeline.hlsli: 32 four-byte numbers (checked against the compiled
        // shader's struct; too small and the driver refuses the pipeline).
        desc.maxPayloadSize = 32 * sizeof(float);
        desc.maxAttributeSize = 2 * sizeof(float);
        desc.maxRecursionDepth = 1;
        desc.allowOpacityMicromaps = m_device->queryFeatureSupport(nvrhi::Feature::RayTracingOpacityMicromap);
        const auto started = std::chrono::steady_clock::now();
        prepared.pipeline = m_device->createRayTracingPipeline(desc);
        prepared.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return prepared;
    }

    PreparedPipeline LightingPass::PrepareCameraPipeline(donut::engine::ShaderFactory& factory, uint32_t surfaceShaders, bool apart,
        uint32_t extras) const
    {
        PreparedPipeline prepared;
        prepared.surfaceShaders = surfaceShaders;
        prepared.apart = apart;
        prepared.extras = extras;
        if (!m_device->queryFeatureSupport(nvrhi::Feature::RayTracingPipeline) || surfaceShaders == 0)
            return prepared;
        if (!prepared.libraries.Load(factory, "rayengine/lighting/GBufferDxr", surfaceShaders, apart))
            return prepared;
        const PipelineLibraries& libraries = prepared.libraries;
        nvrhi::rt::PipelineDesc desc;
        desc.globalBindingLayouts = { m_layout, m_bindlessLayout };
        desc.shaders = { { "Miss", libraries.Shader("Miss", nvrhi::ShaderType::Miss), nullptr } };
        // The split pass's two entry points, RayGenSplit and RayGenLights (the light picked in a dispatch of its own,
        // 2026-12-16); RayGen (both in one) only for Camera's Pass Picks Lights Itself, or where the library has no
        // split (compiled before it); RayGenLean only for Camera Ray and Material Only.
        const nvrhi::ShaderHandle split = libraries.Shader("RayGenSplit", nvrhi::ShaderType::RayGeneration);
        const nvrhi::ShaderHandle lights = libraries.Shader("RayGenLights", nvrhi::ShaderType::RayGeneration);
        if (split && lights)
        {
            desc.shaders.push_back({ "RayGenSplit", split, nullptr });
            desc.shaders.push_back({ "RayGenLights", lights, nullptr });
        }
        if (!(split && lights) || (extras & kCameraPicksLight) != 0)
            desc.shaders.push_back({ "RayGen", libraries.Shader("RayGen", nvrhi::ShaderType::RayGeneration), nullptr });
        if ((extras & kCameraLean) != 0)
            if (nvrhi::ShaderHandle lean = libraries.Shader("RayGenLean", nvrhi::ShaderType::RayGeneration))
                desc.shaders.push_back({ "RayGenLean", lean, nullptr });
        for (uint32_t i = 0; i < surfaceShaders; ++i)
        {
            nvrhi::rt::PipelineHitGroupDesc group;
            group.exportName = "Hit" + std::to_string(i);
            group.closestHitShader = libraries.Hit(i, "ClosestHit", nvrhi::ShaderType::ClosestHit);
            group.anyHitShader = libraries.Hit(i, "AnyHit", nvrhi::ShaderType::AnyHit);
            desc.hitGroups.push_back(group);
        }
        // CameraPayload in GBufferDxr.hlsl: 40 four-byte numbers (checked against the compiled shader's
        // struct; too small and the driver refuses the pipeline).
        desc.maxPayloadSize = 40 * sizeof(float);
        desc.maxAttributeSize = 2 * sizeof(float);
        desc.maxRecursionDepth = 1;
        desc.allowOpacityMicromaps = m_device->queryFeatureSupport(nvrhi::Feature::RayTracingOpacityMicromap);
        const auto started = std::chrono::steady_clock::now();
        prepared.pipeline = m_device->createRayTracingPipeline(desc);
        prepared.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return prepared;
    }

    bool LightingPass::MakePathPipeline(uint32_t surfaceShaders)
    {
        if (m_ptRtPipeline && m_ptRtShaders == surfaceShaders && m_ptRtApart == m_hitsApart)
            return PathPipelineReady();
        m_ptRtPipeline = nullptr;
        for (auto& table : m_ptRtTables)
            table = nullptr;
        PreparedPipeline prepared = std::move(m_offeredPath);
        m_offeredPath = PreparedPipeline();
        const bool ahead = prepared.Matches(surfaceShaders, m_hitsApart);
        if (!ahead)
            prepared = PreparePathPipeline(*m_shaderFactory, surfaceShaders, m_hitsApart);
        if (!prepared.pipeline && !prepared.libraries.base)
            return false;   // (no ray tracing pipelines here, or no shaders: said by the caller)
        // (Said only when slow or failed: 2026-11-03, fewer Console lines.)
        if (prepared.seconds >= 2.0 || !prepared.pipeline)
            log::info("Shaders: the bounce light's ray tracing pipeline took %.1f s%s%s", prepared.seconds, ahead ? " in the background" : "",
                prepared.pipeline ? "" : " and failed");
        m_ptRtLibraries = std::move(prepared.libraries);
        m_ptRtPipeline = prepared.pipeline;
        m_ptRtShaders = m_ptRtPipeline ? surfaceShaders : 0;
        m_ptRtApart = m_hitsApart;
        SetGeometryShaders(m_shaderOfGeometry);
        return PathPipelineReady();
    }

    bool LightingPass::MakeCameraPipeline(uint32_t surfaceShaders)
    {
        if (m_gbufferRtPipeline && m_gbufferRtShaders == surfaceShaders && m_gbufferRtApart == m_hitsApart
            && m_gbufferRtExtras == m_cameraExtras)
            return CameraPipelineReady();
        m_gbufferRtPipeline = nullptr;
        m_gbufferRtTable = nullptr;
        m_gbufferRtLeanTable = nullptr;
        m_gbufferRtSplitTable = nullptr;
        m_gbufferRtLightsTable = nullptr;
        PreparedPipeline prepared = std::move(m_offeredCamera);
        m_offeredCamera = PreparedPipeline();
        const bool ahead = prepared.Matches(surfaceShaders, m_hitsApart, m_cameraExtras);
        if (!ahead)
            prepared = PrepareCameraPipeline(*m_shaderFactory, surfaceShaders, m_hitsApart, m_cameraExtras);
        if (!prepared.pipeline && !prepared.libraries.base)
            return false;
        if (prepared.seconds >= 2.0 || !prepared.pipeline)
            log::info("Shaders: the camera's pass's ray tracing pipeline took %.1f s%s%s", prepared.seconds, ahead ? " in the background" : "",
                prepared.pipeline ? "" : " and failed");
        m_gbufferRtLibraries = std::move(prepared.libraries);
        m_gbufferRtPipeline = prepared.pipeline;
        m_gbufferRtShaders = m_gbufferRtPipeline ? surfaceShaders : 0;
        m_gbufferRtApart = m_hitsApart;
        m_gbufferRtExtras = m_cameraExtras;
        SetGeometryShaders(m_shaderOfGeometry);
        return CameraPipelineReady();
    }

    void LightingPass::SetGeometryShaders(const std::vector<uint32_t>& shaderOfGeometry)
    {
        m_shaderOfGeometry = shaderOfGeometry;
        m_gbufferRtTable = nullptr;
        m_gbufferRtLeanTable = nullptr;
        m_gbufferRtSplitTable = nullptr;
        m_gbufferRtLightsTable = nullptr;
        if (m_gbufferRtPipeline)
        {
            const auto makeTable = [&](const char* rayGen) {
                nvrhi::rt::ShaderTableHandle table = m_gbufferRtPipeline->createShaderTable();
                table->setRayGenerationShader(rayGen);
                table->addMissShader("Miss");
                for (uint32_t shader : shaderOfGeometry)
                    table->addHitGroup(("Hit" + std::to_string(shader < m_gbufferRtShaders ? shader : 0)).c_str());
                if (shaderOfGeometry.empty())
                    table->addHitGroup("Hit0");
                return table;
            };
            // (A table for each entry point the pipeline holds: PrepareCameraPipeline.)
            const bool split = m_gbufferRtLibraries.Shader("RayGenSplit", nvrhi::ShaderType::RayGeneration)
                && m_gbufferRtLibraries.Shader("RayGenLights", nvrhi::ShaderType::RayGeneration);
            if (split)
            {
                m_gbufferRtSplitTable = makeTable("RayGenSplit");
                m_gbufferRtLightsTable = makeTable("RayGenLights");
            }
            if (!split || (m_gbufferRtExtras & kCameraPicksLight) != 0)
                m_gbufferRtTable = makeTable("RayGen");
            if ((m_gbufferRtExtras & kCameraLean) != 0 && m_gbufferRtLibraries.Shader("RayGenLean", nvrhi::ShaderType::RayGeneration))
                m_gbufferRtLeanTable = makeTable("RayGenLean");
        }
        if (!m_ptRtPipeline)
            return;
        // One record per geometry, in global geometry order (an instance's hit group offset is its
        // mesh's first geometry, as for the reference's pipeline).
        nvrhi::rt::ShaderTableHandle table = m_ptRtPipeline->createShaderTable();
        table->setRayGenerationShader("RayGenInitial");
        table->addMissShader("Miss");
        for (uint32_t shader : shaderOfGeometry)
            table->addHitGroup(("Hit" + std::to_string(shader < m_ptRtShaders ? shader : 0)).c_str());
        if (shaderOfGeometry.empty())
            table->addHitGroup("Hit0");
        m_ptRtTables[0] = table;
    }

    bool LightingPass::ReloadShaders()
    {
        // (The bounce light's and the camera's pipelines are made again on their next use, from the new shaders.)
        m_gbufferRtPipeline = nullptr;
        m_gbufferRtTable = nullptr;
        m_gbufferRtLeanTable = nullptr;
        m_gbufferRtSplitTable = nullptr;
        m_gbufferRtLightsTable = nullptr;
        m_gbufferRtShaders = 0;
        m_ptRtPipeline = nullptr;
        for (auto& table : m_ptRtTables)
            table = nullptr;
        m_ptRtShaders = 0;
        // The compiled shaders changed (a project's surface shaders, step S3): the passes again,
        // keeping the denoiser, the fog's grid and every buffer. The light list is made again (its
        // emission comes from the shaders).
        const bool ok = CreateShaderPipelines();
        if (m_fogReady)
            m_fog->ReloadShaders();   // (left out until 2026-12-22: a project's own fog shader never showed)
        m_lightsDirty = true;
        return ok;
    }

    bool LightingPass::MakeComputeVersions(bool camera, bool paths)
    {
        auto create = [&](const char* path) -> nvrhi::ComputePipelineHandle
        {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader(path, "main", nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc pipelineDesc;
            pipelineDesc.CS = shader;
            pipelineDesc.bindingLayouts = { m_layout, m_bindlessLayout };
            return m_device->createComputePipeline(pipelineDesc);
        };
        if (camera && !m_gbufferPipeline)
            m_gbufferPipeline = create("rayengine/lighting/GBufferInitial.hlsl");
        if (paths && !m_ptInitialPipeline)
            m_ptInitialPipeline = create("rayengine/lighting/PTInitialSampling.hlsl");
        return (!camera || m_gbufferPipeline) && (!paths || m_ptInitialPipeline);
    }

    bool LightingPass::OwnPassReady(OwnPass& pass, bool wait)
    {
        if (!pass.tried)
        {
            pass.tried = true;
            pass.start = std::chrono::steady_clock::now();
            std::erase_if(pass.dropped, [](const auto& old) { return old.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader(pass.shader, "main", nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
            {
                log::warning("%s: its light's shader didn't load, so it's drawn as a plain surface.", pass.name);
                return false;
            }
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout, m_bindlessLayout };
            pass.making = std::async(std::launch::async, [device = m_device, desc] { return device->createComputePipeline(desc); });
        }
        if (pass.making.valid() && (wait || pass.making.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
        {
            pass.pipeline = pass.making.get();
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - pass.start).count();
            if (pass.pipeline)
                log::info("%s: its light's shader is ready (%.0f s, in the background; it was drawn plain meanwhile).", pass.name, seconds);
            else
                log::warning("%s: its light's shader can't run on this graphics card, so it's drawn as a plain surface.", pass.name);
        }
        return pass.pipeline != nullptr;
    }

    // (New shaders: made again for the next frame that has some.)
    void LightingPass::DropOwnPass(OwnPass& pass)
    {
        pass.pipeline = nullptr;
        if (pass.making.valid())
            pass.dropped.push_back(std::move(pass.making));
        pass.tried = false;
    }

    bool LightingPass::CreateShaderPipelines()
    {
        auto create = [&](const char* path, nvrhi::IBindingLayout* layout, const char* entry = "main") -> nvrhi::ComputePipelineHandle
        {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader(path, entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc pipelineDesc;
            pipelineDesc.CS = shader;
            pipelineDesc.bindingLayouts = { layout, m_bindlessLayout };
            return m_device->createComputePipeline(pipelineDesc);
        };

        m_preparePipeline = create("rayengine/lighting/PrepareLights.hlsl", m_prepareLayout);
        m_powerPipeline = create("rayengine/lighting/LightPower.hlsl", m_powerLayout);
        // (Optional: without them Light Picking's tree falls back to the power table.)
        m_lightTreeLeavesPipeline = create("rayengine/lighting/LightTreeBuild.hlsl", m_lightTreeLayout, "Leaves");
        m_lightTreeLevelsPipeline = create("rayengine/lighting/LightTreeBuild.hlsl", m_lightTreeLayout, "Levels");
        m_fogReflectionPipeline = create("rayengine/lighting/FogReflection.hlsl", m_layout);
        m_fogFarWeightsPipeline = create("rayengine/lighting/FogFarWeights.hlsl", m_layout);
        if (!m_fogReflectionPipeline)
            log::warning("The shader for fog in reflections didn't load: glossy surfaces won't reflect the fog.");
        // (The camera's pass and the bounce light's path passes as compute shaders: made only when wanted,
        // MakeComputeVersions; the ray tracing pipelines run them by default. Startup trim, 2026-11-01.)
        m_gbufferPipeline = nullptr;
        m_ptInitialPipeline = nullptr;
        m_compositePipeline = create("rayengine/lighting/Composite.hlsl", m_layout);
        m_frostMaskPipeline = create("rayengine/lighting/FrostBlur.hlsl", m_layout, "BlurMask");
        m_frostHorizontalPipeline = create("rayengine/lighting/FrostBlur.hlsl", m_layout, "BlurHorizontal");
        m_frostVerticalPipeline = create("rayengine/lighting/FrostBlur.hlsl", m_layout, "BlurVertical");
        m_frostReflectAcrossPipeline = create("rayengine/lighting/FrostBlur.hlsl", m_layout, "ReflectAcross");
        m_frostReflectDownPipeline = create("rayengine/lighting/FrostBlur.hlsl", m_layout, "ReflectDown");
        if (!m_frostMaskPipeline || !m_frostHorizontalPipeline || !m_frostVerticalPipeline)
            log::warning("The frosted glass blur's shaders didn't load: frosted glass will look clear in real time.");
        // The reflection layer (sharp reflections step 2): bounce light leaves its light to it, so it is
        // as needed as the passes above.
        m_layerBuildPipeline = create("rayengine/lighting/ReflectionLayer.hlsl", m_layout, "Build");
        m_layerCombinePipeline = create("rayengine/lighting/ReflectionLayer.hlsl", m_layout, "Combine");
        DropOwnPass(m_skin);
        DropOwnPass(m_hair);
        // Direct light, shaded from the light each pixel chose.
        m_directShadePipeline = create("rayengine/lighting/DirectShade.hlsl", m_layout);
        m_layerDirectShadePipeline = create("rayengine/lighting/DirectShade.hlsl", m_layout, "ReflectionLayer");
        m_dlssInputsPipeline = create("rayengine/lighting/DlssInputs.hlsl", m_layout);   // optional: only DLSS-RR needs them
        if (!m_dlssInputsPipeline)
            log::warning("The denoiser plugin's input shader didn't load: a plugin can't run.");

        return m_preparePipeline && m_compositePipeline && m_layerBuildPipeline && m_layerCombinePipeline
            && m_directShadePipeline && m_layerDirectShadePipeline;
    }

    void LightingPass::Resize(uint32_t width, uint32_t height, uint32_t outputWidth, uint32_t outputHeight)
    {
        if (outputWidth == 0 || outputHeight == 0)
        {
            outputWidth = width;
            outputHeight = height;
        }
        if (width == m_width && height == m_height && outputWidth == m_outputWidth && outputHeight == m_outputHeight && (m_output || m_saidNoMemory))
            return;
        m_width = width;
        m_height = height;
        m_outputWidth = outputWidth;
        m_outputHeight = outputHeight;

        nvrhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.isUAV = true;
        desc.keepInitialState = true;
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;

        uint32_t missing = 0;   // how many the graphics card had no memory for
        auto make = [&](nvrhi::Format format, const char* name)
        {
            desc.format = format;
            desc.debugName = name;
            nvrhi::TextureHandle made = m_device->createTexture(desc);
            missing += made ? 0u : 1u;
            return made;
        };
        for (GBuffer& g : m_gbuffers)
        {
            g.position = make(nvrhi::Format::RGBA32_FLOAT, "GBufferPosition");
            g.normal = make(nvrhi::Format::RGBA16_FLOAT, "GBufferNormal");
            g.diffuse = make(nvrhi::Format::RGBA32_UINT, "GBufferDiffuse");     // albedo as float bits, packed view direction
            g.specular = make(nvrhi::Format::RGBA32_UINT, "GBufferSpecular");   // F0 and Clear Coat as halves (PackSpecular), packed geometry normal
        }
        for (GBuffer& g : m_layerGbuffers)
        {
            g.position = make(nvrhi::Format::RGBA32_FLOAT, "LayerGBufferPosition");
            g.normal = make(nvrhi::Format::RGBA16_FLOAT, "LayerGBufferNormal");
            g.diffuse = make(nvrhi::Format::RGBA32_UINT, "LayerGBufferDiffuse");
            g.specular = make(nvrhi::Format::RGBA32_UINT, "LayerGBufferSpecular");
        }
        m_layerMotionVectors = make(nvrhi::Format::RGBA16_FLOAT, "LayerMotionVectors");
        m_layerSeen = make(nvrhi::Format::RGBA16_FLOAT, "LayerSeen");
        m_layerThrough = make(nvrhi::Format::RGBA16_FLOAT, "LayerThrough");
        m_layerLight = make(nvrhi::Format::RGBA16_FLOAT, "LayerLight");
        m_directChoice = make(nvrhi::Format::RGBA32_UINT, "DirectChoice");
        m_layerChoice = make(nvrhi::Format::RGBA32_UINT, "LayerChoice");
        // (The light factors, Composite.hlsl, for RayDenoiser's option demod: 16 MB more at 1080p rendered.)
        m_diffuseFactor = make(nvrhi::Format::RGBA16_FLOAT, "DiffuseFactor");
        m_specularFactor = make(nvrhi::Format::RGBA16_FLOAT, "SpecularFactor");
        m_specularMotion = make(nvrhi::Format::RG32_FLOAT, "SpecularMotion");
        m_motionVectors = make(nvrhi::Format::RGBA16_FLOAT, "MotionVectors");
        m_lighting = make(nvrhi::Format::RGBA16_FLOAT, "LightingResult");
        m_viewZ = make(nvrhi::Format::R32_FLOAT, "ViewZ");
        m_diffuseLighting = make(nvrhi::Format::RGBA16_FLOAT, "NoisyDiffuse");
        m_specularLighting = make(nvrhi::Format::RGBA16_FLOAT, "NoisySpecular");
        m_frost = make(nvrhi::Format::R16_FLOAT, "FrostWidth");
        m_glassReflection = make(nvrhi::Format::RGBA16_FLOAT, "GlassReflection");
        m_frostSun = make(nvrhi::Format::RGBA16_FLOAT, "FrostSun");
        m_frostHistory = make(nvrhi::Format::RGBA16_FLOAT, "FrostHistory");
        m_glassMirror = make(nvrhi::Format::RGBA32_FLOAT, "GlassMirror");   // (float32: its distance along the ray, 2026-11-11)
        m_mirrorWater = make(nvrhi::Format::RGBA32_FLOAT, "MirrorWater");   // (water seen in a mirror: its real place, 2026-11-11)
        {
            // The far fog's sun weights for the sky, at every FOG_FAR_WEIGHT_STEPth pixel each way and
            // one past the far edges (FogFarWeights.hlsl; read between its points).
            nvrhi::TextureDesc weights = desc;
            weights.width = width / FOG_FAR_WEIGHT_STEP + 2;
            weights.height = height / FOG_FAR_WEIGHT_STEP + 2;
            weights.format = nvrhi::Format::RG16_FLOAT;
            weights.isUAV = true;
            weights.initialState = nvrhi::ResourceStates::UnorderedAccess;
            weights.keepInitialState = true;
            weights.debugName = "FogFarWeights";
            m_fogFarWeights = m_device->createTexture(weights);
        }
        m_skyRay = make(nvrhi::Format::RGBA32_FLOAT, "SkyRay");   // the sky seen in mirrors: which way, and how far the first mirror is
        // After the denoiser: the output size (R4).
        desc.width = outputWidth;
        desc.height = outputHeight;
        desc.isRenderTarget = true;   // (the particles are drawn into it: render/ParticlePass)
        m_output = make(nvrhi::Format::RGBA16_FLOAT, "LightingOutput");   // linear light, for the post pass (render/PostPass.h)
        desc.isRenderTarget = false;
        m_compositeLinear = make(nvrhi::Format::RGBA16_FLOAT, "CompositeLinear");
        m_frostTemp = make(nvrhi::Format::RGBA16_FLOAT, "FrostBlurTemp");
        m_fog->Resize(width, height);
        CreateDlssImages(m_dlssFullSize);
        // No memory for one of them: nothing is drawn (Render needs m_output) rather than a crash on the one that is missing. Tried again
        // when the size changes. (A user's crash on Linux, 2026-12-26: the frosted glass's was null.)
        if (missing != 0 || !m_fogFarWeights)
        {
            log::error("The graphics card has no memory left for a %u x %u picture (%u of its images couldn't be made). Close other "
                       "programs that use it, or lower the Resolution.", outputWidth, outputHeight, missing);
            m_output = nullptr;
        }
        m_saidNoMemory = !m_output;

        m_bindingSets[0] = m_bindingSets[1] = nullptr;
        m_historyDirty = true;
    }

    std::vector<std::pair<std::string, nvrhi::ITexture*>> LightingPass::CaptureImages() const
    {
        // Noisy light (each divided by its reflectance; w: how far its first bounce went), the light
        // that isn't noisy (emission, the sky and what mirrors and water show: added after denoising),
        // the surfaces (normal, roughness, depth, motion), and the picture shown (for scoring).
        std::vector<std::pair<std::string, nvrhi::ITexture*>> images = {
            { "noisy_diffuse", m_diffuseLighting },
            { "noisy_specular", m_specularLighting },
            { "camera_light", m_lighting },
            { "view_z", m_viewZ },
            { "motion", m_motionVectors },
            { "output", m_output },
        };
        if (m_dlssFullSize)
        {
            // What DLSS-RR was handed this frame that the images above don't already hold (the albedos
            // plain, not packed as the G-buffer's). Its depth, motion and normals are left out: ours
            // above carry the same (the author's first capture, 2026-11-27: 33 MB a frame, to slim).
            images.push_back({ "dlss_color", m_dlssImages.color });
            images.push_back({ "dlss_diffuse_albedo", m_dlssImages.diffuseAlbedo });
            images.push_back({ "dlss_specular_albedo", m_dlssImages.specularAlbedo });
            images.push_back({ "dlss_specular_hit_distance", m_dlssImages.specularHitDistance });
            images.push_back({ "dlss_fog_layer", m_dlssImages.fogLayer });
        }
        std::erase_if(images, [](const auto& image) { return image.second == nullptr; });
        return images;
    }

    void LightingPass::CreateDlssImages(bool fullSize)
    {
        nvrhi::TextureDesc desc;
        desc.width = fullSize ? m_width : 1;
        desc.height = fullSize ? m_height : 1;
        desc.isUAV = true;
        desc.keepInitialState = true;
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
        auto make = [&](nvrhi::Format format, const char* name)
        {
            desc.format = format;
            desc.debugName = name;
            return m_device->createTexture(desc);
        };
        m_dlssImages.color = make(nvrhi::Format::RGBA16_FLOAT, "DlssColor");
        m_dlssImages.diffuseAlbedo = make(nvrhi::Format::RGBA8_UNORM, "DlssDiffuseAlbedo");
        m_dlssImages.specularAlbedo = make(nvrhi::Format::RGBA8_UNORM, "DlssSpecularAlbedo");
        m_dlssImages.normalRoughness = make(nvrhi::Format::RGBA16_FLOAT, "DlssNormalRoughness");
        m_dlssImages.depth = make(nvrhi::Format::R32_FLOAT, "DlssDepth");
        m_dlssImages.specularHitDistance = make(nvrhi::Format::R16_FLOAT, "DlssSpecularHitDistance");
        m_dlssImages.motionVectors = make(nvrhi::Format::RG16_FLOAT, "DlssMotionVectors");
        m_dlssImages.fogLayer = make(nvrhi::Format::RGBA16_FLOAT, "DlssFogLayer");
        m_dlssImages.specularMotionVectors = make(nvrhi::Format::RG16_FLOAT, "DlssSpecularMotionVectors");
        // Its output at the output size (larger when it enlarges the image: R4).
        desc.width = fullSize ? m_outputWidth : 1;
        desc.height = fullSize ? m_outputHeight : 1;
#ifdef __APPLE__
        desc.isRenderTarget = true;   // (MetalFX draws into it)
#endif
        m_dlssImages.output = make(nvrhi::Format::RGBA16_FLOAT, "DlssOutput");
        m_dlssFullSize = fullSize;
        m_bindingSets[0] = m_bindingSets[1] = nullptr;
    }

    void LightingPass::PrepareLights(nvrhi::ICommandList* commandList, const engine::Scene& scene, const GpuScene& gpuScene,
        const MeshLibrary& meshes)
    {
        const GpuSceneData& data = gpuScene.Data();
        nvrhi::rt::IAccelStruct* tlas = gpuScene.GetTlas();

        // One task per emissive geometry instance; the GPU expands tasks into triangles.
        std::vector<shader::PrepareLightsTask> tasks;
        std::vector<LightRange> ranges;
        std::vector<LightGroup> groups;            // (the light tree's slots: LightSlots.h)
        std::vector<uint32_t> groupInstances;
        std::vector<uint32_t> geometryInstanceToLight(std::max<size_t>(data.geometryInstanceCount, 1), RAY_NO_LIGHT_INDEX);
        uint32_t lightCount = 0;

        for (uint32_t i = 0; i < data.instances.size(); ++i)
        {
            if (data.instances[i].flags & GPU_INSTANCE_SOLID_PARTICLE)
                continue;   // (solid particles: no lights of their own, P4)
            const engine::MeshInfo& mesh = meshes.Info(data.meshes[i]);
            for (size_t g = 0; g < mesh.geometries.size(); ++g)
            {
                const auto& geometry = mesh.geometries[g];
                const auto& material = geometry->material;
                if (!material || material->emissiveIntensity <= 0.f || maxComponent(material->emissiveColor) <= 0.f)
                    continue;

                shader::PrepareLightsTask task;
                task.instanceIndex = i;
                task.geometryIndex = uint32_t(g);
                task.triangleCount = geometry->numIndices / 3;
                task.lightBufferOffset = lightCount;
                tasks.push_back(task);
                groups.push_back({ lightCount, task.triangleCount, float3(0.f) });
                groupInstances.push_back(i);

                geometryInstanceToLight[data.instances[i].firstGeometryInstance + g] = lightCount;
                ranges.push_back({ data.entities[i], uint32_t(g), lightCount, task.triangleCount });
                lightCount += task.triangleCount;
            }
        }
        // Then the Point and Spot lights (lights and sky L2), one each, matched between lists by
        // entity like the triangles, with a part number no mesh has: one for a Point Light, another
        // for a Spot Light (an entity may have both).
        const uint32_t triangleCount = lightCount;
        for (size_t l = 0; l < m_localLightEntities.size() && l < m_localLights.size(); ++l)
        {
            const bool spot = m_localLights[l].edge2.x >= -1.f;   // (a point light's cone cosine is -2: all round)
            const uint32_t part = l < m_localLightParts.size() ? m_localLightParts[l] : spot ? 0xFFFFFFFEu : 0xFFFFFFFFu;
            ranges.push_back({ m_localLightEntities[l], part, lightCount++, 1 });
        }

        // Unless the history is being thrown away anyway (a new scene, a resize), keep it: last
        // frame's light numbers are translated to this list's for one frame (LightRemap.h).
        // Before, every rebuild restarted ReSTIR and the denoiser, which flickered for a few frames
        // after switching an instance off, placing or deleting one.
        m_lightsRemapped = !m_historyDirty;
        m_previousLightCount = m_lightCount;
        std::vector<uint32_t> remap = m_lightsRemapped
            ? BuildLightRemap(m_lightRanges, m_lightCount, ranges, lightCount)
            : std::vector<uint32_t>();
        if (remap.empty())
            remap.push_back(kNoLight);
        m_lightRanges = std::move(ranges);
        m_lightCount = lightCount;
        m_triangleLightCount = triangleCount;
        m_lightGroups = std::move(groups);
        m_lightGroupInstances = std::move(groupInstances);
        log::debug("Direct light: %u emissive triangles, %zu point and spot lights", triangleCount, m_localLights.size());

        nvrhi::BufferDesc desc;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;

        desc.byteSize = std::max<size_t>(tasks.size(), 1) * sizeof(shader::PrepareLightsTask);
        desc.structStride = sizeof(shader::PrepareLightsTask);
        desc.debugName = "LightingLightTasks";
        m_taskBuffer = m_device->createBuffer(desc);

        desc.byteSize = geometryInstanceToLight.size() * sizeof(uint32_t);
        desc.structStride = sizeof(uint32_t);
        desc.debugName = "LightingGeometryInstanceToLight";
        m_geometryInstanceToLight = m_device->createBuffer(desc);

        desc.byteSize = std::max<uint32_t>(lightCount, 1) * sizeof(shader::TriangleLight);
        desc.structStride = sizeof(shader::TriangleLight);
        desc.canHaveUAVs = true;
        desc.debugName = "LightingLights";
        m_lightBuffer = m_device->createBuffer(desc);
        desc.byteSize = std::max<uint32_t>(lightCount, 1) * sizeof(float);
        desc.structStride = sizeof(float);
        desc.debugName = "LightingLightPowerTable";
        m_lightCdf = m_device->createBuffer(desc);
        // All zeros until LightPower fills it: no power at all means lights are picked uniformly, so
        // the table is never garbage, even without that shader.
        commandList->clearBufferUInt(m_lightCdf, 0);
        CreateLightTree(commandList, gpuScene);

        if (!tasks.empty())
            commandList->writeBuffer(m_taskBuffer, tasks.data(), tasks.size() * sizeof(shader::PrepareLightsTask));
        commandList->writeBuffer(m_geometryInstanceToLight, geometryInstanceToLight.data(), geometryInstanceToLight.size() * sizeof(uint32_t));
        desc.byteSize = remap.size() * sizeof(uint32_t);
        desc.structStride = sizeof(uint32_t);
        desc.canHaveUAVs = false;
        desc.debugName = "LightingLightRemap";
        m_lightRemap = m_device->createBuffer(desc);
        commandList->writeBuffer(m_lightRemap, remap.data(), remap.size() * sizeof(uint32_t));

        if (lightCount > 0)
        {
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::PrepareLightsConstants)),
                nvrhi::BindingSetItem::RayTracingAccelStruct(0, tlas),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, gpuScene.GetInstanceBuffer()),
                nvrhi::BindingSetItem::RawBuffer_SRV(2, scene.GetGeometryBuffer()),
                nvrhi::BindingSetItem::Sampler(0, m_sampler),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(4, m_taskBuffer),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_lightBuffer),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, gpuScene.GetSurfaceProperties()),
            };
            m_prepareSet = m_device->createBindingSet(setDesc, m_prepareLayout);
            nvrhi::BindingSetDesc powerSet;
            powerSet.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::PrepareLightsConstants)),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_lightBuffer),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_lightCdf),
            };
            m_powerSet = m_powerPipeline ? m_device->createBindingSet(powerSet, m_powerLayout) : nullptr;
        }
        else
        {
            m_prepareSet = nullptr;
            m_powerSet = nullptr;
        }
        m_prepareTaskCount = uint32_t(tasks.size());
        DispatchLightPreparation(commandList, scene);

        // The light buffer changed, so the binding sets must be rebuilt.
        m_bindingSets[0] = m_bindingSets[1] = nullptr;
        m_lightsDirty = false;
    }

    void LightingPass::DispatchLightPreparation(nvrhi::ICommandList* commandList, const engine::Scene& scene)
    {
        // Each emissive triangle in world space, from its instance's current transform; then the
        // Point and Spot lights' records, as the scene gave them, after the triangles.
        if (!m_prepareSet || m_lightCount == 0)
            return;
        nvrhi::ComputeState state;
        if (m_prepareTaskCount > 0)
        {
            shader::PrepareLightsConstants constants = Zeroed<shader::PrepareLightsConstants>();
            constants.numTasks = m_prepareTaskCount;
            state.pipeline = m_preparePipeline;
            state.bindings = { m_prepareSet, scene.GetDescriptorTable() };
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->dispatch((m_triangleLightCount + PREPARE_LIGHTS_GROUP_SIZE - 1) / PREPARE_LIGHTS_GROUP_SIZE);
        }
        if (!m_localLights.empty() && m_triangleLightCount + m_localLights.size() == m_lightCount)
            commandList->writeBuffer(m_lightBuffer, m_localLights.data(), m_localLights.size() * sizeof(shader::TriangleLight),
                uint64_t(m_triangleLightCount) * sizeof(shader::TriangleLight));

        DispatchLightPower(commandList, scene);
    }

    void LightingPass::DispatchLightPower(nvrhi::ICommandList* commandList, const engine::Scene& scene)
    {
        // The power table follows the lights (a light scaled up is brighter overall). Without its
        // shader, the table stays empty and lights are picked uniformly (PickLightByPower).
        nvrhi::ComputeState state;
        if (m_powerSet && m_lightCount > 0)
        {
            state.pipeline = m_powerPipeline;
            state.bindings = { m_powerSet, scene.GetDescriptorTable() };   // (its pipeline has the bindless layout too: --debug said so)
            commandList->setComputeState(state);
            shader::PrepareLightsConstants power = Zeroed<shader::PrepareLightsConstants>();
            power.numTasks = m_lightCount;
            commandList->setPushConstants(&power, sizeof(power));
            commandList->dispatch(1);
        }
        ++m_lightPowerVersion;   // (the light tree follows: UpdateLightTree)
    }

    uint32_t LightingPass::LightPickingMode(const PathTraceSettings& settings) const
    {
        // (The tree without its build shaders: our own picking still, from the power table.)
        const uint32_t mode = std::clamp(settings.lightPicking, uint32_t(LIGHT_PICKING_POWER), uint32_t(LIGHT_PICKING_TREE));
        return mode == LIGHT_PICKING_TREE && !(m_lightTreeLeavesPipeline && m_lightTreeLevelsPipeline) ? uint32_t(LIGHT_PICKING_POWER) : mode;
    }

    void LightingPass::CreateLightTree(nvrhi::ICommandList* commandList, const GpuScene& gpuScene)
    {
        // The light tree's buffers (research, docs/plans/nvidia-optional.md step 2): twice its leaves
        // in nodes (LightTree.h, 64 bytes a light at most) and the slot table (8 bytes a light), at
        // their real size only while Light Picking is the tree; one empty node and one slot otherwise,
        // so that there is always something to bind. Zeros (no light under any node) until built.
        const uint32_t lights = m_lightTreeWanted ? m_lightCount : 0u;
        nvrhi::BufferDesc desc;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.canHaveUAVs = true;
        desc.byteSize = uint64_t(shader::LightTreeLeafCount(lights)) * 2 * sizeof(shader::LightTreeNode);
        desc.structStride = sizeof(shader::LightTreeNode);
        desc.debugName = "LightingLightTree";
        m_lightTreeNodes = m_device->createBuffer(desc);
        commandList->clearBufferUInt(m_lightTreeNodes, 0);
        desc.byteSize = uint64_t(std::max<uint32_t>(lights, 1)) * 2 * sizeof(uint32_t);
        desc.structStride = sizeof(uint32_t);
        desc.canHaveUAVs = false;
        desc.debugName = "LightingLightTreeSlots";
        m_lightTreeSlots = m_device->createBuffer(desc);
        m_lightTreeFull = m_lightTreeWanted;
        WriteLightSlots(commandList, gpuScene);
        m_lightTreeVersion = 0;   // (new buffers: built when next wanted)
        m_lightTreeSet = nullptr;
        if (m_lightTreeFull && m_lightTreeLeavesPipeline && m_lightTreeLevelsPipeline)
        {
            nvrhi::BindingSetDesc treeSet;
            treeSet.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::LightTreeBuildConstants)),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_lightBuffer),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_lightTreeSlots),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_lightTreeNodes),
            };
            m_lightTreeSet = m_device->createBindingSet(treeSet, m_lightTreeLayout);
        }
        // The buffers changed, so the binding sets must be rebuilt.
        m_bindingSets[0] = m_bindingSets[1] = nullptr;
    }

    void LightingPass::WriteLightSlots(nvrhi::ICommandList* commandList, const GpuScene& gpuScene)
    {
        // Which light each leaf of the tree holds (LightSlots.h): each emissive geometry's triangles
        // together, placed by where its instance is; each Point and Spot light by where it is.
        // (Particle lights, the list's last, are written on the GPU: placed by their last record
        // here, which only makes the tree's boxes there looser.)
        std::vector<uint32_t> slots;
        if (m_lightTreeFull)
        {
            const GpuSceneData& data = gpuScene.Data();
            std::vector<LightGroup> groups = m_lightGroups;
            for (size_t g = 0; g < groups.size() && g < m_lightGroupInstances.size(); ++g)
            {
                const uint32_t instance = m_lightGroupInstances[g];
                if (instance < data.instances.size())
                {
                    const float* t = data.instances[instance].transform;   // rows of [rotation | translation]
                    groups[g].position = float3(t[3], t[7], t[11]);
                }
            }
            if (m_triangleLightCount + m_localLights.size() == m_lightCount)
                for (size_t l = 0; l < m_localLights.size(); ++l)
                    groups.push_back({ m_triangleLightCount + uint32_t(l), 1, m_localLights[l].base });
            slots = BuildLightSlots(groups, m_lightCount);
        }
        else
            slots = BuildLightSlots({}, 0);
        if (m_lightTreeSlots)
            commandList->writeBuffer(m_lightTreeSlots, slots.data(), slots.size() * sizeof(uint32_t));
    }

    void LightingPass::UpdateLightTree(nvrhi::ICommandList* commandList, const engine::Scene& scene)
    {
        // Built only while lights are picked from it, and only when the lights' places or powers
        // were written since (m_lightPowerVersion): a still scene pays nothing.
        if (!m_lightTreeWanted || m_lightCount == 0)
            return;
        if (!m_lightTreeFull)
            return;   // (UpdateLights makes the full-size buffers first)
        if (!m_lightTreeSet || m_lightTreeVersion == m_lightPowerVersion)
            return;
        GpuScope timing(m_profiler, commandList, "Light tree");
        const uint32_t leaves = shader::LightTreeLeafCount(m_lightCount);
        shader::LightTreeBuildConstants constants = Zeroed<shader::LightTreeBuildConstants>();
        constants.lightCount = m_lightCount;
        constants.leafCount = leaves;
        nvrhi::ComputeState state;
        state.bindings = { m_lightTreeSet, scene.GetDescriptorTable() };   // (the pipelines have the bindless layout too)
        state.pipeline = m_lightTreeLeavesPipeline;
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((leaves + LIGHT_TREE_GROUP_SIZE - 1) / LIGHT_TREE_GROUP_SIZE);
        // Each level from the one below it, the lowest first: one dispatch a level (20 for a million
        // lights), each reading what the last wrote.
        state.pipeline = m_lightTreeLevelsPipeline;
        for (uint32_t first = leaves / 2; first >= 1; first /= 2)
        {
            constants.firstNode = first;
            constants.nodeCount = first;
            // (A barrier between levels, asked for by hand: with the same bindings as the dispatch
            // before, nvrhi places none, and a level must see the one below it fully written.)
            commandList->setBufferState(m_lightTreeNodes, nvrhi::ResourceStates::UnorderedAccess);
            commandList->commitBarriers();
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->dispatch((first + LIGHT_TREE_GROUP_SIZE - 1) / LIGHT_TREE_GROUP_SIZE);
        }
        m_lightTreeVersion = m_lightPowerVersion;
    }

    void LightingPass::CreateBindingSets(const engine::Scene& scene, const GpuScene& gpuScene)
    {
        nvrhi::rt::IAccelStruct* tlas = gpuScene.GetTlas();
        for (uint32_t i = 0; i < 2; ++i)
        {
            const GBuffer& current = m_gbuffers[i];
            const GBuffer& previous = m_gbuffers[1 - i];
            const GBuffer& layerCurrent = m_layerGbuffers[i];
            const GBuffer& layerPrevious = m_layerGbuffers[1 - i];

            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constantBuffer),
                nvrhi::BindingSetItem::RayTracingAccelStruct(0, tlas),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, gpuScene.GetInstanceBuffer()),
                nvrhi::BindingSetItem::RawBuffer_SRV(2, scene.GetGeometryBuffer()),
                nvrhi::BindingSetItem::Sampler(0, m_sampler),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(4, m_lightBuffer),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(6, m_geometryInstanceToLight),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(13, m_lightRemap),
                nvrhi::BindingSetItem::Texture_SRV(7, previous.position),
                nvrhi::BindingSetItem::Texture_SRV(8, previous.normal),
                nvrhi::BindingSetItem::Texture_SRV(9, previous.diffuse),
                nvrhi::BindingSetItem::Texture_SRV(10, previous.specular),
                nvrhi::BindingSetItem::Texture_UAV(1, current.position),
                nvrhi::BindingSetItem::Texture_UAV(2, current.normal),
                nvrhi::BindingSetItem::Texture_UAV(3, current.diffuse),
                nvrhi::BindingSetItem::Texture_UAV(4, current.specular),
                nvrhi::BindingSetItem::Texture_UAV(5, m_motionVectors),
                nvrhi::BindingSetItem::Texture_UAV(6, m_lighting),
                nvrhi::BindingSetItem::Texture_UAV(7, m_output),
                nvrhi::BindingSetItem::Texture_UAV(9, m_viewZ),
                nvrhi::BindingSetItem::Texture_UAV(11, m_diffuseLighting),
                nvrhi::BindingSetItem::Texture_UAV(12, m_specularLighting),
                nvrhi::BindingSetItem::Texture_SRV(14, m_fog->Integrated()),
                nvrhi::BindingSetItem::Sampler(1, m_fog->Sampler()),
                nvrhi::BindingSetItem::Texture_UAV(13, m_dlssImages.color),
                nvrhi::BindingSetItem::Texture_UAV(14, m_dlssImages.diffuseAlbedo),
                nvrhi::BindingSetItem::Texture_UAV(15, m_dlssImages.specularAlbedo),
                nvrhi::BindingSetItem::Texture_UAV(16, m_dlssImages.normalRoughness),
                nvrhi::BindingSetItem::Texture_UAV(17, m_dlssImages.depth),
                nvrhi::BindingSetItem::Texture_UAV(18, m_dlssImages.specularHitDistance),
                nvrhi::BindingSetItem::Texture_UAV(19, m_dlssImages.motionVectors),
                nvrhi::BindingSetItem::Texture_SRV(15, m_dlssImages.output),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, gpuScene.GetSurfaceProperties()),
                nvrhi::BindingSetItem::Texture_UAV(23, m_dlssImages.fogLayer),
                nvrhi::BindingSetItem::Texture_UAV(24, m_frost),
                nvrhi::BindingSetItem::Texture_UAV(25, m_compositeLinear),
                nvrhi::BindingSetItem::Texture_UAV(26, m_frostTemp),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(18, m_lightCdf),
                nvrhi::BindingSetItem::Texture_SRV(19, m_environment),
                nvrhi::BindingSetItem::Texture_SRV(20, m_environmentPdf),
                nvrhi::BindingSetItem::Sampler(2, m_skySampler),
                nvrhi::BindingSetItem::Texture_SRV(21, m_environmentAverage),
                nvrhi::BindingSetItem::Texture_UAV(28, m_skyRay),
                nvrhi::BindingSetItem::Texture_UAV(29, m_layerSeen),
                nvrhi::BindingSetItem::Texture_UAV(30, m_layerThrough),
                nvrhi::BindingSetItem::Texture_UAV(31, layerCurrent.position),
                nvrhi::BindingSetItem::Texture_UAV(32, layerCurrent.normal),
                nvrhi::BindingSetItem::Texture_UAV(33, layerCurrent.diffuse),
                nvrhi::BindingSetItem::Texture_UAV(34, layerCurrent.specular),
                nvrhi::BindingSetItem::Texture_UAV(35, m_layerMotionVectors),
                nvrhi::BindingSetItem::Texture_UAV(36, m_layerLight),
                nvrhi::BindingSetItem::Texture_UAV(43, m_directChoice),
                nvrhi::BindingSetItem::Texture_UAV(44, m_layerChoice),
                nvrhi::BindingSetItem::Texture_UAV(45, m_frostHistory),
                nvrhi::BindingSetItem::Texture_UAV(47, m_diffuseFactor),
                nvrhi::BindingSetItem::Texture_UAV(48, m_specularFactor),
                nvrhi::BindingSetItem::Texture_UAV(49, m_specularMotion),
                nvrhi::BindingSetItem::Texture_SRV(22, layerPrevious.position),
                nvrhi::BindingSetItem::Texture_SRV(23, layerPrevious.normal),
                nvrhi::BindingSetItem::Texture_SRV(24, layerPrevious.diffuse),
                nvrhi::BindingSetItem::Texture_SRV(25, layerPrevious.specular),
                nvrhi::BindingSetItem::Texture_UAV(37, m_dlssImages.specularMotionVectors),
                nvrhi::BindingSetItem::Texture_UAV(38, m_glassReflection),
                nvrhi::BindingSetItem::Texture_UAV(39, m_frostSun),
                nvrhi::BindingSetItem::Texture_UAV(40, m_glassMirror),
                nvrhi::BindingSetItem::Texture_UAV(41, m_mirrorWater),
                nvrhi::BindingSetItem::Texture_UAV(42, m_fogFarWeights),
                nvrhi::BindingSetItem::Texture_SRV(26, m_fog->SmokeVolume()),
                nvrhi::BindingSetItem::Texture_SRV(27, m_fog->ArrivingLight(0)),
                nvrhi::BindingSetItem::Texture_SRV(28, m_fog->ArrivingLight(1)),
                nvrhi::BindingSetItem::Texture_SRV(29, m_fog->ArrivingDirection(0)),
                nvrhi::BindingSetItem::Texture_SRV(30, m_fog->ArrivingDirection(1)),
                nvrhi::BindingSetItem::RayTracingAccelStruct(31, m_particleShapesBinding.shapes ? m_particleShapesBinding.shapes : tlas),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(32, m_particleShapesBinding.pool ? m_particleShapesBinding.pool : m_noParticlePool.Get()),
                nvrhi::BindingSetItem::RawBuffer_SRV(33, m_particleShapesBinding.chunks ? m_particleShapesBinding.chunks : m_noParticleChunks.Get()),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(36, m_lightTreeNodes),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(37, m_lightTreeSlots),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(38, m_volumes.boxes ? m_volumes.boxes : m_noVolumeBoxes.Get()),
                nvrhi::BindingSetItem::Texture_SRV(39, m_volumes.shape ? m_volumes.shape : m_fog->NoVolume()),
                nvrhi::BindingSetItem::Texture_SRV(40, m_volumes.glow ? m_volumes.glow : m_fog->NoVolume()),
            };
            m_bindingSets[i] = m_device->createBindingSet(setDesc, m_layout);
        }
        m_boundTlas = tlas;
        m_boundInstances = gpuScene.GetInstanceBuffer();
        m_boundFogGrid = m_fog->Integrated();
        m_boundSmokeVolume = m_fog->SmokeVolume();
    }

    static DlssCamera ToDlssCamera(const shader::CameraConstants& c)
    {
        DlssCamera d;
        d.position = c.position;
        d.right = c.right;
        d.up = c.up;
        d.forward = c.forward;
        d.tanHalfFovY = c.tanHalfFovY;
        d.aspect = c.aspect;
        return d;
    }

    shader::CameraConstants LightingPass::MakeCamera(const CameraState& camera, float verticalFovDegrees) const
    {
        shader::CameraConstants c = Zeroed<shader::CameraConstants>();
        c.forward = normalize(camera.forward);
        c.right = normalize(cross(c.forward, camera.up));
        c.up = cross(c.right, c.forward);
        c.position = camera.position;
        c.tanHalfFovY = tanf(radians(verticalFovDegrees) * 0.5f);
        c.aspect = float(m_width) / float(m_height);
        return c;
    }

    void LightingPass::UpdateLights(nvrhi::ICommandList* commandList, const engine::Scene& scene, const GpuScene& gpuScene,
        const MeshLibrary& meshes, const PathTraceSettings& settings)
    {
        // Rebuild the light list when the set of instances or of Point and Spot lights changes
        // (light numbers then mean other lights: last frame's are translated, LightRemap.h), and
        // rebind when buffers move. When instances only moved, the list stays and just the lights'
        // positions follow; a Point or Spot light moved or changed just has its record written.
        m_lightTreeWanted = LightPickingMode(settings) == LIGHT_PICKING_TREE;   // (before the list is made: its buffers' size)
        const bool localSetChanged = settings.localLightEntities != m_localLightEntities || settings.localLightParts != m_localLightParts;
        const bool localLightsChanged = settings.localLights.size() != m_localLights.size()
            || (!m_localLights.empty() && std::memcmp(settings.localLights.data(), m_localLights.data(),
                   m_localLights.size() * sizeof(shader::TriangleLight)) != 0);
        if (m_lightsDirty || m_lightsContentVersion != gpuScene.ContentVersion() || m_lightsInstances != gpuScene.GetInstanceBuffer()
            || localSetChanged)
        {
            CpuScope timing(m_profiler, "Light list");
            m_localLights = settings.localLights;
            m_localLightEntities = settings.localLightEntities;
            m_localLightParts = settings.localLightParts;
            PrepareLights(commandList, scene, gpuScene, meshes);
            m_lightsContentVersion = gpuScene.ContentVersion();
            m_lightsTransformVersion = gpuScene.TransformVersion();
            m_lightsInstances = gpuScene.GetInstanceBuffer();
        }
        // (Leaning instances and deforming meshes move every frame, Deform D1 and D2: light on them follows each frame.)
        else if (m_lightsTransformVersion != gpuScene.TransformVersion() || m_lightRadianceDirty || localLightsChanged
            || gpuScene.MovesEveryFrame())
        {
            GpuScope timing(m_profiler, commandList, "Light positions");
            m_localLights = settings.localLights;
            DispatchLightPreparation(commandList, scene);
            m_lightsTransformVersion = gpuScene.TransformVersion();
        }
        m_lightRadianceDirty = false;
        // Glows as lights (particles, P2b; Volumes, decision 0025): each writes its own (the last of the list) every frame, then
        // the power table follows them (lights are picked by power).
        uint32_t glowLights = 0;
        for (const PathTraceSettings::GlowLights& glow : settings.glowLights)
            glowLights += glow.count;
        if (glowLights > 0 && m_lightBuffer && glowLights <= m_localLights.size()
            && m_triangleLightCount + m_localLights.size() == m_lightCount)
        {
            uint32_t first = m_triangleLightCount + uint32_t(m_localLights.size()) - glowLights;
            for (const PathTraceSettings::GlowLights& glow : settings.glowLights)
            {
                GpuScope timing(m_profiler, commandList, glow.row);
                glow.write(commandList, m_lightBuffer, first);
                first += glow.count;
                if (&glow == &settings.glowLights.back())
                    DispatchLightPower(commandList, scene);
            }
        }
        // The light tree (Light Picking: research): its buffers at full size when switched on and
        // let go when switched off, its slots laid out again when Point or Spot lights moved, and
        // the tree itself built again whenever any light's place or power was written.
        if (m_lightBuffer && m_lightTreeWanted != m_lightTreeFull)
            CreateLightTree(commandList, gpuScene);
        else if (m_lightTreeFull && localLightsChanged)
            WriteLightSlots(commandList, gpuScene);
        UpdateLightTree(commandList, scene);
    }

    void LightingPass::Render(nvrhi::ICommandList* commandList, const engine::Scene& scene,
        const GpuScene& gpuScene, const MeshLibrary& meshes, const CameraState& camera,
        const PathTraceSettings& askedSettings, uint32_t frameIndex, bool enableIndirect, bool enableDenoiser)
    {
        const PathTraceSettings& settings = askedSettings;
        nvrhi::rt::IAccelStruct* tlas = gpuScene.GetTlas();
        // RayDenoiser, or DLSS Ray Reconstruction, when asked for and able to run.
        // RayDenoiser in place of both, when asked for and loaded: the picture is composited without a denoiser (as its
        // training captures were) and it runs over that, at the render size.
        const bool useRayDenoiser = enableDenoiser && settings.rayDenoiser && m_rayDenoiser && m_rayDenoiser->Ready();
        const bool useDlss = enableDenoiser && !useRayDenoiser && settings.dlssRR && m_dlss && m_dlss->Available() && m_dlssInputsPipeline;
        if (useDlss && !m_dlssFullSize)
            CreateDlssImages(true);   // its images, made the first time it's used
        // (The frame's own passes denoise nothing: RayDenoiser and DLSS-RR take the noisy light after them. Where neither
        // runs, the picture is the noisy light.)
        enableDenoiser = false;
        // (A measurement switch's entry point turned on or off: the camera's pipeline made again with it, a moment.)
        if (settings.gbufferPipeline && m_gbufferRtPipeline && CameraExtras(settings) != m_gbufferRtExtras)
        {
            m_cameraExtras = CameraExtras(settings);
            MakeCameraPipeline(m_gbufferRtShaders);
        }
        // (The camera's pass: its ray tracing pipeline, or the compute version; one is made, Viewer::SetCameraPipeline.)
        if (!(settings.gbufferPipeline && CameraPipelineReady()) && !m_gbufferPipeline)
            return;
        if (!m_output || !tlas)
            return;
        // (Bounce light needs its ray tracing pipeline or the compute versions: Viewer::SetPathPipeline makes one.)
        if (!(settings.ptPipeline && PathPipelineReady()) && !m_ptInitialPipeline)
            enableIndirect = false;


        UpdateLights(commandList, scene, gpuScene, meshes, settings);
        // Height Fog's Quality sizes the fog's grid; a new grid is a new texture for the composite.
        if (settings.fog.enabled)
            m_fog->SetQuality(settings.fog.cellSize, settings.fog.sliceCount);
        if (!m_noEnvironmentCleared)
        {
            commandList->clearTextureFloat(m_noEnvironment, nvrhi::AllSubresources, nvrhi::Color(0.f));
            commandList->clearTextureFloat(m_noEnvironmentPdf, nvrhi::AllSubresources, nvrhi::Color(0.f));
            m_noEnvironmentCleared = true;
        }
        nvrhi::ITexture* environment = settings.environment ? settings.environment : m_noEnvironment.Get();
        nvrhi::ITexture* environmentPdf = settings.environmentPdf ? settings.environmentPdf : m_noEnvironmentPdf.Get();
        nvrhi::ITexture* environmentAverage = settings.environmentAverage ? settings.environmentAverage : m_noEnvironment.Get();
        if (environment != m_environment || environmentPdf != m_environmentPdf || environmentAverage != m_environmentAverage)
        {
            m_environment = environment;
            m_environmentPdf = environmentPdf;
            m_environmentAverage = environmentAverage;
            m_bindingSets[0] = m_bindingSets[1] = nullptr;
        }
        const bool skyLight = settings.environmentLit && settings.environmentPdf;
        // (The particles' mirror shapes, P6: bound once made, and kept bound, so the sets aren't made
        // again as they come and go; used only in frames that built them.)
        const ParticleShapesBinding shapes{ settings.particleShapes ? settings.particleShapes : m_particleShapesBinding.shapes,
            settings.particleShapes ? settings.particlePool : m_particleShapesBinding.pool,
            settings.particleShapes ? settings.particleChunks : m_particleShapesBinding.chunks };
        const bool shapesChanged = shapes.shapes != m_particleShapesBinding.shapes || shapes.pool != m_particleShapesBinding.pool
            || shapes.chunks != m_particleShapesBinding.chunks;
        m_particleShapesBinding = shapes;
        const FogPass::Volumes volumes{ settings.volumeBoxes, settings.volumeShape, settings.volumeGlow, settings.volumeCount };
        const bool volumesChanged = volumes.boxes != m_volumes.boxes || volumes.shape != m_volumes.shape || volumes.glow != m_volumes.glow;
        m_volumes = volumes;
        // The smoke's volume filled now (P3b), before the surfaces' light, whose shadow rays read it
        // (TraceLightTransmittance); the fog's passes, after, use it as it is. (Before P3b it was
        // filled with the fog, and the reflection layer's smoke was a frame behind.)
        const bool smokeFilled = settings.fog.enabled != 0 && m_fogReady && settings.particleSmoke && settings.particleSmokeCells > 0
            && m_fog->FillSmoke(commandList,
                FogPass::Particles{ settings.particlePool, settings.particleChunks, settings.particleChunkCount, settings.particleSmoke,
                    settings.particleSmokeOrigin, settings.particleSmokeCells, settings.particleSmokeCell }, frameIndex, m_profiler);
        if (!m_bindingSets[0] || m_boundTlas != tlas || m_boundInstances != gpuScene.GetInstanceBuffer() || m_boundFogGrid != m_fog->Integrated()
            || m_boundSmokeVolume != m_fog->SmokeVolume() || shapesChanged || volumesChanged)
            CreateBindingSets(scene, gpuScene);

        const shader::CameraConstants currentCamera = MakeCamera(camera, settings.verticalFovDegrees);

        const bool historyWasReset = m_historyDirty;
        if (m_historyDirty)
        {
            // Empty history: zero depth marks every previous G-buffer pixel as "no surface".
            for (const GBuffer& g : { m_gbuffers[0], m_gbuffers[1], m_layerGbuffers[0], m_layerGbuffers[1] })
            {
                commandList->clearTextureFloat(g.position, nvrhi::AllSubresources, nvrhi::Color(0.f));
                commandList->clearTextureFloat(g.normal, nvrhi::AllSubresources, nvrhi::Color(0.f));
                commandList->clearTextureUInt(g.diffuse, nvrhi::AllSubresources, 0);
                commandList->clearTextureUInt(g.specular, nvrhi::AllSubresources, 0);
            }
            commandList->clearTextureFloat(m_frostHistory, nvrhi::AllSubresources, nvrhi::Color(0.f));
            m_prevCamera = currentCamera;
            m_historyDirty = false;
        }

        m_indirectWasOn = enableIndirect;

        shader::LightingConstants constants = Zeroed<shader::LightingConstants>();
        constants.camera = currentCamera;
        constants.prevCamera = m_prevCamera;
        constants.viewportSize = float2(float(m_width), float(m_height));
        constants.outputSize = float2(float(m_outputWidth), float(m_outputHeight));
        constants.frameIndex = frameIndex;
        constants.exposure = settings.exposure;
        constants.laterGlassLimit = settings.laterGlassLimit;
        constants.testFlags = (settings.testNoMirrorPaths ? LIGHTING_TEST_NO_MIRROR_PATHS : 0u)
            | (settings.testPlainBounces ? LIGHTING_TEST_PLAIN_BOUNCES : 0u)
            | (settings.testNoPathStopping ? LIGHTING_TEST_NO_PATH_STOPPING : 0u)
            | (settings.testSolidCutoutBounces ? LIGHTING_TEST_SOLID_CUTOUT_BOUNCES : 0u)
            | (settings.testExactCutoutBounces ? LIGHTING_TEST_EXACT_CUTOUT_BOUNCES : 0u)
            | (settings.testNoGlassReflection ? LIGHTING_TEST_NO_GLASS_REFLECTION : 0u)
            | (settings.testNoWaterLight ? LIGHTING_TEST_NO_WATER_LIGHT : 0u)
            | (settings.testPlainUnderGlass ? LIGHTING_TEST_PLAIN_UNDER_GLASS : 0u)
            | (settings.testCameraAsLight ? LIGHTING_TEST_CAMERA_AS_LIGHT : 0u)
            | (settings.testWaterNoShore ? LIGHTING_TEST_WATER_NO_SHORE : 0u)
            | (settings.testWaterNoFoam ? LIGHTING_TEST_WATER_NO_FOAM : 0u)
            | (settings.testWaterFlat ? LIGHTING_TEST_WATER_FLAT : 0u)
            | (settings.testGlassTracedTwice ? LIGHTING_TEST_GLASS_TRACED_TWICE : 0u)
            | (settings.reorderRays ? LIGHTING_TEST_REORDER : 0u)
            | (settings.testLeavesStopBounces ? LIGHTING_TEST_LEAVES_STOP_BOUNCES : 0u)
            | (settings.lightsInMirrors ? LIGHTING_TEST_LIGHTS_IN_MIRRORS : 0u)
            | (settings.testNoSmokeInMirrors ? LIGHTING_TEST_NO_SMOKE_IN_MIRRORS : 0u)
            | (settings.testWaterShowFoam ? LIGHTING_TEST_WATER_SHOW_FOAM : 0u)
            | (settings.testGlitterNoShadow ? LIGHTING_TEST_GLITTER_NO_SHADOW : 0u)
            | (settings.testReflectionSeesWater ? LIGHTING_TEST_REFLECTION_SEES_WATER : 0u)
            | (settings.testLayerNoTrace ? LIGHTING_TEST_LAYER_NO_TRACE : 0u)
            | (settings.testLayerPlainSky ? LIGHTING_TEST_LAYER_PLAIN_SKY : 0u)
            | (settings.testLayerCandidateRays ? LIGHTING_TEST_LAYER_CANDIDATE_RAYS : 0u)
            | (settings.testWaterRawMirror ? LIGHTING_TEST_WATER_RAW_MIRROR : 0u)
            | (settings.testWaterDlssAsFloor ? LIGHTING_TEST_WATER_DLSS_AS_FLOOR : 0u)
            | (settings.testWindowKeepsMirror ? LIGHTING_TEST_WINDOW_KEEPS_MIRROR : 0u)
            | (settings.testGlassSkyOnGlass ? LIGHTING_TEST_GLASS_SKY_ON_GLASS : 0u)
            | (settings.testFogBehindGlassSunOnly ? LIGHTING_TEST_FOG_BEHIND_GLASS_SUN_ONLY : 0u)
            | (settings.testMirrorWaterAtRandom ? LIGHTING_TEST_MIRROR_WATER_AT_RANDOM : 0u)
            | (settings.testFrostedSkyWidest ? LIGHTING_TEST_FROSTED_SKY_WIDEST : 0u)
            | (!settings.testRandomFirstBounce ? LIGHTING_PT_EVEN_FIRST : 0u);
        // Light Picking (research): who picks direct light's candidates, and how many from the list.
        const uint32_t lightPicking = LightPickingMode(settings);
        constants.lightPicking = lightPicking | (std::min(settings.lightCandidates, 64u) << LIGHT_PICKING_CANDIDATES_SHIFT);
        constants.testFlags2 = (settings.testWaterEven ? LIGHTING_TEST2_WATER_EVEN : 0u)
            | (settings.testWaterSmooth2 ? LIGHTING_TEST2_WATER_SMOOTH_2 : 0u)
            | (settings.testWaterSmooth4 ? LIGHTING_TEST2_WATER_SMOOTH_4 : 0u)
            | (settings.testWaterHardEdge ? LIGHTING_TEST2_WATER_HARD_EDGE : 0u)
            | (settings.testFrostEachFrame ? LIGHTING_TEST2_FROST_EACH_FRAME : 0u)
            | (settings.testFrostReadsEdges ? LIGHTING_TEST2_FROST_READS_EDGES : 0u)
            // (Also where the blur won't run to add it: the measurement, or its shaders missing.)
            | (settings.testFrostReflectionWithGlass || settings.testFrostNotBlurred || !m_frostReflectAcrossPipeline
                   || !m_frostReflectDownPipeline || !m_frostMaskPipeline || !m_frostHorizontalPipeline || !m_frostVerticalPipeline
               ? LIGHTING_TEST2_FROST_REFLECTION_WITH_GLASS : 0u)
            | (settings.testSkyStill ? LIGHTING_TEST2_SKY_STILL : 0u)
            | (settings.testMirrorFogFixed ? LIGHTING_TEST2_MIRROR_FOG_FIXED : 0u)
            | (settings.testNoFarFog ? LIGHTING_TEST2_NO_FAR_FOG : 0u)
            | (settings.testCameraMicromaps ? LIGHTING_TEST2_CAMERA_OMM_2_STATE : 0u)
            | (settings.testCameraAllSolid ? LIGHTING_TEST2_CAMERA_ALL_SOLID : 0u)
            | (settings.cameraNoReorder ? LIGHTING_TEST2_CAMERA_NO_REORDER : 0u)
            | (settings.testNoLampsFirstGlass ? LIGHTING_TEST2_NO_LAMPS_FIRST_GLASS : 0u)
            | (settings.testNoLampsLaterGlass ? LIGHTING_TEST2_NO_LAMPS_LATER_GLASS : 0u)
            | (settings.testLaterLampsInLayer ? LIGHTING_TEST2_LATER_LAMPS_IN_LAYER : 0u)
            | (settings.testNoLampsTurnedBack ? LIGHTING_TEST2_NO_LAMPS_TURNED_BACK : 0u)
            | (settings.testNothingPastGlass ? LIGHTING_TEST2_NOTHING_PAST_GLASS : 0u)
            | (settings.testFirstGlassEnds ? LIGHTING_TEST2_FIRST_GLASS_ENDS : 0u)
            | (settings.testNoContactLook ? LIGHTING_TEST2_NO_CONTACT_LOOK : 0u)
            | (settings.testDiBrdfEverywhere ? LIGHTING_TEST2_DI_BRDF_EVERYWHERE : 0u)
            | (settings.testDiFirstRaysExact ? LIGHTING_TEST2_DI_FIRST_RAYS_EXACT : 0u)
            | (settings.testHairFew ? LIGHTING_TEST2_HAIR_FEW : 0u)
            | (settings.testFarFogEveryPixel || !m_fogFarWeightsPipeline ? LIGHTING_TEST2_FAR_FOG_EVERY_PIXEL : 0u);
        constants.underwaterBounces = settings.underwaterBounces != 0 && settings.underwaterBounces < settings.maxBounces
            ? settings.underwaterBounces : 0u;
        constants.localLightCount = m_triangleLightCount + uint32_t(m_localLights.size()) == m_lightCount ? uint32_t(m_localLights.size()) : 0u;
        constants.lightsRemapped = m_lightsRemapped && !historyWasReset ? 1u : 0u;
        constants.previousLightCount = m_previousLightCount;
        m_lightsRemapped = false;   // one frame only: from the next, numbers match again
        // The sun (lights and sky L1): light SUN_LIGHT_INDEX, its data in the constants (Bridge.hlsli's
        // PathLoadLightInfo), one candidate of it per pixel beside the list's.
        constants.sun = settings.sun;
        const bool sun = shader::SunEnabled(settings.sun);
        // What light picking and bounce light read (OwnLightSettings): Light Picking's candidates from the list, 1 of the sun, the
        // sky's and the rays along the reflection as set, a shadow ray checking the choice, rays from 1 mm; 1 new
        // path a pixel.
        constants.own.firstLocalLight = 0;
        constants.own.localLightCount = m_lightCount;
        constants.own.sunPresent = sun ? 1u : 0u;
        constants.own.skyPresent = skyLight ? 1u : 0u;
        constants.own.localCandidates = m_lightCount == 0 ? 0u : settings.lightSamples;
        constants.own.sunCandidates = sun ? 1u : 0u;
        constants.own.skyCandidates = skyLight ? settings.diEnvironmentSamples : 0u;
        constants.own.rayCandidates = settings.testDiNoBrdfRay ? 0u : settings.diBrdfSamples;
        constants.own.rayMinT = 0.001f;
        // (Not checked by the pass that picks, by default (2026-12-16): with no reuse the check only repeated the
        // shading pass's own shadow ray, and a pixel it found in shadow was dropped before that ray, which is the one that
        // says what stopped the light: RayDenoiser's moving-caster rule had no marks. The picture is the same.)
        constants.own.checkChoice = settings.testDiFirstShadowRay ? 1u : 0u;
        constants.own.pathMaxDepth = std::max(settings.maxBounces, 1u) + 2;   // (a path's vertices from the primary surface on, which is vertex 1, and no light is sampled from the last: Bounces N needs N + 2)
        constants.own.pathCount = 1;
        constants.enableIndirect = enableIndirect ? 1 : 0;
        constants.enableDenoiser = 0;   // (unused: the composite always reads the noisy light)
        constants.denoiserRR = useDlss ? 1u : 0u;
        // R3; more points when enlarging, so every output pixel is visited (R4).
        // (And for the capture's targets, added up from many frames: settings.captureJitter.)
        // (RayDenoiser was trained on jittered captures: it moves its picture to the pixels' centres itself.)
        const float2 jitter = useDlss || useRayDenoiser || settings.captureJitter ? DlssPixelJitter(frameIndex, DlssJitterPhases(m_width, m_outputWidth)) : float2(0.f);
        constants.pixelJitter = jitter;
        m_lastJitter = jitter;
        constants.debugView = settings.debugView;
        constants.fog = settings.fog;
        // The froxel fog runs when the fog is on and there are lights to light it (emissive triangles
        // or the sun); otherwise the composite only dims the image by the fog (F1's way).
        // (Or a Volume, whose glow shows with no light at all.)
        const bool fogGrid = settings.fog.enabled != 0 && m_fogReady && m_lightBuffer && (m_lightCount > 0 || sun || volumes.count > 0);
        constants.fogGrid = fogGrid ? 1u : 0u;
        // Smoke (P3): the composite marches it, lit from the copy of the fog's light this frame writes.
        const bool smoke = fogGrid && settings.particleSmoke && settings.particleSmokeCells > 0;
        constants.smokeOn = smoke ? 1u : 0u;
        // (The surfaces' shadows from it, P3b: View > Debug > Measurements > No Smoke Shadows.)
        constants.smokeShadows = smoke && smokeFilled && !settings.testNoSmokeShadows ? 1u : 0u;
        constants.smokeLight = m_fog->NextIndex();
        constants.volumeCount = fogGrid ? volumes.count : 0u;
        constants.volumeShadows = settings.testNoVolumeShadows ? 0u : volumes.count;
        // (As FogPass decides it: the sky's light worked out per column, the grid holding the share seen.)
        constants.fogSkyShare = fogGrid && skyLight && !settings.testFogNoSkyLight && !settings.testFogSkySingleBounce
            && !settings.testFogSkyPerRay && settings.environmentAverage ? 1u : 0u;
        constants.smokeOrigin = settings.particleSmokeOrigin;
        constants.smokeCells = settings.particleSmokeCells;
        constants.smokeCell = max(settings.particleSmokeCell, float3(1e-3f));
        constants.particleShapes = settings.particleShapes && settings.particlePool && settings.particleChunks ? 1u : 0u;
        constants.enablePsr = settings.primarySurfaceReplacement ? 1 : 0;
        commandList->writeBuffer(m_constantBuffer, &constants, sizeof(constants));
        {
            // (LightKey: what makes the noisy light, less what changes every frame anyway. FNV-1a.)
            uint64_t key = 14695981039346656037ull;
            const auto mix = [&key](const void* data, size_t bytes) {
                for (size_t i = 0; i < bytes; ++i)
                    key = (key ^ static_cast<const uint8_t*>(data)[i]) * 1099511628211ull;
            };
            const uint32_t jittered = jitter.x != 0.f || jitter.y != 0.f || useDlss || useRayDenoiser || settings.captureJitter ? 1u : 0u;
            mix(&constants.camera, sizeof(constants.camera));
            mix(&constants.own, sizeof(constants.own));
            mix(&constants.sun, sizeof(constants.sun));
            for (uint32_t value : { constants.testFlags, constants.testFlags2, constants.lightPicking, constants.underwaterBounces, constants.enableIndirect,
                     constants.fogGrid, m_width, m_height, jittered, uint32_t(settings.ptPipeline) })
                mix(&value, sizeof(value));
            m_lightKey = key;
        }

        const uint32_t groupsX = (m_width + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE;
        const uint32_t groupsY = (m_height + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE;

        nvrhi::ComputeState state;
        state.bindings = { m_bindingSets[m_parity], scene.GetDescriptorTable() };

        // Each pass reads what the previous one wrote; NVRHI places the barriers between dispatches.
        auto run = [&](nvrhi::IComputePipeline* pipeline)
        {
            state.pipeline = pipeline;
            commandList->setComputeState(state);
            commandList->dispatch(groupsX, groupsY);
        };
        // Bounce light's new paths through the ray tracing pipeline (View > Debug > Measurements), over the render size.
        const bool rayPipeline = settings.ptPipeline && PathPipelineReady();
        auto traceRays = [&]()
        {
            nvrhi::rt::State rtState;
            rtState.shaderTable = m_ptRtTables[0];
            rtState.bindings = state.bindings;
            commandList->setRayTracingState(rtState);
            nvrhi::rt::DispatchRaysArguments args;
            args.width = m_width;
            args.height = m_height;
            commandList->dispatchRays(args);
        };
        // The passes after the denoiser, over the output size (R4).
        auto runOutput = [&](nvrhi::IComputePipeline* pipeline)
        {
            state.pipeline = pipeline;
            commandList->setComputeState(state);
            commandList->dispatch((m_outputWidth + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE,
                (m_outputHeight + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE);
        };

        // The camera's pass. Through the ray tracing pipeline it is split by default (2026-12-16): the G-buffer
        // (RayGenSplit), then each pixel's light picked in a dispatch of its own (RayGenLights), its own Stats row.
        // Camera's Pass Picks Lights Itself: both in one (RayGen), as before; Camera Ray and Material Only: the
        // measurement (RayGenLean, no light picked).
        const bool rayTracedCamera = settings.gbufferPipeline && CameraPipelineReady();
        const bool lean = rayTracedCamera && settings.testCameraLean && m_gbufferRtLeanTable;
        const bool split = rayTracedCamera && !lean && m_gbufferRtSplitTable && m_gbufferRtLightsTable
            && !(settings.testCameraPicksLight && m_gbufferRtTable);
        const auto dispatchCamera = [&](const nvrhi::rt::ShaderTableHandle& table) {
            nvrhi::rt::State rtState;
            rtState.shaderTable = table;
            rtState.bindings = state.bindings;
            commandList->setRayTracingState(rtState);
            nvrhi::rt::DispatchRaysArguments args;
            args.width = m_width;
            args.height = m_height;
            commandList->dispatchRays(args);
        };
        {
            GpuScope timing(m_profiler, commandList, "Primary rays, G-buffer");
            if (rayTracedCamera)
                dispatchCamera(lean ? m_gbufferRtLeanTable : split ? m_gbufferRtSplitTable : m_gbufferRtTable);
            else
                run(m_gbufferPipeline);
        }
        if (split)
        {
            GpuScope timing(m_profiler, commandList, "Primary rays, light picking");
            dispatchCamera(m_gbufferRtLightsTable);
        }
        {
            GpuScope timing(m_profiler, commandList, "Direct light");
            run(m_directShadePipeline);   // (the choice shaded as it stands, DirectShade.hlsl)
        }
        if (enableIndirect)
        {
            // (One row, 2026-12-16: with reuse gone its one part, "PT: new paths", only repeated it. Before the
            // reflection layer so Stats lists it after Direct light; neither reads what the other writes, the
            // layer's combine below comes after both.)
            GpuScope timing(m_profiler, commandList, "Bounce light");
            if (rayPipeline)
                traceRays();
            else
                run(m_ptInitialPipeline);
        }
        // Skin's diffuse light, in place of what the two passes above gave it (SkinLight.hlsl, decision 0027). A scene
        // with no skin never makes the pass, nor runs it.
        if (settings.skin && !settings.testSkinPlain && OwnPassReady(m_skin, settings.waitForOwnPasses))
        {
            GpuScope timing(m_profiler, commandList, "Skin light");
            run(m_skin.pipeline);
        }
        // Hair's light, all of it (HairLight.hlsl, decision 0029): the same way.
        if (settings.hair && !settings.testHairPlain && OwnPassReady(m_hair, settings.waitForOwnPasses))
        {
            GpuScope timing(m_profiler, commandList, "Hair light");
            run(m_hair.pipeline);
        }
        {
            // What smooth surfaces' mirrors see, lit by direct light of its own (ReflectionLayer.hlsl).
            // The whole, then its parts (2026-11-10: 7 ms looking out over the sea).
            GpuScope timing(m_profiler, commandList, "Reflection layer");
            {
                GpuScope part(m_profiler, commandList, "  Layer: mirror rays");
                run(m_layerBuildPipeline);
            }
            {
                GpuScope part(m_profiler, commandList, "  Layer: shade");
                run(m_layerDirectShadePipeline);
            }
        }

        {
            // ... added to the pixels it belongs to, after the bounce light (it sets the reflection's distance).
            GpuScope timing(m_profiler, commandList, "Reflection layer (combine)");
            run(m_layerCombinePipeline);
        }

        // The fog, lit by the same lights. RayDenoiser never sees it (the composite adds it after); DLSS-RR
        // takes it as its transparency layer (DlssInputs.hlsl), so it's lit before either.
        m_fogLit = false;
        if (fogGrid)
        {
            if (historyWasReset)
                m_fog->ResetHistory();
            const DebugView view = DebugView(settings.debugView);
            const uint32_t fogDebug = view == DebugView::FogThisFrame ? FOG_DEBUG_THIS_FRAME : view == DebugView::FogSpikes ? FOG_DEBUG_SPIKES : FOG_DEBUG_NONE;
            // Something moved in the last half second (about 30 frames): the fog follows faster (F4d).
            if (gpuScene.TransformVersion() != m_fogSeenTransforms || gpuScene.ContentVersion() != m_fogSeenContent
                || std::memcmp(&settings.sun, &m_fogSeenSun, sizeof(m_fogSeenSun)) != 0)   // (the sun turned or changed)
            {
                m_fogSeenSun = settings.sun;
                m_fogSeenTransforms = gpuScene.TransformVersion();
                m_fogSeenContent = gpuScene.ContentVersion();
                m_fogStillFrames = 0;
            }
            else if (m_fogStillFrames < 1000)
                ++m_fogStillFrames;
            const bool sceneMoving = m_fogStillFrames < 30;
            FogSceneAccess fogScene;
            fogScene.instances = gpuScene.GetInstanceBuffer();
            fogScene.geometry = scene.GetGeometryBuffer();
            fogScene.surfaceProperties = gpuScene.GetSurfaceProperties();
            fogScene.sampler = m_sampler;
            fogScene.bindless = scene.GetDescriptorTable();
            fogScene.skyEnvironment = m_environment;
            fogScene.skyAverage = m_environmentAverage;
            fogScene.skyLight = skyLight && !settings.testFogNoSkyLight;
            fogScene.skySingleBounce = settings.testFogSkySingleBounce;
            fogScene.lightHidden = settings.testFogLightHidden;
            fogScene.skyPerRay = settings.testFogSkyPerRay;
            const bool fogLit = m_fog->Render(commandList, tlas, fogScene, m_lightBuffer, m_lightCdf, m_viewZ, m_lightCount, currentCamera, m_prevCamera, settings.fog, settings.sun,
                FogPass::Spray{ settings.sprayOn, settings.sprayOrigin },
                FogPass::Particles{ settings.particlePool, settings.particleChunks, settings.particleChunkCount, settings.particleSmoke,
                    settings.particleSmokeOrigin, settings.particleSmokeCells, settings.particleSmokeCell }, frameIndex, fogDebug,
                sceneMoving, m_profiler, volumes);
            m_fogLit = fogLit && fogDebug == FOG_DEBUG_NONE;
            if (!fogLit)
            {
                // (It couldn't light the grid: the composite and the reflections mustn't read it.)
                constants.fogGrid = 0;
                constants.smokeOn = 0;
                constants.volumeCount = 0;
                commandList->writeBuffer(m_constantBuffer, &constants, sizeof(constants));
            }
            // The fog in glossy reflections, from the grid just lit (before the denoisers see the specular light).
            else if (m_fogReflectionPipeline && fogDebug == FOG_DEBUG_NONE)
            {
                GpuScope timing(m_profiler, commandList, "Fog in reflections");
                run(m_fogReflectionPipeline);
            }
        }

        // The far fog's sun sums for the sky at a few points of the screen, for the fog in front of each
        // pixel (the composite's or DLSS-RR's images': FogOverPixel reads between them). Tiny: in no
        // row of its own.
        if (constants.fogGrid != 0 && m_fogFarWeightsPipeline && (constants.testFlags2 & LIGHTING_TEST2_FAR_FOG_EVERY_PIXEL) == 0)
        {
            const nvrhi::TextureDesc& table = m_fogFarWeights->getDesc();
            state.pipeline = m_fogFarWeightsPipeline;
            commandList->setComputeState(state);
            commandList->dispatch((table.width + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE, (table.height + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE);
        }


        // Or DLSS Ray Reconstruction: its inputs from what the lighting passes wrote, then
        // Streamline. It forgets its history when ReSTIR's was reset or it has been off.
        if (useDlss)
        {
            // The whole, then its two parts (2026-11-13: the row held our own pass too, the fog in front
            // of each pixel in it about 0.65 ms on the RTX 5050): the images made for it, then DLSS itself.
            const bool builtIn = m_dlss->BuiltIn();   // (the Mac's MetalFX)
            GpuScope timing(m_profiler, commandList, builtIn ? "Denoiser (MetalFX)" : "Denoiser (plugin)");
            {
                GpuScope part(m_profiler, commandList, builtIn ? "  MetalFX: its images (ours)" : "  Plugin: its images (ours)");
                run(m_dlssInputsPipeline);
            }
            if (m_onNoisyPicture)
                m_onNoisyPicture(commandList, m_dlssImages.color);
            GpuScope part(m_profiler, commandList, builtIn ? "  MetalFX: its work" : "  Plugin: its work");
            DenoiserPlugin::Images images;
            images.color = m_dlssImages.color;
            images.diffuseAlbedo = m_dlssImages.diffuseAlbedo;
            images.specularAlbedo = m_dlssImages.specularAlbedo;
            images.normalRoughness = m_dlssImages.normalRoughness;
            images.depth = m_dlssImages.depth;
            images.specularHitDistance = m_dlssImages.specularHitDistance;
            images.motionVectors = m_dlssImages.motionVectors;
            images.output = m_dlssImages.output;
            images.fogLayer = m_dlssImages.fogLayer;
            images.specularMotionVectors = m_dlssImages.specularMotionVectors;
            m_dlss->Denoise(commandList, images, ToDlssCamera(currentCamera), ToDlssCamera(m_prevCamera), DlssJitterOffset(jitter),
                historyWasReset || !m_dlssWasOn, frameIndex);
        }
        m_dlssWasOn = useDlss;

        {
            GpuScope timing(m_profiler, commandList, "Composite");
            if (!useDlss && (m_outputWidth != m_width || m_outputHeight != m_height))
            {
                // (Without DLSS-RR below Native, once a rendered pixel, written to the output pixels under it:
                // Composite.hlsl's PerRenderPixel, the same condition.)
                state.pipeline = m_compositePipeline;
                commandList->setComputeState(state);
                commandList->dispatch((m_width + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE,
                    (m_height + LIGHTING_GROUP_SIZE - 1) / LIGHTING_GROUP_SIZE);
            }
            else
                runOutput(m_compositePipeline);
        }
        if (m_onNoisyPicture && !useDlss)
            m_onNoisyPicture(commandList, m_output);
        // What frosted glass shows, blurred (S5c): pixels without it return at once. After the denoiser, as DLSS-RR's
        // light is denoised before the composite: RayDenoiser works on the composited picture, so the blur waits for it.
        // Before it, the blur spread each pixel's noise into a disc wider than the network's reach, which it kept as detail,
        // new every frame (2026-12-07: rough glass "all noise over time ... like white noise").
        auto frost = [&]() {
            // (A measurement, Frosted Glass Not Blurred: the picture the blur would read, left as it is.)
            if (!m_frostMaskPipeline || !m_frostHorizontalPipeline || !m_frostVerticalPipeline || settings.testFrostNotBlurred)
                return;
            GpuScope timing(m_profiler, commandList, "Frosted glass");
            // (Each pass reads what the one before wrote, through one binding set: nvrhi places a barrier between two
            // passes only when the set changes, so without these they may overlap. The mask's pass clears the colours
            // the first blur writes: overlapping, it left 8 x 8 blocks of black in the glass, new every frame (the author,
            // 2026-12-20). As RayDenoiserTemporal::Dispatch, 2026-12-04.)
            runOutput(m_frostMaskPipeline);   // (which pixels the blur reads: those inside the glass)
            nvrhi::utils::TextureUavBarrier(commandList, m_frostTemp);
            runOutput(m_frostHorizontalPipeline);
            nvrhi::utils::TextureUavBarrier(commandList, m_frostTemp);
            nvrhi::utils::TextureUavBarrier(commandList, m_output);
            runOutput(m_frostVerticalPipeline);
            // What the glass reflects, blurred on its own and added (ReflectAcross; the working picture free again).
            if (m_frostReflectAcrossPipeline && m_frostReflectDownPipeline)
            {
                nvrhi::utils::TextureUavBarrier(commandList, m_frostTemp);
                nvrhi::utils::TextureUavBarrier(commandList, m_output);
                runOutput(m_frostReflectAcrossPipeline);
                nvrhi::utils::TextureUavBarrier(commandList, m_frostTemp);
                runOutput(m_frostReflectDownPipeline);
            }
        };
        if (!useRayDenoiser)
            frost();

        if (useRayDenoiser)
        {
            RayDenoiserStage::Images images;
            images.output = m_output;
            images.gbufferDiffuse = m_gbuffers[m_parity].diffuse;
            images.gbufferNormal = m_gbuffers[m_parity].normal;
            images.viewZ = m_viewZ;
            images.motion = m_motionVectors;
            images.gbufferSpecular = m_gbuffers[m_parity].specular;
            images.diffuseLighting = m_diffuseLighting;
            images.specularLighting = m_specularLighting;
            images.diffuseFactor = m_diffuseFactor;
            images.specularFactor = m_specularFactor;
            images.specularMotion = m_specularMotion;
            images.directChoice = m_directChoice;
            m_rayDenoiser->SetView(settings.rayDenoiserTrust ? 1u : 0u);
            m_rayDenoiser->SetTests(settings.rayDenoiserTests, settings.rayDenoiserHold);
            m_rayDenoiser->SetUpscaleHistory(settings.rayDenoiserUpscaleHistory);
            m_rayDenoiser->SetAgeCap(settings.rayDenoiserAgeCap);
            m_rayDenoiser->SetEnlarger(settings.rayDenoiserEnlarger);
            m_rayDenoiser->SetEnlargePicture(settings.rayDenoiserEnlargePicture);
            m_rayDenoiser->SetJitterCheck(settings.rayDenoiserJitterCheck);
            m_rayDenoiser->SetSharpening(settings.rayDenoiserSharpening);
            m_rayDenoiser->SetVerticalFov(2.f * atanf(currentCamera.tanHalfFovY));
            m_rayDenoiser->Render(commandList, m_profiler, images, jitter.x, jitter.y, historyWasReset || !m_rayDenoiserWasOn);
            if (!settings.rayDenoiserTrust)   // (the trust view shown as it is)
                frost();
        }
        m_rayDenoiserWasOn = useRayDenoiser;

        m_prevCamera = currentCamera;
        m_parity = 1 - m_parity;
    }

    void LightingPass::TallyMemory(GpuMemoryTally& tally) const
    {
        using namespace memory;
        for (const GBuffer& g : m_gbuffers)
            tally.AddAll(kRenderer, g.position, g.normal, g.diffuse, g.specular);
        for (const GBuffer& g : m_layerGbuffers)
            tally.AddAll(kRenderer, g.position, g.normal, g.diffuse, g.specular);
        tally.AddAll(kRenderer, m_directChoice, m_layerChoice, m_diffuseFactor, m_specularFactor, m_specularMotion);
        tally.AddAll(kRenderer, m_layerMotionVectors, m_layerSeen, m_layerThrough, m_layerLight, m_motionVectors, m_lighting, m_viewZ,
            m_diffuseLighting, m_specularLighting, m_frost, m_compositeLinear,
            m_frostTemp, m_output, m_glassReflection, m_frostSun, m_frostHistory, m_glassMirror, m_mirrorWater, m_fogFarWeights,
            m_skyRay, m_noEnvironment, m_noEnvironmentPdf);
        const DlssImages& d = m_dlssImages;
        tally.AddAll(kDenoiser, d.color, d.diffuseAlbedo, d.specularAlbedo, d.normalRoughness, d.depth, d.specularHitDistance,
            d.motionVectors, d.output, d.fogLayer, d.specularMotionVectors);
        tally.AddAll(kRenderer, m_lightTreeNodes, m_lightTreeSlots);
        tally.AddAll(kRenderer, m_lightCdf, m_taskBuffer, m_lightBuffer, m_geometryInstanceToLight, m_lightRemap,
            m_constantBuffer, m_noParticlePool, m_noParticleChunks);
        if (m_fog)
            m_fog->TallyMemory(tally);
    }
}

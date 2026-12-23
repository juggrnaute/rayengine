// RayEngine - particles on the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/ParticlePass.h"
#include "VolumeBoxes.h"
#include "stats/GpuMemoryTally.h"

#include "render/Zeroed.h"
#include "SceneTypes.h"
#include "stats/Profiler.h"

#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>

#include <algorithm>
#include <cstring>

namespace ray
{
    namespace
    {
        static_assert(sizeof(shader::Particle) == 128, "Particle (particles/Particles.h): 128 bytes, as the shaders read it");
        static_assert(sizeof(shader::ParticleEmitterData) % 16 == 0, "ParticleEmitterData: whole 16-byte rows");
        static_assert(sizeof(shader::ParticleSimulateConstants) == 16, "ParticleSimulateConstants as a push constant");
        static_assert(sizeof(shader::ParticleLightEmitter) == 32, "ParticleLightEmitter as particles/Lights.hlsl reads it");
        static_assert(sizeof(shader::ParticleLightConstants) == 16, "ParticleLightConstants as a push constant");
        static_assert(sizeof(shader::ParticleDrawConstants) == 208, "ParticleDrawConstants as the draw shader's constant buffer");
    }

    ParticlePass::ParticlePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
        nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device), m_shaderFactory(std::move(shaderFactory)), m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BufferDesc pool;
        pool.byteSize = uint64_t(PARTICLE_POOL) * sizeof(shader::Particle);
        pool.structStride = sizeof(shader::Particle);
        pool.canHaveUAVs = true;
        pool.initialState = nvrhi::ResourceStates::ShaderResource;
        pool.keepInitialState = true;
        pool.debugName = "ParticlePool";
        m_particles = m_device->createBuffer(pool);

        nvrhi::BufferDesc chunks;
        chunks.byteSize = uint64_t(PARTICLE_POOL / PARTICLE_CHUNK) * sizeof(uint32_t);
        chunks.canHaveRawViews = true;
        chunks.initialState = nvrhi::ResourceStates::ShaderResource;
        chunks.keepInitialState = true;
        chunks.debugName = "ParticleChunks";
        m_chunks = m_device->createBuffer(chunks);

        nvrhi::SamplerDesc sampler;
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        sampler.setAllFilters(true);
        m_sampler = m_device->createSampler(sampler);

        nvrhi::BindingLayoutDesc simulate;
        simulate.visibility = nvrhi::ShaderType::Compute;
        simulate.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::ParticleSimulateConstants)),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Sampler(1),
            // (Solid particles' collisions, P4b: the scene's TLAS, its instances, the geometry.)
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(8),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(10),
        };
        m_simulateLayout = m_device->createBindingLayout(simulate);
        // Stand-ins while there's no scene to collide with (never read: the simulation is told so).
        nvrhi::BufferDesc noInstances;
        noInstances.byteSize = sizeof(shader::GpuInstance);
        noInstances.structStride = sizeof(shader::GpuInstance);
        noInstances.initialState = nvrhi::ResourceStates::ShaderResource;
        noInstances.keepInitialState = true;
        noInstances.debugName = "ParticleNoInstances";
        m_noInstances = m_device->createBuffer(noInstances);
        nvrhi::BufferDesc noGeometry;
        noGeometry.byteSize = 256;
        noGeometry.canHaveRawViews = true;
        noGeometry.initialState = nvrhi::ResourceStates::ShaderResource;
        noGeometry.keepInitialState = true;
        noGeometry.debugName = "ParticleNoGeometry";
        m_noGeometry = m_device->createBuffer(noGeometry);

        nvrhi::BindingLayoutDesc lights;
        lights.visibility = nvrhi::ShaderType::Compute;
        lights.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::ParticleLightConstants)),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        m_lightsLayout = m_device->createBindingLayout(lights);

        nvrhi::BindingLayoutDesc solid;
        solid.visibility = nvrhi::ShaderType::Compute;
        solid.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::SolidInstanceConstants)),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1),
        };
        m_solidLayout = m_device->createBindingLayout(solid);

        nvrhi::BindingLayoutDesc shapes;
        shapes.visibility = nvrhi::ShaderType::Compute;
        shapes.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(uint32_t)),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        m_shapesLayout = m_device->createBindingLayout(shapes);

        nvrhi::BindingLayoutDesc draw;
        draw.visibility = nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel;
        draw.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(1),
            nvrhi::BindingLayoutItem::Texture_SRV(2),
            nvrhi::BindingLayoutItem::Texture_SRV(3),
            nvrhi::BindingLayoutItem::Texture_SRV(4),
            nvrhi::BindingLayoutItem::Texture_SRV(5),
            nvrhi::BindingLayoutItem::Texture_SRV(6),
            nvrhi::BindingLayoutItem::Texture_SRV(7),
            nvrhi::BindingLayoutItem::Texture_SRV(8),
            nvrhi::BindingLayoutItem::Texture_SRV(9),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10),   // the Volumes: their boxes and their texture
            nvrhi::BindingLayoutItem::Texture_SRV(11),
            nvrhi::BindingLayoutItem::Sampler(0),
        };
        m_drawLayout = m_device->createBindingLayout(draw);
        nvrhi::BufferDesc noVolumes;
        noVolumes.byteSize = sizeof(shader::VolumeBox);
        noVolumes.structStride = sizeof(shader::VolumeBox);
        noVolumes.initialState = nvrhi::ResourceStates::ShaderResource;
        noVolumes.keepInitialState = true;
        noVolumes.debugName = "ParticlesNoVolumes";
        m_noVolumeBoxes = m_device->createBuffer(noVolumes);
        nvrhi::SamplerDesc linear;
        linear.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        linear.setAllFilters(true);
        m_linear = m_device->createSampler(linear);
        // Stand-ins while there's no fog grid or sky (black: no light from them).
        nvrhi::TextureDesc none;
        none.dimension = nvrhi::TextureDimension::Texture3D;
        none.width = none.height = none.depth = 1;
        none.format = nvrhi::Format::RGBA16_FLOAT;
        none.isUAV = true;   // (cleared once, to black)
        none.initialState = nvrhi::ResourceStates::ShaderResource;
        none.keepInitialState = true;
        none.debugName = "ParticleNoGrid";
        m_noGrid = m_device->createTexture(none);
        none.dimension = nvrhi::TextureDimension::Texture2D;
        none.depth = 1;
        none.debugName = "ParticleNoSky";
        m_noSky = m_device->createTexture(none);
        m_drawConstants = m_device->createBuffer(
            nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::ParticleDrawConstants), "ParticleDrawConstants", 16));
    }

    bool ParticlePass::CreatePipelines()
    {
        m_simulate = nullptr;
        m_drawPipeline = nullptr;   // (made at the first draw, for its target's format)
        nvrhi::ShaderHandle simulate = m_shaderFactory->CreateShader("rayengine/particles/Simulate.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (simulate)
        {
            nvrhi::ComputePipelineDesc desc;
            desc.CS = simulate;
            desc.bindingLayouts = { m_simulateLayout, m_bindlessLayout };
            m_simulate = m_device->createComputePipeline(desc);
        }
        m_lightsPipeline = nullptr;
        if (nvrhi::ShaderHandle lights = m_shaderFactory->CreateShader("rayengine/particles/Lights.hlsl", "main", nullptr, nvrhi::ShaderType::Compute))
        {
            nvrhi::ComputePipelineDesc desc;
            desc.CS = lights;
            desc.bindingLayouts = { m_lightsLayout };
            m_lightsPipeline = m_device->createComputePipeline(desc);   // (optional: without it particles light nothing)
        }
        m_solidPipeline = nullptr;
        if (nvrhi::ShaderHandle solid = m_shaderFactory->CreateShader("rayengine/particles/SolidInstances.hlsl", "main", nullptr, nvrhi::ShaderType::Compute))
        {
            nvrhi::ComputePipelineDesc desc;
            desc.CS = solid;
            desc.bindingLayouts = { m_solidLayout };
            m_solidPipeline = m_device->createComputePipeline(desc);   // (optional: without it, no solid particles)
        }
        m_shapesPipeline = nullptr;
        if (m_device->queryFeatureSupport(nvrhi::Feature::RayQuery))
            if (nvrhi::ShaderHandle shapes = m_shaderFactory->CreateShader("rayengine/particles/Shapes.hlsl", "main", nullptr, nvrhi::ShaderType::Compute))
            {
                nvrhi::ComputePipelineDesc desc;
                desc.CS = shapes;
                desc.bindingLayouts = { m_shapesLayout };
                m_shapesPipeline = m_device->createComputePipeline(desc);   // (optional: without it, none in mirrors)
            }
        m_vertex = m_shaderFactory->CreateShader("rayengine/particles/Draw.hlsl", "MainVS", nullptr, nvrhi::ShaderType::Vertex);
        m_pixel = m_shaderFactory->CreateShader("rayengine/particles/Draw.hlsl", "MainPS", nullptr, nvrhi::ShaderType::Pixel);
        return Ready();
    }

    void ParticlePass::Grow(size_t emitters, size_t blocks)
    {
        bool changed = false;
        if (emitters > m_emitterRoom || !m_emitters)
        {
            m_emitterRoom = std::max<size_t>(std::max<size_t>(emitters, 16), m_emitterRoom * 2);
            nvrhi::BufferDesc desc;
            desc.byteSize = m_emitterRoom * sizeof(shader::ParticleEmitterData);
            desc.structStride = sizeof(shader::ParticleEmitterData);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "ParticleEmitters";
            m_emitters = m_device->createBuffer(desc);
            changed = true;
        }
        if (blocks > m_blockRoom || !m_blocks)
        {
            m_blockRoom = std::max<size_t>(std::max<size_t>(blocks, 17), m_blockRoom * 2);
            nvrhi::BufferDesc desc;
            desc.byteSize = m_blockRoom * sizeof(SurfaceBlock);
            desc.canHaveRawViews = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "ParticleShaderBlocks";
            m_blocks = m_device->createBuffer(desc);
            changed = true;
        }
        if (changed)
            m_simulateSet = nullptr;
    }

    void ParticlePass::Simulate(nvrhi::ICommandList* commandList, const ParticlePlan& plan, const std::vector<SurfaceBlock>& blocks,
        float dt, float time, const CollisionScene& scene, nvrhi::IDescriptorTable* descriptorTable, Profiler* profiler)
    {
        m_chunkCount = 0;
        if (!m_simulate || plan.chunks.empty() || blocks.size() < plan.emitters.size() + 3)   // (the engine's block, the Surface Effect's and the Sky's first)
            return;
        GpuScope timing(profiler, commandList, "Particles (simulate)");
        Grow(plan.emitters.size(), blocks.size());
        // What solid particles collide with (P4b): the scene as last frame built it, or nothing.
        const bool collide = scene.tlas && scene.instances && scene.geometry;
        if (!collide && !m_noScene)
        {
            nvrhi::rt::AccelStructDesc desc;
            desc.isTopLevel = true;
            desc.topLevelMaxInstances = 1;
            desc.debugName = "ParticleNoScene";
            m_noScene = m_device->createAccelStruct(desc);
            nvrhi::rt::InstanceDesc nothing = {};
            nothing.instanceMask = 0;
            commandList->buildTopLevelAccelStruct(m_noScene, &nothing, 1, nvrhi::rt::AccelStructBuildFlags::AllowEmptyInstances);
        }
        nvrhi::rt::IAccelStruct* tlas = collide ? scene.tlas : m_noScene.Get();
        nvrhi::IBuffer* instances = collide ? scene.instances : m_noInstances.Get();
        nvrhi::IBuffer* geometry = collide ? scene.geometry : m_noGeometry.Get();
        if (!m_simulateSet || m_simulateSetTlas != tlas || m_simulateSetInstances != instances || m_simulateSetGeometry != geometry)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::ParticleSimulateConstants)),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_emitters),
                nvrhi::BindingSetItem::RawBuffer_SRV(1, m_chunks),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_particles),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, m_blocks),
                nvrhi::BindingSetItem::Sampler(1, m_sampler),
                nvrhi::BindingSetItem::RayTracingAccelStruct(8, tlas),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(9, instances),
                nvrhi::BindingSetItem::RawBuffer_SRV(10, geometry),
            };
            m_simulateSet = m_device->createBindingSet(set, m_simulateLayout);
            // (Held, so a new one can't come back at its address.)
            m_simulateSetTlas = tlas;
            m_simulateSetInstances = instances;
            m_simulateSetGeometry = geometry;
        }
        // (No clearing: an emitter's chunks are new to it the first frame it holds them, `fresh`, and
        // the simulation empties each slot then.)
        commandList->writeBuffer(m_emitters, plan.emitters.data(), plan.emitters.size() * sizeof(shader::ParticleEmitterData));
        commandList->writeBuffer(m_chunks, plan.chunks.data(), plan.chunks.size() * sizeof(uint32_t));
        commandList->writeBuffer(m_blocks, blocks.data(), blocks.size() * sizeof(SurfaceBlock));

        shader::ParticleSimulateConstants constants;
        std::memset(static_cast<void*>(&constants), 0, sizeof(constants));
        constants.dt = dt;
        constants.time = time;
        constants.chunkCount = uint32_t(plan.chunks.size());
        constants.collide = collide ? 1u : 0u;
        nvrhi::ComputeState state;
        state.pipeline = m_simulate;
        state.bindings = { m_simulateSet, descriptorTable };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch(constants.chunkCount);
        m_chunkCount = constants.chunkCount;
    }

    void ParticlePass::BuildShapes(nvrhi::ICommandList* commandList, bool sharp, bool all, Profiler* profiler)
    {
        m_shapesBuilt = false;
        if (!sharp || !m_shapesPipeline || m_chunkCount == 0)
            return;
        GpuScope timing(profiler, commandList, "Particles (mirror shapes)");
        const uint64_t count = uint64_t(m_chunkCount) * PARTICLE_CHUNK;
        auto boxesGeometry = [&](uint64_t boxes) {
            nvrhi::rt::GeometryDesc geometry;
            geometry.setAABBs(nvrhi::rt::GeometryAABBs().setBuffer(m_boxes).setCount(uint32_t(boxes)).setStride(24));
            geometry.setFlags(nvrhi::rt::GeometryFlags::None);   // (not opaque: every box the ray passes is looked at)
            return geometry;
        };
        if (count > m_boxRoom || !m_boxes)
        {
            // Room for twice as many, at least 4,096, so it's seldom made again.
            m_boxRoom = std::max<uint64_t>(4096, std::max<uint64_t>(count, m_boxRoom * 2));
            nvrhi::BufferDesc desc;
            desc.byteSize = m_boxRoom * 24;
            desc.structStride = 24;
            desc.canHaveUAVs = true;
            desc.isAccelStructBuildInput = true;
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.keepInitialState = true;
            desc.debugName = "ParticleMirrorBoxes";
            m_boxes = m_device->createBuffer(desc);
            nvrhi::rt::AccelStructDesc blas;
            blas.bottomLevelGeometries = { boxesGeometry(m_boxRoom) };
            blas.buildFlags = nvrhi::rt::AccelStructBuildFlags::PreferFastBuild;
            blas.debugName = "ParticleMirrorShapes";
            m_shapeBlas = m_device->createAccelStruct(blas);
            if (!m_shapeTlas)
            {
                nvrhi::rt::AccelStructDesc tlas;
                tlas.isTopLevel = true;
                tlas.topLevelMaxInstances = 1;
                tlas.debugName = "ParticleMirrorShapesTop";
                m_shapeTlas = m_device->createAccelStruct(tlas);
            }
            m_shapesSet = nullptr;
        }
        if (!m_shapeBlas || !m_shapeTlas)
            return;
        if (!m_shapesSet)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(uint32_t)),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_particles),
                nvrhi::BindingSetItem::RawBuffer_SRV(1, m_chunks),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_boxes),
            };
            m_shapesSet = m_device->createBindingSet(set, m_shapesLayout);
        }
        nvrhi::ComputeState state;
        state.pipeline = m_shapesPipeline;
        state.bindings = { m_shapesSet };
        commandList->setComputeState(state);
        const uint32_t everyOne = all ? 1u : 0u;
        commandList->setPushConstants(&everyOne, sizeof(everyOne));
        commandList->dispatch(m_chunkCount);
        const nvrhi::rt::GeometryDesc geometry = boxesGeometry(count);
        commandList->buildBottomLevelAccelStruct(m_shapeBlas, &geometry, 1, nvrhi::rt::AccelStructBuildFlags::PreferFastBuild);
        nvrhi::rt::InstanceDesc instance;
        instance.setBLAS(m_shapeBlas);
        instance.setInstanceMask(0xFF);
        instance.setTransform(nvrhi::rt::c_IdentityTransform);
        commandList->buildTopLevelAccelStruct(m_shapeTlas, &instance, 1);
        m_shapesBuilt = true;
    }

    void ParticlePass::WriteLights(nvrhi::ICommandList* commandList, nvrhi::IBuffer* lights, uint32_t firstLight)
    {
        if (!m_lightsPipeline || !lights || m_lightEmitterList.empty())
            return;
        bool changed = false;
        if (m_lightEmitterList.size() > m_lightEmitterRoom || !m_lightEmitters)
        {
            m_lightEmitterRoom = std::max<size_t>(std::max<size_t>(m_lightEmitterList.size(), 16), m_lightEmitterRoom * 2);
            nvrhi::BufferDesc desc;
            desc.byteSize = m_lightEmitterRoom * sizeof(shader::ParticleLightEmitter);
            desc.structStride = sizeof(shader::ParticleLightEmitter);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "ParticleLightEmitters";
            m_lightEmitters = m_device->createBuffer(desc);
            changed = true;
        }
        if (changed || !m_lightsSet || m_lightsSetFor != lights)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::ParticleLightConstants)),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_particles),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_lightEmitters),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, lights),
            };
            m_lightsSet = m_device->createBindingSet(set, m_lightsLayout);
            m_lightsSetFor = lights;
            m_lightsSetHeld = lights;
        }
        commandList->writeBuffer(m_lightEmitters, m_lightEmitterList.data(), m_lightEmitterList.size() * sizeof(shader::ParticleLightEmitter));
        shader::ParticleLightConstants constants = Zeroed<shader::ParticleLightConstants>();
        constants.emitterCount = uint32_t(m_lightEmitterList.size());
        constants.firstLight = firstLight;
        nvrhi::ComputeState state;
        state.pipeline = m_lightsPipeline;
        state.bindings = { m_lightsSet };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch(constants.emitterCount);
    }

    void ParticlePass::WriteSolidInstances(nvrhi::ICommandList* commandList, const std::vector<shader::SolidParticleEmitter>& emitters,
        nvrhi::IBuffer* instances, nvrhi::IBuffer* tlasInstances, Profiler* profiler)
    {
        if (!m_solidPipeline || emitters.empty() || !instances || !tlasInstances)
            return;
        GpuScope timing(profiler, commandList, "Particles (solid)");
        bool changed = false;
        if (emitters.size() > m_solidEmitterRoom || !m_solidEmitters)
        {
            m_solidEmitterRoom = std::max<size_t>(std::max<size_t>(emitters.size(), 16), m_solidEmitterRoom * 2);
            nvrhi::BufferDesc desc;
            desc.byteSize = m_solidEmitterRoom * sizeof(shader::SolidParticleEmitter);
            desc.structStride = sizeof(shader::SolidParticleEmitter);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "SolidParticleEmitters";
            m_solidEmitters = m_device->createBuffer(desc);
            changed = true;
        }
        if (changed || !m_solidSet || m_solidSetInstances != instances || m_solidSetTlas != tlasInstances)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::SolidInstanceConstants)),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_solidEmitters),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_particles),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, instances),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(1, tlasInstances),
            };
            m_solidSet = m_device->createBindingSet(set, m_solidLayout);
            m_solidSetInstances = instances;   // (held, so a new buffer can't come back at its address)
            m_solidSetTlas = tlasInstances;
        }
        commandList->writeBuffer(m_solidEmitters, emitters.data(), emitters.size() * sizeof(shader::SolidParticleEmitter));
        shader::SolidInstanceConstants constants = Zeroed<shader::SolidInstanceConstants>();
        constants.emitterCount = uint32_t(emitters.size());
        for (const shader::SolidParticleEmitter& e : emitters)
            constants.slotCount += e.capacity;
        nvrhi::ComputeState state;
        state.pipeline = m_solidPipeline;
        state.bindings = { m_solidSet };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((constants.slotCount + 63) / 64);
    }

    void ParticlePass::Draw(nvrhi::ICommandList* commandList, nvrhi::ITexture* target, nvrhi::ITexture* viewZ, const Light& light,
        const shader::ParticleDrawConstants& constants, nvrhi::IDescriptorTable* descriptorTable, Profiler* profiler)
    {
        if (m_chunkCount == 0 || !target || !viewZ || !m_vertex || !m_pixel || !descriptorTable)
            return;
        GpuScope timing(profiler, commandList, "Particles (draw)");
        if (!m_standInsCleared)
        {
            commandList->clearTextureFloat(m_noGrid, nvrhi::AllSubresources, nvrhi::Color(0.f));
            commandList->clearTextureFloat(m_noSky, nvrhi::AllSubresources, nvrhi::Color(0.f));
            m_standInsCleared = true;
        }
        nvrhi::ITexture* arriving = light.arriving && light.arrivingDirection ? light.arriving : m_noGrid.Get();
        nvrhi::ITexture* direction = light.arriving && light.arrivingDirection ? light.arrivingDirection : m_noGrid.Get();
        nvrhi::ITexture* sky = light.skyAverage ? light.skyAverage : m_noSky.Get();
        nvrhi::ITexture* integrated = light.integrated && light.arriving ? light.integrated : m_noGrid.Get();
        nvrhi::ITexture* smoke = light.smokeVolume ? light.smokeVolume : m_noGrid.Get();
        nvrhi::IBuffer* volumeBoxes = light.volumeBoxes ? light.volumeBoxes : m_noVolumeBoxes.Get();
        nvrhi::ITexture* volumes = light.volumeShape ? light.volumeShape : m_noGrid.Get();
        nvrhi::ITexture* position = light.gbufferPosition ? light.gbufferPosition : m_noSky.Get();   // (w 0: no surface)
        nvrhi::ITexture* skyRay = light.skyRay ? light.skyRay : m_noSky.Get();                      // (w 0: no mirror)
        if (m_framebufferFor.Get() != target || !m_framebuffer)
        {
            m_framebufferFor = target;
            m_framebuffer = m_device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(target));
            m_drawPipeline = nullptr;
        }
        if (!m_drawPipeline)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = m_vertex;
            desc.PS = m_pixel;
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.bindingLayouts = { m_drawLayout, m_bindlessLayout };   // (the flipbooks' textures: P5)
            // Premultiplied: their light added, the image behind dimmed by their cover (P2a; 0 for glowing
            // ones: only added). The image's alpha (the debug views' mark) kept.
            desc.renderState.blendState.targets[0]
                .enableBlend()
                .setSrcBlend(nvrhi::BlendFactor::One)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add)
                .setSrcBlendAlpha(nvrhi::BlendFactor::Zero)
                .setDestBlendAlpha(nvrhi::BlendFactor::One)
                .setBlendOpAlpha(nvrhi::BlendOp::Add);
            desc.renderState.depthStencilState.disableDepthTest().disableDepthWrite().disableStencil();
            desc.renderState.rasterState.setCullNone();
            m_drawPipeline = m_device->createGraphicsPipeline(desc, m_framebuffer->getFramebufferInfo());
            if (!m_drawPipeline)
                return;
        }
        if (m_drawSetFor.Get() != viewZ || m_drawSetArriving.Get() != arriving || m_drawSetDirection.Get() != direction
            || m_drawSetSky.Get() != sky || m_drawSetIntegrated.Get() != integrated
            || m_drawSetVolumes.Get() != volumes || m_drawSetVolumeBoxes.Get() != volumeBoxes
            || m_drawSetSmoke.Get() != smoke || m_drawSetPosition.Get() != position || m_drawSetSkyRay.Get() != skyRay || !m_drawSet)
        {
            m_drawSetFor = viewZ;
            m_drawSetArriving = arriving;
            m_drawSetDirection = direction;
            m_drawSetSky = sky;
            m_drawSetIntegrated = integrated;
            m_drawSetSmoke = smoke;
            m_drawSetVolumes = volumes;
            m_drawSetVolumeBoxes = volumeBoxes;
            m_drawSetPosition = position;
            m_drawSetSkyRay = skyRay;
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_drawConstants),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_particles),
                nvrhi::BindingSetItem::RawBuffer_SRV(1, m_chunks),
                nvrhi::BindingSetItem::Texture_SRV(2, viewZ),
                nvrhi::BindingSetItem::Texture_SRV(3, arriving),
                nvrhi::BindingSetItem::Texture_SRV(4, direction),
                nvrhi::BindingSetItem::Texture_SRV(5, sky),
                nvrhi::BindingSetItem::Texture_SRV(6, integrated),
                nvrhi::BindingSetItem::Texture_SRV(7, smoke),
                nvrhi::BindingSetItem::Texture_SRV(8, position),
                nvrhi::BindingSetItem::Texture_SRV(9, skyRay),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(10, volumeBoxes),
                nvrhi::BindingSetItem::Texture_SRV(11, volumes),
                nvrhi::BindingSetItem::Sampler(0, m_linear),
            };
            m_drawSet = m_device->createBindingSet(set, m_drawLayout);
        }
        commandList->writeBuffer(m_drawConstants, &constants, sizeof(constants));
        const nvrhi::TextureDesc& size = target->getDesc();
        nvrhi::GraphicsState state;
        state.pipeline = m_drawPipeline;
        state.framebuffer = m_framebuffer;
        state.bindings = { m_drawSet, descriptorTable };
        state.viewport.addViewport(nvrhi::Viewport(float(size.width), float(size.height)));
        state.viewport.addScissorRect(nvrhi::Rect(int(size.width), int(size.height)));
        commandList->setGraphicsState(state);
        nvrhi::DrawArguments args;
        args.vertexCount = 6;
        args.instanceCount = m_chunkCount * PARTICLE_CHUNK;
        commandList->draw(args);
    }

    void ParticlePass::TallyMemory(GpuMemoryTally& tally) const
    {
        using namespace memory;
        tally.AddAll(kParticles, m_particles, m_chunks, m_emitters, m_blocks, m_noInstances, m_noGeometry, m_lightEmitters,
            m_solidEmitters, m_boxes, m_drawConstants, m_noGrid, m_noSky);
        tally.AddAll(kParticles, m_noScene, m_shapeBlas, m_shapeTlas);
    }

    void ParticlePass::ForgetScene()
    {
        m_simulateSet = nullptr;
        m_simulateSetTlas = nullptr;
        m_simulateSetInstances = nullptr;
        m_simulateSetGeometry = nullptr;
        m_solidSet = nullptr;
        m_solidSetInstances = nullptr;
        m_solidSetTlas = nullptr;
    }
}

// RayEngine - particles on the GPU (particles P1, docs/plans/particles.md): the simulation (a compute
// pass, shaders/particles/Simulate.hlsl, which runs each emitter's Particles shader) and the drawing
// (the engine's first rasterized pass, shaders/particles/Draw.hlsl: camera-facing quads added to the
// real-time renderer's image after the denoiser, before the post effects). The plan of what runs
// (which emitters, which chunks of the pool, how many are born) is render/SceneParticles'. Stats
// rows: "Particles (simulate)", "Particles (draw)".
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"
#include "particles/Particles.h"
#include "render/SceneParticles.h"

#include <nvrhi/nvrhi.h>

#include <memory>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class GpuMemoryTally;
    class ParticlePass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // Lets go of what it last bound of the scene (its binding sets hold the scene's TLAS, which holds
        // every BLAS): called when the scene is rebuilt, so a pass that doesn't run in the new one (no
        // water, no particles) doesn't keep the old one's on the graphics card (2026-11-05: 1 GB
        // "Not counted" after a big scene and back to an empty one).
        void ForgetScene();
        // `bindlessLayout`: the scene's texture table (a Particles shader's textures).
        ParticlePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            nvrhi::IBindingLayout* bindlessLayout);
        // (Again after a project's shaders are compiled: the simulation runs them.)
        bool CreatePipelines();
        [[nodiscard]] bool Ready() const { return m_simulate && m_vertex && m_pixel; }

        // This frame's simulation: `plan` (its emitters' `shader` filled in), `blocks` the property
        // blocks it reads (the engine's first, then each emitter's by its `block`), `dt` seconds on,
        // at the engine's `time`. `descriptorTable`: the bindless textures.
        // What solid particles collide with (P4b): the scene's TLAS as last frame built it, its
        // instance buffer and Donut's geometry buffer. Any missing: they don't collide.
        struct CollisionScene
        {
            nvrhi::rt::IAccelStruct* tlas = nullptr;
            nvrhi::IBuffer* instances = nullptr;
            nvrhi::IBuffer* geometry = nullptr;
        };
        void Simulate(nvrhi::ICommandList* commandList, const ParticlePlan& plan, const std::vector<SurfaceBlock>& blocks, float dt,
            float time, const CollisionScene& scene, nvrhi::IDescriptorTable* descriptorTable, Profiler* profiler);
        // Nothing simulated this frame: nothing drawn.
        void Forget() { m_chunkCount = 0; }
        [[nodiscard]] uint32_t ChunkCount() const { return m_chunkCount; }

        // Adds the particles simulated last to `target` (linear light, RGBA16_FLOAT, a render target),
        // hidden behind the scene by `viewZ` (each pixel's distance along the view, at the render size).
        // Lit particles' light (P2a): the fog's grid of the light arriving (FogPass::ArrivingLight,
        // ArrivingDirection; null, or constants.gridLit 0: none) and the sky's average (1 x 1; null: none).
        struct Light
        {
            nvrhi::ITexture* arriving = nullptr;
            nvrhi::ITexture* arrivingDirection = nullptr;
            nvrhi::ITexture* skyAverage = nullptr;
            nvrhi::ITexture* integrated = nullptr;   // the fog's (FogPass::Integrated: transmittance in a), P3
            nvrhi::IBuffer* volumeBoxes = nullptr;   // the scene's Volumes' boxes and texture (null: none)
            nvrhi::ITexture* volumeShape = nullptr;
            nvrhi::ITexture* smokeVolume = nullptr;  // the smoke's (FogPass::SmokeVolume), P3
            // The G-buffer's positions (LightingPass::GetGBufferPosition): particles behind a mirror
            // hidden by it (the distances are to what the mirror shows). Null: none.
            nvrhi::ITexture* gbufferPosition = nullptr;
            // The sky seen in mirrors (LightingPass::GetSkyRay: w how far the first mirror is): where a
            // mirror shows the sky, there's no surface to find it by. Null: none.
            nvrhi::ITexture* skyRay = nullptr;
        };
        void Draw(nvrhi::ICommandList* commandList, nvrhi::ITexture* target, nvrhi::ITexture* viewZ, const Light& light,
            const shader::ParticleDrawConstants& constants, nvrhi::IDescriptorTable* descriptorTable, Profiler* profiler);
        // Glowing particles as lights (P2b): this frame's emitters whose particles light the scene
        // (uploaded at the next WriteLights), and writing their records into the renderer's light
        // list from `firstLight` on (LightingPass calls it, through PathTraceSettings::writeParticleLights).
        void SetLights(std::vector<shader::ParticleLightEmitter> emitters) { m_lightEmitterList = std::move(emitters); }
        void WriteLights(nvrhi::ICommandList* commandList, nvrhi::IBuffer* lights, uint32_t firstLight);
        // Solid particles (P4): each solid emitter's living particles placed as its instances in the
        // GPU scene (`instances`, and `tlasInstances`, the TLAS's instance list, built after). Stats:
        // Particles (solid).
        void WriteSolidInstances(nvrhi::ICommandList* commandList, const std::vector<shader::SolidParticleEmitter>& emitters,
            nvrhi::IBuffer* instances, nvrhi::IBuffer* tlasInstances, Profiler* profiler);
        [[nodiscard]] bool SolidReady() const { return m_solidPipeline != nullptr; }

        // The pool and this frame's chunk list (the fog's grid marks where lit particles are: P2a).
        [[nodiscard]] nvrhi::IBuffer* Pool() const { return m_particles; }
        [[nodiscard]] nvrhi::IBuffer* Chunks() const { return m_chunks; }

        // Sharp particles in mirrors and through glass and water (P6): after Simulate, a box around
        // each reflected sharp particle (particles/Shapes.hlsl) and a ray-tracing structure of them,
        // which only mirror rays and rays through glass and water test (particles/ParticleShapes.hlsli).
        // `sharp`: any sharp emitter runs this frame (else nothing is built). `all`: every sharp
        // particle, not only the reflected ones (the Reference renderer's: it sees them from the camera
        // too, P5d). Stats: "Particles (mirror shapes)".
        void BuildShapes(nvrhi::ICommandList* commandList, bool sharp, bool all, Profiler* profiler);
        // This frame's (null: none): the structure, built from the chunk list (box i: chunk i / 64, slot i % 64).
        [[nodiscard]] nvrhi::rt::IAccelStruct* Shapes() const { return m_shapesBuilt ? m_shapeTlas.Get() : nullptr; }
        // Its memory (the boxes and the two structures), for the Stats.
        [[nodiscard]] uint64_t ShapeBytes() const { return m_boxRoom * 24 * 3; }

    private:
        void Grow(size_t emitters, size_t blocks);

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_bindlessLayout;

        nvrhi::BufferHandle m_particles;   // the pool (PARTICLE_POOL)
        nvrhi::BufferHandle m_chunks;      // the chunk list
        nvrhi::BufferHandle m_emitters;    // this frame's emitters
        nvrhi::BufferHandle m_blocks;      // the engine's block, then the emitters' shaders' blocks
        size_t m_emitterRoom = 0;
        size_t m_blockRoom = 0;
        uint32_t m_chunkCount = 0;

        nvrhi::BindingLayoutHandle m_simulateLayout;
        nvrhi::BindingSetHandle m_simulateSet;
        nvrhi::rt::AccelStructHandle m_simulateSetTlas;
        nvrhi::BufferHandle m_simulateSetInstances, m_simulateSetGeometry;
        nvrhi::rt::AccelStructHandle m_noScene;
        nvrhi::BufferHandle m_noInstances, m_noGeometry;
        nvrhi::ComputePipelineHandle m_simulate;
        nvrhi::SamplerHandle m_sampler;

        // Particle lights (P2b).
        std::vector<shader::ParticleLightEmitter> m_lightEmitterList;
        nvrhi::BufferHandle m_lightEmitters;
        size_t m_lightEmitterRoom = 0;
        nvrhi::BindingLayoutHandle m_lightsLayout;
        nvrhi::ComputePipelineHandle m_lightsPipeline;
        nvrhi::BindingSetHandle m_lightsSet;
        nvrhi::IBuffer* m_lightsSetFor = nullptr;
        nvrhi::BufferHandle m_lightsSetHeld;   // (held, so a new buffer can't come back at its address)

        // Mirror shapes (P6).
        nvrhi::BindingLayoutHandle m_solidLayout;
        nvrhi::ComputePipelineHandle m_solidPipeline;
        nvrhi::BindingSetHandle m_solidSet;
        nvrhi::BufferHandle m_solidEmitters;
        size_t m_solidEmitterRoom = 0;
        nvrhi::BufferHandle m_solidSetInstances, m_solidSetTlas;

        nvrhi::BindingLayoutHandle m_shapesLayout;
        nvrhi::ComputePipelineHandle m_shapesPipeline;
        nvrhi::BindingSetHandle m_shapesSet;
        nvrhi::BufferHandle m_boxes;
        uint64_t m_boxRoom = 0;   // boxes the buffer and the structure have room for
        nvrhi::rt::AccelStructHandle m_shapeBlas;
        nvrhi::rt::AccelStructHandle m_shapeTlas;
        bool m_shapesBuilt = false;

        nvrhi::BindingLayoutHandle m_drawLayout;
        nvrhi::BufferHandle m_drawConstants;
        nvrhi::ShaderHandle m_vertex;
        nvrhi::ShaderHandle m_pixel;
        nvrhi::GraphicsPipelineHandle m_drawPipeline;
        nvrhi::FramebufferHandle m_framebuffer;
        nvrhi::TextureHandle m_framebufferFor;   // (held, so a new texture can't come back at its address)
        nvrhi::BindingSetHandle m_drawSet;
        nvrhi::TextureHandle m_drawSetFor;
        nvrhi::TextureHandle m_drawSetArriving, m_drawSetDirection, m_drawSetSky, m_drawSetIntegrated, m_drawSetSmoke, m_drawSetVolumes, m_drawSetPosition, m_drawSetSkyRay;
        nvrhi::BufferHandle m_noVolumeBoxes;
        nvrhi::BufferHandle m_drawSetVolumeBoxes;
        nvrhi::TextureHandle m_noGrid;   // (a 1 x 1 x 1 black grid, and a black sky, when there's none)
        nvrhi::TextureHandle m_noSky;
        nvrhi::SamplerHandle m_linear;
        bool m_standInsCleared = false;
    };
}

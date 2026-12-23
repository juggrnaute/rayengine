// RayEngine - fills the scene's Volumes (decision 0025, step 2): each box's cells worked out by its shader (fog/VolumeFill.hlsl) into one
// 3D texture they share, before the frame is lit. The passes that light, draw and shadow with them read what it leaves
// (fog/VolumeBoxes.hlsli). A box is filled again only when something about it changed or its shader moves, and nothing is kept while the
// scene has none.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"
#include "render/SceneVolumes.h"
#include "stats/Profiler.h"

#include <future>
#include <memory>
#include <nvrhi/nvrhi.h>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;

    class VolumePass
    {
    public:
        VolumePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout);

        // How each one's shader is run: its number and settings as a material's block, and what its header says of it.
        struct Look
        {
            SurfaceBlock block{};
            bool animated = false;   // it moves: filled every frame
            bool glows = false;      // it gives off light: the glow's texture is needed
        };
        // Fills what needs it; true if there is something to draw. `everyFrame`: all of them, whatever changed (compute passes run,
        // whose textures a shader may read). `wait`: for its shader, the first time (else nothing shows until it's made, in the background).
        bool Update(nvrhi::ICommandList* commandList, const std::vector<VolumeSeen>& volumes, const std::vector<Look>& looks,
            const SurfaceBlock& engine, const SurfaceBlock& compute, bool everyFrame, bool wait, nvrhi::IDescriptorTable* bindless, Profiler* profiler);
        // Glowing ones as lights (step 3): how many places each needs in the light list, in the scene's order (from the last Update;
        // empty: none), and writing them into it from `firstLight` on (LightingPass calls it, through PathTraceSettings::glowLights).
        struct Lights
        {
            flecs::entity_t entity = 0;
            uint32_t count = 0;
        };
        [[nodiscard]] const std::vector<Lights>& GlowLights() const { return m_glowLights; }
        void WriteLights(nvrhi::ICommandList* commandList, nvrhi::IBuffer* lights, uint32_t firstLight);
        // The project's shaders were compiled again.
        void ReloadShaders();

        // What the passes bind (stand-ins while there are none), and how many boxes there are.
        [[nodiscard]] nvrhi::IBuffer* Boxes() const { return m_boxes; }
        [[nodiscard]] nvrhi::ITexture* Shape() const { return m_shape ? m_shape.Get() : m_none.Get(); }
        [[nodiscard]] nvrhi::ITexture* Glow() const { return m_glow ? m_glow.Get() : m_none.Get(); }
        [[nodiscard]] nvrhi::IBuffer* Most() const { return m_most; }   // each one's thickest cell (float bits)
        [[nodiscard]] uint32_t Count() const { return m_count; }
        // Changes whenever what's in them does: the Reference renderer starts again.
        [[nodiscard]] uint64_t Version() const { return m_version; }
        [[nodiscard]] uint64_t MemoryBytes() const;
        void TallyMemory(GpuMemoryTally& tally) const;

    private:
        bool Ready(bool wait);
        void MakeTextures(const donut::math::uint3& size, bool glow);

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::BindingLayoutHandle m_bindlessLayout;
        nvrhi::ComputePipelineHandle m_pipeline;
        std::future<nvrhi::ComputePipelineHandle> m_making;
        std::vector<std::future<nvrhi::ComputePipelineHandle>> m_dropped;   // (old shaders', still being made)
        bool m_tried = false;
        nvrhi::BindingSetHandle m_set;
        nvrhi::BindingLayoutHandle m_lightsLayout;
        nvrhi::ComputePipelineHandle m_lightsPipeline;
        nvrhi::BindingSetHandle m_lightsSet;
        nvrhi::BufferHandle m_lightsSetFor;
        nvrhi::SamplerHandle m_lightsSampler;
        bool m_lightsTried = false;
        std::vector<Lights> m_glowLights;
        std::vector<shader::VolumeLightConstants> m_lightFills;   // (the same ones, `firstLight` counted from the first's)
        nvrhi::BufferHandle m_properties;   // the engine's blocks, then each box's settings
        nvrhi::BufferHandle m_boxes;
        nvrhi::BufferHandle m_most;
        nvrhi::SamplerHandle m_sampler;
        nvrhi::TextureHandle m_shape;
        nvrhi::TextureHandle m_glow;
        nvrhi::TextureHandle m_none;
        nvrhi::TextureHandle m_noGlowOut;   // (written to in the glow's place when none glows)
        donut::math::uint3 m_size = donut::math::uint3(0u);
        std::vector<uint64_t> m_filled;     // what each box's cells were worked out from
        std::vector<shader::VolumeBox> m_boxesWritten;
        uint32_t m_count = 0;
        uint32_t m_idle = 0;                // frames in a row with none
        uint32_t m_roomy = 0;               // and with much less than the textures hold
        uint64_t m_version = 0;
    };
}

// RayEngine - the simulated ocean on the GPU (the Water shader, R1; shaders/water/Ocean.hlsl): every
// frame there is a `simulated` Water, its waves turned to the moment and transformed into the heights,
// sideways movement and slopes water shaders read (surface/Ocean.hlsli), for each cascade, with their
// smaller levels. Two sets of those, this frame's and last frame's (the deform pass moves vertices for
// last frame's time too, so motion vectors follow the waves). The starting waves are made here too,
// from the spectrum's few numbers, whenever the Water's settings or the wind change (water R7: the
// wind can change every frame), with the sun's glitter table (water/OceanStart.hlsl).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "water/OceanSpectrum.h"

#include <nvrhi/nvrhi.h>
#include <array>
#include <memory>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class GpuMemoryTally;
    class OceanPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        static constexpr uint32_t kLevels = OCEAN_LOG2_N + 1;   // 256 down to 1

        OceanPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);
        bool CreatePipelines();

        // New starting waves (the settings or the wind changed): each cascade's spectrum
        // (SceneOcean's OceanSpectrumFrom); the next Update makes them, and the glitter table, on the GPU.
        // The sea keeps its pattern (each wave's random start is its cell's), so last frame's waves still
        // stand for it, except the first time.
        // `continuous`: the sea changed a little from last frame's (the wind turning or growing), so its
        // waves still stand for last frame's; false (a setting jumped): they don't (motion vectors).
        void SetSpectrum(const std::array<shader::OceanSpectrumParameters, OCEAN_CASCADES>& spectrum, bool continuous);
        [[nodiscard]] bool HasWaves() const { return m_hasWaves; }
        // Its shaders loaded and a spectrum given: Update will write waves (else nothing may read them).
        [[nodiscard]] bool Ready() const
        {
            return m_hasWaves && m_evolve && m_rows && m_columns && m_assemble && m_downsample && m_start && m_slopeRows && m_slopeTable;
        }
        // Last frame's waves no longer stand for the sea (no ocean last frame): the next frame's are its own previous.
        void ForgetHistory() { m_written = { false, false }; }

        // The set Update writes this frame (0 or 1), and whether last frame's set holds waves.
        [[nodiscard]] int NextSet() const { return m_next; }
        [[nodiscard]] bool PreviousValid() const { return m_written[1 - m_next]; }

        // Moves the waves to `time` (seconds; wrapped round OCEAN_REPEAT here) and writes set NextSet();
        // then it becomes the current one.
        void Update(nvrhi::ICommandList* commandList, double time, float choppiness, Profiler* profiler);

        // A set's textures for a cascade (bindless readers register these once).
        [[nodiscard]] nvrhi::ITexture* Displacement(int set, int cascade) const { return m_displacement[set][cascade]; }
        [[nodiscard]] nvrhi::ITexture* Slopes(int set, int cascade) const { return m_slopes[set][cascade]; }
        // The sun's glitter table (water R7): x the textures' smaller level (0 to OCEAN_LOG2_N), y the
        // cascade; the slopes' covariance (x x, z z, x z) of every wave that level averages away.
        [[nodiscard]] nvrhi::ITexture* GlitterTable() const { return m_table; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout, m_startLayout;
        nvrhi::ComputePipelineHandle m_evolve, m_rows, m_columns, m_assemble, m_downsample;
        nvrhi::ComputePipelineHandle m_start, m_slopeRows, m_slopeTable;   // (water/OceanStart.hlsl)
        std::array<nvrhi::TextureHandle, OCEAN_CASCADES> m_startWaves, m_packed0, m_packed1;
        nvrhi::TextureHandle m_slopeRowSums, m_table;
        std::array<nvrhi::BindingSetHandle, OCEAN_CASCADES> m_startSets;
        std::array<shader::OceanSpectrumParameters, OCEAN_CASCADES> m_spectrum = {};
        bool m_spectrumChanged = false;
        std::array<std::array<nvrhi::TextureHandle, OCEAN_CASCADES>, 2> m_displacement, m_slopes;
        // Per set and cascade: the evolve/transform/assemble bindings, then one per smaller level.
        std::array<std::array<nvrhi::BindingSetHandle, OCEAN_CASCADES>, 2> m_mainSets;
        std::array<std::array<std::array<nvrhi::BindingSetHandle, kLevels>, OCEAN_CASCADES>, 2> m_levelSets;
        bool m_hasWaves = false;
        int m_next = 0;
        std::array<bool, 2> m_written = { false, false };
    };
}

// RayEngine - the post pass (post effects; 2026-10-15): either renderer's linear light made
// into the picture on screen, as the scene's Exposure, Bloom and Tone Mapping components ask, and the
// colour grading and lens effects (2026-10-27) (render/ScenePost.h; shaders/post/Post.hlsl). Both
// renderers go through it, so the reference and real time are compared through the same exposure,
// bloom, grading and tone mapping. Exposure's Automatic mode measures the image first
// (shaders/post/Exposure.hlsl); the grading is baked into a small table when a setting changes
// (shaders/post/GradingLut.hlsl). All of it shows as the Stats panel's "Post effects".
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <memory>
#include <vector>
#include <nvrhi/nvrhi.h>
#include "render/ScenePost.h"

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class GpuMemoryTally;
    class PostPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        PostPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);

        bool CreatePipelines();

        // What changes from frame to frame besides the settings.
        struct Frame
        {
            float deltaTime = 1.f / 60.f;   // seconds (Automatic exposure's adapting)
            uint32_t index = 0;             // (the film grain's pattern)
            bool resetExposure = false;     // Automatic exposure straight to what it measures (a scene just opened)
            // Depth of field's: the renderer's distances along the view (metres; null: none, so no depth
            // of field: the reference has none) and the camera's vertical field of view.
            nvrhi::ITexture* depth = nullptr;
            float verticalFovDegrees = 50.f;
            double time = 0.0;              // seconds (heat haze's ripples)
            // The sun's lens flare: towards the sun, its light (Colour x Intensity: 0, no sun), its drawn
            // disc's size, and the camera's facing.
            donut::math::float3 toSun = { 0.f, 1.f, 0.f };
            donut::math::float3 sunIrradiance = { 0.f, 0.f, 0.f };
            float sunDrawnCosRadius = 0.99999f;
            donut::math::float3 cameraForward = { 0.f, 0.f, 1.f };
            donut::math::float3 cameraUp = { 0.f, 1.f, 0.f };
        };

        // `light`: the renderer's image, linear (alpha 0: a debug view's own values, shown as they
        // are), `width` x `height` of it used. Writes GetOutput (sRGB-encoded, 8 bits per colour).
        void Render(nvrhi::ICommandList* commandList, nvrhi::ITexture* light, uint32_t width, uint32_t height,
            const PostSettings& settings, const Frame& frame, Profiler* profiler);

        // The Bloom's Lens Dirt picture (null: none).
        void SetDirt(nvrhi::ITexture* dirt);
        // The Colour Lookup's table (size^3 colours, red fastest; empty: none), uploaded at the next Render.
        void SetLookup(uint32_t size, std::vector<float> rgb);


        [[nodiscard]] nvrhi::ITexture* GetOutput() const { return m_output; }

        // What the picture's light is multiplied by: the Exposure component's, or what Automatic arrived at a few frames ago (read
        // back without waiting for the graphics card).
        [[nodiscard]] float Exposure(const PostSettings& settings) const;

    private:
        void Resize(uint32_t width, uint32_t height);
        nvrhi::BindingSetHandle MakeSet(nvrhi::ITexture* source, nvrhi::ITexture* second, nvrhi::ITexture* target);

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::SamplerHandle m_linear;
        nvrhi::ComputePipelineHandle m_downsample;
        nvrhi::ComputePipelineHandle m_upsample;
        nvrhi::ComputePipelineHandle m_final;
        nvrhi::ComputePipelineHandle m_sunVisibilityPipeline;   // (Lens Flare: Post.hlsl's SunVisibility)
        nvrhi::BindingSetHandle m_sunVisibilitySet;
        nvrhi::TextureHandle m_sunVisibility;                    // how much of the sun shows, 1 x 1, kept frame to frame
        bool m_sunFresh = true;                                  // (no flare last frame: this one's cover at once)

        bool CreateGradingPipelines();
        bool CreateDepthOfFieldPipelines();
        // Depth of field on `light` (shaders/post/DepthOfField.hlsl): its result, the image the rest reads.
        nvrhi::ITexture* DepthOfField(nvrhi::ICommandList* commandList, nvrhi::ITexture* light, uint32_t width, uint32_t height,
            const PostSettings& settings, const Frame& frame, Profiler* profiler);
        void BakeGrading(nvrhi::ICommandList* commandList, const PostSettings& settings, Profiler* profiler);
        void MeasureExposure(nvrhi::ICommandList* commandList, nvrhi::ITexture* light, uint32_t width, uint32_t height,
            const PostSettings& settings, const Frame& frame, Profiler* profiler);

        // Colour grading (shaders/post/GradingLut.hlsl): the table, made again when its settings change.
        nvrhi::BindingLayoutHandle m_gradingLayout;
        nvrhi::ComputePipelineHandle m_gradingPipeline;
        nvrhi::TextureHandle m_gradingTable;
        nvrhi::BufferHandle m_gradingConstants;
        nvrhi::BindingSetHandle m_gradingSet;
        std::vector<uint8_t> m_gradingBaked;               // the constants the table was made with
        nvrhi::TextureHandle m_lookup;                      // the Colour Lookup's table (a 2 x 2 x 2 stand-in when none)
        nvrhi::TextureHandle m_noLookup;
        uint32_t m_lookupSize = 0;
        std::vector<float> m_lookupPending;
        bool m_lookupChanged = false;
        // Automatic exposure (shaders/post/Exposure.hlsl): the stops it arrived at, kept on the GPU.
        nvrhi::BindingLayoutHandle m_exposureLayout;
        nvrhi::ComputePipelineHandle m_exposurePipeline;
        nvrhi::BufferHandle m_exposure;
        bool m_exposureCleared = false;
        static constexpr uint32_t kExposureCopies = 5;          // (more than the frames in flight: the oldest is always done)
        nvrhi::BufferHandle m_exposureCopies[kExposureCopies];
        uint32_t m_exposureCopied = 0;                          // how many were made
        float m_measuredStops = 0.f;
        bool m_measured = false;
        nvrhi::ITexture* m_exposureSetFor = nullptr;
        nvrhi::BindingSetHandle m_exposureSet;
        // Depth of field: half-size images (prepared, blurred), the nearest blur per tile, the result,
        // Centre's focus distance, and stand-ins for the slots a step doesn't use.
        nvrhi::BindingLayoutHandle m_dofLayout;
        nvrhi::ComputePipelineHandle m_dofFocus, m_dofPrepare, m_dofTileMax, m_dofGather, m_dofCombine;
        nvrhi::TextureHandle m_dofHalf[2];
        nvrhi::TextureHandle m_dofTiles;
        nvrhi::TextureHandle m_dofOutput;
        nvrhi::TextureHandle m_dofSpare, m_dofSpareR;
        nvrhi::BufferHandle m_focus;
        bool m_focusCleared = false;
        uint32_t m_dofWidth = 0, m_dofHeight = 0;
        nvrhi::ITexture* m_dofSetsFor[2] = {};          // the light and depth the sets were made for
        nvrhi::BindingSetHandle m_dofSets[5];
        // The last step's settings (a constant buffer: shaders/post/PostParameters.h).
        nvrhi::BufferHandle m_finalConstants;
        nvrhi::ITexture* m_dirt = nullptr;
        nvrhi::ITexture* m_setsDirt = nullptr;
        nvrhi::ITexture* m_depth = nullptr;              // heat haze's (null: m_noDepth, as far as the sky)
        nvrhi::ITexture* m_setsDepth = nullptr;
        nvrhi::TextureHandle m_noDepth;

        uint32_t m_width = 0;
        uint32_t m_height = 0;
        nvrhi::TextureHandle m_output;
        nvrhi::TextureHandle m_black;                       // the glow when there is no bloom
        bool m_blackCleared = false;
        std::vector<nvrhi::TextureHandle> m_down;           // the bloom's levels, halving from half size
        std::vector<nvrhi::TextureHandle> m_up;             // ... built back up (the smallest is m_down's own)
        // The sets each step binds, made again when the size or the renderer's image changes.
        nvrhi::ITexture* m_setsFor = nullptr;
        std::vector<nvrhi::BindingSetHandle> m_downSets;
        std::vector<nvrhi::BindingSetHandle> m_upSets;
        nvrhi::BindingSetHandle m_finalSet;
        nvrhi::BindingSetHandle m_finalNoBloomSet;
    };
}

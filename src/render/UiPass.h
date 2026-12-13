// RayEngine - game UI drawn over the finished picture (docs/plans/ui.md, "Drawing it"): the draw list
// ui/UiScene makes, in as few draws as its pictures allow (one for every run of rectangles sharing a
// picture; Panels go with any), by shaders/ui/Ui.hlsl. After the post effects and the upscaler, at the
// picture's full size, so text and edges are sharp whatever the render resolution. Costs nothing with
// no Screen showing.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "ui/UiScene.h"

#include <nvrhi/nvrhi.h>

#include <memory>
#include <unordered_map>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;
    class UiFontAtlas;

    class UiPass
    {
    public:
        UiPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);
        bool CreatePipelines();
        [[nodiscard]] bool Ready() const { return m_vertex && m_pixel; }
        void TallyMemory(GpuMemoryTally& tally) const;

        // Draws `list` into `target` (a render target, display-encoded RGBA8), in its `viewport` (the
        // picture's place in it, pixels). `textures`: the list's pictures, in its order (null: not
        // loaded yet, skipped).
        void Render(nvrhi::ICommandList* commandList, nvrhi::ITexture* target, const nvrhi::Viewport& viewport, const UiDrawList& list,
            const std::vector<nvrhi::ITexture*>& textures);
        // The same into a framebuffer (the window's, in a game).
        void Render(nvrhi::ICommandList* commandList, nvrhi::IFramebuffer* framebuffer, const nvrhi::Viewport& viewport,
            const UiDrawList& list, const std::vector<nvrhi::ITexture*>& textures);
        // The font sheet's texture (UiDrawList's kUiFontAtlasTexture), and its letters sent to it when
        // they changed (a few hundred KB, the frames new letters first show).
        [[nodiscard]] nvrhi::ITexture* FontSheet() const { return m_fontSheet; }
        void UploadFontSheet(nvrhi::ICommandList* commandList, UiFontAtlas& atlas);
        // Draws last frame (Stats: the UI row's count).
        [[nodiscard]] uint32_t LastDraws() const { return m_lastDraws; }

    private:
        nvrhi::BindingSetHandle SetFor(nvrhi::ITexture* image);

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::ShaderHandle m_vertex, m_pixel;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::BufferHandle m_quads, m_constants;
        size_t m_quadRoom = 0;
        nvrhi::TextureHandle m_white;   // the picture bound for Panels
        nvrhi::TextureHandle m_fontSheet;   // the letters' distance sheet (R8)
        nvrhi::SamplerHandle m_linear;
        // Framebuffers made for targets drawn into, and the pipeline for their format.
        std::unordered_map<nvrhi::ITexture*, nvrhi::FramebufferHandle> m_framebuffers;
        // (One for each format drawn into: the picture's, and a Screen's texture's, U6c, turn about.)
        std::unordered_map<uint32_t, nvrhi::GraphicsPipelineHandle> m_pipelines;
        std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> m_sets;
        nvrhi::BufferHandle m_setsQuads;   // (the quad buffer the sets were made with)
        bool m_whiteFilled = false;
        uint32_t m_lastDraws = 0;
    };
}

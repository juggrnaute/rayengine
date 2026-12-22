// RayEngine - a project's own full-screen effect (post shaders, 2026-11-16; docs/shaders.md, "Post
// shaders"): a Post Shader component's shader (`model Post`) run on every pixel of the finished
// picture, after the engine's post effects (render/PostPass) and before the game's UI. One compute
// pass at the picture's size (shaders/post/PostShader.hlsl); nothing with no Post Shader on.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"

#include <nvrhi/nvrhi.h>

#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;
    class Profiler;

    class PostShaderPass
    {
    public:
        PostShaderPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            nvrhi::IBindingLayout* bindlessLayout);
        // (Again after the project's shaders were compiled: the pass holds them.)
        bool CreatePipeline();
        [[nodiscard]] bool Ready() const { return m_pipeline != nullptr; }
        void TallyMemory(GpuMemoryTally& tally) const;

        // Runs shader number `shader` with its settings `block` over `picture` (display-encoded RGBA8,
        // `width` x `height` of it), into GetOutput. `textures`: the bindless table its texture
        // settings index. False (and nothing written) when it can't.
        bool Render(nvrhi::ICommandList* commandList, nvrhi::ITexture* picture, uint32_t width, uint32_t height, uint32_t shader,
            const SurfaceBlock& block, float seconds, nvrhi::IDescriptorTable* textures, Profiler* profiler);
        [[nodiscard]] nvrhi::ITexture* GetOutput() const { return m_output; }
        // The compute passes' textures this frame (kComputeBlockOffset), for ComputeTexture in a Post shader.
        void SetComputeBlock(const SurfaceBlock& block) { m_computeBlock = block; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::IBindingLayout* m_bindlessLayout = nullptr;
        nvrhi::ComputePipelineHandle m_pipeline;
        nvrhi::BufferHandle m_constants, m_properties;
        nvrhi::SamplerHandle m_linear, m_materialSampler;
        nvrhi::TextureHandle m_output;
        nvrhi::BindingSetHandle m_set;
        nvrhi::ITexture* m_setPicture = nullptr;
        SurfaceBlock m_computeBlock = NoComputeTexturesBlock();
    };
}

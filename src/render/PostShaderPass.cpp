// RayEngine - a project's own full-screen effect (render/PostShaderPass.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/PostShaderPass.h"

#include "render/Zeroed.h"
#include "stats/GpuMemoryTally.h"
#include "stats/Profiler.h"

#include <donut/core/math/math.h>
#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>

using namespace donut::math;

namespace ray
{
    namespace shader
    {
#include "post/PostShaderParameters.h"
    }
    static_assert(sizeof(shader::PostShaderConstants) % 16 == 0, "PostShaderConstants: whole 16-byte rows, as HLSL lays them out");

    PostShaderPass::PostShaderPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
        nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device)
        , m_shaderFactory(std::move(shaderFactory))
        , m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Sampler(1),
        };
        m_layout = m_device->createBindingLayout(layoutDesc);

        // Post shaders read their settings as surface shaders read a material: block 0 the engine's
        // (empty here), block 1 the Post Shader component's (SurfaceProperties.hlsli).
        nvrhi::BufferDesc propertiesDesc;
        propertiesDesc.byteSize = SurfaceBlockOffset(0) + sizeof(SurfaceBlock);
        propertiesDesc.canHaveRawViews = true;
        propertiesDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        propertiesDesc.keepInitialState = true;
        propertiesDesc.debugName = "PostShaderProperties";
        m_properties = m_device->createBuffer(propertiesDesc);
        m_constants = m_device->createBuffer(
            nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(shader::PostShaderConstants), "PostShaderConstants", 16));

        nvrhi::SamplerDesc linear;
        linear.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        linear.setAllFilters(true);
        m_linear = m_device->createSampler(linear);
        nvrhi::SamplerDesc material;
        material.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        material.setAllFilters(true);
        m_materialSampler = m_device->createSampler(material);
    }

    bool PostShaderPass::CreatePipeline()
    {
        m_pipeline = nullptr;
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/post/PostShader.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout, m_bindlessLayout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    void PostShaderPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.Add(memory::kPost, m_output.Get(), "PostShaderOutput");
    }

    bool PostShaderPass::Render(nvrhi::ICommandList* commandList, nvrhi::ITexture* picture, uint32_t width, uint32_t height, uint32_t shader,
        const SurfaceBlock& block, float seconds, nvrhi::IDescriptorTable* textures, Profiler* profiler)
    {
        if (!m_pipeline || !picture || !textures || width == 0 || height == 0)
            return false;
        // Its own picture, the size and kind of the one it reads.
        const nvrhi::TextureDesc& source = picture->getDesc();
        if (!m_output || m_output->getDesc().width != source.width || m_output->getDesc().height != source.height)
        {
            nvrhi::TextureDesc desc;
            desc.isUAV = true;
            desc.keepInitialState = true;
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.width = source.width;
            desc.height = source.height;
            desc.format = nvrhi::Format::RGBA8_UNORM;   // holds sRGB-encoded values, as the picture it reads
            desc.debugName = "PostShaderOutput";
            m_output = m_device->createTexture(desc);
            m_set = nullptr;
        }
        if (!m_set || m_setPicture != picture)
        {
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::Texture_SRV(0, picture),
                nvrhi::BindingSetItem::Texture_UAV(0, m_output),
                nvrhi::BindingSetItem::Sampler(0, m_linear),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, m_properties),
                nvrhi::BindingSetItem::Sampler(1, m_materialSampler),
            };
            m_set = m_device->createBindingSet(setDesc, m_layout);
            m_setPicture = picture;
        }
        GpuScope timing(profiler, commandList, "Post shader");
        const SurfaceBlock engine{};
        commandList->writeBuffer(m_properties, &engine, sizeof(engine), 0);
        const SurfaceBlock noEffect = NoSurfaceEffectBlock();   // (the Surface Effect's block's place: nothing here reads it)
        commandList->writeBuffer(m_properties, &noEffect, sizeof(noEffect), kSurfaceEffectOffset);
        const SurfaceBlock noSky = NoSkyDetailBlock();   // (the Sky's block's place: nothing here reads it)
        commandList->writeBuffer(m_properties, &noSky, sizeof(noSky), kSkyBlockOffset);
        commandList->writeBuffer(m_properties, &m_computeBlock, sizeof(m_computeBlock), kComputeBlockOffset);
        commandList->writeBuffer(m_properties, &block, sizeof(block), SurfaceBlockOffset(0));
        shader::PostShaderConstants constants = Zeroed<shader::PostShaderConstants>();
        constants.size = float2(float(width), float(height));
        constants.time = seconds;
        constants.shader = shader;
        commandList->writeBuffer(m_constants, &constants, sizeof(constants));
        nvrhi::ComputeState state;
        state.pipeline = m_pipeline;
        state.bindings = { m_set, textures };
        commandList->setComputeState(state);
        commandList->dispatch((width + 7) / 8, (height + 7) / 8);
        return true;
    }
}

// RayEngine - game UI drawn over the finished picture: see UiPass.h.
// Copyright (c) 2026 RayEngine contributors.

#include "render/UiPass.h"

#include "render/Zeroed.h"
#include "ui/UiText.h"
#include "stats/GpuMemoryTally.h"
#include "../../shaders/ui/UiParameters.h"

#include <donut/engine/ShaderFactory.h>

#include <algorithm>

namespace ray
{
    UiPass::UiPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel;
        layout.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Sampler(0),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::BufferDesc constants;
        constants.byteSize = sizeof(shader::UiConstants);
        constants.isConstantBuffer = true;
        constants.isVolatile = true;
        constants.maxVersions = 64;   // (a draw each: as many as a frame's pictures allow)
        constants.debugName = "UiConstants";
        m_constants = m_device->createBuffer(constants);

        nvrhi::TextureDesc white;
        white.width = white.height = 1;
        white.format = nvrhi::Format::RGBA8_UNORM;
        white.initialState = nvrhi::ResourceStates::ShaderResource;
        white.keepInitialState = true;
        white.debugName = "UiWhite";
        m_white = m_device->createTexture(white);

        m_linear = m_device->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));

        nvrhi::TextureDesc sheet;
        sheet.width = sheet.height = UiFontAtlas::kSize;
        sheet.format = nvrhi::Format::R8_UNORM;
        sheet.initialState = nvrhi::ResourceStates::ShaderResource;
        sheet.keepInitialState = true;
        sheet.debugName = "UiFontSheet";
        m_fontSheet = m_device->createTexture(sheet);
    }

    void UiPass::UploadFontSheet(nvrhi::ICommandList* commandList, UiFontAtlas& atlas)
    {
        if (!atlas.Dirty() || !m_fontSheet)
            return;
        commandList->writeTexture(m_fontSheet, 0, 0, atlas.Pixels().data(), UiFontAtlas::kSize);
        atlas.ClearDirty();
    }

    bool UiPass::CreatePipelines()
    {
        m_vertex = m_shaderFactory->CreateShader("rayengine/ui/Ui.hlsl", "MainVS", nullptr, nvrhi::ShaderType::Vertex);
        m_pixel = m_shaderFactory->CreateShader("rayengine/ui/Ui.hlsl", "MainPS", nullptr, nvrhi::ShaderType::Pixel);
        m_pipelines.clear();
        return Ready();
    }

    void UiPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kUi, m_quads, m_constants, m_white, m_fontSheet);
    }

    nvrhi::BindingSetHandle UiPass::SetFor(nvrhi::ITexture* image)
    {
        if (m_setsQuads != m_quads)
        {
            m_sets.clear();
            m_setsQuads = m_quads;
        }
        if (m_sets.size() > 256)
            m_sets.clear();   // (pictures come and go: don't keep sets for ones gone)
        auto& set = m_sets[image];
        if (!set)
        {
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_constants),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_quads),
                nvrhi::BindingSetItem::Texture_SRV(1, image),
                nvrhi::BindingSetItem::Sampler(0, m_linear),
            };
            set = m_device->createBindingSet(desc, m_layout);
        }
        return set;
    }

    void UiPass::Render(nvrhi::ICommandList* commandList, nvrhi::ITexture* target, const nvrhi::Viewport& viewport, const UiDrawList& list,
        const std::vector<nvrhi::ITexture*>& textures)
    {
        if (!target || list.quads.empty())
        {
            m_lastDraws = 0;
            return;
        }
        if (m_framebuffers.size() > 8)
            m_framebuffers.clear();   // (targets remade as the panel grows)
        auto& framebuffer = m_framebuffers[target];
        if (!framebuffer)
            framebuffer = m_device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(target));
        Render(commandList, framebuffer, viewport, list, textures);
    }

    void UiPass::Render(nvrhi::ICommandList* commandList, nvrhi::IFramebuffer* framebuffer, const nvrhi::Viewport& viewport,
        const UiDrawList& list, const std::vector<nvrhi::ITexture*>& textures)
    {
        m_lastDraws = 0;
        if (!Ready() || !framebuffer || list.quads.empty() || viewport.width() <= 0.f || viewport.height() <= 0.f)
            return;
        if (!m_whiteFilled)
        {
            const uint32_t white = 0xffffffffu;
            commandList->writeTexture(m_white, 0, 0, &white, 4);
            m_whiteFilled = true;
        }
        const nvrhi::Format format = framebuffer->getFramebufferInfo().colorFormats.empty() ? nvrhi::Format::UNKNOWN
                                                                                           : framebuffer->getFramebufferInfo().colorFormats[0];
        nvrhi::GraphicsPipelineHandle& m_pipeline = m_pipelines[uint32_t(format)];
        if (!m_pipeline)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = m_vertex;
            desc.PS = m_pixel;
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.bindingLayouts = { m_layout };
            // Premultiplied over what's there; the picture's alpha kept.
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
            m_pipeline = m_device->createGraphicsPipeline(desc, framebuffer->getFramebufferInfo());
            if (!m_pipeline)
                return;
        }

        // The quads, as the shader reads them.
        std::vector<shader::UiQuad> quads(list.quads.size(), Zeroed<shader::UiQuad>());
        for (size_t i = 0; i < list.quads.size(); ++i)
        {
            const UiDrawQuad& q = list.quads[i];
            shader::UiQuad& o = quads[i];
            o.rect = { q.x0, q.y0, q.x1, q.y1 };
            o.colour = { q.colour[0], q.colour[1], q.colour[2], q.colour[3] };
            o.borderColour = { q.borderColour[0], q.borderColour[1], q.borderColour[2], q.borderColour[3] };
            o.radius = q.radius;
            o.border = q.border;
            o.shadowSize = q.shadowSize;
            o.shadowOffset = q.shadowOffset;
            o.shadowOpacity = q.shadowOpacity;
            o.textured = q.glyph ? 2u : q.texture >= 0 ? 1u : 0u;
            o.pixelsPerTexel = q.pixelsPerTexel;
            o.spread = float(kUiGlyphSpread);
            o.uv = { q.u0, q.v0, q.u1, q.v1 };
            o.slant = q.slant;
            o.baseline = q.baseline;
            // (Not cut: a box far outside any picture.)
            o.clip = q.clipped ? donut::math::float4(q.clipX0, q.clipY0, q.clipX1, q.clipY1) : donut::math::float4(-1.0e6f, -1.0e6f, 1.0e6f, 1.0e6f);
            o.clipRadius = q.clipped ? q.clipRadius : 0.f;
        }
        if (!m_quads || quads.size() > m_quadRoom)
        {
            m_quadRoom = std::max<size_t>(std::max<size_t>(quads.size(), 64), m_quadRoom * 2);
            nvrhi::BufferDesc desc;
            desc.byteSize = m_quadRoom * sizeof(shader::UiQuad);
            desc.structStride = sizeof(shader::UiQuad);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "UiQuads";
            m_quads = m_device->createBuffer(desc);
        }
        commandList->writeBuffer(m_quads, quads.data(), quads.size() * sizeof(shader::UiQuad));

        // A draw for each run of quads that can share one picture (Panels share any); quads whose
        // picture isn't loaded yet are left out of their run.
        size_t at = 0;
        while (at < list.quads.size())
        {
            nvrhi::ITexture* image = nullptr;
            size_t end = at;
            for (; end < list.quads.size(); ++end)
            {
                const int t = list.quads[end].texture;
                if (t < 0)
                    continue;
                nvrhi::ITexture* wanted = size_t(t) < textures.size() ? textures[size_t(t)] : nullptr;
                if (!wanted)
                    break;   // (not loaded: drawn alone below, as nothing)
                if (image && wanted != image)
                    break;
                image = wanted;
            }
            if (end == at)
            {
                ++at;   // a picture not loaded yet: skipped
                continue;
            }
            shader::UiConstants constants = Zeroed<shader::UiConstants>();
            constants.size = { viewport.width(), viewport.height() };
            constants.firstQuad = uint32_t(at);
            commandList->writeBuffer(m_constants, &constants, sizeof(constants));
            nvrhi::GraphicsState state;
            state.pipeline = m_pipeline;
            state.framebuffer = framebuffer;
            state.bindings = { SetFor(image ? image : m_white.Get()) };
            state.viewport.addViewport(viewport);
            state.viewport.addScissorRect(nvrhi::Rect(viewport));
            commandList->setGraphicsState(state);
            nvrhi::DrawArguments args;
            args.vertexCount = 6;
            args.instanceCount = uint32_t(end - at);
            commandList->draw(args);
            ++m_lastDraws;
            at = end;
        }
    }
}

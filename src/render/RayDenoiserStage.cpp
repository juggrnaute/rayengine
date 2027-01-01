// RayEngine - RayDenoiser in the renderer.
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserStage.h"

#include "render/RayDenoiserFile.h"
#include "render/RayDenoiserSupport.h"
#include "stats/Profiler.h"

#include <donut/core/log.h>
#include <donut/engine/ShaderFactory.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace ray
{
    namespace
    {
        struct RendererConstants
        {
            uint32_t width, height, outputWidth, outputHeight;
            float pixelAngle;   // a rendered pixel's height as an angle (option footprint_inputs)
            uint32_t glassOutOfFactor;   // the check 65536: glass and water left out of the light's factors (Gather)
        };
        // As Renderer.hlsl's UpscaleConstants; the settings as upsample.py's defaults.
        struct UpscaleConstants
        {
            uint32_t width, height, outputWidth, outputHeight;
            float jitterX, jitterY, sharpness, historyCap, floor;
            uint32_t restart;
        };
    }

    std::string RayDenoiserStage::Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders,
                                       const std::string& weightsPath, bool half, const std::vector<std::string>& halfLayers,
                                       bool joinedInput, const std::string& watch, float exposureFloor,
                                       int inputDither)
    {
        m_device = device;
        m_ready = false;
        auto fail = [&](std::string why) {
            m_status = std::move(why);
            return m_status;
        };
        const RayDenoiserSupport support = QueryRayDenoiserSupport(device);
        if (!support.CanRun())
            return fail("RayDenoiser " + support.Describe());
        std::ifstream in(weightsPath, std::ios::binary);
        if (!in)
            return fail("RayDenoiser's network isn't there: " + weightsPath + " (give one with --raydenoiser <file>)");
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        RayDenoiserFile file;
        if (std::string why = ParseRayDenoiserFile(bytes, file); !why.empty())
            return fail(weightsPath + ": " + why);
        m_network.SetHalfLayers(halfLayers);
        m_network.SetSplitInput(!joinedInput);
        m_network.SetWatch(watch);
        if (inputDither >= 0)
            m_temporal.SetInputDither(uint32_t(inputDither));
        if (exposureFloor >= 0.f)
            m_temporal.SetExposureFloor(exposureFloor);
        if (std::string why = m_network.Load(device, shaders, file, support.int8 && !half ? support.int8K : 0); !why.empty())
            return fail(why);
        if (std::string why = m_temporal.Load(device, shaders); !why.empty())
            return fail(why);

        // (A network trained with the coupling is wrong without it; any other only loses the check.)
        if (std::string why = m_coupling.Load(device, shaders); !why.empty())
        {
            if (file.couple)
                return fail("RayDenoiser: " + why);
            donut::log::warning("RayDenoiser: %s.", why.c_str());
        }

        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(RendererConstants)) };
        for (uint32_t i = 0; i < 5; ++i)
            layout.bindings.push_back(nvrhi::BindingLayoutItem::Texture_SRV(i));
        for (uint32_t i = 8; i < 14; ++i)   // (the F0 and the two noisy lights: Gather's surface inputs; the factors: demod;
                                            // the reflections' motion: option specular_history)
            layout.bindings.push_back(nvrhi::BindingLayoutItem::Texture_SRV(i));
        layout.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_SRV(5));
        layout.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_UAV(0));
        layout.bindings.push_back(nvrhi::BindingLayoutItem::Texture_UAV(1));
        m_layout = device->createBindingLayout(layout);
        auto make = [&](const char* entry, nvrhi::ComputePipelineHandle& pipeline) {
            nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Renderer.hlsl", entry, nullptr,
                                                              nvrhi::ShaderType::Compute);
            if (!shader)
                return false;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            pipeline = device->createComputePipeline(desc);
            return bool(pipeline);
        };
        if (!make("Gather_main", m_gather) || !make("Show_main", m_show))
            return fail("its renderer shaders aren't there (shaders/raydenoiser/Renderer.hlsl)");
        {
            nvrhi::BindingLayoutDesc up;
            up.visibility = nvrhi::ShaderType::Compute;
            up.bindings = {
                nvrhi::BindingLayoutItem::PushConstants(1, sizeof(UpscaleConstants)),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(5),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(6),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(7),
                nvrhi::BindingLayoutItem::Texture_UAV(1),
                nvrhi::BindingLayoutItem::RawBuffer_UAV(2),
            };
            m_upscaleLayout = device->createBindingLayout(up);
            // (RAY_UPSCALE_PASS: its push constants are g_Upscale, Vulkan's one block an entry point; Shaders.cfg.)
            const std::vector<donut::engine::ShaderMacro> upscaleDefines = { { "RAY_UPSCALE_PASS", "1" } };
            nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Renderer.hlsl", "Upscale_main", &upscaleDefines,
                                                              nvrhi::ShaderType::Compute);
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_upscaleLayout };
            m_upscale = shader ? device->createComputePipeline(desc) : nullptr;
            if (!m_upscale)
                return fail("its enlarging shader isn't there (Renderer.hlsl's Upscale_main)");
        }
        {
            // The FSR 3.1 choice of enlarging (render/FsrUpscaler): its three images made from RayDenoiser's picture, the
            // depth and the motion. If FSR can't run here, RayDenoiser still does, with its own enlarging.
            nvrhi::BindingLayoutDesc fsr;
            fsr.visibility = nvrhi::ShaderType::Compute;
            fsr.bindings = {
                nvrhi::BindingLayoutItem::PushConstants(0, sizeof(RendererConstants)),
                nvrhi::BindingLayoutItem::Texture_SRV(3),
                nvrhi::BindingLayoutItem::Texture_SRV(4),
                nvrhi::BindingLayoutItem::RawBuffer_SRV(5),
                nvrhi::BindingLayoutItem::Texture_UAV(3),
                nvrhi::BindingLayoutItem::Texture_UAV(4),
                nvrhi::BindingLayoutItem::Texture_UAV(5),
            };
            m_fsrLayout = device->createBindingLayout(fsr);
            nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Renderer.hlsl", "FsrInputs_main", nullptr,
                                                              nvrhi::ShaderType::Compute);
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_fsrLayout };
            m_fsrInputs = shader ? device->createComputePipeline(desc) : nullptr;
            const std::string why = m_fsrInputs ? m_fsr.Load(device) : std::string("its inputs shader isn't there");
            m_fsrWhyNot = why;
        }
        m_centred = std::find(file.options.begin(), file.options.end(), "centred_target") != file.options.end();
        m_jittered = file.jittered;

        nvrhi::TextureDesc placeholder;
        placeholder.width = placeholder.height = 1;
        placeholder.format = nvrhi::Format::RGBA16_FLOAT;
        placeholder.isUAV = true;
        placeholder.initialState = nvrhi::ResourceStates::UnorderedAccess;
        placeholder.keepInitialState = true;
        placeholder.debugName = "RayDenoiser placeholder";
        m_placeholder = device->createTexture(placeholder);

        m_sets.clear();
        m_width = m_height = 0;
        m_ready = true;
        const uint32_t eight = m_network.EightBitLayers();
        m_status = file.source + ", trained " + std::to_string(file.step) + " steps, " +
                   (eight ? std::to_string(eight) + " of " + std::to_string(file.layers.size()) + " layers in 8 bits"
                          : std::string("half precision")) +
                   (file.blend ? ", blend" : "") + (file.couple ? ", light coupling" : "") + (file.historyLength ? ", history length" : "") + (file.closestDepth ? ", closest depth" : "") + " (" + std::filesystem::path(weightsPath).filename().string() + ")";
        return {};
    }

    void RayDenoiserStage::Render(nvrhi::ICommandList* commandList, Profiler* profiler, const Images& images,
                                  float jitterX, float jitterY, bool restart)
    {
        if (!m_ready || !images.output)
            return;
        // (At the render size: the G-buffer's. The output may be larger: Performance.)
        const nvrhi::TextureDesc& desc = images.viewZ->getDesc();
        const nvrhi::TextureDesc& outputDesc = images.output->getDesc();
        if (desc.width != m_width || desc.height != m_height || outputDesc.width != m_outputWidth ||
            outputDesc.height != m_outputHeight)
        {
            m_width = desc.width;
            m_height = desc.height;
            m_outputWidth = outputDesc.width;
            m_outputHeight = outputDesc.height;
            m_temporal.SetSize(m_network, m_width, m_height);
            // (Without all of its buffers the first barrier on a missing one crashed: a user's, on Linux, 2026-12-26.)
            m_noMemory = !m_temporal.Made();
            if (m_noMemory)
                donut::log::error("RayDenoiser: the graphics card has no memory left for it at %u x %u, so the picture stays noisy. Close "
                                  "other programs that use it, or lower the Resolution.", m_width, m_height);
            for (nvrhi::BufferHandle& h : m_upscaleHistory)
            {
                nvrhi::BufferDesc b;
                b.byteSize = std::max<uint64_t>(uint64_t(m_outputWidth) * m_outputHeight * 32, 16);
                b.canHaveRawViews = true;
                b.canHaveUAVs = true;
                b.debugName = "RayDenoiser enlarging history";
                b.initialState = nvrhi::ResourceStates::UnorderedAccess;
                b.keepInitialState = true;
                h = m_device->createBuffer(b);
            }
            m_fsrColour = m_fsrDepth = m_fsrMotion = nullptr;
            if (m_fsr.Ready() && (m_outputWidth != m_width || m_outputHeight != m_height || m_jittered))
            {
                auto make = [&](nvrhi::Format format, const char* name) {
                    nvrhi::TextureDesc t;
                    t.width = m_width;
                    t.height = m_height;
                    t.format = format;
                    t.isUAV = true;
                    t.initialState = nvrhi::ResourceStates::UnorderedAccess;
                    t.keepInitialState = true;
                    t.debugName = name;
                    return m_device->createTexture(t);
                };
                m_fsrColour = make(nvrhi::Format::RGBA16_FLOAT, "FSR colour");
                m_fsrDepth = make(nvrhi::Format::R32_FLOAT, "FSR depth");
                m_fsrMotion = make(nvrhi::Format::RG16_FLOAT, "FSR motion");
            }
            m_sets.clear();
            restart = true;
        }
        if (m_noMemory)
            return;

        const Sets* sets = nullptr;
        for (const Sets& s : m_sets)
            if (s.images.output == images.output && s.images.gbufferDiffuse == images.gbufferDiffuse &&
                s.images.gbufferNormal == images.gbufferNormal && s.images.viewZ == images.viewZ &&
                s.images.motion == images.motion && s.images.gbufferSpecular == images.gbufferSpecular &&
                s.images.diffuseLighting == images.diffuseLighting && s.images.specularLighting == images.specularLighting &&
                s.images.diffuseFactor == images.diffuseFactor && s.images.specularFactor == images.specularFactor &&
                s.images.specularMotion == images.specularMotion && s.images.directChoice == images.directChoice &&
                s.inputs == m_temporal.Inputs())
                sets = &s;
        if (!sets)
        {
            if (m_sets.size() >= 8)
                m_sets.clear();
            Sets s;
            s.images = images;
            s.inputs = m_temporal.Inputs();
            nvrhi::BindingSetDesc gather;
            gather.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(RendererConstants)),
                nvrhi::BindingSetItem::Texture_SRV(0, images.output),
                nvrhi::BindingSetItem::Texture_SRV(1, images.gbufferDiffuse),
                nvrhi::BindingSetItem::Texture_SRV(2, images.gbufferNormal),
                nvrhi::BindingSetItem::Texture_SRV(3, images.viewZ),
                nvrhi::BindingSetItem::Texture_SRV(4, images.motion),
                nvrhi::BindingSetItem::Texture_SRV(8, images.gbufferSpecular),
                nvrhi::BindingSetItem::Texture_SRV(9, images.diffuseLighting),
                nvrhi::BindingSetItem::Texture_SRV(10, images.specularLighting),
                nvrhi::BindingSetItem::Texture_SRV(11, images.diffuseFactor),
                nvrhi::BindingSetItem::Texture_SRV(12, images.specularFactor),
                // (No reflections' motion handed over: the surface's motion read in its place, never used without the option.)
                nvrhi::BindingSetItem::Texture_SRV(13, images.specularMotion ? images.specularMotion : images.motion),
                nvrhi::BindingSetItem::RawBuffer_SRV(5, m_temporal.Picture()),
                nvrhi::BindingSetItem::RawBuffer_UAV(0, m_temporal.Inputs()),
                nvrhi::BindingSetItem::Texture_UAV(1, m_placeholder),   // (Gather writes no texture)
            };
            s.gather = m_device->createBindingSet(gather, m_layout);
            // (Show: the output written, so not bound to be read too: its read slot takes the depth, unused there.)
            nvrhi::BindingSetDesc show = gather;
            show.bindings[1] = nvrhi::BindingSetItem::Texture_SRV(0, images.viewZ);
            show.bindings.back() = nvrhi::BindingSetItem::Texture_UAV(1, images.output);
            s.show = m_device->createBindingSet(show, m_layout);
            for (uint32_t i = 0; i < 2; ++i)
            {
                nvrhi::BindingSetDesc up;
                up.bindings = {
                    nvrhi::BindingSetItem::PushConstants(1, sizeof(UpscaleConstants)),
                    nvrhi::BindingSetItem::RawBuffer_SRV(5, m_temporal.Picture()),
                    nvrhi::BindingSetItem::RawBuffer_SRV(6, m_temporal.Inputs()),
                    nvrhi::BindingSetItem::RawBuffer_SRV(7, m_upscaleHistory[1 - i]),
                    nvrhi::BindingSetItem::Texture_UAV(1, images.output),
                    nvrhi::BindingSetItem::RawBuffer_UAV(2, m_upscaleHistory[i]),
                };
                s.upscale[i] = m_device->createBindingSet(up, m_upscaleLayout);
            }
            if (m_fsrColour)
            {
                nvrhi::BindingSetDesc fsr;
                fsr.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(RendererConstants)),
                    nvrhi::BindingSetItem::Texture_SRV(3, images.viewZ),
                    nvrhi::BindingSetItem::Texture_SRV(4, images.motion),
                    nvrhi::BindingSetItem::RawBuffer_SRV(5, m_temporal.Picture()),
                    nvrhi::BindingSetItem::Texture_UAV(3, m_fsrColour),
                    nvrhi::BindingSetItem::Texture_UAV(4, m_fsrDepth),
                    nvrhi::BindingSetItem::Texture_UAV(5, m_fsrMotion),
                };
                s.fsr = m_device->createBindingSet(fsr, m_fsrLayout);
            }
            m_sets.push_back(std::move(s));
            sets = &m_sets.back();
        }

        RendererConstants c{ m_width, m_height, outputDesc.width, outputDesc.height,
                             2.f * std::tan(0.5f * m_verticalFov) / float(std::max(m_height, 1u)),
                             (m_temporal.Tests() & 65536u) != 0 ? 1u : 0u };
        auto pass = [&](nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* set, uint32_t width, uint32_t height) {
            nvrhi::ComputeState state;
            state.pipeline = pipeline;
            state.bindings = { set };
            commandList->setComputeState(state);
            commandList->setPushConstants(&c, sizeof(c));
            commandList->dispatch((width + 7) / 8, (height + 7) / 8, 1);
        };

        // (A network trained on the jittered samples, below Native: its estimate before the blend is what's enlarged.)
        const bool belowNative = outputDesc.width != m_width || outputDesc.height != m_height;
        m_temporal.SetView(m_view == 1 ? 1u : (m_jittered && belowNative && !m_enlargePicture ? 2u : 0u));
        GpuScope whole(profiler, commandList, "Denoiser (RayDenoiser)");
        {
            GpuScope part(profiler, commandList, "  RayDenoiser: inputs, exposure");
            // (The fused passes (the author, the laptop, 2026-12-08: 3.17 to 3.07 ms, "I'll take it"): Blocks and Pack read
            // the renderer's images themselves, so Gather's eight float4s a pixel are neither written nor read back;
            // Gather where they can't run, or with check 8192.)
            RayDenoiserTemporal::FusedImages fused;
            fused.noisy = images.output;
            fused.gbufferDiffuse = images.gbufferDiffuse;
            fused.gbufferNormal = images.gbufferNormal;
            fused.viewZ = images.viewZ;
            fused.motion = images.motion;
            fused.gbufferSpecular = images.gbufferSpecular;
            fused.diffuseLighting = images.diffuseLighting;
            fused.specularLighting = images.specularLighting;
            fused.diffuseFactor = images.diffuseFactor;
            fused.specularFactor = images.specularFactor;
            fused.specularMotion = images.specularMotion;
            fused.directChoice = images.directChoice;
            const bool coupling = RayDenoiserCouples(m_network.File(), m_checks) &&
                                  m_coupling.SetSize(m_temporal.PaddedWidth(), m_temporal.PaddedHeight());
            m_temporal.SetCoupling(coupling ? m_coupling.RawCells() : nullptr, coupling ? m_coupling.Gain() : nullptr);
            if (!m_temporal.SetFused(m_fuse || coupling ? &fused : nullptr, outputDesc.width, outputDesc.height, c.pixelAngle))
                pass(m_gather, sets->gather, m_width, m_height);
            m_temporal.Expose(commandList, restart, jitterX - m_lastJitterX, jitterY - m_lastJitterY);
        }
        {
            GpuScope part(profiler, commandList, "  RayDenoiser: packing");
            m_temporal.Pack(commandList);
        }
        {
            GpuScope part(profiler, commandList, "  RayDenoiser: network");
            m_network.SetInputBytes(m_temporal.InputBytes());
            m_network.SetWatchExposure(m_temporal.Exposure());
            m_network.Run(commandList);
        }
        if (m_temporal.Coupled())
        {
            // (The light's broad level from the raw light: docs/plans/raydenoiser-light-coupling.md. The rest of it is in packing and picture.)
            GpuScope part(profiler, commandList, "  RayDenoiser: light coupling");
            m_coupling.Run(commandList, m_network.Output(), m_network.OutputPadded());
        }
        {
            GpuScope part(profiler, commandList, "  RayDenoiser: picture");
            m_temporal.Finish(commandList);
            if (outputDesc.width == m_width && outputDesc.height == m_height && !m_jittered)
                pass(m_show, sets->show, outputDesc.width, outputDesc.height);
        }
        // (Below Native; and at Native too for a network trained on the jittered samples: its picture moves with each
        // frame's jitter, so it's gathered back into place at 1x, anti-aliased, not shown as it is. 2026-12-06:
        // net7hdn "weird" at Native.)
        const bool below = outputDesc.width != m_width || outputDesc.height != m_height || m_jittered;
        bool enlarged = false;
        const bool wasFsr = m_fsrWasOn;
        if (below && m_enlarger == 1 && m_fsr.Ready() && sets->fsr)
        {
            // Or AMD's FSR 3.1 (2026-12-06). A network trained on pixel centres put its samples there, so FSR is
            // told there's no jitter; else it's the jitter as FSR counts it, how far the image moved (the opposite of
            // where the rays went, as for DLSS).
            GpuScope part(profiler, commandList, "  RayDenoiser: enlarging (FSR 3.1)");
            pass(m_fsrInputs, sets->fsr, m_width, m_height);
            FsrUpscaler::Frame f;
            f.colour = m_fsrColour;
            f.depth = m_fsrDepth;
            f.motion = m_fsrMotion;
            f.output = images.output;
            const bool atCentres = m_centred || m_jitterCheck == 1;
            const float sign = m_jitterCheck == 2 ? 1.f : -1.f;
            f.jitterX = atCentres ? 0.f : sign * jitterX;
            f.jitterY = atCentres ? 0.f : sign * jitterY;
            f.verticalFovRadians = m_verticalFov;
            f.reset = restart || !m_fsrWasOn;
            f.sharpening = m_sharpening;
            enlarged = m_fsr.Upscale(commandList, f);
            m_fsrWasOn = enlarged;
        }
        if (below && !enlarged)
        {
            const bool fresh = restart || wasFsr;   // (its own history is stale after FSR's frames)
            m_fsrWasOn = false;
            // Below Native: enlarged and anti-aliased over frames. A network trained on targets at pixel centres
            // already moved its picture there, so its samples are placed at the centres, not at the jitter.
            GpuScope part(profiler, commandList, "  RayDenoiser: enlarging");
            UpscaleConstants u{};
            u.width = m_width;
            u.height = m_height;
            u.outputWidth = outputDesc.width;
            u.outputHeight = outputDesc.height;
            u.jitterX = m_centred || m_jitterCheck == 1 ? 0.f : jitterX;
            u.jitterY = m_centred || m_jitterCheck == 1 ? 0.f : jitterY;
            u.sharpness = 0.5f;
            u.historyCap = m_upscaleFrames;
            u.floor = 0.02f;
            u.restart = fresh ? 1 : 0;
            nvrhi::ComputeState state;
            state.pipeline = m_upscale;
            state.bindings = { sets->upscale[m_upscaleCurrent] };
            commandList->setComputeState(state);
            commandList->setPushConstants(&u, sizeof(u));
            commandList->dispatch((u.outputWidth + 7) / 8, (u.outputHeight + 7) / 8, 1);
            m_upscaleCurrent = 1 - m_upscaleCurrent;
        }
        m_lastJitterX = jitterX;
        m_lastJitterY = jitterY;
    }
}

// RayEngine - RayDenoiser's work around the network, a frame at a time.
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserTemporal.h"

#include "render/RayDenoiserNetwork.h"
#include "render/DlssMath.h"
#include "render/RayDenoiserFile.h"

#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>

#include <algorithm>

namespace ray
{
    namespace
    {
        constexpr uint32_t kHistoryStride = 12;   // floats a pixel: the picture, the memory (8), the age (a blind network's: 4, SetSize)
    }

    std::string RayDenoiserTemporal::Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders)
    {
        m_device = device;
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Constants)) };
        for (uint32_t i = 0; i < 5; ++i)
            layout.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_SRV(i));
        for (uint32_t i = 0; i < 7; ++i)
            layout.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_UAV(i));
        m_layout = device->createBindingLayout(layout);

        auto make = [&](const char* entry, nvrhi::ComputePipelineHandle& pipeline) {
            nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Frame.hlsl", entry, nullptr,
                                                              nvrhi::ShaderType::Compute);
            if (!shader)
                return false;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            pipeline = device->createComputePipeline(desc);
            return bool(pipeline);
        };
        // The fused passes: the buffers but this frame's inputs read (it is written: u7), and the renderer's images
        // (t5 to t15, as Frame.hlsl's FUSED declares them). Missing shaders only leave the engine unfused.
        {
            nvrhi::BindingLayoutDesc fused;
            fused.visibility = nvrhi::ShaderType::Compute;
            fused.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Constants)) };
            // (t0 and u8: last frame's and this frame's depths, apart from the inputs, for the four taps a pixel.)
            for (uint32_t i = 0; i < 5; ++i)
                fused.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_SRV(i));
            for (uint32_t i = 0; i < 9; ++i)
                fused.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_UAV(i));
            fused.bindings.push_back(nvrhi::BindingLayoutItem::Texture_UAV(9));   // (the same-ray test's depths)
            fused.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_UAV(10));   // (the light coupling's: SetCoupling)
            fused.bindings.push_back(nvrhi::BindingLayoutItem::RawBuffer_SRV(17));
            for (uint32_t i = 5; i < 17; ++i)   // (t16: each pixel's chosen light, for the moving-caster rule's mark)
                fused.bindings.push_back(nvrhi::BindingLayoutItem::Texture_SRV(i));
            m_fusedLayout = device->createBindingLayout(fused);
            const std::vector<donut::engine::ShaderMacro> defines = { { "FUSED", "1" } };
            const std::vector<donut::engine::ShaderMacro> coupled = { { "FUSED", "1" }, { "COUPLED", "1" } };
            auto makeFused = [&](const char* entry, nvrhi::ComputePipelineHandle& pipeline, bool couples = false) {
                nvrhi::ShaderHandle shader = shaders.CreateShader("raydenoiser/Frame.hlsl", entry, couples ? &coupled : &defines,
                                                                  nvrhi::ShaderType::Compute);
                if (!shader || !m_fusedLayout)
                    return;
                nvrhi::ComputePipelineDesc desc;
                desc.CS = shader;
                desc.bindingLayouts = { m_fusedLayout };
                pipeline = device->createComputePipeline(desc);
            };
            makeFused("BlocksFused_main", m_blocksFused);
            makeFused("PackFused_main", m_packFused);
            makeFused("FinishFused_main", m_finishFused);
            makeFused("PackCoupled_main", m_packCoupled, true);
            makeFused("FinishCoupled_main", m_finishCoupled, true);
            auto makeStandIn = [&](const char* name) {
                nvrhi::BufferDesc desc;
                desc.byteSize = 16;
                desc.canHaveRawViews = true;
                desc.canHaveUAVs = true;
                desc.debugName = name;
                desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
                desc.keepInitialState = true;
                return device->createBuffer(desc);
            };
            m_noCells = makeStandIn("RayDenoiser no coupling cells");
            m_noGain = makeStandIn("RayDenoiser no coupling gain");
        }
        if (!make("Blocks_main", m_blocks) || !make("Exposure_main", m_exposurePass) || !make("Pack_main", m_pack) ||
            !make("Finish_main", m_finish))
            return "its frame shaders aren't there (shaders/raydenoiser/Frame.hlsl)";
        return {};
    }

    void RayDenoiserTemporal::SetSize(RayDenoiserNetwork& network, uint32_t width, uint32_t height)
    {
        network.SetSize(width, height);
        m_width = width;
        m_height = height;
        m_paddedWidth = network.Width();
        m_paddedHeight = network.Height();
        m_inChannels = network.InputPadded();
        m_outChannels = network.OutputPadded();
        m_memory = network.File().memory;
        m_blend = network.File().blend ? 1 : 0;
        m_keepCap = network.File().keepCap;
        m_historyLength = network.File().historyLength ? 1 : 0;
        m_closestDepth = network.File().closestDepth ? 1 : 0;
        m_surfaceInputs = network.File().surfaceInputs ? 1 : 0;
        m_demod = network.File().demod ? 1 : 0;
        m_footprint = network.File().footprint ? 1 : 0;
        m_trustShare = network.File().trustShare ? 64u : 0u;
        m_lightBlend = network.File().lightBlend ? 1 : 0;
        m_specularHistory = network.File().specularHistory ? 1 : 0;
        m_rawMean = network.File().rawMean ? 1 : 0;
        m_inputMask[0] = network.File().fullInputChannels ? network.File().inputMask[0] : 0;
        m_inputMask[1] = network.File().fullInputChannels ? network.File().inputMask[1] : 0;
        m_ownKeep = network.File().countKeep ? 0u : 32768u;
        m_blind = (network.File().blindEstimate ? 512u : 0u) | (network.File().crossover ? 1024u : 0u);
        // (A blind_estimate network reads its memory as zero (check 512, always on for it), so its history is the picture
        // and the age alone: 4 floats a pixel, not 12, the memory's eight neither fetched in Pack nor squashed and stored
        // in Finish. Measured on the RTX 5050 laptop, 2026-12-09: 0.15 ms less at Quality, the same picture.)
        m_historyStride = network.File().blindEstimate ? 4u : kHistoryStride;
        {
            const std::vector<std::string>& o = network.File().options;
            m_centred = std::find(o.begin(), o.end(), "centred_target") != o.end() ? 1 : 0;
        }
        m_keepAge[0] = network.File().keepAge[0];
        m_keepAge[1] = network.File().keepAge[1];
        m_current = 0;
        m_fusedSets[0] = m_fusedSets[1] = nullptr;   // (their buffers are made again below)
        m_rayDepths = nullptr;
        m_jitterPhases = 0;
        m_fusedImages = {};
        m_fused = false;
        m_networkInput = network.Input();
        m_inputStepInv = network.InputStepInv();
        m_networkOutput = network.Output();

        auto makeBuffer = [&](uint64_t bytes, const char* name) {
            nvrhi::BufferDesc desc;
            desc.byteSize = std::max<uint64_t>(bytes, 16);
            desc.canHaveRawViews = true;
            desc.canHaveUAVs = true;
            desc.debugName = name;
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.keepInitialState = true;
            return m_device->createBuffer(desc);
        };
        const uint64_t pixels = uint64_t(width) * height, padded = uint64_t(m_paddedWidth) * m_paddedHeight;
        m_inputs[0] = makeBuffer(pixels * 128, "RayDenoiser inputs A");   // (eight float4s a pixel: Renderer.hlsl's Gather)
        m_inputs[1] = makeBuffer(pixels * 128, "RayDenoiser inputs B");
        m_depths[0] = makeBuffer(pixels * 8, "RayDenoiser depths A");
        m_depths[1] = makeBuffer(pixels * 8, "RayDenoiser depths B");
        m_history[0] = makeBuffer(padded * m_historyStride * 4, "RayDenoiser history A");
        m_history[1] = makeBuffer(padded * m_historyStride * 4, "RayDenoiser history B");
        // (Option raw_mean: the raw light's mean and its count, a float4 a pixel. Without it, the short average: the
        // estimate's short mean and its wobble (Frame.hlsl, FastFrames), a float4 a pixel too.)
        m_rawMeans[0] = makeBuffer(padded * 16, "RayDenoiser raw mean or short average A");
        m_rawMeans[1] = makeBuffer(padded * 16, "RayDenoiser raw mean or short average B");
        m_blockMeans = makeBuffer(uint64_t((width + 15) / 16) * ((height + 15) / 16) * 4, "RayDenoiser blocks");
        m_exposure = makeBuffer(32, "RayDenoiser exposure");   // (3 floats; the median and the mean for the watch)
        m_picture = makeBuffer(pixels * 8, "RayDenoiser picture");   // (4 halves a pixel: Frame.hlsl's Finish)
        m_held = makeBuffer(padded * 32, "RayDenoiser held history");   // (the history through the curve and its trust; the age and the motion's length)

        for (uint32_t i = 0; i < 2; ++i)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(Constants)),
                nvrhi::BindingSetItem::RawBuffer_SRV(0, m_inputs[i]),
                nvrhi::BindingSetItem::RawBuffer_SRV(1, m_inputs[1 - i]),
                nvrhi::BindingSetItem::RawBuffer_SRV(2, m_history[1 - i]),
                nvrhi::BindingSetItem::RawBuffer_SRV(3, network.Output()),
                nvrhi::BindingSetItem::RawBuffer_SRV(4, m_rawMeans[1 - i]),
                nvrhi::BindingSetItem::RawBuffer_UAV(6, m_rawMeans[i]),
                nvrhi::BindingSetItem::RawBuffer_UAV(0, m_history[i]),
                nvrhi::BindingSetItem::RawBuffer_UAV(1, m_blockMeans),
                nvrhi::BindingSetItem::RawBuffer_UAV(2, m_exposure),
                nvrhi::BindingSetItem::RawBuffer_UAV(3, network.Input()),
                nvrhi::BindingSetItem::RawBuffer_UAV(4, m_picture),
                nvrhi::BindingSetItem::RawBuffer_UAV(5, m_held),
            };
            m_sets[i] = m_device->createBindingSet(set, m_layout);
        }
    }

    bool RayDenoiserTemporal::Made() const
    {
        for (uint32_t i = 0; i < 2; ++i)
            if (!m_inputs[i] || !m_depths[i] || !m_history[i] || !m_rawMeans[i] || !m_sets[i])
                return false;
        return m_blockMeans && m_exposure && m_picture && m_held && m_networkInput && m_networkOutput;
    }

    void RayDenoiserTemporal::SetCoupling(nvrhi::IBuffer* rawCells, nvrhi::IBuffer* gain)
    {
        if (!rawCells || !gain || !m_packCoupled || !m_finishCoupled)
            rawCells = gain = nullptr;
        if (rawCells == m_rawCells && gain == m_gain)
            return;
        m_rawCells = rawCells;
        m_gain = gain;
        m_fusedSets[0] = m_fusedSets[1] = nullptr;   // (made again by SetFused, with these)
    }

    bool RayDenoiserTemporal::SetFused(const FusedImages* images, uint32_t outputWidth, uint32_t outputHeight,
                                       float pixelAngle)
    {
        m_fused = false;
        if (!images || !m_blocksFused || !m_packFused || !m_inputs[0])
            return false;
        const FusedImages& f = *images;
        if (!f.noisy || !f.gbufferDiffuse || !f.gbufferNormal || !f.viewZ || !f.motion || !f.gbufferSpecular ||
            !f.diffuseLighting || !f.specularLighting || !f.diffuseFactor || !f.specularFactor)
            return false;
        // (The same-ray test's depths: a half a pixel for each point of the camera's jitter, which the output's size
        // sets: 16 at Native, more below it, the same bytes either way. About 32 bytes an output pixel: 66 MB at 1080p.
        // An image with a layer a point: a frame touches one layer.)
        const uint32_t phases = DlssJitterPhases(m_width, outputWidth);
        if (!m_rayDepths || phases != m_jitterPhases)
        {
            nvrhi::TextureDesc desc;
            desc.width = std::max(m_width, 1u);
            desc.height = std::max(m_height, 1u);
            desc.arraySize = RayDenoiserRayLayers(phases);
            desc.dimension = nvrhi::TextureDimension::Texture2DArray;
            desc.format = nvrhi::Format::R16_FLOAT;
            desc.isUAV = true;
            desc.debugName = "RayDenoiser ray depths";
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.keepInitialState = true;
            m_rayDepths = m_device->createTexture(desc);
            m_jitterPhases = phases;
            m_fusedSets[0] = m_fusedSets[1] = nullptr;
        }
        if (!m_rayDepths)
            return false;
        if (!m_fusedSets[0] || !(m_fusedImages == f))
        {
            for (uint32_t i = 0; i < 2; ++i)
            {
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(Constants)),
                    nvrhi::BindingSetItem::RawBuffer_SRV(0, m_depths[1 - i]),
                    nvrhi::BindingSetItem::RawBuffer_SRV(1, m_inputs[1 - i]),
                    nvrhi::BindingSetItem::RawBuffer_SRV(2, m_history[1 - i]),
                    nvrhi::BindingSetItem::RawBuffer_SRV(3, m_networkOutput),
                    nvrhi::BindingSetItem::RawBuffer_SRV(4, m_rawMeans[1 - i]),
                    nvrhi::BindingSetItem::RawBuffer_UAV(0, m_history[i]),
                    nvrhi::BindingSetItem::RawBuffer_UAV(1, m_blockMeans),
                    nvrhi::BindingSetItem::RawBuffer_UAV(2, m_exposure),
                    nvrhi::BindingSetItem::RawBuffer_UAV(3, m_networkInput),
                    nvrhi::BindingSetItem::RawBuffer_UAV(4, m_picture),
                    nvrhi::BindingSetItem::RawBuffer_UAV(5, m_held),
                    nvrhi::BindingSetItem::RawBuffer_UAV(6, m_rawMeans[i]),
                    nvrhi::BindingSetItem::RawBuffer_UAV(7, m_inputs[i]),
                    nvrhi::BindingSetItem::RawBuffer_UAV(8, m_depths[i]),
                    nvrhi::BindingSetItem::Texture_UAV(9, m_rayDepths),
                    nvrhi::BindingSetItem::RawBuffer_UAV(10, m_rawCells ? m_rawCells : m_noCells.Get()),
                    nvrhi::BindingSetItem::RawBuffer_SRV(17, m_gain ? m_gain : m_noGain.Get()),
                    nvrhi::BindingSetItem::Texture_SRV(5, f.noisy),
                    nvrhi::BindingSetItem::Texture_SRV(6, f.gbufferDiffuse),
                    nvrhi::BindingSetItem::Texture_SRV(7, f.gbufferNormal),
                    nvrhi::BindingSetItem::Texture_SRV(8, f.viewZ),
                    nvrhi::BindingSetItem::Texture_SRV(9, f.motion),
                    nvrhi::BindingSetItem::Texture_SRV(10, f.gbufferSpecular),
                    nvrhi::BindingSetItem::Texture_SRV(11, f.diffuseLighting),
                    nvrhi::BindingSetItem::Texture_SRV(12, f.specularLighting),
                    nvrhi::BindingSetItem::Texture_SRV(13, f.diffuseFactor),
                    nvrhi::BindingSetItem::Texture_SRV(14, f.specularFactor),
                    // (No reflections' motion handed over: the surface's read in its place, never used without the option.)
                    nvrhi::BindingSetItem::Texture_SRV(15, f.specularMotion ? f.specularMotion : f.motion),
                    // (No chosen lights handed over: a G-buffer image of whole numbers stands in, and the rule is off.)
                    nvrhi::BindingSetItem::Texture_SRV(16, f.directChoice ? f.directChoice : f.gbufferDiffuse),
                };
                m_fusedSets[i] = m_device->createBindingSet(set, m_fusedLayout);
            }
            m_fusedImages = f;
        }
        if (!m_fusedSets[0] || !m_fusedSets[1])
            return false;
        m_outputWidth = outputWidth;
        m_outputHeight = outputHeight;
        m_pixelAngle = pixelAngle;
        m_fused = true;
        return true;
    }

    void RayDenoiserTemporal::Dispatch(nvrhi::ICommandList* commandList, nvrhi::IComputePipeline* pipeline, uint32_t x,
                                       uint32_t y, bool fused)
    {
        // (The passes share one binding set, and nvrhi tracks a set's resources only when the set changes: without
        // these, Exposure could read the blocks and Pack the scale before the pass before had written them. The
        // first laptop check, 2026-12-04: frame 600 packed with a scale of 0.)
        nvrhi::utils::BufferUavBarrier(commandList, m_blockMeans);
        nvrhi::utils::BufferUavBarrier(commandList, m_exposure);
        nvrhi::utils::BufferUavBarrier(commandList, m_held);
        nvrhi::ComputeState state;
        state.pipeline = pipeline;
        state.bindings = { fused ? m_fusedSets[m_current] : m_sets[m_current] };
        commandList->setComputeState(state);
        commandList->setPushConstants(&m_constants, sizeof(m_constants));
        commandList->dispatch(x, y, 1);
    }

    void RayDenoiserTemporal::Expose(nvrhi::ICommandList* commandList, bool starting, float jitterShiftX, float jitterShiftY)
    {
        // (nvrhi's push constants hold 128 bytes at most: the blocks' counts are worked out in the shader, the output's
        // size packed, to stay under.)
        static_assert(sizeof(Constants) <= nvrhi::c_MaxPushConstantSize);
        Constants& c = m_constants;
        c = {};
        c.width = m_width;
        c.height = m_height;
        c.paddedWidth = m_paddedWidth;
        c.paddedHeight = m_paddedHeight;
        c.inChannels = m_inChannels;
        c.outChannels = m_outChannels;
        c.memoryStride = m_memory | (m_historyStride << 8) | (m_exposureFloor << 16) | (m_inputDither << 24) |
                         RayDenoiserCasterBits(m_tests) | RayDenoiserSurpriseBits(m_tests);   // (Frame.hlsl's ExposureFloor,
                                                                              // InputDither, CasterFrames, SurpriseRule)
        // (The network's input as signed bytes where every layer reading it runs in 8 bits; check 67108864: halves.)
        c.inputStepInv = (m_tests & 67108864u) != 0 ? 0.f : m_inputStepInv;
        c.starting = starting ? 1 : 0;
        c.jitterShiftX = starting ? 0.f : jitterShiftX;
        c.jitterShiftY = starting ? 0.f : jitterShiftY;
        const uint32_t blocksX = (m_width + 15) / 16, blocksY = (m_height + 15) / 16;   // (as Frame.hlsl's BlocksX, BlocksY)
        c.view = RayDenoiserViewWord(m_view, m_fused ? m_jitterPhases : 0u) | RayDenoiserInsideBits(m_tests);   // (Frame.hlsl's JitterPhases, InsideFrames)
        // (The keep follows the file: a network trained with the count rule (option count_keep, net9rq) blends by the
        // hand-built keep, any other by its own, learned keep (net8cq, the bundled one, and net8rq before it: the author, moving
        // shadows "a much better job"). Check 32768 swaps them, to compare.)
        c.tests = (RayDenoiserTestsWord(m_tests) ^ m_ownKeep) | m_trustShare | m_blind;
        // (One pass moves the history and blends it (2026-12-17): Finish reprojects for itself, so Pack hands it nothing
        // through Held and the short means (about 48 bytes a pixel written and read back, less). Where Finish can: the
        // fused passes, a blind network with the short history, no crossover (it reads its neighbours' Held), raw mean or
        // specular history. Check 134217728 puts it back in Pack, to compare: the picture should not change.)
        // (The light coupling is only in the fused passes with the history moved in Finish: the checks that take that apart wait.)
        if (m_rawCells)
            c.tests &= ~(3072u | 134217728u);
        m_historyInFinish = m_fused && m_finishFused && (m_blind & 512u) != 0 && (m_blind & 1024u) == 0 && m_rawMean == 0 &&
                            m_specularHistory == 0 && m_historyStride == 4u && (c.tests & (3072u | 134217728u)) == 0;
        if (m_historyInFinish)
            c.tests |= 8u;
        m_coupled = m_historyInFinish && m_rawCells;
        // (The moving-caster rule needs the direct light pass's marks: without them, its check is forced on.)
        if (!m_fused || !m_fusedImages.directChoice)
            c.tests |= 16777216u;
        c.hold = m_hold;
        c.blend = m_blend;
        c.keepCap = m_keepCap;
        c.historyLength = m_historyLength;
        c.closestDepth = m_closestDepth;
        c.keepAgeX = m_keepAge[0];
        c.keepAgeY = m_keepAge[1];
        c.ageCap = m_ageCap;
        c.surfaceInputs = m_surfaceInputs;
        c.demod = m_demod;
        c.footprint = m_footprint;
        c.lightBlend = m_lightBlend;
        c.centred = m_centred;
        c.specularHistory = m_specularHistory;
        c.rawMean = m_rawMean;
        c.outputSize = (m_outputWidth & 0xffffu) | (m_outputHeight << 16);
        c.pixelAngle = m_pixelAngle;
        c.inputMaskLow = m_inputMask[0];
        c.inputMaskHigh = m_inputMask[1];
        Dispatch(commandList, m_fused ? m_blocksFused : m_blocks, (blocksX * blocksY + 63) / 64, 1, m_fused);
        Dispatch(commandList, m_exposurePass, 1, 1);
    }

    void RayDenoiserTemporal::Pack(nvrhi::ICommandList* commandList)
    {
        Dispatch(commandList, m_coupled ? m_packCoupled : m_fused ? m_packFused : m_pack, (m_paddedWidth + 7) / 8, (m_paddedHeight + 7) / 8, m_fused);
    }

    void RayDenoiserTemporal::Finish(nvrhi::ICommandList* commandList)
    {
        Dispatch(commandList, m_coupled ? m_finishCoupled : m_historyInFinish ? m_finishFused : m_finish, (m_paddedWidth + 7) / 8, (m_paddedHeight + 7) / 8,
                 m_historyInFinish);
        m_current = 1 - m_current;
    }

    void RayDenoiserTemporal::Run(nvrhi::ICommandList* commandList, RayDenoiserNetwork& network, bool starting,
                                  float jitterShiftX, float jitterShiftY)
    {
        Expose(commandList, starting, jitterShiftX, jitterShiftY);
        Pack(commandList);
        network.SetInputBytes(InputBytes());
        network.Run(commandList);
        Finish(commandList);
    }
}

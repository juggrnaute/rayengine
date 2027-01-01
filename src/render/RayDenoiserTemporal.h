// RayEngine - RayDenoiser's work around the network, a frame at a time (docs/plans/raydenoiser-engine.md, step 3):
// shaders/raydenoiser/Frame.hlsl's passes (the exposure, the history moved along the motion and its trust, the network's
// input packed, its output turned into the picture and next frame's history) around RayDenoiserNetwork.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <algorithm>
#include <nvrhi/nvrhi.h>

#include <string>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class RayDenoiserNetwork;

    class RayDenoiserTemporal
    {
    public:
        // The renderer's images the fused passes read themselves (Renderer.hlsl's Gather reads the same).
        struct FusedImages
        {
            nvrhi::ITexture* noisy = nullptr;
            nvrhi::ITexture* gbufferDiffuse = nullptr;
            nvrhi::ITexture* gbufferNormal = nullptr;
            nvrhi::ITexture* viewZ = nullptr;
            nvrhi::ITexture* motion = nullptr;
            nvrhi::ITexture* gbufferSpecular = nullptr;
            nvrhi::ITexture* diffuseLighting = nullptr;
            nvrhi::ITexture* specularLighting = nullptr;
            nvrhi::ITexture* diffuseFactor = nullptr;
            nvrhi::ITexture* specularFactor = nullptr;
            nvrhi::ITexture* specularMotion = nullptr;
            nvrhi::ITexture* directChoice = nullptr;   // (w: the moving-caster mark, DirectShade.hlsl; none: the noisy picture stands in, no marks)
            bool operator==(const FusedImages&) const = default;
        };
        // The fused passes (docs/plans/raydenoiser-engine.md, "Speed: the list"): Blocks and Pack read the renderer's
        // images themselves, so the caller skips Gather; Pack stores the four parts of this frame's inputs later passes
        // read. images null: the unfused passes (the inputs buffer filled by Gather, or by a check). Returns whether
        // the fused passes will run (false where their shaders or an image are missing: the caller runs Gather).
        bool SetFused(const FusedImages* images, uint32_t outputWidth, uint32_t outputHeight, float pixelAngle);
        // Empty on success, else why not.
        std::string Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders);
        // The picture's size; the network sized to it (padded to 16). Forgets the history.
        void SetSize(RayDenoiserNetwork& network, uint32_t width, uint32_t height);
        // Whether the graphics card had the memory for all of it: Run nothing where it hadn't.
        [[nodiscard]] bool Made() const;

        // This frame's inputs, to fill before Run: 4 float4 a pixel, width x height: (noisy light, linear; the depth
        // along the view), (diffuse albedo; 0), (normal, -1 to 1; 0), (motion to last frame's position, pixels, xy;
        // the depth's change, z; 0). The capture's meanings (docs/capture.md).
        [[nodiscard]] nvrhi::IBuffer* Inputs() const { return m_inputs[m_current].Get(); }
        // starting: a clip's first frame or a cut (no history; the exposure afresh). jitterShift: this frame's camera
        // jitter less last frame's, pixels.
        void Run(nvrhi::ICommandList* commandList, RayDenoiserNetwork& network, bool starting, float jitterShiftX,
                 float jitterShiftY);
        // Run's parts, in this order (to time each): the exposure; the network's input; (the network); the picture.
        void Expose(nvrhi::ICommandList* commandList, bool starting, float jitterShiftX, float jitterShiftY);
        // Whether this frame's Pack writes the network's input as signed bytes (set by Expose): the network must read it
        // so (RayDenoiserNetwork::SetInputBytes) before it runs.
        [[nodiscard]] bool InputBytes() const { return m_constants.inputStepInv > 0.f; }
        void Pack(nvrhi::ICommandList* commandList);
        void Finish(nvrhi::ICommandList* commandList);
        // 0 the picture; 1 the history's trust as the picture (white where it's used), to look at.
        void SetView(uint32_t view) { m_view = view; }
        // Checks, to look at (Fable's review, 2026-12-04): tests 1 no history, 2 no memory, 4 the exposure frozen, 16 the plain depth test, 32 half must agree, 64 trust by share, 128 blend in linear light;
        // hold: a fixed share of the history kept (times its trust) after the network, 0 none.
        // (Bits 0 to 31: Frame.hlsl's Tests. Bits 32 to 35: the moving-caster rule's settings while they're tuned, the
        // frames its mark lasts and the frames it keeps (Frame.hlsl's CasterFrames, CasterRestart), handed over in
        // MemoryStride's bits 26 to 29: Tests is full, and until 2026-12-20 they shared its bits 20 and 21 with two
        // checks.)
        void SetTests(uint64_t tests, float hold) { m_tests = tests; m_hold = hold; }
        // The exposure's floor: the brightness the scale is worked out from is no less than this share of the frame's
        // mean (0 to 0.99; 0: none, the median alone, as before 2026-12-20; Frame.hlsl's ExposureFloor). In 256ths.
        // 0.15 unless set: a lamp in the dark measured a median 0.001 of the mean (the scale 923, the frame red), a
        // sunlit street 0.19, so 0.15 leaves the lit scene alone; at 0.15 the dark scene stays in the layers' ranges
        // (2026-12-20: no pink). model.py's EXPOSURE_FLOOR, the same.
        static constexpr float kExposureFloor = 0.15f;
        // The input's dither (Frame.hlsl's InputDither): 0 none, 1 the frame's light (channels 0 to 2), 2 every channel.
        // 1 unless set (2026-12-20: the faint rings left in a lamp's falloff gone with either, no grain, no
        // difference in sunlit scenes, 6.61 ms at Native: no cost to see; the light alone leaves the noise-free inputs
        // as they were). oidn_unet.py's option input_dither, the same.
        void SetInputDither(uint32_t which) { m_inputDither = which > 2u ? 0u : which; }
        void SetExposureFloor(float share) { m_exposureFloor = uint32_t(std::clamp(share, 0.f, 0.996f) * 256.f + 0.5f); }
        [[nodiscard]] uint64_t Tests() const { return m_tests; }
        void SetAgeCap(float frames) { m_ageCap = frames; }

        // The last frame run's picture: 4 halves a pixel (light, linear; 1), width x height.
        [[nodiscard]] nvrhi::IBuffer* Picture() const { return m_picture.Get(); }
        // The exposure: 3 floats (the steadied brightness, the scale to 0.18, last frame's scale).
        [[nodiscard]] nvrhi::IBuffer* Exposure() const { return m_exposure.Get(); }

        // The light coupling (RayDenoiserCoupling), before SetFused each frame: where Pack adds up the raw light and the gain Finish
        // reads; null, null: off. Only the fused passes have it, with the history moved in Finish: SetFused, then Expose, then
        // Coupled() says whether this frame has it (else the network's light is used as it is).
        void SetCoupling(nvrhi::IBuffer* rawCells, nvrhi::IBuffer* gain);
        [[nodiscard]] bool Coupled() const { return m_coupled; }
        [[nodiscard]] uint32_t PaddedWidth() const { return m_paddedWidth; }
        [[nodiscard]] uint32_t PaddedHeight() const { return m_paddedHeight; }

    private:
        nvrhi::IDevice* m_device = nullptr;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_blocks, m_exposurePass, m_pack, m_finish;
        // The fused passes: their own layout (the images, and this frame's inputs written), pipelines and sets.
        nvrhi::BindingLayoutHandle m_fusedLayout;
        nvrhi::ComputePipelineHandle m_blocksFused, m_packFused, m_finishFused, m_packCoupled, m_finishCoupled;
        nvrhi::IBuffer* m_rawCells = nullptr;   // the light coupling's (SetCoupling); null: off
        nvrhi::IBuffer* m_gain = nullptr;
        nvrhi::BufferHandle m_noCells, m_noGain;   // (stand in for them in the fused sets while it's off)
        bool m_coupled = false;                    // (this frame: Expose decides)
        bool m_historyInFinish = false;   // (this frame: Finish moves the history itself, FinishFused; Expose decides)
        nvrhi::BindingSetHandle m_fusedSets[2];
        // (The same-ray test's depths, made in SetFused, which knows the output's size and so the jitter's points.)
        nvrhi::TextureHandle m_rayDepths;
        uint32_t m_jitterPhases = 0;
        FusedImages m_fusedImages;
        nvrhi::IBuffer* m_networkInput = nullptr;    // (for the fused sets, made when the images are known)
        nvrhi::IBuffer* m_networkOutput = nullptr;
        bool m_fused = false;
        uint32_t m_outputWidth = 0, m_outputHeight = 0;
        float m_pixelAngle = 0.f;
        nvrhi::BufferHandle m_inputs[2], m_history[2], m_blockMeans, m_exposure, m_picture, m_held;
        float m_inputStepInv = 0.f;   // the network's (InputStepInv), from SetSize: 0, the input as halves
        nvrhi::BufferHandle m_depths[2];   // each pixel's depth and the glass test's, for next frame's taps (fused: Frame.hlsl's PreviousDepths)
        nvrhi::BindingSetHandle m_sets[2];      // by which of the pairs is this frame's
        uint32_t m_current = 0;
        uint32_t m_inputDither = 1;
        uint64_t m_tests = 0;
        uint32_t m_view = 0, m_exposureFloor = uint32_t(kExposureFloor * 256.f + 0.5f);
        uint32_t m_historyStride = 12;  // the history's floats a pixel (FrameConstants' HistoryStride): SetSize
        float m_hold = 0.f;
        uint32_t m_width = 0, m_height = 0, m_paddedWidth = 0, m_paddedHeight = 0;
        uint32_t m_inChannels = 0, m_outChannels = 0, m_memory = 0, m_blend = 0;
        float m_keepCap = 0.95f;
        uint32_t m_historyLength = 0, m_closestDepth = 0;
        float m_keepAge[2] = { 0.f, 0.f };
        float m_ageCap = 32.f;
        uint32_t m_surfaceInputs = 0;
        uint32_t m_demod = 0;
        uint32_t m_footprint = 0;
        uint32_t m_centred = 1;
        uint32_t m_trustShare = 0;   // option trust_share: check 64's trust, trained, always on
        uint32_t m_lightBlend = 0;   // option light_blend: the history is the light
        uint32_t m_specularHistory = 0;
        uint32_t m_rawMean = 0;      // option raw_mean: the raw light's mean kept beside the network, four inputs
        nvrhi::BufferHandle m_rawMeans[2];
        uint32_t m_inputMask[2] = { 0, 0 };   // the inputs the file keeps (0: all): a blind network's dropped at export
        uint32_t m_ownKeep = 0;      // 32768 for a network with a learned keep (no option count_keep): Frame.hlsl's check 32768, flipped
        uint32_t m_blind = 0;        // options blind_estimate (check 512) and crossover (1024): trained, always on   // option specular_history: the history fetched again along the reflection's motion
        struct Constants
        {
            uint32_t width, height, paddedWidth, paddedHeight;
            uint32_t inChannels, outChannels, memoryStride, starting;   // (the memory's channels; the history's floats from bit 8)
            float jitterShiftX, jitterShiftY;
            uint32_t view;
            uint32_t tests;
            float hold;
            uint32_t blend;
            float keepCap;
            uint32_t historyLength, closestDepth;
            float keepAgeX, keepAgeY;
            float ageCap;
            uint32_t surfaceInputs;
            uint32_t demod;
            uint32_t footprint;
            uint32_t lightBlend;
            uint32_t centred;
            uint32_t specularHistory;
            uint32_t rawMean;
            uint32_t outputSize;   // (the width, and the height from bit 16)
            float pixelAngle;
            uint32_t inputMaskLow, inputMaskHigh;
            float inputStepInv;   // not 0: the network's input as signed bytes (RayDenoiserNetwork::InputStepInv); 0: halves
        } m_constants{};   // (as Frame.hlsl's FrameConstants: this frame's, set by Expose)
        void Dispatch(nvrhi::ICommandList* commandList, nvrhi::IComputePipeline* pipeline, uint32_t x, uint32_t y,
                      bool fused = false);
    };
}

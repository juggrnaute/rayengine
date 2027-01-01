// RayEngine - RayDenoiser in the renderer (docs/plans/raydenoiser-engine.md, step 4): its weights loaded, and each frame
// the renderer's picture with no denoiser, its G-buffer's albedo and normal, the depth and the motion turned into
// RayDenoiser's inputs, the network and the work around it run, and the result written back over the picture. At the
// render size; below Native each rendered pixel fills the output pixels under it (the enlarging is step 6).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/FsrUpscaler.h"
#include "render/RayDenoiserCoupling.h"
#include "render/RayDenoiserNetwork.h"
#include "render/RayDenoiserTemporal.h"

#include <nvrhi/nvrhi.h>

#include <algorithm>
#include <string>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class RayDenoiserStage
    {
    public:
        // Reads the weights (.rdnn, tools/denoiser/export_engine.py) and makes the passes. Empty if it can run, else
        // why not, in plain words (shown as the Denoiser list's tooltip).
        // half: every layer in half precision (--raydenoiser-half); else the layers trained for 8 bits run in 8 bits.
        // halfLayers: layers in half precision though trained for 8 bits (--raydenoiser-half-layers).
        // inputDither: RayDenoiserTemporal::SetInputDither (--raydenoiser-input-dither off|light|all); under 0: its own, the light.
        // exposureFloor: RayDenoiserTemporal::SetExposureFloor (--raydenoiser-exposure-floor); under 0: its own, 0.15.
        // joinedInput: the layer joining the network's input back in rounds it again at its own, coarser step, as before
        // 2026-12-19 (--raydenoiser-joined-input; RayDenoiserNetwork::SetSplitInput).
        std::string Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders, const std::string& weightsPath,
                         bool half = false, const std::vector<std::string>& halfLayers = {}, bool joinedInput = false,
                         const std::string& watch = {}, float exposureFloor = -1.f,
                         int inputDither = -1);
        [[nodiscard]] bool Ready() const { return m_ready; }
        // Which network it runs ("net7ms, trained 1500 steps"), or why it can't.
        [[nodiscard]] const std::string& Status() const { return m_status; }

        struct Images
        {
            nvrhi::ITexture* output = nullptr;           // in: the composite with no denoiser; out: denoised
            nvrhi::ITexture* gbufferDiffuse = nullptr;   // this frame's G-buffer (render/LightingPass's)
            nvrhi::ITexture* gbufferNormal = nullptr;
            nvrhi::ITexture* viewZ = nullptr;
            nvrhi::ITexture* motion = nullptr;
            // (Option surface_inputs: the F0 (the G-buffer's specular) and the two noisy lights, for their hit distances.)
            nvrhi::ITexture* gbufferSpecular = nullptr;
            nvrhi::ITexture* diffuseLighting = nullptr;
            nvrhi::ITexture* specularLighting = nullptr;
            // (Option demod: the light factors, Composite.hlsl: the diffuse's with the fog's transmittance in w.)
            nvrhi::ITexture* diffuseFactor = nullptr;
            nvrhi::ITexture* specularFactor = nullptr;
            // (Option specular_history: where what each pixel reflects was last frame, Composite.hlsl.)
            nvrhi::ITexture* specularMotion = nullptr;
            // (The moving-caster rule: each pixel's chosen light, whose w the direct light pass marks where the light's
            // ray was stopped by something that moved. Null: no rule.)
            nvrhi::ITexture* directChoice = nullptr;
        };
        // One frame. jitter: the camera's this frame, pixels; restart: forget the history (a cut, a reset).
        void Render(nvrhi::ICommandList* commandList, Profiler* profiler, const Images& images, float jitterX,
                    float jitterY, bool restart);
        // 0 the denoised picture; 1 the history's trust instead (white where last frame's picture is used).
        void SetView(uint32_t view) { m_view = view; }
        // Below Native: how many frames the enlarging's own history counts as at most (16 by default). With a network that
        // holds most of its past itself (net7mse), the two histories stack and ghost (2026-12-04): shorter is the check.
        void SetUpscaleHistory(float frames) { m_upscaleFrames = std::max(frames, 1.f); }
        // A network that reads its history's age: the age held to this many frames (32: off).
        void SetAgeCap(float frames) { m_temporal.SetAgeCap(std::clamp(frames, 1.f, 32.f)); }
        // (Check 8192, the stage's own: the passes unfused, to compare; the rest go to the frame passes.)
        // Bits 40 to 42, the stage's too: the 8-bit layers' kernel (RayDenoiserNetwork::Kernel); 43 and 44 the light coupling (RayDenoiserCouples).
        void SetTests(uint64_t tests, float hold)
        {
            m_fuse = (tests & 8192u) == 0;
            m_network.SetKernel(RayDenoiserNetwork::Kernel((tests >> 40) & 7u));
            m_checks = tests;
            m_temporal.SetTests(tests & ~(uint64_t(31) << 40), hold);
        }
        // Below Native, which enlarging: 0 its own (Renderer.hlsl's Upscale), 1 AMD's FSR 3.1 where it runs (else its own; the
        // default: 2026-12-06, "the ghosting is ... much better", 0.41 ms on the laptop).
        void SetEnlarger(uint32_t enlarger) { m_enlarger = enlarger; }
        // The camera's vertical field of view, radians: FSR turns its depth back into distances with it.
        void SetVerticalFov(float radians) { m_verticalFov = radians; }
        // A check (2026-12-06: net7hdj's estimate flickers at Performance): a network trained on the jittered samples
        // hands the enlarging its blended picture, steadier, still at the jitter, not its estimate before the blend.
        void SetEnlargePicture(bool on) { m_enlargePicture = on; }
        // A check (2026-12-06: net7hdj flickers at Performance, not at Native): 1 the enlarging places the samples at
        // the pixel centres (no jitter), 2 FSR's jitter the other way round.
        void SetJitterCheck(uint32_t check) { m_jitterCheck = check; }
        // FSR 3.1's own sharpening, 0 to 1 (0: off).
        void SetSharpening(float amount) { m_sharpening = amount; }
        // Whether FSR 3.1 can run here, and if not why not (the Enlarging list's tooltip).
        [[nodiscard]] bool FsrReady() const { return m_fsr.Ready(); }
        [[nodiscard]] std::string FsrStatus() const { return m_fsrWhyNot.empty() ? m_fsr.Status() : m_fsrWhyNot; }

    private:
        nvrhi::IDevice* m_device = nullptr;
        bool m_ready = false;
        std::string m_status = "not loaded";
        RayDenoiserNetwork m_network;
        RayDenoiserTemporal m_temporal;
        RayDenoiserCoupling m_coupling;
        uint64_t m_checks = 0;   // (as SetTests was given them: the coupling's bits, RayDenoiserCouples)
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_gather, m_show;
        nvrhi::TextureHandle m_placeholder;   // (a write slot Gather doesn't use)
        bool m_fuse = true;                   // (the fused passes; check 8192 turns them off)
        // The enlarging below Native (Renderer.hlsl's Upscale): its own binding layout, its history at the output size
        // (8 floats a pixel), two to swap.
        nvrhi::BindingLayoutHandle m_upscaleLayout;
        nvrhi::ComputePipelineHandle m_upscale;
        nvrhi::BufferHandle m_upscaleHistory[2];
        uint32_t m_upscaleCurrent = 0, m_outputWidth = 0, m_outputHeight = 0;
        float m_upscaleFrames = 16.f;
        // The FSR 3.1 enlarging: AMD's upscaler and the three images it's handed (the render size).
        FsrUpscaler m_fsr;
        std::string m_fsrWhyNot = "not loaded";   // (empty once it loaded: then its own status)
        nvrhi::BindingLayoutHandle m_fsrLayout;
        nvrhi::ComputePipelineHandle m_fsrInputs;
        bool m_noMemory = false;   // its buffers for this size couldn't all be made: nothing runs
        nvrhi::TextureHandle m_fsrColour, m_fsrDepth, m_fsrMotion;
        uint32_t m_enlarger = 1;
        float m_verticalFov = 1.f;
        bool m_fsrWasOn = false;
        bool m_centred = false;
        bool m_jittered = false;   // trained on the jittered samples: below Native its estimate is enlarged, at the jitter
        uint32_t m_view = 0;
        bool m_enlargePicture = true;
        float m_sharpening = 1.f;
        uint32_t m_jitterCheck = 0;   // a network trained on targets at pixel centres: its picture is there, not at the jitter
        struct Sets
        {
            Images images;
            nvrhi::IBuffer* inputs = nullptr;
            nvrhi::BindingSetHandle gather, show, upscale[2], fsr;
        };
        std::vector<Sets> m_sets;   // (by the images and the input buffer bound: the G-buffers alternate)
        uint32_t m_width = 0, m_height = 0;
        float m_lastJitterX = 0, m_lastJitterY = 0;
    };
}

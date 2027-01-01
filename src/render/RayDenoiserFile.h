// RayEngine - RayDenoiser's files, read and checked without a GPU (tested): the network's weights (.rdnn) and a frame
// with PyTorch's output for it (.rdin), both written by tools/denoiser/export_engine.py on the research branch; and
// how far two outputs are apart. docs/plans/raydenoiser-engine.md.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    // Where a layer's input channels come from: the network's input or an earlier layer's output, read as it is,
    // max-pooled (2 x 2, from a picture twice the size) or upsampled (from one half the size).
    struct RayDenoiserPart
    {
        enum class Mode { Direct, Pool, Up };
        std::string from;           // "input" or an earlier layer's name
        Mode mode = Mode::Direct;
        uint32_t channels = 0;      // as trained
        uint32_t padded = 0;        // as stored: a multiple of 16
    };

    struct RayDenoiserLayer
    {
        std::string name;
        uint32_t level = 0;                     // its picture is the input's size / 2^level
        std::vector<RayDenoiserPart> parts;     // 1 or 2: its input channels, in order
        uint32_t out = 0, outPadded = 0;
        bool relu = true;
        uint64_t weightsOffset = 0, weightsBytes = 0;   // in the file's data: half, [tap][input][output], padded
        uint64_t biasesOffset = 0, biasesBytes = 0;     // half, one an output channel, padded
        float actTop = 0.f;                     // trained for 8 bits (option qat): its input range; else 0
        // Trained for 8 bits, its weights in 8 bits too (export_engine.py): signed bytes [tap][in8][output], in8 the
        // input channels rounded up to 32 (the rows past them zero), and a float scale an output channel. 0: none.
        uint64_t weights8Offset = 0, weights8Bytes = 0, scalesOffset = 0, scalesBytes = 0;
        uint32_t in8 = 0;
        [[nodiscard]] bool EightBit() const { return actTop > 0.f && weights8Bytes > 0; }
        int source[2] = { -1, -1 };             // (filled in by the check: the parts' layers, -1 the input)

        [[nodiscard]] uint32_t InPadded() const;
    };

    // A weights file as read: the recipe it was trained with, its layers and their numbers.
    struct RayDenoiserFile
    {
        std::string source;                     // the run it came from (e.g. net7ms)
        int step = 0;
        std::vector<std::string> options, inputs;
        uint32_t inputChannels = 0, inputPadded = 0, memory = 0;
        // Option blend: the last layer's fourth output, after the picture's three, is how much of the history to keep
        // (keepCap x its sigmoid x the trust); the memory follows it.
        bool blend = false;
        float keepCap = 0.95f;
        // Option history_length: the history's age rides after the memory (the twelfth float), and the age and the
        // motion's length are inputs 16 + memory and 17 + memory, and go onto the keep's logit by keepAge's two weights.
        bool historyLength = false;
        float keepAge[2] = { 0.f, 0.f };
        // Option closest_depth: the history's depth test passes where any of the four pixels round the fetch agrees, and
        // the history is fetched from those that agree.
        bool closestDepth = false;
        // Option surface_inputs: the F0 in the albedo's second three, and the roughness and the two hit distances as inputs
        // after the memory and the age and motion.
        bool surfaceInputs = false;
        // Option demod: the network reads the reflected light over its reflectance in place of the noisy picture, and its
        // estimate is multiplied by the reflectance and the rest of the picture added back before the blend.
        bool demod = false;
        // Option footprint_inputs: two inputs after the surface inputs, the reflection's blur on screen and the diffuse
        // light's hit distance over the depth (Gather's parts 5 and 6, their w).
        bool footprint = false;
        // Option specular_history: six inputs after the footprint's: last frame's picture fetched again along where what
        // the pixel reflects was (Composite.hlsl's reflections' motion, Gather's part 7 w), as its difference from the
        // noisy light times its trust; the trust; the specular share of the reflected light (part 4 w); the roughness.
        bool specularHistory = false;
        // Option blind_estimate: the network trained never seeing its history (its history, trust, memory and age read as
        // zero), the blend alone keeping it; Frame.hlsl's check 512, always on for it.
        bool couple = false;                    // option couple: trained with the light's broad level taken from the raw light (RayDenoiserCoupling)
        bool blindEstimate = false;
        // Option crossover: the picture takes only the broad band of the blended light (a 5 x 5 Gaussian of the blend's
        // difference from the estimate); the fine band is this frame's estimate. Finish's check 1024, trained, always on.
        // Inputs dropped at export (export_engine.py): a blind_estimate network reads its history's difference and trust,
        // the memory and the age as zero, so their weights do nothing and the file leaves them out (28 inputs become 15:
        // one block of 16 a pixel where there were two). fullInputChannels: the layout Pack fills (0: nothing dropped);
        // inputMask: which of them the file keeps, bit c for channel c, in order.
        uint32_t fullInputChannels = 0;
        uint32_t inputMask[2] = { 0, 0 };
        bool crossover = false;
        // Option raw_mean: the raw light the network reads, averaged over up to 32 frames beside it (reprojected, depth
        // tested; never the network's output), as four inputs after all the others (Frame.hlsl's Pack).
        bool rawMean = false;
        bool countKeep = false;                 // option count_keep: trained with the hand-built keep (the count rule), so its own keep output means nothing; without it the network's own, learned keep is used
        // Option nearest_target: trained on the jittered samples (each frame's target where its sample landed), so below
        // Native its estimate before the blend is enlarged, placed at the jitter (2026-12-06).
        bool jittered = false;
        // Option trust_share: the four-tap depth test's trust as the agreeing taps' share, 0 to 1 (check 64, trained).
        bool trustShare = false;
        // Option light_blend: with demod, the light blended over frames and this frame's reflectance multiplied in after.
        bool lightBlend = false;
        std::vector<RayDenoiserLayer> layers;   // in order; the last one's output is the network's
        std::vector<uint8_t> data;
    };

    // Reads and checks a .rdnn file's bytes (no GPU: tested). Empty if it's usable, else why not, in plain words.
    std::string ParseRayDenoiserFile(const std::vector<uint8_t>& bytes, RayDenoiserFile& file);

    // An 8-bit layer of two parts whose second is the network's input: its 8-bit weights and scales made again from
    // its half-precision ones so that the input part can be read at the input's own step (inputStep: its first
    // reader's range / 127) while the layer still scales its sums by its own (actTop / 127): the input part's weights
    // times inputStep / the layer's step, then each output channel rounded to 8 bits at its largest (as
    // export_engine.py's pack; oidn_unet.py's option split_input trains the same). The same layout as the file's.
    // Why: rounded again at the layer's coarser step, the input's light banded in a smooth falloff (the author,
    // 2026-12-19); summing the parts apart cured it at 0.23 ms, this at none. A scale moved between a layer's input
    // and its weights is cross-layer equalization's idea (Nagel et al., "Data-Free Quantization Through Weight
    // Equalization and Bias Correction", ICCV 2019). False if the layer isn't such a one.
    bool FoldInputStep(const RayDenoiserFile& file, size_t layer, float inputStep, std::vector<int8_t>& weights8,
                       std::vector<float>& scales);

    // --raydenoiser-watch's line for the log, from Watch.hlsl's counts (4 a channel: the largest value's bits, how
    // many above the range, how many under half a step, how many not zero; values: how many a channel): what the
    // layer reads against the range it rounds in, the share cut off at the top and the share rounded to nothing, and
    // the channels cut off most.
    // listFirst: also each of the first channels' largest value (the network's input: its light comes first).
    std::string DescribeRayDenoiserWatch(const std::string& layer, float top, const uint32_t* counts, uint32_t channels,
                                         uint64_t values, uint32_t listFirst = 0);

    // A frame as tools/denoiser/export_engine.py --frame writes it: "RDIN", version 1, width, height (multiples of
    // 16), the input's channels and the output's, then the input and PyTorch's output, single precision, pixel after
    // pixel with their channels side by side.
    struct RayDenoiserFrame
    {
        uint32_t width = 0, height = 0, inChannels = 0, outChannels = 0;
        std::vector<float> input, output;
    };

    // Frames in a row as tools/denoiser/export_engine.py --clip writes them (step 3): each frame's inputs as the engine
    // has them, the exposure scale run.py chose, the network's exact input and run.py's final picture.
    struct RayDenoiserClipFrame
    {
        int number = 0;
        float jitterX = 0, jitterY = 0, scale = 0;
        bool fresh = false;
        uint64_t inputs = 0, networkInput = 0, picture = 0;   // where in the data
    };
    struct RayDenoiserClip
    {
        uint32_t width = 0, height = 0, paddedWidth = 0, paddedHeight = 0, inputChannels = 0;
        std::vector<RayDenoiserClipFrame> frames;
        std::vector<uint8_t> data;
        // A frame's parts: inputs float32 [height][width][16]; the network's input float16 [padded height][padded
        // width][inputChannels]; the picture float32 [height][width][3].
        uint32_t inputParts = 4;   // float4s a pixel in its raw inputs (5 since surface_inputs: the F0; 8 since demod)
        [[nodiscard]] uint64_t InputsBytes() const { return uint64_t(width) * height * inputParts * 16; }
        [[nodiscard]] uint64_t NetworkInputBytes() const { return uint64_t(paddedWidth) * paddedHeight * inputChannels * 2; }
        [[nodiscard]] uint64_t PictureBytes() const { return uint64_t(width) * height * 3 * 4; }
    };

    // Reads a .rdclip file's bytes (no GPU: tested). Empty if usable, else why not.
    std::string ParseRayDenoiserClip(const std::vector<uint8_t>& bytes, RayDenoiserClip& clip);

    // Reads a .rdin file's bytes (no GPU: tested). Empty if usable, else why not.
    std::string ParseRayDenoiserFrame(const std::vector<uint8_t>& bytes, RayDenoiserFrame& frame);

    // How far two outputs are apart, over the first `channels` of each pixel (no GPU: tested).
    struct RayDenoiserDifference
    {
        double largest = 0, mean = 0, largestValue = 0;
        size_t notNumbers = 0;
        [[nodiscard]] bool Matches() const;   // within half precision's rounding through the layers
    };
    RayDenoiserDifference CompareRayDenoiserOutputs(const std::vector<float>& reference, uint32_t referenceChannels,
                                                    const std::vector<float>& engine, uint32_t engineChannels,
                                                    uint32_t pixels, uint32_t channels);

    // Two pictures of light compared as log(1 + light) (so a bright pixel counts no more than a dark one), over the
    // first 3 channels of each pixel; the engine's has `engineChannels` a pixel. Matches(): average under 0.01.
    struct RayDenoiserPictureDifference
    {
        double largest = 0, mean = 0;
        size_t notNumbers = 0;
        [[nodiscard]] bool Matches() const { return notNumbers == 0 && mean <= 0.01; }
    };
    RayDenoiserPictureDifference CompareRayDenoiserPictures(const float* reference, const float* engine,
                                                            uint32_t engineChannels, size_t pixels);

    // RayDenoiser's Development checks as the editor keeps them, 64 bits: the low 32 are Frame.hlsl's Tests; bits 32
    // to 35 the moving-caster rule's two settings (the frames its mark lasts, the frames it keeps), which go to the
    // shader in MemoryStride's bits 26 to 29 (Frame.hlsl's CasterFrames, CasterRestart). Tests is full, and until
    // 2026-12-20 the settings shared its bits 20 and 21 with two checks (the still count's view, the still pixels'
    // depth tests): ticking a check changed a setting, and picking a setting ticked a check.
    // The same-ray test's depths (Frame.hlsl's SameRayUpdate): a half a pixel for each point of the camera's jitter,
    // an image with a layer a point. `phases` above 255 can't be handed over (the View word's second byte): the test
    // is off, and one layer is kept for the binding.
    [[nodiscard]] constexpr uint32_t RayDenoiserRayPhases(uint32_t jitterPhases) { return jitterPhases <= 255u ? jitterPhases : 0u; }
    [[nodiscard]] constexpr uint32_t RayDenoiserRayLayers(uint32_t jitterPhases)
    {
        return RayDenoiserRayPhases(jitterPhases) != 0u ? RayDenoiserRayPhases(jitterPhases) : 1u;
    }
    [[nodiscard]] constexpr uint64_t RayDenoiserRayDepthBytes(uint64_t pixels, uint32_t jitterPhases)
    {
        return pixels * RayDenoiserRayLayers(jitterPhases) * 2u;
    }
    // Frame.hlsl's View: the view in its first byte, the jitter's points in its second (JitterPhases).
    [[nodiscard]] constexpr uint32_t RayDenoiserViewWord(uint32_t view, uint32_t jitterPhases)
    {
        return (view & 255u) | (RayDenoiserRayPhases(jitterPhases) << 8);
    }
    [[nodiscard]] constexpr uint32_t RayDenoiserTestsWord(uint64_t checks) { return uint32_t(checks); }
    [[nodiscard]] constexpr uint32_t RayDenoiserCasterBits(uint64_t checks) { return uint32_t((checks >> 32) & 15u) << 26; }
    // Bits 36 and 37: the summed surprise beside the short average (0 quick, the default; 1 calm; 3 off), in MemoryStride's bits 30
    // and 31 (Frame.hlsl's SurpriseRule).
    [[nodiscard]] constexpr uint32_t RayDenoiserSurpriseBits(uint64_t checks) { return uint32_t((checks >> 36) & 3u) << 30; }
    // Whether this frame's light is coupled (RayDenoiserCoupling): the checks' bits 43 and 44 (0: as the network was trained; 1: on;
    // 2: off), where the network can be at all: blind, its light blended before the surfaces' colours go on.
    [[nodiscard]] inline bool RayDenoiserCouples(const RayDenoiserFile& file, uint64_t checks)
    {
        const uint32_t pick = uint32_t((checks >> 43) & 3u);
        return file.demod && file.lightBlend && file.blindEstimate && !file.crossover && !file.rawMean && !file.specularHistory && (pick == 1u || (pick != 2u && file.couple));
    }
    // Bits 38 and 39: how much the inside of a moving shadow keeps (0: 8 frames, the default; 1: 4; 2: 16; 3: the rule's half a frame), in View's
    // bits 16 and 17 (Frame.hlsl's InsideFrames).
    [[nodiscard]] constexpr uint32_t RayDenoiserInsideBits(uint64_t checks) { return uint32_t((checks >> 38) & 3u) << 16; }
}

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

}

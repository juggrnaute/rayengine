// RayEngine - RayDenoiser's network on the GPU (docs/plans/raydenoiser-engine.md, step 2): a weights file (.rdnn,
// written by tools/denoiser/export_engine.py on the research branch) read, checked and run layer by layer through
// shaders/raydenoiser/Conv3x3.hlsl (Shader Model 6.10's matrix operations).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/RayDenoiserFile.h"

#include <nvrhi/nvrhi.h>

#include <string>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    // The network on the GPU for one picture size.
    class RayDenoiserNetwork
    {
    public:
        // Empty on success, else why not. The shaders come from the factory's /shaders/raydenoiser.
        // eightBitK: 0 runs every layer in half precision; 16 or 32 (RayDenoiserSupport::int8K) runs the layers trained
        // for 8 bits (RayDenoiserLayer::EightBit) in 8 bits, with that many input channels a step.
        // eightBitRows: the 8-bit kernel's group shape, rows of output (2, 4 or 8; 8 / rows strips of 16 pixels).
        std::string Load(nvrhi::IDevice* device, donut::engine::ShaderFactory& shaders, const RayDenoiserFile& file,
                         unsigned eightBitK = 0, unsigned eightBitRows = kDefaultEightBitRows);
        static constexpr unsigned kDefaultEightBitRows = 8;   // (the laptop, 2026-12-04: 8 rows 3.56 ms, 4 rows 3.67, 2 rows 4.05)
        // How many layers run in 8 bits.
        [[nodiscard]] uint32_t EightBitLayers() const;
        // How many layers' outputs are stored in 8 bits (all their readers run in 8 bits).
        [[nodiscard]] uint32_t EightBitOutputs() const;
        // The input's size; rounded up to a multiple of 16 inside (the network halves it 4 times).
        void SetSize(uint32_t width, uint32_t height);
        // Records the layers, in order. Before: the input buffer filled. After: the output buffer holds the result.
        // layerTimers: one a layer, or empty; each layer's dispatch timed in its own (the check's table).
        void Run(nvrhi::ICommandList* commandList, const std::vector<nvrhi::TimerQueryHandle>* layerTimers = nullptr);
        // Whether a layer runs in 8 bits, and whether its output is stored in 8 bits.
        [[nodiscard]] bool LayerEightBit(size_t layer) const { return layer < m_eightBit.size() && m_eightBit[layer]; }
        [[nodiscard]] bool LayerStoresEightBit(size_t layer) const { return layer < m_out8.size() && m_out8[layer]; }

        // Half precision, pixel after pixel, InputPadded() channels each, Pitch(0) pixels a row; or, while
        // SetInputBytes(true) is in force, a signed byte a channel at the step InputStepInv() gives.
        [[nodiscard]] nvrhi::IBuffer* Input() const { return m_input.Get(); }
        // 1 / the input's step where the input may be stored as signed bytes: every layer reading it runs in 8 bits,
        // and it's stored at the first one's step, so that layer's rounding happens once, when it's written (Frame.hlsl's
        // Pack), exactly as on loading; a later reader rounds the bytes again to its own step, as the network's other
        // skip connections do. 0: halves only.
        [[nodiscard]] float InputStepInv() const { return m_inputStepInv; }
        // Whether Run reads the input as signed bytes (only if InputStepInv() isn't 0). Pack must write it the same way.
        void SetInputBytes(bool bytes) { m_inputBytes = bytes && m_inputStepInv > 0.f; }
        [[nodiscard]] bool InputBytes() const { return m_inputBytes; }
        // The last layer's output, the same layout with OutputPadded() channels.
        [[nodiscard]] nvrhi::IBuffer* Output() const { return m_outputs.empty() ? nullptr : m_outputs.back().Get(); }
        [[nodiscard]] uint32_t Width(uint32_t level = 0) const { return m_width >> level; }
        [[nodiscard]] uint32_t Height(uint32_t level = 0) const { return m_height >> level; }
        [[nodiscard]] uint32_t Pitch(uint32_t level) const;
        [[nodiscard]] uint32_t InputPadded() const { return m_file.inputPadded; }
        [[nodiscard]] uint32_t OutputPadded() const { return m_file.layers.back().outPadded; }
        [[nodiscard]] const RayDenoiserFile& File() const { return m_file; }

    private:
        nvrhi::IDevice* m_device = nullptr;
        RayDenoiserFile m_file;
        nvrhi::ShaderHandle m_shaders[3];           // 1, 2 and 4 output tiles a group
        nvrhi::ComputePipelineHandle m_pipelines[3];
        nvrhi::ComputePipelineHandle m_pipelines8[3];   // the same, in 8 bits (Conv3x3_8.hlsl)
        std::vector<bool> m_eightBit;                    // a layer's: run in 8 bits
        unsigned m_rows8 = kDefaultEightBitRows;
        std::vector<bool> m_out8;                        // a layer's output stored in 8 bits (all its readers 8-bit)
        std::vector<float> m_outStep;                    // that output's step: its first reader's input step
        float m_inputStep = 0.f, m_inputStepInv = 0.f;   // the input's, as bytes (InputStepInv), 0: halves only
        bool m_inputBytes = false;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::BufferHandle m_weights;              // the file's data, as it is
        nvrhi::BufferHandle m_input;
        std::vector<nvrhi::BufferHandle> m_outputs; // one a layer (step 2: no reuse yet)
        std::vector<nvrhi::BindingSetHandle> m_sets;
        uint32_t m_width = 0, m_height = 0;
    };
}

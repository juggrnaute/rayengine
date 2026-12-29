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
        // The 8-bit layers' kernel (docs/plans/raydenoiser-fast-kernel.md). PerLayer, the default: each layer the shape of
        // Conv3x3_8Fast.hlsl that is quickest for it. To compare: Older, Conv3x3_8.hlsl, the same bytes with more reads; or every layer
        // in one shape: 8 rows and 16 output channels a wave; 4 rows and 16; 8 rows and 32 (a layer whose channels aren't a multiple
        // of 32 takes the first). May change between frames; Older where the others couldn't be made.
        // The last three: the same three shapes with the sums read from the registers, not sent out through groupshared memory
        // (docs/plans/raydenoiser-registers.md); only where the card holds a tile's elements in the order they expect (else PerLayer).
        enum class Kernel : uint32_t { PerLayer, Older, Rows8, Rows4, Rows8Wide, Rows8Registers, Rows4Registers, Rows8WideRegisters, Count };
        // What a layer of so many output channels and pixels runs (registers: whether this card can read its sums from them).
        // PerLayer by the RTX 5050 laptop's times, 2026-12-29, layer by layer at 960 x 544 and 1920 x 1088. From the registers: 8 rows x 16
        // channels everywhere, but 4 x 16 for the last layer's 16. Through groupshared memory: 64 channels are quickest 32 a wave from
        // 480 x 272 up, not at 240 x 136; the last layer in 4 rows; the rest in 8.
        [[nodiscard]] static constexpr Kernel LayerKernel(Kernel kernel, uint32_t outPadded, uint32_t pixels, bool registers)
        {
            const bool wide = outPadded % 32 == 0;
            if (kernel == Kernel::PerLayer && registers)
                return outPadded < 32 ? Kernel::Rows4Registers : Kernel::Rows8Registers;
            if (kernel == Kernel::PerLayer)
                return outPadded < 32 ? Kernel::Rows4 : wide && outPadded >= 64 && pixels >= 65536 ? Kernel::Rows8Wide : Kernel::Rows8;
            return wide ? kernel : kernel == Kernel::Rows8Wide ? Kernel::Rows8 : kernel == Kernel::Rows8WideRegisters ? Kernel::Rows8Registers : kernel;
        }
        [[nodiscard]] bool KernelReady(Kernel kernel) const
        {
            return kernel < Kernel::Rows8Registers ? kernel == Kernel::Older || m_fastReady : kernel < Kernel::Count && m_registersReady;
        }
        void SetKernel(Kernel kernel) { m_kernel = KernelReady(kernel) ? kernel : m_fastReady ? Kernel::PerLayer : Kernel::Older; }
        [[nodiscard]] Kernel ActiveKernel() const { return m_kernel; }
        [[nodiscard]] bool FastKernelReady() const { return m_fastReady; }
        [[nodiscard]] static const char* KernelName(Kernel kernel);
        static constexpr unsigned kDefaultEightBitRows = 8;   // (the laptop, 2026-12-04: 8 rows 3.56 ms, 4 rows 3.67, 2 rows 4.05)
        // Layers to run in half precision though trained for 8 bits (by name: enc_conv0 ... dec_conv0), from the next
        // Load on (--raydenoiser-half-layers). Unknown names are said in the log.
        void SetHalfLayers(std::vector<std::string> names) { m_halfLayers = std::move(names); }
        // A layer joining the network's input back in (dec_conv1a) reads that part at the input's own step, the
        // difference folded into its weights at Load (FoldInputStep, RayDenoiserFile.h; on by default; false: the
        // input rounded again at the layer's coarser step, as before 2026-12-19: --raydenoiser-joined-input).
        void SetSplitInput(bool split) { m_splitInput = split; }
        // A development readout (--raydenoiser-watch <layer>, or all; before Load): about once a second the log says
        // what that layer reads from each layer it reads against the range it rounds to 8 bits in (Watch.hlsl,
        // DescribeRayDenoiserWatch; a pooled source's values before pooling). Those sources are kept in half precision meanwhile, so the values are those before
        // rounding; the layer rounds them on loading, the picture the same. Empty: off, and nothing of it runs.
        void SetWatch(std::string layer) { m_watch = std::move(layer); }
        // The watch also says the exposure's numbers (Frame.hlsl's Exposure buffer: the blocks' median and mean, the
        // brightness used and the scale), given the buffer (RayDenoiserTemporal::Exposure) before Run. And the network's
        // input, at its first reader: as stored (bytes: how much of the 8-bit range each of its first channels uses).
        void SetWatchExposure(nvrhi::IBuffer* exposure) { m_watchExposure = exposure; }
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
        std::vector<std::string> m_halfLayers;
        bool m_splitInput = true;
        std::vector<bool> m_split;                       // a layer's: its weights folded (above)
        std::vector<uint64_t> m_foldWeights, m_foldScales;   // where in the data (after the file's own)
        std::vector<nvrhi::BindingSetHandle> m_setsFold;     // a folded layer's bindings with those
        std::string m_watch;
        struct Watch   // a watched layer's part and the layer it reads, with its counts
        {
            int layer, part, source;
            nvrhi::BufferHandle counts, back;
            nvrhi::BindingSetHandle set;
        };
        std::vector<Watch> m_watches;
        nvrhi::IBuffer* m_watchExposure = nullptr;
        nvrhi::BufferHandle m_watchExposureBack;
        bool m_watchExposureRead = false;
        [[nodiscard]] uint32_t WatchChannels(int source) const;
        nvrhi::BindingLayoutHandle m_watchLayout;
        nvrhi::ComputePipelineHandle m_watchPipeline;
        uint32_t m_watchFrame = 0;
        bool m_watchPending = false;
        void RunWatch(nvrhi::ICommandList* commandList);
        nvrhi::IDevice* m_device = nullptr;
        RayDenoiserFile m_file;
        nvrhi::ShaderHandle m_shaders[3];           // 1, 2 and 4 output tiles a group
        nvrhi::ComputePipelineHandle m_pipelines[3];
        nvrhi::ComputePipelineHandle m_pipelines8[3];   // the same, in 8 bits (Conv3x3_8.hlsl)
        nvrhi::ComputePipelineHandle m_pipelinesFast[6][3];   // Conv3x3_8Fast.hlsl's: by shape (Kernel, from Rows8) and waves (1, 2, 4)
        bool m_fastReady = false, m_registersReady = false;
        // Asks the card which thread holds which of a tile's sums: empty, or why the registers can't be read here.
        std::string ReadElements(donut::engine::ShaderFactory& shaders);
        Kernel m_kernel = Kernel::Older;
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

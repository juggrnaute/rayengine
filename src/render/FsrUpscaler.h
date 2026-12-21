// RayEngine - AMD FidelityFX Super Resolution 3.1's upscaler (MIT; the FidelityFX SDK v1.1.4), a second way to
// enlarge RayDenoiser's picture, or at Native to anti-alias it (2026-12-06: how much of Performance's blur and ghosting does a
// top-quality upscaler fix, with no training?). Windows: AMD's own signed DLLs, amd_fidelityfx_dx12.dll and
// amd_fidelityfx_vk.dll (the SDK requires applications to use them), the one for the graphics API in use. Linux, where AMD
// ships none: libray_fsr31.so, built from AMD's source (cmake/FsrLinux.cmake). Downloaded at configure time (CMakeLists.txt),
// beside the program, opened when RayDenoiser loads; if it can't run it says why not, and RayDenoiser enlarges its picture
// itself. It records into the frame's command list: nvrhi's states are set before and its bindings forgotten after.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

#include <chrono>
#include <cstdint>
#include <string>

namespace ray
{
    class FsrUpscaler
    {
    public:
        FsrUpscaler() = default;
        FsrUpscaler(const FsrUpscaler&) = delete;
        FsrUpscaler& operator=(const FsrUpscaler&) = delete;
        ~FsrUpscaler();

        // Finds AMD's DLL and checks the device. Empty if it can run, else why not, in plain words.
        std::string Load(nvrhi::IDevice* device);
        [[nodiscard]] bool Ready() const { return m_functions != nullptr && !m_broken; }
        [[nodiscard]] const std::string& Status() const { return m_status; }

        // The depth FSR is given: inverted with no far plane, near / view depth (1 at the near plane, 0 at infinity),
        // the layout its documentation recommends, as FsrInputs_main (shaders/raydenoiser/Renderer.hlsl) writes it.
        static constexpr float kNear = 0.1f;

        struct Frame
        {
            nvrhi::ITexture* colour = nullptr;   // the render size, linear light (RGBA16F)
            nvrhi::ITexture* depth = nullptr;    // the render size, as kNear says (R32F)
            nvrhi::ITexture* motion = nullptr;   // the render size, pixels to last frame, without the jitter (RG16F)
            nvrhi::ITexture* output = nullptr;   // the output size, written (needs UAV)
            float jitterX = 0.f, jitterY = 0.f;  // where this frame's samples sit in their pixels, as FSR counts it
            float verticalFovRadians = 1.f;
            bool reset = false;                  // a cut: forget the history
            float sharpening = 0.f;              // its own sharpening pass, 0 to 1 (0: off)
        };
        // False if nothing was written (the caller enlarges another way this frame).
        bool Upscale(nvrhi::ICommandList* commandList, const Frame& frame);

    private:
        void DestroyContext();

        nvrhi::IDevice* m_device = nullptr;
        void* m_module = nullptr;      // HMODULE
        void* m_functions = nullptr;   // ffxFunctions (in the .cpp, so the header needs no Windows headers)
        void* m_context = nullptr;     // ffxContext
        bool m_broken = false;         // its context couldn't be made: not tried again
        uint32_t m_renderWidth = 0, m_renderHeight = 0, m_outputWidth = 0, m_outputHeight = 0;
        uint32_t m_roomWidth = 0, m_roomHeight = 0, m_roomOutputWidth = 0, m_roomOutputHeight = 0;   // the context's
        bool m_dispatchWarned = false;
        std::chrono::steady_clock::time_point m_last{};
        std::string m_status = "not loaded";
    };
}

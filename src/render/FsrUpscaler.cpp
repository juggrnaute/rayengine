// RayEngine - AMD FidelityFX Super Resolution 3.1's upscaler (FsrUpscaler.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/FsrUpscaler.h"

#include <donut/core/log.h>

#if defined(_WIN32) && defined(RAYENGINE_WITH_FSR)
#define RAY_FSR 1
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <ffx_api/ffx_api.h>
#include <ffx_api/ffx_api_loader.h>
#include <ffx_api/ffx_upscale.h>
#include <ffx_api/dx12/ffx_api_dx12.h>
#include <windows.h>

#include <algorithm>
#include <cfloat>
#include <filesystem>
#endif

namespace ray
{
#if RAY_FSR
    namespace
    {
        ffxFunctions& Fn(void* p) { return *static_cast<ffxFunctions*>(p); }

        // FSR's own messages (its checks of what it's given, in debug builds) into the console.
        void Message(uint32_t type, const wchar_t* message)
        {
            const std::string text = std::filesystem::path(message ? message : L"").string();
            if (type == FFX_API_MESSAGE_TYPE_ERROR)
                donut::log::error("FSR 3.1: %s", text.c_str());
            else
                donut::log::warning("FSR 3.1: %s", text.c_str());
        }

        // A size room is made for, rounded up, so dragging the view's edge doesn't make the context again every frame.
        uint32_t Room(uint32_t size) { return (size + 255u) / 256u * 256u; }

        std::filesystem::path BesideExe(const wchar_t* name)
        {
            wchar_t path[MAX_PATH] = {};
            const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
            if (length == 0 || length >= MAX_PATH)
                return name;
            return std::filesystem::path(path).parent_path() / name;
        }
    }

    FsrUpscaler::~FsrUpscaler()
    {
        DestroyContext();
        delete static_cast<ffxFunctions*>(m_functions);
        if (m_module)
            FreeLibrary(static_cast<HMODULE>(m_module));
    }

    std::string FsrUpscaler::Load(nvrhi::IDevice* device)
    {
        m_device = device;
        auto fail = [&](std::string why) { m_status = why; return why; };
        if (!device || device->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            return fail("it runs on D3D12 only");
        const std::filesystem::path dll = BesideExe(L"amd_fidelityfx_dx12.dll");
        HMODULE module = LoadLibraryW(dll.c_str());
        if (!module)
            return fail("amd_fidelityfx_dx12.dll isn't beside the program");
        auto* functions = new ffxFunctions{};
        ffxLoadFunctions(functions, module);
        if (!functions->CreateContext || !functions->DestroyContext || !functions->Dispatch || !functions->Configure)
        {
            delete functions;
            FreeLibrary(module);
            return fail("amd_fidelityfx_dx12.dll is missing its functions");
        }
        m_module = module;
        m_functions = functions;
        m_status = "AMD FidelityFX Super Resolution 3.1 (amd_fidelityfx_dx12.dll)";
        return {};
    }

    void FsrUpscaler::DestroyContext()
    {
        if (!m_context)
            return;
        // (Its own images may still be in flight on the GPU.)
        if (m_device)
            m_device->waitForIdle();
        ffxContext context = m_context;
        Fn(m_functions).DestroyContext(&context, nullptr);
        m_context = nullptr;
    }

    bool FsrUpscaler::Upscale(nvrhi::ICommandList* commandList, const Frame& frame)
    {
        if (!Ready() || !frame.colour || !frame.depth || !frame.motion || !frame.output)
            return false;
        const nvrhi::TextureDesc& in = frame.colour->getDesc();
        const nvrhi::TextureDesc& out = frame.output->getDesc();
        bool reset = frame.reset || in.width != m_renderWidth || in.height != m_renderHeight ||
                     out.width != m_outputWidth || out.height != m_outputHeight;
        if (!m_context || in.width > m_roomWidth || in.height > m_roomHeight || out.width > m_roomOutputWidth ||
            out.height > m_roomOutputHeight)
        {
            DestroyContext();
            ffxCreateBackendDX12Desc backend{};
            backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
            backend.device = m_device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
            ffxCreateContextDescUpscale create{};
            create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
            create.header.pNext = &backend.header;
            // (Linear light above 1, the inverted depth with no far plane FsrInputs_main writes, and its own exposure
            // estimate: the renderer's exposure is applied after, in the tone mapping. The sizes vary under the room
            // made: dynamic resolution, as FSR calls it.)
            create.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED |
                           FFX_UPSCALE_ENABLE_DEPTH_INFINITE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE |
                           FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION;
#ifndef NDEBUG
            create.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
#endif
            create.fpMessage = &Message;
            m_roomWidth = std::max(Room(in.width), m_roomWidth);
            m_roomHeight = std::max(Room(in.height), m_roomHeight);
            m_roomOutputWidth = std::max(Room(out.width), m_roomOutputWidth);
            m_roomOutputHeight = std::max(Room(out.height), m_roomOutputHeight);
            create.maxRenderSize = { m_roomWidth, m_roomHeight };
            create.maxUpscaleSize = { m_roomOutputWidth, m_roomOutputHeight };
            ffxContext context = nullptr;
            if (Fn(m_functions).CreateContext(&context, &create.header, nullptr) != FFX_API_RETURN_OK)
            {
                donut::log::warning("FSR 3.1: couldn't make its context for %ux%u to %ux%u.", in.width, in.height, out.width, out.height);
                m_broken = true;
                m_status = "its context couldn't be made (see the console)";
                return false;
            }
            m_context = context;
            reset = true;
        }
        m_renderWidth = in.width;
        m_renderHeight = in.height;
        m_outputWidth = out.width;
        m_outputHeight = out.height;

        // nvrhi's states for FSR's reads and write, then the D3D12 command list itself; FSR returns each image to the
        // state it was given in.
        commandList->setTextureState(frame.colour, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(frame.depth, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(frame.motion, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(frame.output, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        commandList->commitBarriers();
        auto resource = [](nvrhi::ITexture* t, uint32_t state) {
            return ffxApiGetResourceDX12(static_cast<ID3D12Resource*>(t->getNativeObject(nvrhi::ObjectTypes::D3D12_Resource).pointer),
                                         state);
        };
        const auto now = std::chrono::steady_clock::now();
        const float ms = m_last == std::chrono::steady_clock::time_point{} ? 16.7f
            : std::clamp(std::chrono::duration<float, std::milli>(now - m_last).count(), 1.f, 100.f);
        m_last = now;

        ffxDispatchDescUpscale d{};
        d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        d.commandList = commandList->getNativeObject(nvrhi::ObjectTypes::D3D12_GraphicsCommandList).pointer;
        d.color = resource(frame.colour, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.depth = resource(frame.depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.motionVectors = resource(frame.motion, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.output = resource(frame.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        d.jitterOffset = { frame.jitterX, frame.jitterY };
        d.motionVectorScale = { 1.f, 1.f };   // (the renderer's motion is in rendered pixels already)
        d.renderSize = { in.width, in.height };
        d.upscaleSize = { out.width, out.height };
        d.enableSharpening = frame.sharpening > 0.f;
        d.sharpness = std::clamp(frame.sharpening, 0.f, 1.f);
        d.frameTimeDelta = ms;
        d.preExposure = 1.f;
        d.reset = reset;
        // (Inverted with no far plane: FSR wants the near plane in cameraFar and FLT_MAX in cameraNear.)
        d.cameraNear = FLT_MAX;
        d.cameraFar = kNear;
        d.cameraFovAngleVertical = frame.verticalFovRadians;
        d.viewSpaceToMetersFactor = 1.f;
        const bool done = Fn(m_functions).Dispatch(&m_context, &d.header) == FFX_API_RETURN_OK;
        // (FSR set its own descriptor heaps, pipeline and root signature: nvrhi binds its own again before the next pass.)
        commandList->clearState();
        if (!done && !m_dispatchWarned)
        {
            donut::log::warning("FSR 3.1: its dispatch failed; RayDenoiser's own enlarging is used instead.");
            m_dispatchWarned = true;
        }
        return done;
    }
#else
    FsrUpscaler::~FsrUpscaler() = default;

    std::string FsrUpscaler::Load(nvrhi::IDevice* device)
    {
        m_device = device;
#if defined(_WIN32)
        m_status = "this build has no FSR 3.1 (its files didn't download when the build was set up)";
#else
        m_status = "this build has no FSR 3.1 (Windows builds only)";
#endif
        return m_status;
    }

    void FsrUpscaler::DestroyContext() {}

    bool FsrUpscaler::Upscale(nvrhi::ICommandList*, const Frame&) { return false; }
#endif
}

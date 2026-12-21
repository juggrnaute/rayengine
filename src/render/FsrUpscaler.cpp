// RayEngine - AMD FidelityFX Super Resolution 3.1's upscaler (FsrUpscaler.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/FsrUpscaler.h"

#include <donut/core/log.h>

#if defined(RAYENGINE_WITH_FSR)
#define RAY_FSR 1
#if DONUT_WITH_VULKAN
#include "render/FsrUpscalerVulkan.h"
#endif
#include <ffx_api/ffx_api.h>
#include <ffx_api/ffx_upscale.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <ffx_api/ffx_api_loader.h>
#include <ffx_api/dx12/ffx_api_dx12.h>
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <algorithm>
#include <cfloat>
#include <filesystem>
#endif

namespace ray
{
#if RAY_FSR
    namespace
    {
#ifndef _WIN32
        // (As AMD's ffx_api_loader.h has them, which is Windows'.)
        struct ffxFunctions
        {
            PfnFfxCreateContext CreateContext;
            PfnFfxDestroyContext DestroyContext;
            PfnFfxConfigure Configure;
            PfnFfxQuery Query;
            PfnFfxDispatch Dispatch;
        };
#endif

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

        // The library beside the program, opened, and its functions; null if it isn't there or can't be opened.
        void* OpenLibrary(const std::string& name, ffxFunctions& functions)
        {
#ifdef _WIN32
            wchar_t path[MAX_PATH] = {};
            const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
            std::filesystem::path file = name;
            if (length != 0 && length < MAX_PATH)
                file = std::filesystem::path(path).parent_path() / name;
            const HMODULE module = LoadLibraryW(file.c_str());
            if (module)
                ffxLoadFunctions(&functions, module);
            return module;
#else
            std::error_code ec;
            const std::filesystem::path program = std::filesystem::read_symlink("/proc/self/exe", ec);
            const std::filesystem::path file = program.parent_path() / name;
            void* const module = std::filesystem::exists(file, ec) ? dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL) : nullptr;
            if (!module)
            {
                if (std::filesystem::exists(file, ec))
                    donut::log::warning("FSR 3.1: %s", dlerror());
                return nullptr;
            }
            functions.CreateContext = reinterpret_cast<PfnFfxCreateContext>(dlsym(module, "ffxCreateContext"));
            functions.DestroyContext = reinterpret_cast<PfnFfxDestroyContext>(dlsym(module, "ffxDestroyContext"));
            functions.Configure = reinterpret_cast<PfnFfxConfigure>(dlsym(module, "ffxConfigure"));
            functions.Query = reinterpret_cast<PfnFfxQuery>(dlsym(module, "ffxQuery"));
            functions.Dispatch = reinterpret_cast<PfnFfxDispatch>(dlsym(module, "ffxDispatch"));
            return module;
#endif
        }

        void CloseLibrary(void* module)
        {
#ifdef _WIN32
            FreeLibrary(static_cast<HMODULE>(module));
#else
            dlclose(module);
#endif
        }
    }

    // An image as FSR takes it: the graphics API's own, and the state nvrhi has it in (FSR gives it back in that one).
    static FfxApiResource Image(nvrhi::IDevice* device, nvrhi::ITexture* texture, uint32_t state)
    {
#if DONUT_WITH_VULKAN
        if (device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN)
            return FsrVulkanImage(texture, state);
#endif
        (void)device;
#ifdef _WIN32
        return ffxApiGetResourceDX12(static_cast<ID3D12Resource*>(texture->getNativeObject(nvrhi::ObjectTypes::D3D12_Resource).pointer),
                                     state);
#else
        (void)texture;
        (void)state;
        return {};
#endif
    }

    FsrUpscaler::~FsrUpscaler()
    {
        DestroyContext();
        delete static_cast<ffxFunctions*>(m_functions);
        if (m_module)
            CloseLibrary(m_module);
    }

    std::string FsrUpscaler::Load(nvrhi::IDevice* device)
    {
        m_device = device;
        auto fail = [&](std::string why) { m_status = why; return why; };
        const bool vulkan = device && device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN;
#if !DONUT_WITH_VULKAN
        if (vulkan)
            return fail("this build has no Vulkan");
#endif
        if (!device || (!vulkan && device->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12))
            return fail("it runs on DirectX 12 and Vulkan only");
#ifdef _WIN32
        // (AMD ships one library for each graphics API, with the same functions.)
        const std::string name = vulkan ? "amd_fidelityfx_vk.dll" : "amd_fidelityfx_dx12.dll";
#else
        const std::string name = "libray_fsr31.so";   // (built from AMD's source: cmake/FsrLinux.cmake)
#endif
        auto* functions = new ffxFunctions{};
        void* const module = OpenLibrary(name, *functions);
        if (!module)
        {
            delete functions;
            return fail(name + " isn't beside the program, or couldn't be opened");
        }
        if (!functions->CreateContext || !functions->DestroyContext || !functions->Dispatch || !functions->Configure)
        {
            delete functions;
            CloseLibrary(module);
            return fail(name + " is missing its functions");
        }
        m_module = module;
        m_functions = functions;
        m_status = "AMD FidelityFX Super Resolution 3.1 (" + name + ")";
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
            ffxCreateContextDescUpscale create{};
            create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
#ifdef _WIN32
            ffxCreateBackendDX12Desc backend{};
            backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
            backend.device = m_device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
            create.header.pNext = &backend.header;
#endif
#if DONUT_WITH_VULKAN
            std::shared_ptr<ffxApiHeader> backendVulkan;
            if (m_device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN)
            {
                backendVulkan = FsrVulkanBackend(m_device);
                create.header.pNext = backendVulkan.get();
            }
#endif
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

        // nvrhi's states for FSR's reads and write, then the graphics API's own command list; FSR returns each image to the
        // state it was given in.
        commandList->setTextureState(frame.colour, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(frame.depth, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(frame.motion, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(frame.output, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        commandList->commitBarriers();
        const auto now = std::chrono::steady_clock::now();
        const float ms = m_last == std::chrono::steady_clock::time_point{} ? 16.7f
            : std::clamp(std::chrono::duration<float, std::milli>(now - m_last).count(), 1.f, 100.f);
        m_last = now;

        ffxDispatchDescUpscale d{};
        d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        d.commandList = commandList->getNativeObject(m_device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN
            ? nvrhi::ObjectTypes::VK_CommandBuffer : nvrhi::ObjectTypes::D3D12_GraphicsCommandList).pointer;
        d.color = Image(m_device, frame.colour, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.depth = Image(m_device, frame.depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.motionVectors = Image(m_device, frame.motion, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.output = Image(m_device, frame.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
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
        m_status = "this build has no FSR 3.1 (its files didn't download when the build was set up, or it was switched off)";
        return m_status;
    }

    void FsrUpscaler::DestroyContext() {}

    bool FsrUpscaler::Upscale(nvrhi::ICommandList*, const Frame&) { return false; }
#endif
}

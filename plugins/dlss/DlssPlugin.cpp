// RayEngine's DLSS plugin - NVIDIA DLSS Ray Reconstruction behind the engine's denoiser plugin contract
// (include/rayengine/DenoiserPlugin.h; docs/plans/denoiser-plugins.md). Not part of the engine: built apart
// (this folder's CMakeLists.txt), installed by whoever accepts NVIDIA's terms for the libraries it loads.
//
// It calls NVIDIA Streamline (MIT) directly, hooked by hand as Donut's own integration is
// (external/donut/src/app/streamline/StreamlineIntegration.cpp, MIT: the order of calls follows it): slInit
// before the device, slSetD3DDevice after, then each frame a frame token, the constants, the tagged images, the
// options, and the evaluation. Direct3D 12 only for now (Vulkan asks for device extensions before the device is
// made, which the contract doesn't carry yet).
//
// Windows only. Nothing of NVIDIA's is in this file or this repository: Streamline's headers and libraries are
// downloaded when the plugin's build is set up.
// Copyright (c) 2026 RayEngine contributors.

#include <rayengine/DenoiserPlugin.h>

#include "ViewportSlots.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>

#include <sl.h>
#include <sl_consts.h>
#include <sl_dlss_d.h>
#include <sl_pcl.h>
#include <sl_security.h>

#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    constexpr const char* kName = "DLSS Ray Reconstruction";
    // What NVIDIA's licence asks to be shown where DLSS is used (the NVIDIA RTX SDKs License's supplement, 7.1(b)
    // and 7.2(c): the "NVIDIA Marks" on splash screens, in the about box and in a game's credits). Words only, no
    // logo. A proposal: every use of the marks needs NVIDIA's written approval before anything is distributed
    // (docs/plans/nvidia-licence.md). "\xE2\x84\xA2" is the trademark sign, "\xC2\xAE" the registered sign.
    constexpr const char* kNotice =
        "NVIDIA RTX\xE2\x84\xA2\n"
        "This software uses NVIDIA\xC2\xAE DLSS Ray Reconstruction.\n"
        "NVIDIA, RTX and DLSS are trademarks or registered trademarks of NVIDIA Corporation in the United States and other countries.";
    constexpr const char* kSplashLine = "NVIDIA RTX\xE2\x84\xA2  \xC2\xB7  NVIDIA DLSS";

    // What the plugin needs beside itself that it doesn't bring: NVIDIA's DLSS Ray Reconstruction library, under the
    // NVIDIA RTX SDKs License, fetched from NVIDIA's own DLSS repository on GitHub when the user installs it (the
    // editor's Install button shows kInstallPrompt first), with the licence's text. The tag is the DLSS version
    // Streamline 2.14.16 ships with, so the two match: the file there is the same, byte for byte, as the one in
    // Streamline's release (the author hashed both, 2026-12-08). Streamline's own libraries are MIT and come with the
    // editor beside this plugin.
    constexpr const char* kInstallPrompt =
        "DLSS Ray Reconstruction is NVIDIA's denoiser and upscaler for path-traced pictures. It runs on NVIDIA RTX graphics cards.\n"
        "\n"
        "It is NVIDIA's software, not part of RayEngine. Installing it downloads NVIDIA's DLSS library from NVIDIA's own "
        "repository on GitHub and puts it beside this plugin. Your use of it is under NVIDIA's licence (the NVIDIA RTX SDKs "
        "License), which you accept by installing it.\n"
        "\n"
        "If you ship a game that uses it, that licence asks things of you: NVIDIA's marks in the game's credits and on its "
        "splash, NVIDIA's written approval of how the marks are used, and telling NVIDIA before a commercial release.\n"
        "\n"
        "NVIDIA is under no obligation to give that approval. If you intend to ship a game with DLSS, ask NVIDIA for it "
        "early, before your game relies on their denoiser.";
    constexpr const char* kLicenceUrl = "https://github.com/NVIDIA/DLSS/blob/main/LICENSE.txt";
    constexpr RayDenoiserFile kLibrary[] = { { nullptr, "nvngx_dlssd.dll" } };
    constexpr RayDenoiserFile kLicence[] = { { nullptr, "DLSS-LICENSE.txt" } };
    constexpr RayDenoiserDownload kDownloads[] = {
        { "https://github.com/NVIDIA/DLSS/raw/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlssd.dll",
          "b49435ae346f227feafe7bbe937d88277ea0ee7323975ec06488f377fdb46cee", 46u, kLibrary, 1u },
        { "https://github.com/NVIDIA/DLSS/raw/v310.9.16/LICENSE.txt",
          "d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0", 0u, kLicence, 1u },
    };

    void (*g_log)(uint32_t level, const char* message) = nullptr;
    bool g_started = false;      // slInit succeeded
    bool g_available = false;    // DLSS-RR can run on this device
    bool g_windowed = true;
    uint32_t g_preset = 0;
    ID3D12Device* g_device = nullptr;
    std::string g_status = "DLSS Ray Reconstruction: not started";
    ViewportSlots g_viewports;   // which of Streamline's viewports a frame uses (ViewportSlots.h: why more than one)
    sl::FrameToken* g_lastFrame = nullptr;   // the last frame denoised: its present is marked when the next begins
    bool g_saidFailure = false;  // a failed frame is said once, not sixty times a second

    void Log(uint32_t level, const std::string& message)
    {
        if (g_log)
            g_log(level, message.c_str());
    }

    // Streamline's own messages, when asked for (--denoiser-log).
    void StreamlineLog(sl::LogType type, const char* message)
    {
        Log(type == sl::LogType::eError ? 2u : type == sl::LogType::eWarn ? 1u : 0u, message ? message : "");
    }

    bool Ok(sl::Result result, const char* what)
    {
        if (result == sl::Result::eOk)
            return true;
        char text[160];
        std::snprintf(text, sizeof(text), "DLSS Ray Reconstruction: %s failed (Streamline result %d)", what, int(result));
        Log(1, text);
        return false;
    }

    // The folder this library is in, where NVIDIA's libraries sit beside it.
    std::wstring OwnFolder()
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&OwnFolder), &module))
            return {};
        wchar_t path[MAX_PATH] = {};
        const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
        if (length == 0 || length >= MAX_PATH)
            return {};
        std::wstring folder(path, length);
        const size_t slash = folder.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring() : folder.substr(0, slash);
    }

    sl::float4x4 Matrix(const float m[16])
    {
        sl::float4x4 out;
        for (uint32_t row = 0; row < 4; ++row)
            out.setRow(row, sl::float4{ m[row * 4], m[row * 4 + 1], m[row * 4 + 2], m[row * 4 + 3] });
        return out;
    }

    sl::DLSSMode Mode(uint32_t mode)
    {
        switch (mode)
        {
        case RAY_DENOISER_MODE_QUALITY: return sl::DLSSMode::eMaxQuality;
        case RAY_DENOISER_MODE_BALANCED: return sl::DLSSMode::eBalanced;
        case RAY_DENOISER_MODE_PERFORMANCE: return sl::DLSSMode::eMaxPerformance;
        default: return sl::DLSSMode::eDLAA;
        }
    }

    sl::DLSSDOptions Options(sl::DLSSMode mode, uint32_t outputWidth, uint32_t outputHeight)
    {
        sl::DLSSDOptions options;
        options.mode = mode;
        options.outputWidth = outputWidth;
        options.outputHeight = outputHeight;
        options.colorBuffersHDR = sl::Boolean::eTrue;
        options.normalRoughnessMode = sl::DLSSDNormalRoughnessMode::ePacked;   // roughness in the normal's alpha
        const sl::DLSSDPreset preset = sl::DLSSDPreset(g_preset);
        options.dlaaPreset = preset;
        options.qualityPreset = preset;
        options.balancedPreset = preset;
        options.performancePreset = preset;
        options.ultraPerformancePreset = preset;
        options.ultraQualityPreset = preset;
        return options;
    }

    // An image as Streamline names it. Null: the engine has none.
    bool Resource(const RayDenoiserImage& image, sl::Resource& resource)
    {
        if (!image.resource)
            return false;
        resource = sl::Resource(sl::ResourceType::eTex2d, image.resource, nullptr, nullptr, image.state);
        return true;
    }

    // The graphics memory Streamline and DLSS ask for, made and let go here, as Donut's integration does. Without
    // these Streamline puts what it lets go in the same queue it never works through (ViewportSlots.h): an old DLSS
    // instance's memory would stay until the program quits. Let go at once is safe: the plugin frees an instance
    // only when the graphics card has finished with it.
    sl::Resource AllocateResource(const sl::ResourceAllocationDesc* wanted, void* device)
    {
        sl::Resource made = {};
        ID3D12Resource* resource = nullptr;
        if (!wanted || !device
            || FAILED(static_cast<ID3D12Device*>(device)->CreateCommittedResource(static_cast<const D3D12_HEAP_PROPERTIES*>(wanted->heap),
                D3D12_HEAP_FLAG_NONE, static_cast<const D3D12_RESOURCE_DESC*>(wanted->desc), D3D12_RESOURCE_STATES(wanted->state), nullptr,
                IID_PPV_ARGS(&resource))))
        {
            Log(1, "DLSS Ray Reconstruction: the graphics card had no memory for what it asked");
            return made;
        }
        made.type = wanted->type;
        made.native = resource;
        return made;
    }

    void ReleaseResource(sl::Resource* resource, void*)
    {
        if (resource && resource->native)
            static_cast<IUnknown*>(resource->native)->Release();
    }

    // A viewport the graphics card has finished with: the images Streamline was told about for it are untold, and
    // its DLSS instance freed.
    void FreeViewport(uint32_t number)
    {
        const sl::ViewportHandle viewport(number);
        const sl::BufferType types[] = {
            sl::kBufferTypeMotionVectors, sl::kBufferTypeDepth, sl::kBufferTypeScalingInputColor, sl::kBufferTypeAlbedo,
            sl::kBufferTypeSpecularAlbedo, sl::kBufferTypeNormalRoughness, sl::kBufferTypeSpecularMotionVectors,
            sl::kBufferTypeSpecularHitDistance, sl::kBufferTypeTransparencyLayer, sl::kBufferTypeScalingOutputColor,
        };
        sl::ResourceTag tags[10];
        for (uint32_t i = 0; i < 10; ++i)
            tags[i] = sl::ResourceTag(nullptr, types[i], sl::ResourceLifecycle::eValidUntilPresent);
        Ok(slSetTag(viewport, tags, 10, nullptr), "slSetTag (clearing)");
        Ok(slFreeResources(sl::kFeatureDLSS_RR, viewport), "slFreeResources");
    }

    int32_t BeforeDevice(const RayDenoiserHost* host)
    {
        g_log = host->log;
        g_windowed = host->windowed != 0;
        g_preset = host->preset;
        if (host->api != RAY_DENOISER_API_D3D12)
        {
            g_status = "DLSS Ray Reconstruction: this plugin runs on Direct3D 12 only";
            return 1;
        }
        const std::wstring folder = OwnFolder();
        const std::wstring interposer = folder + L"\\sl.interposer.dll";
        // NVIDIA's library, only if it is NVIDIA's: its signature checked before it is loaded, as Streamline's
        // guide asks. (It is linked by its import library, delay-loaded: this library loads without it, so the
        // engine can read what the plugin needs before any of NVIDIA's code runs; loading it here first, by its
        // full path, is what the linked calls then find.)
        if (!sl::security::verifyEmbeddedSignature(interposer.c_str()) || !LoadLibraryW(interposer.c_str()))
        {
            g_status = "DLSS Ray Reconstruction: NVIDIA's libraries aren't beside the plugin, or aren't NVIDIA's (sl.interposer.dll)";
            Log(1, g_status);
            return 1;
        }

        sl::Preferences preferences;
        preferences.renderAPI = sl::RenderAPI::eD3D12;
        preferences.applicationId = 1;   // (Streamline's default for an application without an id of NVIDIA's)
        preferences.flags |= sl::PreferenceFlags::eUseManualHooking;
        preferences.allocateCallback = &AllocateResource;
        preferences.releaseCallback = &ReleaseResource;
        static const sl::Feature features[] = { sl::kFeatureDLSS_RR, sl::kFeaturePCL };
        preferences.featuresToLoad = features;
        preferences.numFeaturesToLoad = uint32_t(sizeof(features) / sizeof(features[0]));
        static std::wstring pluginFolder;
        pluginFolder = folder;
        static const wchar_t* paths[1];
        paths[0] = pluginFolder.c_str();
        preferences.pathsToPlugins = paths;
        preferences.numPathsToPlugins = 1;
        if (host->verbose)
        {
            preferences.logLevel = sl::LogLevel::eDefault;
            preferences.logMessageCallback = &StreamlineLog;
        }
        else
            preferences.logLevel = sl::LogLevel::eOff;

        g_started = Ok(slInit(preferences, sl::kSDKVersion), "slInit");
        if (!g_started)
            g_status = "DLSS Ray Reconstruction: Streamline didn't start (--denoiser-log shows its own messages)";
        return g_started ? 0 : 1;
    }

    int32_t AfterDevice(const RayDenoiserHost* host)
    {
        if (!g_started || !host->device)
            return 0;
        g_device = static_cast<ID3D12Device*>(host->device);
        if (!Ok(slSetD3DDevice(g_device), "slSetD3DDevice"))
        {
            g_status = "DLSS Ray Reconstruction: Streamline didn't take the graphics device";
            return 0;
        }
        LUID luid = g_device->GetAdapterLuid();
        sl::AdapterInfo adapter;
        adapter.deviceLUID = reinterpret_cast<uint8_t*>(&luid);
        adapter.deviceLUIDSizeInBytes = sizeof(LUID);
        const bool supported = slIsFeatureSupported(sl::kFeatureDLSS_RR, adapter) == sl::Result::eOk;
        g_available = supported && g_windowed;
        if (g_available)
            g_status = "DLSS Ray Reconstruction: available on this GPU (Edit > Graphics Settings > Denoiser)";
        else if (supported)
            g_status = "DLSS Ray Reconstruction: supported, but not used without a window (headless runs don't use it)";
        else
            g_status = "DLSS Ray Reconstruction: not available here (it needs an NVIDIA RTX GPU and a recent driver; "
                       "--denoiser-log shows Streamline's own messages)";
        return g_available ? 1 : 0;
    }

    const char* Status(void)
    {
        return g_status.c_str();
    }

    int32_t RenderSize(uint32_t mode, uint32_t outputWidth, uint32_t outputHeight, uint32_t* renderWidth, uint32_t* renderHeight)
    {
        if (!g_available || mode == RAY_DENOISER_MODE_NATIVE)
            return 0;
        sl::DLSSDOptimalSettings optimal = {};
        if (slDLSSDGetOptimalSettings(Options(Mode(mode), outputWidth, outputHeight), optimal) != sl::Result::eOk)
            return 0;
        // (Within the output and above nothing: anything else, the engine's own scale.)
        if (optimal.optimalRenderWidth == 0 || optimal.optimalRenderHeight == 0 || optimal.optimalRenderWidth > outputWidth
            || optimal.optimalRenderHeight > outputHeight)
            return 0;
        *renderWidth = optimal.optimalRenderWidth;
        *renderHeight = optimal.optimalRenderHeight;
        return 1;
    }

    int32_t Denoise(const RayDenoiserFrame* frame)
    {
        if (!g_available || !frame->commandList || !frame->output.resource || !frame->color.resource)
            return 0;
        bool ok = true;

        // The frame, as Streamline counts them, with the markers its frame bookkeeping expects (as Donut's loop
        // sets them around a frame; its present is marked when the next frame begins, above).
        // The frame before this one has been shown by now: its present is marked, as Donut's loop marks every one.
        // (For NVIDIA's latency statistics only: Streamline's own clearing-up goes by presents through its swap
        // chain, which it never sees here, so "presentCommon() was not observed" stays in its log. ViewportSlots.h:
        // how the plugin does without.)
        if (g_lastFrame)
        {
            slPCLSetMarker(sl::PCLMarker::ePresentStart, *g_lastFrame);
            slPCLSetMarker(sl::PCLMarker::ePresentEnd, *g_lastFrame);
            g_lastFrame = nullptr;
        }
        sl::FrameToken* token = nullptr;
        const uint32_t index = frame->frameIndex;
        if (!Ok(slGetNewFrameToken(token, &index), "slGetNewFrameToken") || !token)
            return 0;
        slPCLSetMarker(sl::PCLMarker::eSimulationStart, *token);
        slPCLSetMarker(sl::PCLMarker::eSimulationEnd, *token);
        slPCLSetMarker(sl::PCLMarker::eRenderSubmitStart, *token);

        // Full resolution (DLAA) or the mode the render size was asked for. (Sizes that differ without a mode asked
        // for can't be DLAA: Quality's, the nearest.) Another mode or size takes another viewport.
        const bool enlarging = frame->outputWidth != frame->renderWidth || frame->outputHeight != frame->renderHeight;
        const sl::DLSSMode mode = !enlarging ? sl::DLSSMode::eDLAA
            : frame->mode == RAY_DENOISER_MODE_NATIVE ? sl::DLSSMode::eMaxQuality : Mode(frame->mode);
        const sl::ViewportHandle viewport(g_viewports.For(uint32_t(mode), frame->outputWidth, frame->outputHeight, frame->frameIndex, &FreeViewport));

        // The camera (row vectors; the matrices without the jitter, which is given apart, in pixels).
        sl::Constants constants;
        constants.cameraViewToClip = Matrix(frame->viewToClip);
        constants.clipToCameraView = Matrix(frame->clipToView);
        const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        constants.clipToLensClip = Matrix(identity);
        constants.clipToPrevClip = Matrix(frame->clipToPrevClip);
        constants.prevClipToClip = Matrix(frame->prevClipToClip);
        constants.jitterOffset = sl::float2{ frame->jitter[0], frame->jitter[1] };
        // (The engine's motion vectors are in pixels; Streamline wants them as fractions of the picture.)
        constants.mvecScale = sl::float2{ 1.f / float(frame->renderWidth), 1.f / float(frame->renderHeight) };
        constants.cameraPinholeOffset = sl::float2{ 0.f, 0.f };
        constants.cameraPos = sl::float3{ frame->cameraPosition[0], frame->cameraPosition[1], frame->cameraPosition[2] };
        constants.cameraUp = sl::float3{ frame->cameraUp[0], frame->cameraUp[1], frame->cameraUp[2] };
        constants.cameraRight = sl::float3{ frame->cameraRight[0], frame->cameraRight[1], frame->cameraRight[2] };
        constants.cameraFwd = sl::float3{ frame->cameraForward[0], frame->cameraForward[1], frame->cameraForward[2] };
        constants.cameraNear = frame->nearPlane;
        constants.cameraFar = frame->farPlane;
        constants.cameraFOV = frame->verticalFov;
        constants.cameraAspectRatio = frame->aspect;
        constants.depthInverted = sl::Boolean::eFalse;
        constants.cameraMotionIncluded = sl::Boolean::eTrue;
        constants.motionVectors3D = sl::Boolean::eFalse;
        constants.reset = frame->reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
        constants.orthographicProjection = sl::Boolean::eFalse;
        constants.motionVectorsDilated = sl::Boolean::eFalse;
        constants.motionVectorsJittered = sl::Boolean::eFalse;
        ok = Ok(slSetConstants(constants, *token, viewport), "slSetConstants") && ok;

        // The matrices it needs to move reflections.
        sl::DLSSDOptions options = Options(mode, frame->outputWidth, frame->outputHeight);
        options.worldToCameraView = Matrix(frame->worldToView);
        options.cameraViewToWorld = Matrix(frame->viewToWorld);
        ok = Ok(slDLSSDSetOptions(viewport, options), "slDLSSDSetOptions") && ok;

        // The images. The reflections' motion: DLSS-RR takes it either as the specular hit distance or as specular
        // motion vectors, one or the other (Streamline refuses both, and then has neither): the motion vectors
        // win when there are any.
        sl::Extent renderExtent{ 0, 0, frame->renderWidth, frame->renderHeight };
        sl::Extent outputExtent{ 0, 0, frame->outputWidth, frame->outputHeight };
        sl::Resource resources[10];
        sl::ResourceTag tags[10];
        uint32_t count = 0;
        const auto tag = [&](const RayDenoiserImage& image, sl::BufferType type, sl::Extent& extent) {
            if (count < 10 && Resource(image, resources[count]))
            {
                tags[count] = sl::ResourceTag(&resources[count], type, sl::ResourceLifecycle::eValidUntilPresent, &extent);
                ++count;
            }
        };
        tag(frame->motion, sl::kBufferTypeMotionVectors, renderExtent);
        tag(frame->depth, sl::kBufferTypeDepth, renderExtent);
        tag(frame->color, sl::kBufferTypeScalingInputColor, renderExtent);
        tag(frame->diffuseAlbedo, sl::kBufferTypeAlbedo, renderExtent);
        tag(frame->specularAlbedo, sl::kBufferTypeSpecularAlbedo, renderExtent);
        tag(frame->normalRoughness, sl::kBufferTypeNormalRoughness, renderExtent);
        if (frame->specularMotion.resource)
            tag(frame->specularMotion, sl::kBufferTypeSpecularMotionVectors, renderExtent);
        else
            tag(frame->specularHitDistance, sl::kBufferTypeSpecularHitDistance, renderExtent);
        tag(frame->fogLayer, sl::kBufferTypeTransparencyLayer, renderExtent);   // the fog: added in front, not denoised
        tag(frame->output, sl::kBufferTypeScalingOutputColor, outputExtent);
        ok = Ok(slSetTag(viewport, tags, count, static_cast<sl::CommandBuffer*>(frame->commandList)), "slSetTag") && ok;

        const sl::BaseStructure* inputs[] = { &viewport };
        ok = Ok(slEvaluateFeature(sl::kFeatureDLSS_RR, *token, inputs, 1, static_cast<sl::CommandBuffer*>(frame->commandList)),
            "slEvaluateFeature") && ok;
        slPCLSetMarker(sl::PCLMarker::eRenderSubmitEnd, *token);
        g_lastFrame = token;

        if (!ok && !g_saidFailure)
        {
            g_saidFailure = true;
            Log(1, "DLSS Ray Reconstruction: a frame failed (above); said once");
        }
        return ok ? 1 : 0;
    }

    void Shutdown(void)
    {
        // The engine has waited for the graphics card to finish first. Every DLSS instance made is freed, then
        // Streamline ends. Only where frames were denoised: before that Streamline has nothing to untell or free,
        // and before it has the device asking it to is a fault (quitting while the editor was still starting).
        g_lastFrame = nullptr;
        g_viewports.FreeAll(&FreeViewport);
        if (g_started)
            Ok(slShutdown(), "slShutdown");
        g_started = false;
        g_available = false;
        g_device = nullptr;
    }

    const RayDenoiserPlugin g_plugin = {
        RAY_DENOISER_PLUGIN_VERSION, kName, kNotice, kSplashLine, 1u,
        &BeforeDevice, &AfterDevice, &Status, &RenderSize, &Denoise, &Shutdown,
        kInstallPrompt, kLicenceUrl, kDownloads, 2u, "NVIDIA",
    };
}

extern "C" RAY_PLUGIN_EXPORT const RayDenoiserPlugin* RayDenoiserPluginGet(void)
{
    return &g_plugin;
}

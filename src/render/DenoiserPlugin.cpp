// RayEngine - a denoiser plugin, loaded (DenoiserPlugin.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/DenoiserPlugin.h"

#include "DenoiserParameters.h"
#ifdef __APPLE__
#include "render/mac/MetalFx.h"
#endif

#include "LogFile.h"

#include <donut/core/log.h>

#include <cstdio>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#if DONUT_WITH_VULKAN
#include <vulkan/vulkan.h>
#endif

using namespace donut::math;

namespace ray
{
    namespace
    {
        void* OpenLibrary(const std::filesystem::path& path, std::string& error)
        {
#if defined(_WIN32)
            // (Its own folder searched for what it loads in turn: a vendor's libraries sit beside it.)
            HMODULE module = LoadLibraryExW(path.wstring().c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if (!module)
                error = "Windows couldn't load it (error " + std::to_string(GetLastError()) + ")";
            return module;
#else
            void* handle = dlopen(path.string().c_str(), RTLD_NOW | RTLD_LOCAL);
            if (!handle)
                error = dlerror();
            return handle;
#endif
        }

        void* FindSymbol(void* handle, const char* name)
        {
#if defined(_WIN32)
            return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), name));
#else
            return dlsym(handle, name);
#endif
        }

        void CloseLibrary(void* handle)
        {
#if defined(_WIN32)
            FreeLibrary(static_cast<HMODULE>(handle));
#else
            dlclose(handle);
#endif
        }

        void PluginLog(uint32_t level, const char* message)
        {
            if (!message)
                return;
            if (level >= 2)
                donut::log::error("%s", message);
            else if (level == 1)
                donut::log::warning("%s", message);
            else
                donut::log::info("%s", message);
        }

        void Copy(float out[16], const float4x4& m)
        {
            std::memcpy(out, m.m_data, sizeof(float) * 16);
        }

        void Copy(float out[3], const float3& v)
        {
            out[0] = v.x;
            out[1] = v.y;
            out[2] = v.z;
        }

        uint32_t ContractApi(nvrhi::GraphicsAPI api)
        {
            return api == nvrhi::GraphicsAPI::VULKAN ? RAY_DENOISER_API_VULKAN : api == nvrhi::GraphicsAPI::D3D12 ? RAY_DENOISER_API_D3D12 : 0u;
        }

        // A texture as the contract names it, put in the state the contract promises (Direct3D 12: common;
        // Vulkan: general) and left there: nvrhi goes on from that state.
        RayDenoiserImage MakeImage(nvrhi::ICommandList* commandList, nvrhi::ITexture* texture)
        {
            RayDenoiserImage image = {};
            if (!texture)
                return image;
            const nvrhi::TextureDesc& desc = texture->getDesc();
            image.width = desc.width;
            image.height = desc.height;
            switch (commandList->getDevice()->getGraphicsAPI())
            {
            case nvrhi::GraphicsAPI::D3D12:
                commandList->setTextureState(texture, nvrhi::AllSubresources, nvrhi::ResourceStates::Common);
                image.resource = texture->getNativeObject(nvrhi::ObjectTypes::D3D12_Resource);
                image.state = 0u;   // D3D12_RESOURCE_STATE_COMMON (the plugin asks the resource its format)
                break;
#if DONUT_WITH_VULKAN
            case nvrhi::GraphicsAPI::VULKAN:
            {
                commandList->setTextureState(texture, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
                const auto* info = static_cast<const VkImageCreateInfo*>(texture->getNativeObject(nvrhi::ObjectTypes::VK_ImageCreateInfo).pointer);
                image.resource = texture->getNativeObject(nvrhi::ObjectTypes::VK_Image);
                image.memory = texture->getNativeObject(nvrhi::ObjectTypes::VK_DeviceMemory);
                image.view = texture->getNativeView(nvrhi::ObjectTypes::VK_ImageView, desc.format, nvrhi::TextureSubresourceSet(0, 1, 0, 1));
                image.state = uint32_t(VK_IMAGE_LAYOUT_GENERAL);
                image.nativeFormat = info ? uint32_t(info->format) : 0u;
                image.usage = info ? uint32_t(info->usage) : 0u;
                image.flags = info ? uint32_t(info->flags) : 0u;
                break;
            }
#endif
            default:
                break;
            }
            return image;
        }

        bool g_pluginRan = false;   // a plugin's BeforeDevice was called in this process
        std::unique_ptr<DenoiserPlugin> g_plugin;
        std::unique_ptr<DenoiserPlugin> g_offered;   // found, its maker's files not installed: never started
    }

    void FillDenoiserCamera(RayDenoiserFrame& frame, const DlssCamera& camera, const DlssCamera& previous, float2 jitter)
    {
        const DlssMatrices m = MakeDlssMatrices(camera, previous);
        frame.jitter[0] = jitter.x;
        frame.jitter[1] = jitter.y;
        Copy(frame.cameraPosition, camera.position);
        Copy(frame.cameraRight, camera.right);
        Copy(frame.cameraUp, camera.up);
        Copy(frame.cameraForward, camera.forward);
        frame.verticalFov = 2.f * std::atan(camera.tanHalfFovY);
        frame.aspect = camera.aspect;
        frame.nearPlane = float(DENOISER_Z_NEAR);
        frame.farPlane = float(DENOISER_Z_FAR);
        Copy(frame.worldToView, m.worldToView);
        Copy(frame.viewToWorld, m.viewToWorld);
        Copy(frame.viewToClip, m.viewToClip);
        Copy(frame.clipToView, m.clipToView);
        Copy(frame.clipToPrevClip, m.clipToPrevClip);
        Copy(frame.prevClipToClip, m.prevClipToClip);
    }

    std::vector<std::filesystem::path> DenoiserPlugin::Find(const std::filesystem::path& folder)
    {
        std::vector<std::filesystem::path> found;
        std::error_code ec;
#if defined(_WIN32)
        const char* extension = ".dll";
#elif defined(__APPLE__)
        const char* extension = ".dylib";
#else
        const char* extension = ".so";
#endif
        // (A plugin's file name ends in "Plugin": its maker's own libraries sit beside it in the same folder, where
        // the system finds them when the plugin loads, and aren't tried as plugins.)
        for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        {
            const std::string stem = it->path().stem().string();
            if (it->is_regular_file(ec) && it->path().extension() == extension && stem.size() > 6 && stem.compare(stem.size() - 6, 6, "Plugin") == 0)
                found.push_back(it->path());
        }
        std::sort(found.begin(), found.end());
        return found;
    }

    std::unique_ptr<DenoiserPlugin> DenoiserPlugin::Open(const std::filesystem::path& path, std::string& said)
    {
        std::string error;
        void* library = OpenLibrary(path, error);
        if (!library)
        {
            said = path.filename().string() + ": " + error;
            return nullptr;
        }
        const auto get = reinterpret_cast<RayDenoiserPluginGetFunction>(FindSymbol(library, RAY_DENOISER_PLUGIN_GET_NAME));
        const RayDenoiserPlugin* plugin = get ? get() : nullptr;
        if (!plugin)
            said = path.filename().string() + ": not a denoiser plugin (no " RAY_DENOISER_PLUGIN_GET_NAME ")";
        else if (plugin->version != RAY_DENOISER_PLUGIN_VERSION)
            said = path.filename().string() + ": made for version " + std::to_string(plugin->version) + " of the plugin contract, this engine has version "
                + std::to_string(RAY_DENOISER_PLUGIN_VERSION);
        else if (!plugin->name || !plugin->AfterDevice || !plugin->Status || !plugin->Denoise)
            said = path.filename().string() + ": its plugin record is incomplete";
        else
        {
            std::unique_ptr<DenoiserPlugin> made(new DenoiserPlugin());
            made->m_library = library;
            made->m_plugin = plugin;
            made->m_folder = path.parent_path().string();
            made->m_folderPath = path.parent_path();
            const auto lines = [](const char* text) {
                std::vector<std::string> out;
                std::istringstream stream(text ? text : "");
                for (std::string line; std::getline(stream, line);)
                    out.push_back(line);
                return out;
            };
            made->m_installPrompt = lines(plugin->installPrompt);
            made->m_licenceUrl = plugin->licenceUrl ? plugin->licenceUrl : "";
            if (plugin->maker && plugin->maker[0])
                made->m_makers = std::string(plugin->maker) + "'s";
            for (uint32_t i = 0; plugin->downloads && i < plugin->downloadCount; ++i)
            {
                const RayDenoiserDownload& from = plugin->downloads[i];
                PluginDownload download;
                download.url = from.url ? from.url : "";
                download.sha256 = from.sha256 ? from.sha256 : "";
                download.megabytes = from.megabytes;
                for (uint32_t f = 0; from.files && f < from.fileCount; ++f)
                {
                    const RayDenoiserFile& file = from.files[f];
                    if (!file.to)
                        continue;
                    if (file.use == RAY_DENOISER_FILE_MADE)
                        download.made.emplace_back(file.to);
                    else
                        (file.use == RAY_DENOISER_FILE_FOR_INSTALL ? download.forInstall : download.files).emplace_back(file.from ? file.from : "", file.to);
                }
                made->m_downloads.push_back(std::move(download));
            }
            made->m_name = plugin->name;
            if (plugin->notice)
            {
                std::istringstream lines(plugin->notice);
                for (std::string line; std::getline(lines, line);)
                    if (!line.empty())
                        made->m_notice.push_back(line);
            }
            made->m_splashLine = plugin->splashLine ? plugin->splashLine : "";
            made->m_status = made->m_name + ": not started";
            return made;
        }
        CloseLibrary(library);
        return nullptr;
    }

    bool DenoiserPlugin::NeedsInstall() const
    {
        std::error_code ec;
        for (const PluginDownload& download : m_downloads)
            for (const std::string& file : download.Kept())
                if (!std::filesystem::is_regular_file(m_folderPath / file, ec))
                    return true;
        return false;
    }

    std::vector<std::string> PluginDownload::Kept() const
    {
        std::vector<std::string> kept = made;
        for (const auto& file : files)
            kept.push_back(file.second);
        return kept;
    }

    PluginInstallStep DenoiserPlugin::InstallStep()
    {
        if (!m_plugin || !m_plugin->Install)
            return {};
        m_everStarted = true;
        return [install = m_plugin->Install](const std::filesystem::path& folder, std::string& error) {
            char why[512] = {};
            const std::u8string path = folder.u8string();
            if (install(reinterpret_cast<const char*>(path.c_str()), why, uint32_t(sizeof(why))) == 0)
                return true;
            error = why;
            return false;
        };
    }

    DenoiserPlugin::~DenoiserPlugin()
    {
        if (m_plugin && m_started && m_plugin->Shutdown)
            m_plugin->Shutdown();
        // A plugin that was started stays loaded until the program ends: its maker's libraries may keep pointers
        // into it (what it handed them when it started) that they use while the program exits. (Unloaded here,
        // the DLSS plugin's first run crashed in one of Streamline's libraries on exit: 2026-12-08.)
        if (m_library && !m_everStarted)
            CloseLibrary(m_library);
    }

    void DenoiserPlugin::VulkanExtensions(std::vector<std::string>& instance, std::vector<std::string>& device) const
    {
        if (!m_plugin || !m_started || m_api != nvrhi::GraphicsAPI::VULKAN)
            return;
        auto take = [](uint32_t (*list)(const char**, uint32_t), std::vector<std::string>& into) {
            if (!list)
                return;
            const uint32_t count = list(nullptr, 0);
            std::vector<const char*> names(count, nullptr);
            const uint32_t written = count ? list(names.data(), count) : 0;
            for (uint32_t i = 0; i < written && i < count; ++i)
                if (names[i] && *names[i] && std::find(into.begin(), into.end(), names[i]) == into.end())
                    into.emplace_back(names[i]);
        };
        take(m_plugin->VulkanInstanceExtensions, instance);
        take(m_plugin->VulkanDeviceExtensions, device);
    }

    bool DenoiserPlugin::BeforeDevice(nvrhi::GraphicsAPI api, bool windowed, bool verbose, uint32_t preset)
    {
        m_api = api;
        m_windowed = windowed;
        m_verbose = verbose;
        m_preset = preset;
        RayDenoiserHost host = {};
        host.api = ContractApi(api);
        host.windowed = windowed ? 1u : 0u;
        host.pluginFolder = m_folder.c_str();
        host.log = &PluginLog;
        host.verbose = verbose ? 1u : 0u;
        host.preset = preset;
        m_everStarted = true;   // (its BeforeDevice ran, whatever it answered)
        g_pluginRan = true;
        m_started = !m_plugin->BeforeDevice || m_plugin->BeforeDevice(&host) == 0;
        m_status = m_plugin->Status();
        return m_started;
    }

    void DenoiserPlugin::AfterDevice(nvrhi::IDevice* device)
    {
        if (!m_started || !device)
            return;
        RayDenoiserHost host = {};
        host.api = ContractApi(m_api);
        host.windowed = m_windowed ? 1u : 0u;
        host.pluginFolder = m_folder.c_str();
        host.log = &PluginLog;
        host.verbose = m_verbose ? 1u : 0u;
        host.preset = m_preset;
        switch (device->getGraphicsAPI())
        {
        case nvrhi::GraphicsAPI::D3D12:
            host.device = device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
            break;
        case nvrhi::GraphicsAPI::VULKAN:
            host.device = device->getNativeObject(nvrhi::ObjectTypes::VK_Device);
            host.physicalDevice = device->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice);
            host.instance = device->getNativeObject(nvrhi::ObjectTypes::VK_Instance);
            break;
        default:
            break;
        }
        m_available = m_plugin->AfterDevice(&host) == 1;
        m_status = m_plugin->Status();
    }

    uint2 DenoiserPlugin::RenderSize(QualityResolution mode, uint32_t outputWidth, uint32_t outputHeight)
    {
        m_mode = mode;
        if (mode == QualityResolution::Native || outputWidth == 0 || outputHeight == 0)
            return uint2(outputWidth, outputHeight);
        if (mode == m_askedMode && all(m_askedOutput == uint2(outputWidth, outputHeight)))
            return m_answer;
        uint2 size = ScaledRenderSize(mode, outputWidth, outputHeight);
        if (m_available && m_plugin && m_plugin->RenderSize)
        {
            uint32_t width = 0, height = 0;
            // (Within the output and above nothing: anything else, the engine's scale.)
            if (m_plugin->RenderSize(uint32_t(mode), outputWidth, outputHeight, &width, &height) != 0 && width > 0 && height > 0
                && width <= outputWidth && height <= outputHeight)
                size = uint2(width, height);
        }
        m_askedMode = mode;
        m_askedOutput = uint2(outputWidth, outputHeight);
        m_answer = size;
        return size;
    }

    bool DenoiserPlugin::Denoise(nvrhi::ICommandList* commandList, const Images& images, const DlssCamera& camera, const DlssCamera& previous,
        float2 jitter, bool reset, uint32_t frameIndex)
    {
        if (!m_available || !images.output || !images.color)
            return false;
        RayDenoiserFrame frame = {};
        frame.frameIndex = frameIndex;
        frame.reset = reset ? 1u : 0u;
        frame.renderWidth = images.color->getDesc().width;
        frame.renderHeight = images.color->getDesc().height;
        frame.outputWidth = images.output->getDesc().width;
        frame.outputHeight = images.output->getDesc().height;
        // (Sizes that differ without a mode asked for: Quality's, the nearest.)
        const bool enlarging = frame.outputWidth != frame.renderWidth || frame.outputHeight != frame.renderHeight;
        frame.mode = !enlarging ? RAY_DENOISER_MODE_NATIVE : m_mode == QualityResolution::Native ? RAY_DENOISER_MODE_QUALITY : uint32_t(m_mode);
        frame.color = MakeImage(commandList, images.color);
        frame.diffuseAlbedo = MakeImage(commandList, images.diffuseAlbedo);
        frame.specularAlbedo = MakeImage(commandList, images.specularAlbedo);
        frame.normalRoughness = MakeImage(commandList, images.normalRoughness);
        frame.depth = MakeImage(commandList, images.depth);
        frame.motion = MakeImage(commandList, images.motionVectors);
        frame.specularHitDistance = MakeImage(commandList, images.specularHitDistance);
        frame.specularMotion = MakeImage(commandList, images.specularMotionVectors);
        frame.fogLayer = MakeImage(commandList, images.fogLayer);
        frame.output = MakeImage(commandList, images.output);
        commandList->commitBarriers();
        FillDenoiserCamera(frame, camera, previous, jitter);
        frame.commandList = m_api == nvrhi::GraphicsAPI::VULKAN ? commandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer).pointer
            : commandList->getNativeObject(nvrhi::ObjectTypes::D3D12_GraphicsCommandList).pointer;
        const bool done = m_plugin->Denoise(&frame) == 1;
        // (The plugin recorded into the native list behind nvrhi's back: its bindings are made again.)
        commandList->clearState();
        if (!done && !m_failureSaid)
        {
            m_failureSaid = true;
            m_status = m_plugin->Status();
            donut::log::warning("%s", m_status.c_str());
        }
        return done;
    }

    void StartDenoiserPlugin(const std::filesystem::path& folder, nvrhi::GraphicsAPI api, bool windowed, bool verbose, uint32_t preset)
    {
        g_plugin.reset();
        g_offered.reset();
#ifdef __APPLE__
        (void)folder, (void)api, (void)windowed, (void)verbose, (void)preset;
        g_plugin = mac::MakeMetalFx();
#else
        for (const std::filesystem::path& path : DenoiserPlugin::Find(folder))
        {
            std::string said;
            std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(path, said);
            if (!plugin)
            {
                donut::log::warning("Denoiser plugin %s", said.c_str());
                continue;
            }
            // (Uninstall asked for last time: its maker's files go now, before any of them is loaded.)
            ApplyPluginUninstall(*plugin);
            // Its maker's files not installed: nothing of it runs or is said; the editor offers to install it.
            if (plugin->NeedsInstall())
            {
                if (!g_offered)
                    g_offered = std::move(plugin);
                continue;
            }
            plugin->BeforeDevice(api, windowed, verbose, preset);
            donut::log::info("Denoiser plugin %s loaded: %s", path.filename().string().c_str(), plugin->Name().c_str());
            g_plugin = std::move(plugin);
            return;   // (one at most)
        }
#endif
    }

    DenoiserPlugin* LoadedDenoiserPlugin()
    {
        return g_plugin.get();
    }

    void EndProcessAfterDenoiserPlugin(int exitCode)
    {
        if (!g_pluginRan)
            return;
        StopLogFile();   // (closed here: nothing that would close it later runs)
        std::fflush(nullptr);
#if defined(_WIN32)
        TerminateProcess(GetCurrentProcess(), static_cast<UINT>(exitCode));
#else
        (void)exitCode;
#endif
    }

    void AddDenoiserPluginVulkanExtensions(std::vector<std::string>& optionalInstance, std::vector<std::string>& optionalDevice)
    {
        if (DenoiserPlugin* plugin = LoadedDenoiserPlugin())
            plugin->VulkanExtensions(optionalInstance, optionalDevice);
    }

    DenoiserPlugin* OfferedDenoiserPlugin()
    {
        return g_offered.get();
    }

    void StopDenoiserPlugin()
    {
        g_plugin.reset();
        g_offered.reset();
    }

    namespace
    {
        constexpr const char* kUninstallNote = "uninstall-requested.txt";
    }

    void RequestPluginUninstall(const std::filesystem::path& folder, bool uninstall)
    {
        std::error_code ec;
        if (uninstall)
            std::ofstream(folder / kUninstallNote) << "The denoiser plugin's downloaded files are removed when the editor next starts.\n";
        else
            std::filesystem::remove(folder / kUninstallNote, ec);
    }

    bool PluginUninstallRequested(const std::filesystem::path& folder)
    {
        std::error_code ec;
        return std::filesystem::is_regular_file(folder / kUninstallNote, ec);
    }

    bool ApplyPluginUninstall(const DenoiserPlugin& plugin)
    {
        if (!PluginUninstallRequested(plugin.Folder()))
            return false;
        std::error_code ec;
        for (const PluginDownload& download : plugin.Downloads())
            for (const std::string& file : download.Kept())
                std::filesystem::remove(plugin.Folder() / file, ec);
        std::filesystem::remove(plugin.Folder() / kUninstallNote, ec);
        donut::log::info("Denoiser plugin %s: uninstalled (its downloaded files removed)", plugin.Name().c_str());
        return true;
    }

    bool DenoiserPluginInstalled(const std::filesystem::path& folder)
    {
        for (const std::filesystem::path& path : DenoiserPlugin::Find(folder))
        {
            std::string said;
            if (std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(path, said); plugin && !plugin->NeedsInstall())
                return true;
        }
        return false;
    }

    std::vector<std::string> InstalledDenoiserPluginNotice(const std::filesystem::path& folder)
    {
        if (g_plugin)
            return g_plugin->Notice();
        for (const std::filesystem::path& path : DenoiserPlugin::Find(folder))
        {
            std::string said;
            if (std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(path, said); plugin && !plugin->NeedsInstall())
                return plugin->Notice();   // (never started: closing it calls nothing of the plugin's)
        }
        return {};
    }
}

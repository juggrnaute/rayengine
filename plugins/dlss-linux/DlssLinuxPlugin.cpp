// RayEngine's DLSS plugin for Linux - NVIDIA DLSS Ray Reconstruction behind the engine's denoiser plugin contract
// (include/rayengine/DenoiserPlugin.h; docs/plans/denoiser-plugins.md, "Linux"), on Vulkan.
//
// This file is ours, and so is everything it is built from but Khronos's Vulkan headers: no file of NVIDIA's is included or linked, and
// the engine ships it like the rest of its code. What it needs of NVIDIA's comes from NVIDIA to the user's computer when they press
// Install in the editor and accept NVIDIA's licence: DLSS's library, and the small library DLSS is started through (NGX). NVIDIA
// publishes that one for Linux only as a static library, a bundle of compiled pieces that can't be loaded as it is; Install (below) has
// a linker put the pieces together into a file that can, on that computer. This plugin then loads it and finds its functions by name.
//
// The Windows plugin (plugins/dlss) calls NVIDIA Streamline, which has no Linux version. The images, their meaning and the settings
// are the same, so the two pictures should match. How to call NGX: NgxInterface.h. How DLSS works inside: its library is loaded, never
// looked into.
// Copyright (c) 2026 RayEngine contributors.

#include <rayengine/DenoiserPlugin.h>

#include "NgxInterface.h"
#include "ViewportSlots.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace
{
    constexpr const char* kName = "DLSS Ray Reconstruction";
    // Shown only where the user has installed DLSS. (The words are the Windows plugin's, DlssPlugin.cpp, but for the line about
    // containing NVIDIA's source code: this one contains none.)
    constexpr const char* kNotice =
        "NVIDIA RTX\xE2\x84\xA2\n"
        "This software uses NVIDIA\xC2\xAE DLSS Ray Reconstruction.\n"
        "NVIDIA, RTX and DLSS are trademarks or registered trademarks of NVIDIA Corporation in the United States and other countries.";
    constexpr const char* kSplashLine = "NVIDIA RTX\xE2\x84\xA2  \xC2\xB7  NVIDIA DLSS";
    constexpr const char* kLicenceUrl = "https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt";
    // RayEngine's own identifier, which NGX asks an engine without one of NVIDIA's to make up (a GUID; the engine type is "custom").
    constexpr const char* kProject = "b4b6b6e6-d2f1-46ee-a6df-a1828026117d";

    // What Install fetches: DLSS's library, NGX's and the licence from NVIDIA's own repository, and a linker from its makers'
    // (mold, MIT: this version needs nothing a desktop Linux lacks). NGX's bundle and the linker are used once and not kept.
    constexpr const char* kLibrary = "libnvidia-ngx-dlssd.so.310.9.16";   // (the name NGX looks for)
    constexpr const char* kBundle = "libnvsdk_ngx.a";
    constexpr const char* kLinker = "mold";
    constexpr const char* kConnector = "libray-ngx.so";
    constexpr const char* kInstallPrompt =
        "DLSS Ray Reconstruction is NVIDIA's denoiser, for NVIDIA RTX graphics cards.\n"
        "\n"
        "Installing downloads it from NVIDIA's own repository on GitHub, with the small library it is started through, and puts them in the "
        "plugins folder beside RayEngine. That library comes in pieces, so a linker (mold, open source, from its makers' page on GitHub) is "
        "downloaded too, puts them together on this computer, and is deleted.\n"
        "\n"
        "They are NVIDIA's software, under the NVIDIA RTX SDKs License: read it before you accept it. A game you build with DLSS installed "
        "takes it along, and NVIDIA's licence then has terms for you: showing its marks, with NVIDIA's approval (which it need not give), "
        "and telling NVIDIA before a commercial release. Ask NVIDIA early.";
    const RayDenoiserFile kLibraryFiles[] = { { nullptr, kLibrary, RAY_DENOISER_FILE_KEPT } };
    const RayDenoiserFile kLicenceFiles[] = { { nullptr, "DLSS-LICENSE.txt", RAY_DENOISER_FILE_KEPT } };
    const RayDenoiserFile kBundleFiles[] = { { nullptr, kBundle, RAY_DENOISER_FILE_FOR_INSTALL }, { nullptr, kConnector, RAY_DENOISER_FILE_MADE } };
    const RayDenoiserFile kLinkerFiles[] = { { "mold-2.30.0-x86_64-linux/bin/mold", kLinker, RAY_DENOISER_FILE_FOR_INSTALL } };
    const RayDenoiserDownload kDownloads[] = {
        { "https://github.com/NVIDIA/DLSS/raw/v310.9.16/lib/Linux_x86_64/rel/libnvidia-ngx-dlssd.so.310.9.16",
            "a5d59de18841f15779039dda567a15dd723ba737915f489271fdb5f109fbfb96", 46u, kLibraryFiles, 1u },
        { "https://github.com/NVIDIA/DLSS/raw/v310.9.16/LICENSE.txt",
            "d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0", 0u, kLicenceFiles, 1u },
        { "https://github.com/NVIDIA/DLSS/raw/v310.9.16/lib/Linux_x86_64/libnvsdk_ngx.a",
            "d3c50bb0d9624fc35e502a8e929b8fc1e2b505017ebdb84c0d5b627e11a235df", 0u, kBundleFiles, 2u },
        { "https://github.com/rui314/mold/releases/download/v2.30.0/mold-2.30.0-x86_64-linux.tar.gz",
            "977e6a123f9c7a45c73f84cd47fc7d4113fb39471d0de7a751ee39350888ac93", 8u, kLinkerFiles, 1u },
    };

    void (*g_log)(uint32_t level, const char* message) = nullptr;
    bool g_available = false;
    bool g_windowed = true;
    bool g_verbose = false;
    bool g_started = false;        // NGX initialised
    bool g_saidFailure = false;    // a failed frame is said once, not sixty times a second
    uint32_t g_preset = 0;
    VkDevice g_device = VK_NULL_HANDLE;
    ngx::Functions g_ngx = {};
    ngx::Parameters* g_parameters = nullptr;
    PFN_vkCmdPipelineBarrier g_barrier = nullptr;
    std::string g_status = "DLSS Ray Reconstruction: not started";
    std::vector<std::string> g_instanceExtensions, g_deviceExtensions;

    // One DLSS instance for each mode and size (ViewportSlots.h): a change makes another, and the one left is freed once the
    // graphics card has finished with it.
    ViewportSlots g_slots;
    std::map<uint32_t, ngx::Feature*> g_features;

    void Log(uint32_t level, const std::string& message)
    {
        if (g_log)
            g_log(level, message.c_str());
    }

    std::string Text(const wchar_t* wide)
    {
        std::string out;
        for (; wide && *wide; ++wide)
            out += *wide < 128 ? char(*wide) : '?';
        return out;
    }

    std::wstring Wide(const std::string& utf8) { return std::filesystem::path(utf8).wstring(); }

    std::string Result(ngx::Result result)
    {
        char code[32];
        std::snprintf(code, sizeof(code), "0x%08x, ", result);
        return code + Text(g_ngx.Describe(result));
    }

    bool Ok(ngx::Result result, const char* what)
    {
        if (!ngx::Failed(result))
            return true;
        Log(1, std::string("DLSS Ray Reconstruction: ") + what + " failed (" + Result(result) + ")");
        return false;
    }

    // ---- Installing -----------------------------------------------------------------------------------------------------

    int32_t Fail(char* error, uint32_t capacity, const std::string& why)
    {
        if (error && capacity)
            std::snprintf(error, capacity, "%s", why.c_str());
        return 1;
    }

    // NGX's bundle made into a library that can be loaded: every piece of it, as it is, and nothing of ours with it.
    int32_t Install(const char* folder, char* error, uint32_t capacity)
    {
        const std::filesystem::path in = folder;
        const std::string linker = (in / kLinker).string(), bundle = (in / kBundle).string(), made = (in / kConnector).string(),
            output = (in / "linker.txt").string();
        chmod(linker.c_str(), 0755);
        // The system's libraries it needs, by the paths this program has them loaded from.
        std::vector<std::string> system;
        dl_iterate_phdr([](dl_phdr_info* info, size_t, void* to) {
            const std::string path = info->dlpi_name ? info->dlpi_name : "", file = std::filesystem::path(path).filename().string();
            for (const char* wanted : { "libstdc++.so.6", "libgcc_s.so.1", "libm.so.6", "libc.so.6" })
                if (file == wanted)
                    static_cast<std::vector<std::string>*>(to)->push_back(path);
            return 0;
        }, &system);
        std::vector<std::string> arguments = { linker, "--no-fork", "-shared", "-soname", kConnector, "-o", made, "--whole-archive", bundle, "--no-whole-archive" };
        arguments.insert(arguments.end(), system.begin(), system.end());
        std::vector<char*> argv;
        for (std::string& argument : arguments)
            argv.push_back(argument.data());
        argv.push_back(nullptr);

        posix_spawn_file_actions_t files;
        posix_spawn_file_actions_init(&files);
        posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, output.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        posix_spawn_file_actions_adddup2(&files, STDOUT_FILENO, STDERR_FILENO);
        pid_t child = 0;
        const int started = posix_spawn(&child, linker.c_str(), &files, nullptr, argv.data(), environ);
        posix_spawn_file_actions_destroy(&files);
        if (started != 0)
            return Fail(error, capacity, std::string("the linker didn't start: ") + std::strerror(started));
        int status = 0;
        while (waitpid(child, &status, 0) < 0)
            if (errno != EINTR)
                return Fail(error, capacity, "the linker was lost");
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        {
            std::string last;
            std::ifstream said(output);
            for (std::string line; std::getline(said, line);)
                if (!line.empty())
                    last = line;
            return Fail(error, capacity, "the linker failed: " + last);
        }

        // Loaded once here, so what doesn't work says so now and nothing is installed.
        void* connector = dlopen(made.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!connector)
            return Fail(error, capacity, std::string("what the linker made can't be loaded: ") + dlerror());
        ngx::Functions functions = {};
        const char* missing = functions.Load([&](const char* name) { return dlsym(connector, name); });
        const std::string without = missing ? missing : "";
        dlclose(connector);
        return missing ? Fail(error, capacity, "NVIDIA's library has no " + without) : 0;
    }

    // ---- Running --------------------------------------------------------------------------------------------------------

    // NGX's own messages, when asked for (--denoiser-log).
    void NgxLog(const char* message, int, int)
    {
        std::string line = message ? message : "";
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        if (!line.empty())
            Log(0, "NGX: " + line);
    }

    // A folder NGX may write its own files in.
    std::string DataFolder()
    {
        std::string folder;
        if (const char* cache = std::getenv("XDG_CACHE_HOME"); cache && *cache == '/')
            folder = cache;
        else if (const char* home = std::getenv("HOME"); home && *home)
            folder = std::string(home) + "/.cache";
        else
            folder = "/tmp";
        folder += "/rayengine/ngx";
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        return folder;
    }

    // An image as NGX names it.
    ngx::Image Image(const RayDenoiserImage& image, bool written)
    {
        ngx::Image out = {};
        out.view = reinterpret_cast<VkImageView>(image.view);
        out.image = reinterpret_cast<VkImage>(image.resource);
        out.range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        out.format = VkFormat(image.nativeFormat);
        out.width = image.width;
        out.height = image.height;
        out.written = written;
        return out;
    }

    // The images DLSS reads, from the layout the contract hands them over in to the one NGX asks for (read by a shader), or back.
    void Move(VkCommandBuffer commands, const std::vector<const RayDenoiserImage*>& images, bool toRead)
    {
        std::vector<VkImageMemoryBarrier> barriers;
        for (const RayDenoiserImage* image : images)
        {
            const VkImageLayout theirs = VkImageLayout(image->state);
            if (theirs == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
                continue;
            VkImageMemoryBarrier barrier = {};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.srcAccessMask = toRead ? VK_ACCESS_SHADER_WRITE_BIT : VK_ACCESS_SHADER_READ_BIT;
            barrier.dstAccessMask = toRead ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            barrier.oldLayout = toRead ? theirs : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.newLayout = toRead ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : theirs;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = reinterpret_cast<VkImage>(image->resource);
            barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            barriers.push_back(barrier);
        }
        if (!barriers.empty())
            g_barrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr,
                uint32_t(barriers.size()), barriers.data());
    }

    ngx::Quality Quality(uint32_t mode)
    {
        switch (mode)
        {
        case RAY_DENOISER_MODE_QUALITY: return ngx::kQuality;
        case RAY_DENOISER_MODE_BALANCED: return ngx::kBalanced;
        case RAY_DENOISER_MODE_PERFORMANCE: return ngx::kPerformance;
        default: return ngx::kNative;
        }
    }

    void FreeSlot(uint32_t slot)
    {
        const auto found = g_features.find(slot);
        if (found == g_features.end())
            return;
        Ok(g_ngx.ReleaseFeature(found->second), "freeing an instance");
        g_features.erase(found);
    }

    int32_t BeforeDevice(const RayDenoiserHost* host)
    {
        g_log = host->log;
        g_windowed = host->windowed != 0;
        g_verbose = host->verbose != 0;
        g_preset = host->preset;
        if (host->api != RAY_DENOISER_API_VULKAN)
        {
            g_status = "DLSS Ray Reconstruction: this plugin runs on Vulkan only";
            return 1;
        }
        void* connector = dlopen((std::filesystem::path(host->pluginFolder ? host->pluginFolder : ".") / kConnector).c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!connector)
        {
            g_status = std::string("DLSS Ray Reconstruction: a file Install made can't be loaded: uninstall it and install it again (") + dlerror() + ")";
            return 1;
        }
        if (const char* missing = g_ngx.Load([&](const char* name) { return dlsym(connector, name); }))
        {
            g_status = std::string("DLSS Ray Reconstruction: NVIDIA's library has no ") + missing + ": uninstall it and install it again";
            return 1;
        }
        // The extensions NGX needs on the device the engine is about to make. (NGX's newer question for them wants an instance and a
        // device to ask about, which don't exist yet; this one, which Donut uses too, doesn't.)
        unsigned int instanceCount = 0, deviceCount = 0;
        const char** instance = nullptr;
        const char** device = nullptr;
        if (Ok(g_ngx.RequiredExtensions(&instanceCount, &instance, &deviceCount, &device), "asking which Vulkan extensions it needs"))
        {
            for (unsigned int i = 0; instance && i < instanceCount; ++i)
                g_instanceExtensions.emplace_back(instance[i]);
            // (The older of the two buffer address extensions can't be on beside the one ray tracing uses.)
            for (unsigned int i = 0; device && i < deviceCount; ++i)
                if (std::strcmp(device[i], VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME) != 0)
                    g_deviceExtensions.emplace_back(device[i]);
        }
        return 0;
    }

    uint32_t Give(const std::vector<std::string>& from, const char** names, uint32_t capacity)
    {
        for (uint32_t i = 0; names && i < capacity && i < from.size(); ++i)
            names[i] = from[i].c_str();
        return uint32_t(from.size());
    }
    uint32_t InstanceExtensions(const char** names, uint32_t capacity) { return Give(g_instanceExtensions, names, capacity); }
    uint32_t DeviceExtensions(const char** names, uint32_t capacity) { return Give(g_deviceExtensions, names, capacity); }

    int32_t AfterDevice(const RayDenoiserHost* host)
    {
        if (!host->device || !host->physicalDevice || !host->instance)
            return 0;
        // Vulkan's own functions, from the loader the engine has open.
        void* loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
        const auto instanceFunction = loader ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(loader, "vkGetInstanceProcAddr")) : nullptr;
        const VkInstance instance = static_cast<VkInstance>(host->instance);
        const auto deviceFunction = instanceFunction
            ? reinterpret_cast<PFN_vkGetDeviceProcAddr>(instanceFunction(instance, "vkGetDeviceProcAddr")) : nullptr;
        g_device = static_cast<VkDevice>(host->device);
        g_barrier = deviceFunction ? reinterpret_cast<PFN_vkCmdPipelineBarrier>(deviceFunction(g_device, "vkCmdPipelineBarrier")) : nullptr;
        if (!g_barrier)
        {
            g_status = "DLSS Ray Reconstruction: Vulkan's loader (libvulkan.so.1) wasn't found";
            return 0;
        }

        // DLSS's own library sits beside this one.
        const std::wstring folder = Wide(host->pluginFolder ? host->pluginFolder : "."), data = Wide(DataFolder());
        const wchar_t* paths[] = { folder.c_str() };
        ngx::Setup setup = {};
        setup.folders = paths;
        setup.folderCount = 1;
        setup.log = &NgxLog;
        setup.logLevel = g_verbose ? 2 : 0;
        setup.onlyOurLog = true;
        const ngx::Result result = g_ngx.Init(kProject, ngx::kCustomEngine, "0.1", data.c_str(), instance, static_cast<VkPhysicalDevice>(host->physicalDevice),
            g_device, instanceFunction, deviceFunction, &setup, ngx::kSdkVersion);
        if (ngx::Failed(result))
        {
            g_status = "DLSS Ray Reconstruction: not available here (it needs an NVIDIA RTX GPU and NVIDIA's own driver, 580 or newer; NGX said "
                + Result(result) + "; --denoiser-log shows more)";
            return 0;
        }
        g_started = true;
        if (!Ok(g_ngx.GetCapabilities(&g_parameters), "asking what this GPU can do") || !g_parameters)
        {
            g_status = "DLSS Ray Reconstruction: NVIDIA's driver is too old for it";
            return 0;
        }
        int available = 0;
        g_ngx.GetInt(g_parameters, ngx::name::kAvailable, &available);
        if (!available)
        {
            int why = int(0xBAD00000u);
            g_ngx.GetInt(g_parameters, ngx::name::kWhyNot, &why);
            g_status = "DLSS Ray Reconstruction: not available here (NGX said " + Result(ngx::Result(why)) + "; --denoiser-log shows more)";
            return 0;
        }
        g_available = g_windowed;
        g_status = g_available ? "DLSS Ray Reconstruction: available on this GPU (Edit > Graphics Settings > Denoiser)"
            : "DLSS Ray Reconstruction: supported, but not used without a window (headless runs don't use it)";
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
        // (The question is a function NGX leaves among its parameters: the DLSS Programming Guide, 5.2.8.)
        void* function = nullptr;
        g_ngx.GetPointer(g_parameters, ngx::name::kBestSize, &function);
        if (!function)
            return 0;
        g_ngx.SetUint(g_parameters, ngx::name::kWidth, outputWidth);
        g_ngx.SetUint(g_parameters, ngx::name::kHeight, outputHeight);
        g_ngx.SetInt(g_parameters, ngx::name::kMode, int(Quality(mode)));
        if (ngx::Failed(reinterpret_cast<ngx::Result (*)(ngx::Parameters*)>(function)(g_parameters)))
            return 0;
        unsigned int width = 0, height = 0;
        g_ngx.GetUint(g_parameters, ngx::name::kOutputWidth, &width);
        g_ngx.GetUint(g_parameters, ngx::name::kOutputHeight, &height);
        // (Within the output and above nothing: anything else, the engine's own scale.)
        if (width == 0 || height == 0 || width > outputWidth || height > outputHeight)
            return 0;
        *renderWidth = width;
        *renderHeight = height;
        return 1;
    }

    // The DLSS instance for this frame's mode and sizes, made in its commands the first time.
    ngx::Feature* Feature(const RayDenoiserFrame* frame, VkCommandBuffer commands)
    {
        const bool enlarging = frame->outputWidth != frame->renderWidth || frame->outputHeight != frame->renderHeight;
        // (Sizes that differ without a mode asked for can't be DLAA: Quality's, the nearest.)
        const uint32_t mode = !enlarging ? RAY_DENOISER_MODE_NATIVE : frame->mode == RAY_DENOISER_MODE_NATIVE ? RAY_DENOISER_MODE_QUALITY : frame->mode;
        // (An instance is for one render size too: the engine's Resolution Scale can change it under the same mode.)
        const uint32_t slot = g_slots.For(mode | frame->renderWidth << 2, frame->outputWidth, frame->outputHeight | frame->renderHeight << 16,
            frame->frameIndex, &FreeSlot);
        if (const auto found = g_features.find(slot); found != g_features.end())
            return found->second;

        for (const char* model : ngx::name::kModels)
            g_ngx.SetUint(g_parameters, model, g_preset);
        g_ngx.SetUint(g_parameters, ngx::name::kCreatedOn, 1u);
        g_ngx.SetUint(g_parameters, ngx::name::kSeenBy, 1u);
        g_ngx.SetUint(g_parameters, ngx::name::kWidth, frame->renderWidth);
        g_ngx.SetUint(g_parameters, ngx::name::kHeight, frame->renderHeight);
        g_ngx.SetUint(g_parameters, ngx::name::kOutputWidth, frame->outputWidth);
        g_ngx.SetUint(g_parameters, ngx::name::kOutputHeight, frame->outputHeight);
        g_ngx.SetInt(g_parameters, ngx::name::kMode, int(Quality(mode)));
        // (Linear light; motion at the render size, without the jitter; depth not inverted.)
        g_ngx.SetInt(g_parameters, ngx::name::kFlags, ngx::kLinearLight | ngx::kMotionAtRenderSize);
        g_ngx.SetInt(g_parameters, ngx::name::kPartOfOutput, 0);
        g_ngx.SetInt(g_parameters, ngx::name::kDenoise, 1);
        g_ngx.SetInt(g_parameters, ngx::name::kRoughnessPacked, 1);
        g_ngx.SetInt(g_parameters, ngx::name::kHardwareDepth, 1);
        ngx::Feature* made = nullptr;
        if (!Ok(g_ngx.CreateFeature(g_device, commands, ngx::kRayReconstruction, g_parameters, &made), "making an instance") || !made)
            return nullptr;
        g_features[slot] = made;
        return made;
    }

    int32_t Denoise(const RayDenoiserFrame* frame)
    {
        if (!g_available || !frame->commandList || !frame->output.resource || !frame->color.resource)
            return 0;
        const VkCommandBuffer commands = static_cast<VkCommandBuffer>(frame->commandList);
        ngx::Feature* feature = Feature(frame, commands);
        if (!feature)
        {
            // (Asked again every frame, it would fail again every frame.)
            g_status = "DLSS Ray Reconstruction: it couldn't start at this size (the log says why)";
            g_available = false;
            return 0;
        }

        // The reflections' motion: either how far each reflection went or its own motion vectors, the motion vectors where there are any
        // (as the Windows plugin).
        const bool reflectionMotion = frame->specularMotion.resource != nullptr;
        std::vector<const RayDenoiserImage*> read = { &frame->color, &frame->diffuseAlbedo, &frame->specularAlbedo, &frame->normalRoughness,
            &frame->depth, &frame->motion, reflectionMotion ? &frame->specularMotion : &frame->specularHitDistance, &frame->fogLayer };
        std::erase_if(read, [](const RayDenoiserImage* image) { return image->resource == nullptr; });

        ngx::Image color = Image(frame->color, false), output = Image(frame->output, true), diffuse = Image(frame->diffuseAlbedo, false),
            specular = Image(frame->specularAlbedo, false), normals = Image(frame->normalRoughness, false), depth = Image(frame->depth, false),
            motion = Image(frame->motion, false), reflectionMotions = Image(frame->specularMotion, false),
            reflectionDistances = Image(frame->specularHitDistance, false), fog = Image(frame->fogLayer, false);
        // (Every one set every frame, null where there is none: the parameters keep what they were given.)
        const auto give = [](const char* name, ngx::Image& image, bool use = true) {
            g_ngx.SetPointer(g_parameters, name, use && image.image ? &image : nullptr);
        };
        give(ngx::name::kColor, color);
        give(ngx::name::kOutput, output);
        give(ngx::name::kDiffuseAlbedo, diffuse);
        give(ngx::name::kSpecularAlbedo, specular);
        give(ngx::name::kNormals, normals);
        give(ngx::name::kRoughness, normals);
        give(ngx::name::kDepth, depth);
        give(ngx::name::kMotion, motion);
        give(ngx::name::kReflectionMotion, reflectionMotions, reflectionMotion);
        give(ngx::name::kReflectionDistance, reflectionDistances, !reflectionMotion);
        give(ngx::name::kLayerInFront, fog);   // (the fog: added in front, not denoised)
        // Row by row, for row vectors: as the guide asks ("row major, left multiplication"), and as the contract has them.
        float worldToView[16], viewToClip[16];
        std::memcpy(worldToView, frame->worldToView, sizeof(worldToView));
        std::memcpy(viewToClip, frame->viewToClip, sizeof(viewToClip));
        g_ngx.SetPointer(g_parameters, ngx::name::kWorldToView, worldToView);
        g_ngx.SetPointer(g_parameters, ngx::name::kViewToClip, viewToClip);
        g_ngx.SetUint(g_parameters, ngx::name::kRenderWidth, frame->renderWidth);
        g_ngx.SetUint(g_parameters, ngx::name::kRenderHeight, frame->renderHeight);
        g_ngx.SetFloat(g_parameters, ngx::name::kJitterX, frame->jitter[0]);
        g_ngx.SetFloat(g_parameters, ngx::name::kJitterY, frame->jitter[1]);
        g_ngx.SetFloat(g_parameters, ngx::name::kMotionScaleX, 1.f);   // (the engine's are in pixels already)
        g_ngx.SetFloat(g_parameters, ngx::name::kMotionScaleY, 1.f);
        g_ngx.SetFloat(g_parameters, ngx::name::kPreExposure, 1.f);
        g_ngx.SetFloat(g_parameters, ngx::name::kExposureScale, 1.f);
        g_ngx.SetInt(g_parameters, ngx::name::kReset, frame->reset ? 1 : 0);

        Move(commands, read, true);
        const ngx::Result result = g_ngx.EvaluateFeature(commands, feature, g_parameters, nullptr);
        Move(commands, read, false);
        if (!ngx::Failed(result))
            return 1;
        if (!g_saidFailure)
        {
            g_saidFailure = true;
            g_status = "DLSS Ray Reconstruction: a frame failed (" + Result(result) + "); said once";
            Log(1, g_status);
        }
        return 0;
    }

    void Shutdown(void)
    {
        // (The engine has waited for the graphics card to finish first.)
        g_slots.FreeAll(&FreeSlot);
        if (g_parameters)
            g_ngx.DestroyParameters(g_parameters);
        g_parameters = nullptr;
        if (g_started)
            Ok(g_ngx.Shutdown(g_device), "ending");
        g_started = false;
        g_available = false;
        g_device = VK_NULL_HANDLE;
    }

    const RayDenoiserPlugin g_plugin = {
        RAY_DENOISER_PLUGIN_VERSION, kName, kNotice, kSplashLine, 1u,
        &BeforeDevice, &AfterDevice, &Status, &RenderSize, &Denoise, &Shutdown,
        kInstallPrompt, kLicenceUrl, kDownloads, 4u, "NVIDIA",
        &InstanceExtensions, &DeviceExtensions, &Install,
    };
}

extern "C" RAY_PLUGIN_EXPORT const RayDenoiserPlugin* RayDenoiserPluginGet(void)
{
    return &g_plugin;
}

// RayEngine - the graphics card's own versions of the engine's shaders, kept in a file between starts (Vulkan:
// VulkanPipelineCache). This: the file, with no Vulkan and no graphics card, tested. What is in it means something only to
// the driver that made it, so it is handed back only where the card and the driver are the same, and only if every byte is
// as it was written: a driver given a damaged one may crash.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    // The card and driver a file is for: VkPhysicalDeviceProperties' three.
    struct PipelineCacheOwner
    {
        uint32_t vendor = 0;
        uint32_t device = 0;
        std::array<uint8_t, 16> driver = {};   // pipelineCacheUUID: another for every driver version
    };

    // The largest kept: past this it starts again (old shaders' versions are never taken out one by one).
    inline constexpr uint64_t kPipelineCacheLargest = 512ull << 20;

    // The folder for files the engine can always make again: Linux $XDG_CACHE_HOME/rayengine or ~/.cache/rayengine; a Mac's
    // ~/Library/Caches/RayEngine; Windows %LOCALAPPDATA%\RayEngine\Cache. Empty where there is no home.
    std::filesystem::path UserCacheFolder();

    // The file for a card ("Pipelines-10de-28a0.bin"): one a card, so a driver update replaces it.
    std::string PipelineCacheFileName(const PipelineCacheOwner& owner);

    // The driver's data, or none; `why`: what was wrong with a file that is there ("" for no file).
    std::vector<uint8_t> ReadPipelineCache(const std::filesystem::path& file, const PipelineCacheOwner& owner, std::string& why);
    // Written beside it first, then put in its place: a crash half way leaves the old one. False: it couldn't be, or it is too large.
    bool WritePipelineCache(const std::filesystem::path& file, const std::vector<uint8_t>& data);
}

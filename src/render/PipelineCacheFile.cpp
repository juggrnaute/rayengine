// RayEngine - the file the graphics card's own versions of the shaders are kept in (PipelineCacheFile.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/PipelineCacheFile.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <system_error>

namespace ray
{
    namespace fs = std::filesystem;

    namespace
    {
        constexpr char kMagic[8] = { 'R', 'A', 'Y', 'P', 'S', 'O', '1', '\n' };
        struct Head
        {
            char magic[8];
            uint64_t bytes;
            uint64_t hash;
        };
        static_assert(sizeof(Head) == 24);

        // FNV-1a, eight bytes at a time (hundreds of megabytes, at every start).
        uint64_t Hash(const uint8_t* data, size_t bytes)
        {
            uint64_t hash = 14695981039346656037ull;
            size_t i = 0;
            for (; i + 8 <= bytes; i += 8)
            {
                uint64_t word;
                std::memcpy(&word, data + i, 8);
                hash = (hash ^ word) * 1099511628211ull;
                hash ^= hash >> 32;
            }
            for (; i < bytes; ++i)
                hash = (hash ^ data[i]) * 1099511628211ull;
            return hash;
        }

        // What Vulkan puts first in the data (VkPipelineCacheHeaderVersionOne): its length, 1, the vendor, the device, the driver.
        bool IsFor(const std::vector<uint8_t>& data, const PipelineCacheOwner& owner)
        {
            uint32_t head[4];
            if (data.size() < 32)
                return false;
            std::memcpy(head, data.data(), sizeof(head));
            return head[0] >= 32 && head[1] == 1 && head[2] == owner.vendor && head[3] == owner.device
                && std::memcmp(data.data() + 16, owner.driver.data(), 16) == 0;
        }
    }

    fs::path UserCacheFolder()
    {
#if defined(_WIN32)
        if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA"); local && *local)
            return fs::path(local) / "RayEngine" / "Cache";
#elif defined(__APPLE__)
        if (const char* home = std::getenv("HOME"); home && *home)
            return fs::path(home) / "Library" / "Caches" / "RayEngine";
#else
        // (The XDG Base Directory specification: a path that isn't absolute is ignored.)
        if (const char* cache = std::getenv("XDG_CACHE_HOME"); cache && *cache == '/')
            return fs::path(cache) / "rayengine";
        if (const char* home = std::getenv("HOME"); home && *home)
            return fs::path(home) / ".cache" / "rayengine";
#endif
        return {};
    }

    std::string PipelineCacheFileName(const PipelineCacheOwner& owner)
    {
        char name[64];
        std::snprintf(name, sizeof(name), "Pipelines-%04x-%04x.bin", owner.vendor, owner.device);
        return name;
    }

    std::vector<uint8_t> ReadPipelineCache(const fs::path& file, const PipelineCacheOwner& owner, std::string& why)
    {
        why.clear();
        std::ifstream in(file, std::ios::binary);
        if (!in)
            return {};
        std::error_code ec;
        const uint64_t size = fs::file_size(file, ec);
        Head head = {};
        if (ec || !in.read(reinterpret_cast<char*>(&head), sizeof(head)) || std::memcmp(head.magic, kMagic, sizeof(kMagic)) != 0
            || head.bytes != size - sizeof(head) || head.bytes > kPipelineCacheLargest)
        {
            why = "it isn't whole";
            return {};
        }
        std::vector<uint8_t> data(static_cast<size_t>(head.bytes));
        if (!in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())) || Hash(data.data(), data.size()) != head.hash)
        {
            why = "it's damaged";
            return {};
        }
        if (!IsFor(data, owner))
        {
            why = "it's another driver's";
            return {};
        }
        return data;
    }

    bool WritePipelineCache(const fs::path& file, const std::vector<uint8_t>& data)
    {
        if (data.empty() || data.size() > kPipelineCacheLargest)
            return false;
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        fs::path beside = file;
        beside += ".new";
        {
            Head head = {};
            std::memcpy(head.magic, kMagic, sizeof(kMagic));
            head.bytes = data.size();
            head.hash = Hash(data.data(), data.size());
            std::ofstream out(beside, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(&head), sizeof(head));
            out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
            out.close();
            if (!out)
            {
                fs::remove(beside, ec);
                return false;
            }
        }
        fs::rename(beside, file, ec);
        if (ec)
        {
            std::error_code ignored;
            fs::remove(beside, ignored);
            return false;
        }
        return true;
    }
}

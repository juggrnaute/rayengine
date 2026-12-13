// RayEngine - textures compressed in the background (assets/TextureCompress.h): the editor asks for
// each texture it draws that has no compressed file yet, and draws the plain picture until it's
// made. One texture at a time, on half the machine's threads, so the editor stays smooth. Tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/TextureCompress.h"
#include "assets/TexturePack.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace ray
{
    class TextureCompressQueue
    {
    public:
        TextureCompressQueue() = default;
        ~TextureCompressQueue();
        TextureCompressQueue(const TextureCompressQueue&) = delete;
        TextureCompressQueue& operator=(const TextureCompressQueue&) = delete;

        // Compresses `source` into `destination` (CompressTextureFile) for `use`, with its import settings,
        // unless it's already asked for.
        void Request(const std::filesystem::path& source, TextureUse use, const std::filesystem::path& destination,
            const TextureImportSettings& settings = {});
        // Packs a material's maps into `destination` (PackTextureFile, the sources under `assetsFolder`),
        // unless it's already asked for (texture packing B).
        void RequestPack(const TexturePack& pack, const std::filesystem::path& assetsFolder, const std::filesystem::path& destination);
        // How many are waiting or being made.
        [[nodiscard]] size_t Pending() const;
        // Those finished since the last call (made or failed), and the messages of those that failed. With
        // `sources`: the pictures they were made from (absolute; a pack's, each of its maps), so only those
        // need reading again (the rest stay loaded: Viewer::PumpTextureCompression).
        size_t TakeFinished(std::vector<std::string>& failures, std::vector<std::filesystem::path>* sources = nullptr);
        // Waits until none are left (the tests; a command that needs them all).
        void WaitAll();

    private:
        void Run();
        struct Job
        {
            std::filesystem::path source;
            TextureUse use = TextureUse::Color;
            std::filesystem::path destination;
            TextureImportSettings settings;
            TexturePack pack;                       // a packing job when it has sources
            std::filesystem::path assetsFolder;
        };
        mutable std::mutex m_mutex;
        std::condition_variable m_wake, m_idle;
        std::deque<Job> m_jobs;
        std::set<std::filesystem::path> m_asked;   // destinations asked for (each once)
        bool m_working = false, m_stop = false;
        size_t m_finished = 0;
        std::vector<std::filesystem::path> m_finishedSources;
        std::vector<std::string> m_failures;
        std::thread m_thread;
    };
}

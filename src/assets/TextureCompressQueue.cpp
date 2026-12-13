// RayEngine - textures compressed in the background.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/TextureCompressQueue.h"

#include "assets/TextureCompress.h"
#include "project/AssetMeta.h"

#include <algorithm>
#include <utility>

namespace ray
{
    TextureCompressQueue::~TextureCompressQueue()
    {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
            m_jobs.clear();
        }
        m_wake.notify_all();
        if (m_thread.joinable())
            m_thread.join();
    }

    void TextureCompressQueue::Request(const std::filesystem::path& source, TextureUse use, const std::filesystem::path& destination,
        const TextureImportSettings& settings)
    {
        {
            std::lock_guard lock(m_mutex);
            if (!m_asked.insert(destination).second)
                return;
            m_jobs.push_back({ source, use, destination, settings, {}, {} });
            if (!m_thread.joinable())
                m_thread = std::thread([this] { Run(); });
        }
        m_wake.notify_one();
    }

    void TextureCompressQueue::RequestPack(const TexturePack& pack, const std::filesystem::path& assetsFolder,
        const std::filesystem::path& destination)
    {
        {
            std::lock_guard lock(m_mutex);
            if (pack.sources.empty() || !m_asked.insert(destination).second)
                return;
            m_jobs.push_back({ {}, TextureUse::Data, destination, {}, pack, assetsFolder });
            if (!m_thread.joinable())
                m_thread = std::thread([this] { Run(); });
        }
        m_wake.notify_one();
    }

    size_t TextureCompressQueue::Pending() const
    {
        std::lock_guard lock(m_mutex);
        return m_jobs.size() + (m_working ? 1 : 0);
    }

    size_t TextureCompressQueue::TakeFinished(std::vector<std::string>& failures, std::vector<std::filesystem::path>* sources)
    {
        std::lock_guard lock(m_mutex);
        failures = std::exchange(m_failures, {});
        if (sources)
            *sources = std::exchange(m_finishedSources, {});
        else
            m_finishedSources.clear();
        return std::exchange(m_finished, 0);
    }

    void TextureCompressQueue::WaitAll()
    {
        std::unique_lock lock(m_mutex);
        m_idle.wait(lock, [&] { return m_jobs.empty() && !m_working; });
    }

    void TextureCompressQueue::Run()
    {
        // Half the machine (at least one thread), leaving the rest to the editor and the GPU's driver.
        const unsigned threads = std::max(1u, std::thread::hardware_concurrency() / 2);
        std::unique_lock lock(m_mutex);
        while (true)
        {
            m_wake.wait(lock, [&] { return m_stop || !m_jobs.empty(); });
            if (m_stop)
                return;
            const Job job = m_jobs.front();
            m_jobs.pop_front();
            m_working = true;
            lock.unlock();
            std::string error;
            const bool ok = job.pack.sources.empty() ? CompressTextureFile(job.source, job.use, job.destination, error, threads, job.settings)
                                                     : PackTextureFile(job.pack, job.assetsFolder, job.destination, error, threads);
            lock.lock();
            m_working = false;
            ++m_finished;
            if (job.pack.sources.empty())
                m_finishedSources.push_back(job.source);
            else
                for (const TexturePackSource& source : job.pack.sources)
                    m_finishedSources.push_back(source.file.empty() ? job.assetsFolder / FromUtf8(source.path) : source.file);
            if (!ok)
            {
                // Asked for again if it's wanted again (a file moved while waiting, say: Finish sorting a
                // pack's folder; its copy keeps its name, so it would never be made this session). A source
                // that's gone isn't worth a warning: whoever moved it asks again at its new place.
                m_asked.erase(job.destination);
                std::error_code ec;
                const bool gone = job.pack.sources.empty() ? !std::filesystem::exists(job.source, ec) : false;
                if (!gone)
                    m_failures.push_back(error);
            }
            if (m_jobs.empty())
                m_idle.notify_all();
        }
    }
}

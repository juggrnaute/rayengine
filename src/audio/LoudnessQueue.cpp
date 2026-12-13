// RayEngine - sounds' loudness measured in the background.
// Copyright (c) 2026 RayEngine contributors.

#include "audio/LoudnessQueue.h"

#include "audio/Loudness.h"

namespace ray
{
    LoudnessQueue::~LoudnessQueue()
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

    void LoudnessQueue::Request(const std::filesystem::path& source, const SoundPrepare& prepare, const std::filesystem::path& prepared,
        const std::filesystem::path& loudness, const std::string& name)
    {
        {
            std::lock_guard lock(m_mutex);
            if (!m_asked.insert({ prepared, loudness }).second)
                return;
            m_jobs.push_back({ source, prepare, prepared, loudness, name });
            if (!m_thread.joinable())
                m_thread = std::thread([this] { Run(); });
        }
        m_wake.notify_one();
    }

    std::vector<std::string> LoudnessQueue::TakeDone(std::vector<std::string>& failures)
    {
        std::lock_guard lock(m_mutex);
        failures.insert(failures.end(), m_failures.begin(), m_failures.end());
        m_failures.clear();
        std::vector<std::string> done;
        done.swap(m_done);
        return done;
    }

    void LoudnessQueue::Run()
    {
        for (;;)
        {
            Job job;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
                if (m_stop)
                    return;
                job = std::move(m_jobs.front());
                m_jobs.pop_front();
            }
            std::string error;
            std::error_code ec;
            bool ok = std::filesystem::exists(job.prepared, ec) || PrepareSoundFile(job.source, job.prepare, job.prepared, error);
            if (ok && !job.loudness.empty() && !std::filesystem::exists(job.loudness, ec))
                ok = MeasureLoudnessFile(job.prepared, job.loudness, error);
            std::lock_guard lock(m_mutex);
            if (ok)
                m_done.push_back(job.name);
            else
                m_failures.push_back(job.name + ": " + error);
        }
    }
}

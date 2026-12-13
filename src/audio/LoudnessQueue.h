// RayEngine - sounds prepared and measured in the background, as textures are compressed: one worker
// thread, a sound at a time. Prepared (S4c, audio/SoundPrepare: its import settings worked out on the
// audio, into the cache), then its loudness measured from that (S4b). What's done is collected each
// frame, so the sound plays as prepared, at its bus's target, from its next play.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <thread>

#include "audio/SoundPrepare.h"
#include <vector>

namespace ray
{
    class LoudnessQueue
    {
    public:
        ~LoudnessQueue();
        // Prepares `source` into `prepared` where it isn't yet, then (`loudness` not empty) measures that into
        // `loudness`, unless the same was asked for already. `name` comes back from TakeDone.
        void Request(const std::filesystem::path& source, const SoundPrepare& prepare, const std::filesystem::path& prepared,
            const std::filesystem::path& loudness, const std::string& name);
        // The names measured since this was last asked, and any failures' messages.
        std::vector<std::string> TakeDone(std::vector<std::string>& failures);

    private:
        struct Job
        {
            std::filesystem::path source;
            SoundPrepare prepare;
            std::filesystem::path prepared, loudness;
            std::string name;
        };
        void Run();
        std::mutex m_mutex;
        std::condition_variable m_wake;
        std::deque<Job> m_jobs;
        std::set<std::pair<std::filesystem::path, std::filesystem::path>> m_asked;
        std::vector<std::string> m_done, m_failures;
        std::thread m_thread;
        bool m_stop = false;
    };
}

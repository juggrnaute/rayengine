// RayEngine - the messages the Console panel shows: everything the engine logs (asset changes,
// warnings, errors, timings), kept in memory, newest last. Repeated identical messages in a row
// are counted rather than repeated, like Unity's Collapse. Messages still go to the terminal too.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace ray
{
    class ConsoleLog
    {
    public:
        enum class Level { Info, Warning, Error };

        struct Message
        {
            Level level = Level::Info;
            std::string text;
            uint32_t count = 1;         // identical messages in a row
            uint64_t serial = 0;        // increases with every message, for "scroll to newest"
        };

        explicit ConsoleLog(size_t capacity = 2000) : m_capacity(capacity) {}

        // Safe to call from any thread (textures load on a worker thread).
        void Add(Level level, std::string text);

        // A copy of the messages, oldest first. The panel takes one per frame.
        [[nodiscard]] std::vector<Message> Snapshot() const;
        [[nodiscard]] uint64_t LastSerial() const;
        [[nodiscard]] uint32_t Count(Level level) const;
        void Clear();

        // Routes Donut's log (log::info and friends) here as well as to its usual outputs, until
        // the returned guard is destroyed.
        class Capture
        {
        public:
            explicit Capture(ConsoleLog& log);
            ~Capture();
            Capture(const Capture&) = delete;
            Capture& operator=(const Capture&) = delete;
        };

    private:
        mutable std::mutex m_mutex;
        std::vector<Message> m_messages;
        size_t m_capacity;
        uint64_t m_serial = 0;
        uint32_t m_counts[3] = {};
    };
}

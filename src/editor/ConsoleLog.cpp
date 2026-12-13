// RayEngine - console messages.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/ConsoleLog.h"

#include <donut/core/log.h>

namespace ray
{
    void ConsoleLog::Add(Level level, std::string text)
    {
        // Messages end without a newline in the panel; Donut's sometimes carry one.
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
            text.pop_back();
        std::lock_guard lock(m_mutex);
        ++m_counts[int(level)];
        ++m_serial;
        if (!m_messages.empty() && m_messages.back().level == level && m_messages.back().text == text)
        {
            ++m_messages.back().count;
            m_messages.back().serial = m_serial;
            return;
        }
        if (m_messages.size() >= m_capacity)
            m_messages.erase(m_messages.begin(), m_messages.begin() + m_capacity / 4);   // drop the oldest quarter
        m_messages.push_back({ level, std::move(text), 1, m_serial });
    }

    std::vector<ConsoleLog::Message> ConsoleLog::Snapshot() const
    {
        std::lock_guard lock(m_mutex);
        return m_messages;
    }

    uint64_t ConsoleLog::LastSerial() const
    {
        std::lock_guard lock(m_mutex);
        return m_serial;
    }

    uint32_t ConsoleLog::Count(Level level) const
    {
        std::lock_guard lock(m_mutex);
        return m_counts[int(level)];
    }

    void ConsoleLog::Clear()
    {
        std::lock_guard lock(m_mutex);
        m_messages.clear();
        m_counts[0] = m_counts[1] = m_counts[2] = 0;
    }

    namespace
    {
        ConsoleLog* g_capturing = nullptr;
        donut::log::Callback g_previous;
    }

    ConsoleLog::Capture::Capture(ConsoleLog& log)
    {
        g_capturing = &log;
        g_previous = donut::log::GetCallback();
        donut::log::SetCallback([](donut::log::Severity severity, const char* text) {
            if (g_previous)
                g_previous(severity, text);   // the terminal, the debugger, error boxes, as before
            if (!g_capturing || severity == donut::log::Severity::Debug)
                return;
            const Level level = severity >= donut::log::Severity::Error ? Level::Error
                : severity == donut::log::Severity::Warning             ? Level::Warning
                                                                        : Level::Info;
            g_capturing->Add(level, text);
        });
    }

    ConsoleLog::Capture::~Capture()
    {
        donut::log::SetCallback(g_previous);
        g_capturing = nullptr;
    }
}

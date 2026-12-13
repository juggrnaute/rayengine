// RayEngine - the log file.
// Copyright (c) 2026 RayEngine contributors.

#include "LogFile.h"

#include <donut/core/log.h>

#include <chrono>
#include <ctime>
#include <mutex>

namespace ray
{
    namespace
    {
        std::mutex g_mutex;
        std::FILE* g_file = nullptr;
        std::filesystem::path g_path;
        donut::log::Callback g_previous;
        std::filesystem::path g_crashDump;

        const char* SeverityName(donut::log::Severity severity)
        {
            switch (severity)
            {
            case donut::log::Severity::Debug: return "DEBUG";
            case donut::log::Severity::Info: return "INFO";
            case donut::log::Severity::Warning: return "WARNING";
            case donut::log::Severity::Error: return "ERROR";
            case donut::log::Severity::Fatal: return "FATAL";
            default: return "";
            }
        }
    }

    bool StartLogFile(const std::filesystem::path& file)
    {
        StopLogFile();
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        const std::filesystem::path previous = file.parent_path() / (file.stem().string() + "-previous" + file.extension().string());
        if (std::filesystem::exists(file, ec))
            std::filesystem::rename(file, previous, ec);
#ifdef _WIN32
        std::FILE* opened = _wfsopen(file.wstring().c_str(), L"w", 0x20 /* _SH_DENYWR: others may read it while it's written */);
#else
        std::FILE* opened = std::fopen(file.string().c_str(), "w");
#endif
        if (!opened)
            return false;
        {
            std::lock_guard lock(g_mutex);
            g_file = opened;
            g_path = file;
            g_crashDump = file.parent_path() / (file.stem().string() + "-crash.dmp");
        }
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        char stamp[64] = {};
        std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        std::fprintf(opened, "RayEngine log, started %s\n", stamp);
        std::fflush(opened);
        g_previous = donut::log::GetCallback();
        donut::log::SetCallback([](donut::log::Severity severity, const char* text) {
            if (g_previous)
                g_previous(severity, text);   // (the console, the debugger, error boxes, as before)
            std::lock_guard lock(g_mutex);
            if (!g_file)
                return;
            std::fprintf(g_file, "%s: %s\n", SeverityName(severity), text);
            std::fflush(g_file);
        });
        return true;
    }

    void StopLogFile()
    {
        std::FILE* file = nullptr;
        {
            std::lock_guard lock(g_mutex);
            file = g_file;
            g_file = nullptr;
            g_path.clear();
        }
        if (!file)
            return;
        if (g_previous)
            donut::log::SetCallback(g_previous);
        else
            donut::log::ResetCallback();
        g_previous = nullptr;
        std::fclose(file);
    }

    std::filesystem::path LogFilePath()
    {
        std::lock_guard lock(g_mutex);
        return g_path;
    }

    std::FILE* LogFileHandle()
    {
        return g_file;
    }

    const std::filesystem::path& CrashDumpPath()
    {
        return g_crashDump;
    }
}

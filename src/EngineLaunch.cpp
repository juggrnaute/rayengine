// RayEngine - starting another copy of the engine.
// Copyright (c) 2026 RayEngine contributors.

#include "EngineLaunch.h"
#include "project/AssetMeta.h"

#include <cstdlib>
#include <filesystem>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <spawn.h>
#include <unistd.h>
extern char** environ;
#endif

namespace ray
{
    unsigned long CurrentProcessId()
    {
#ifdef _WIN32
        return GetCurrentProcessId();
#else
        return static_cast<unsigned long>(getpid());
#endif
    }

    void WaitForEarlierEngine(int& argc, char** argv, double seconds)
    {
        for (int i = 1; i + 1 < argc; ++i)
        {
            if (std::string(argv[i]) != "--after")
                continue;
            const unsigned long id = std::strtoul(argv[i + 1], nullptr, 10);
            for (int j = i; j + 2 <= argc; ++j)
                argv[j] = argv[j + 2];
            argc -= 2;
#ifdef _WIN32
            if (HANDLE earlier = OpenProcess(SYNCHRONIZE, FALSE, DWORD(id)))
            {
                WaitForSingleObject(earlier, DWORD(seconds * 1000.0));
                CloseHandle(earlier);
            }
#else
            for (double waited = 0.0; waited < seconds && id != 0 && kill(pid_t(id), 0) == 0; waited += 0.05)
                usleep(50000);
#endif
            return;
        }
    }

#ifdef _WIN32
    static BOOL WINAPI OnConsoleControl(DWORD event)
    {
        (void)event;
        // (Windows would end the process in a few seconds anyway, without DLSS's shutdown; ending it now
        // skips the libraries' unloading, where NVIDIA's crashes. The log is written line by line.)
        TerminateProcess(GetCurrentProcess(), 0);
        return TRUE;
    }
#endif

    void QuitAtOnceOnConsoleClose()
    {
#ifdef _WIN32
        SetConsoleCtrlHandler(OnConsoleControl, TRUE);
#endif
    }

    bool LaunchEngine(const std::vector<std::string>& arguments, std::string& error)
    {
#ifdef _WIN32
        std::wstring exe(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
        if (length == 0 || length >= exe.size())
        {
            error = "couldn't find the engine's executable";
            return false;
        }
        exe.resize(length);
        return LaunchProgram(std::filesystem::path(exe), arguments, error);
#else
        std::error_code ec;
        const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
        if (ec)
        {
            error = "couldn't find the engine's executable";
            return false;
        }
        return LaunchProgram(exe, arguments, error);
#endif
    }

    bool LaunchProgram(const std::filesystem::path& program, const std::vector<std::string>& arguments, std::string& error)
    {
#ifdef _WIN32
        const std::wstring exe = program.wstring();
        std::wstring command = L"\"" + exe + L"\"";
        for (std::string argument : arguments)
        {
            // A trailing backslash would escape the closing quote.
            while (argument.size() > 1 && (argument.back() == '\\' || argument.back() == '/'))
                argument.pop_back();
            command += L" \"" + FromUtf8(argument).wstring() + L"\"";
        }
        const std::wstring folder = program.parent_path().wstring();
        STARTUPINFOW startup = {};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process = {};
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.empty() ? nullptr : folder.c_str(),
                &startup, &process))
        {
            error = "Windows couldn't start it (error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
#else
        std::vector<std::string> owned = { program.string() };
        owned.insert(owned.end(), arguments.begin(), arguments.end());
        std::vector<char*> argv;
        for (std::string& argument : owned)
            argv.push_back(argument.data());
        argv.push_back(nullptr);
        pid_t pid = 0;
        if (posix_spawn(&pid, program.c_str(), nullptr, nullptr, argv.data(), environ) != 0)
        {
            error = "couldn't start it";
            return false;
        }
        return true;
#endif
    }
}

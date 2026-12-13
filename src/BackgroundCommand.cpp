// RayEngine - a program run in the background.
// Copyright (c) 2026 RayEngine contributors.

#include "BackgroundCommand.h"

#include "project/AssetMeta.h"

#include <cstdio>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#endif

namespace ray
{
    BackgroundCommand::~BackgroundCommand()
    {
        if (m_thread.joinable())
        {
            if (m_state->running.load())
                m_thread.detach();
            else
                m_thread.join();
        }
    }

    std::filesystem::path BackgroundCommand::ThisProgram()
    {
#ifdef _WIN32
        std::wstring exe(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
        exe.resize(length < exe.size() ? length : 0);
        return std::filesystem::path(exe);
#else
        std::error_code ec;
        return std::filesystem::read_symlink("/proc/self/exe", ec);
#endif
    }

    void BackgroundCommand::Start(const std::filesystem::path& program, const std::vector<std::string>& arguments)
    {
        if (m_state->running.load())
            return;
        Wait();
        const std::u8string native = program.lexically_normal().make_preferred().u8string();
        std::string command = "\"" + std::string(native.begin(), native.end()) + "\"";
        for (std::string argument : arguments)
        {
            // A trailing backslash would escape the closing quote.
            while (argument.size() > 1 && (argument.back() == '\\' || argument.back() == '/'))
                argument.pop_back();
            command += " \"" + argument + "\"";
        }
        m_state = std::make_shared<State>();
        m_state->running = true;
        m_thread = std::thread(Run, m_state, command);
    }

    std::vector<std::string> BackgroundCommand::TakeOutput()
    {
        std::lock_guard lock(m_state->mutex);
        return std::exchange(m_state->output, {});
    }

    std::optional<int> BackgroundCommand::TakeExitCode()
    {
        if (m_state->running.load())
            return std::nullopt;
        std::lock_guard lock(m_state->mutex);
        return std::exchange(m_state->exitCode, std::nullopt);
    }

    void BackgroundCommand::Wait()
    {
        if (m_thread.joinable())
            m_thread.join();
    }

    void BackgroundCommand::Run(std::shared_ptr<State> state, std::string command)
    {
#ifdef _WIN32
        // cmd.exe takes off one pair of quotes around the whole line; wide, so any folder name works.
        const std::wstring line = L"\"" + FromUtf8(command + " 2>&1").wstring() + L"\"";
        FILE* pipe = _wpopen(line.c_str(), L"r");
#else
        FILE* pipe = popen((command + " 2>&1").c_str(), "r");
#endif
        int code = -1;
        if (!pipe)
        {
            std::lock_guard lock(state->mutex);
            state->output.push_back("Couldn't run " + command);
        }
        else
        {
            std::string pending;
            char buffer[512];
            auto flush = [&](bool all) {
                size_t end;
                while ((end = pending.find('\n')) != std::string::npos || (all && !pending.empty()))
                {
                    if (end == std::string::npos)
                        end = pending.size();
                    std::string text = pending.substr(0, end);
                    if (!text.empty() && text.back() == '\r')
                        text.pop_back();
                    pending.erase(0, end < pending.size() ? end + 1 : end);
                    std::lock_guard lock(state->mutex);
                    state->output.push_back(std::move(text));
                }
            };
            while (fgets(buffer, sizeof buffer, pipe))
            {
                pending += buffer;
                flush(false);
            }
            flush(true);
#ifdef _WIN32
            code = _pclose(pipe);
#else
            const int status = pclose(pipe);
            code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
        }
        {
            std::lock_guard lock(state->mutex);
            state->exitCode = code;
        }
        state->running = false;
    }
}

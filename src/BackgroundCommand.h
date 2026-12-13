// RayEngine - a program run in the background, its output passed on line by line (File > Build Game
// runs `RayEngine --build-game` this way, so the editor stays usable while the game builds). Tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ray
{
    class BackgroundCommand
    {
    public:
        BackgroundCommand() = default;
        ~BackgroundCommand();
        BackgroundCommand(const BackgroundCommand&) = delete;
        BackgroundCommand& operator=(const BackgroundCommand&) = delete;

        // Runs `program` with `arguments` (UTF-8; each quoted), its output and errors read together.
        // Ignored while one is running.
        void Start(const std::filesystem::path& program, const std::vector<std::string>& arguments);
        [[nodiscard]] bool Running() const { return m_state->running.load(); }
        // The output since the last call, a line each.
        std::vector<std::string> TakeOutput();
        // The program's exit code once it has finished (once).
        std::optional<int> TakeExitCode();
        void Wait();

        // This program's own path (the editor's), to run it again with other arguments.
        static std::filesystem::path ThisProgram();

    private:
        // Shared with the thread reading the program's output, which outlives this if the editor closes
        // mid-build (the program finishes on its own; nothing waits for it).
        struct State
        {
            std::atomic<bool> running = false;
            std::mutex mutex;
            std::vector<std::string> output;
            std::optional<int> exitCode;
        };
        static void Run(std::shared_ptr<State> state, std::string command);
        std::shared_ptr<State> m_state = std::make_shared<State>();
        std::thread m_thread;
    };
}

// RayEngine - starting another copy of the engine (File > Open Project and New Project: the
// editor closes and opens again on the other project, as Unity does).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    // Runs this executable again with `arguments` (UTF-8). False, with the reason, if it couldn't.
    bool LaunchEngine(const std::vector<std::string>& arguments, std::string& error);
    // The process id of this one (for `--after`).
    unsigned long CurrentProcessId();
    // When started with `--after <process id>` (a project switch: the editor that launched this one
    // still closing), waits up to `seconds` for that process to end, so the two never hold the log
    // file, the console or the graphics card's DLSS at once. Before anything else in main. Removes the
    // two arguments from argc and argv.
    void WaitForEarlierEngine(int& argc, char** argv, double seconds);
    // Closing the console window (or Ctrl+C in it) ends the program at once, rather than through
    // Windows' default, which unloads NVIDIA's DLSS without its shutdown and crashes on the way out.
    void QuitAtOnceOnConsoleClose();
    // Starts another program (a built game: Build Settings' Play), in its own folder, without waiting.
    bool LaunchProgram(const std::filesystem::path& program, const std::vector<std::string>& arguments, std::string& error);
}

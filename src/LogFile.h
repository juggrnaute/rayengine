// RayEngine - every message a run logs, also written to a file: a program started by double-clicking
// has no console window (ConsoleWindow.h), so the file is where its messages and any crash report
// are (Help > Show Log File in the editor). Tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdio>
#include <filesystem>

namespace ray
{
    // Writes every message logged from now on to `file` as well (folders made; the run before's file
    // kept beside it as "<name>-previous.log"), each line written out at once, so a crash loses nothing.
    // False if the file can't be made (nothing changes then).
    bool StartLogFile(const std::filesystem::path& file);
    // Stops writing to it (the tests; a program's end closes it anyway).
    void StopLogFile();
    // The file being written, or empty.
    std::filesystem::path LogFilePath();
    // The open file, for the crash handler to write its report into (nullptr when none), and where its
    // crash dump goes (beside the log; empty when none). Neither waits on a lock: a crash may happen
    // while a message is being written.
    std::FILE* LogFileHandle();
    const std::filesystem::path& CrashDumpPath();
}

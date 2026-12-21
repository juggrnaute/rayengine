// RayEngine - crash reports. When the engine crashes, it prints what happened and where
// (the call stack, with function names and source lines from the build's debug symbols) to the
// terminal and the log file. On Windows it also writes RayEngine-crash.dmp, which Visual Studio can
// open; on Linux the system keeps its own core dump where it is set up to. Without this a crash closes the window silently.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

namespace ray
{
    // Call once, first thing in main. Windows and Linux.
    void InstallCrashHandler();
}

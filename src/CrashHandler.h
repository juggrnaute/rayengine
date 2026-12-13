// RayEngine - crash reports. When the engine crashes on Windows, it prints what happened and where
// (the call stack, with function names and source lines from the build's debug symbols) to the
// terminal, and writes RayEngine-crash.dmp next to where it was started, which Visual Studio can
// open. Without this a crash closes the window silently.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

namespace ray
{
    // Call once, first thing in main. Does nothing on other platforms (yet).
    void InstallCrashHandler();
}

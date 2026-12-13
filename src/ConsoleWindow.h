// RayEngine - no console window when the editor or a game is started by double-clicking it; its
// messages still print in a terminal it's started from (and always go to the log file, LogFile.h).
// The programs' manifest (src/RayEngine.manifest) asks Windows (11 24H2 and later) not to open a
// console for them; this does the rest. Windows only; nothing elsewhere.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

namespace ray
{
    // Call first thing in main. Started from a terminal: its output goes there. Started otherwise: a
    // console without a window, so the programs it runs (the code's build, File > Build Game's) don't
    // open console windows of their own either.
    void SetUpConsole();
}

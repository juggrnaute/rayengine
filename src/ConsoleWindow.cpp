// RayEngine - the console window.
// Copyright (c) 2026 RayEngine contributors.

#include "ConsoleWindow.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>

namespace ray
{
    namespace
    {
        // AllocConsoleWithOptions (Windows 11 24H2), looked up so older Windows and SDKs still build and run.
        struct AllocOptions
        {
            int mode;           // 2: ALLOC_CONSOLE_MODE_NO_WINDOW
            BOOL useShowWindow;
            WORD showWindow;
        };
        using AllocConsoleWithOptionsFn = HRESULT(WINAPI*)(AllocOptions*, int*);

        bool HasStandardOutput()
        {
            const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
            return out != nullptr && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN;
        }
    }

    void SetUpConsole()
    {
        if (GetConsoleWindow() != nullptr)
            return;   // (a console already: an older Windows that opened one, or a terminal's)
        // Started from a terminal, if Windows didn't attach to it already: its window takes the output
        // (unless the output already goes somewhere, a pipe or a file).
        if (AttachConsole(ATTACH_PARENT_PROCESS))
        {
            if (!HasStandardOutput())
            {
                FILE* stream = nullptr;
                freopen_s(&stream, "CONOUT$", "w", stdout);
                freopen_s(&stream, "CONOUT$", "w", stderr);
            }
            return;
        }
        // Double-clicked: a console without a window, for the programs it runs to share.
        if (HMODULE kernel = GetModuleHandleW(L"kernel32.dll"))
            if (auto alloc = reinterpret_cast<AllocConsoleWithOptionsFn>(GetProcAddress(kernel, "AllocConsoleWithOptions")))
            {
                AllocOptions options = { 2, FALSE, 0 };
                int result = 0;
                alloc(&options, &result);
            }
    }
}
#else
namespace ray
{
    void SetUpConsole() {}
}
#endif

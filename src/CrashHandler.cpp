// RayEngine - crash reports.
// Copyright (c) 2026 RayEngine contributors.

#include "CrashHandler.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#include <cstring>

#include <cstdarg>

#include "LogFile.h"

namespace ray
{
    // To the console and the log file (a program started by double-clicking has no console).
    static void Report(const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        std::vfprintf(stderr, format, args);
        va_end(args);
        if (std::FILE* file = LogFileHandle())
        {
            va_start(args, format);
            std::vfprintf(file, format, args);
            va_end(args);
            std::fflush(file);
        }
    }

    static const char* ExceptionName(DWORD code)
    {
        switch (code)
        {
        case EXCEPTION_ACCESS_VIOLATION: return "access violation (a bad pointer)";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds exceeded";
        case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
        case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer divide by zero";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
        case 0xE06D7363: return "unhandled C++ exception";
        case 0xC0000409: return "stack buffer overrun or fast-fail (often an assertion or std::terminate)";
        default: return "exception";
        }
    }

    static LONG WINAPI OnCrash(EXCEPTION_POINTERS* info)
    {
        // Keep it simple and self-contained: the process is in an unknown state.
        const DWORD code = info->ExceptionRecord->ExceptionCode;
        Report("\nRayEngine crashed: %s (0x%08lX).\nWhere it happened (most recent first):\n",
            ExceptionName(code), static_cast<unsigned long>(code));

        HANDLE process = GetCurrentProcess();
        HANDLE thread = GetCurrentThread();
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS);
        SymInitialize(process, nullptr, TRUE);

        CONTEXT context = *info->ContextRecord;
        STACKFRAME64 frame = {};
        frame.AddrPC.Offset = context.Rip;
        frame.AddrPC.Mode = AddrModeFlat;
        frame.AddrFrame.Offset = context.Rbp;
        frame.AddrFrame.Mode = AddrModeFlat;
        frame.AddrStack.Offset = context.Rsp;
        frame.AddrStack.Mode = AddrModeFlat;
        for (int depth = 0; depth < 32; ++depth)
        {
            if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, nullptr, SymFunctionTableAccess64,
                    SymGetModuleBase64, nullptr) || frame.AddrPC.Offset == 0)
                break;
            const DWORD64 address = frame.AddrPC.Offset;

            char symbolBuffer[sizeof(SYMBOL_INFO) + 256] = {};
            SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(symbolBuffer);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = 255;
            DWORD64 symbolOffset = 0;
            IMAGEHLP_LINE64 line = {};
            line.SizeOfStruct = sizeof(line);
            DWORD lineOffset = 0;
            char module[MAX_PATH] = "?";
            if (const DWORD64 base = SymGetModuleBase64(process, address))
                GetModuleFileNameA(reinterpret_cast<HMODULE>(base), module, MAX_PATH);
            const char* moduleName = std::strrchr(module, '\\') ? std::strrchr(module, '\\') + 1 : module;

            if (SymFromAddr(process, address, &symbolOffset, symbol))
            {
                if (SymGetLineFromAddr64(process, address, &lineOffset, &line))
                    Report("  %s  (%s:%lu)\n", symbol->Name, line.FileName, static_cast<unsigned long>(line.LineNumber));
                else
                    Report("  %s  [%s]\n", symbol->Name, moduleName);
            }
            else
                Report("  %s+0x%llx\n", moduleName,
                    static_cast<unsigned long long>(address - SymGetModuleBase64(process, address)));
        }

        // A dump for Visual Studio (File > Open > the .dmp, with the matching build's .pdb).
        // (Beside the log file when there is one: a game's own folder may not be writable.)
        const std::filesystem::path& dumpPath = CrashDumpPath();
        const std::wstring dumpFile = dumpPath.empty() ? std::wstring(L"RayEngine-crash.dmp") : dumpPath.wstring();
        HANDLE file = CreateFileW(dumpFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION exception = { GetCurrentThreadId(), info, FALSE };
            MiniDumpWriteDump(process, GetCurrentProcessId(), file, MiniDumpNormal, &exception, nullptr, nullptr);
            CloseHandle(file);
            Report("A crash dump was written to %ls.\n", dumpFile.c_str());
        }
        std::fflush(stderr);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    void InstallCrashHandler()
    {
        SetUnhandledExceptionFilter(OnCrash);
    }
}
#else
namespace ray
{
    void InstallCrashHandler() {}
}
#endif

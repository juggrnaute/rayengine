// RayEngine - what a crash in a project's system was (CrashReport.h).
// Copyright (c) 2026 RayEngine contributors.

#include "play/CrashReport.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#if defined(_MSC_VER)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <cstring>
#include <mutex>
#endif

namespace ray
{
    std::string CrashMessage(const std::string& name, const std::string& where, const CrashDetails& details)
    {
        std::string at = details.file[0] ? std::string(" at ") + details.file + ":" + std::to_string(details.line) : std::string();
        std::string what;
        if (details.nullPointer)
            what = "it used a null pointer: most often a Get that found nothing (an empty object field, or an object without "
                   "that component) used without checking it first";
        else if (details.badMemory)
            what = "it read or wrote memory it shouldn't, such as through a pointer kept from an earlier frame";
        else if (details.code == 0xC0000094u)
            what = "it divided a whole number by zero";
        else if (details.code == 0xC00000FDu)
            what = "it ran out of stack, often a function that calls itself without end";
        else
        {
            char code[16];
            std::snprintf(code, sizeof code, "0x%08X", static_cast<unsigned>(details.code));
            what = std::string("Windows reported exception ") + code;
        }
        return "The system " + name + " (" + where + ") crashed" + at + ": " + what + ". It has stopped; the other systems go on.";
    }

    bool IsLibraryFile(const std::string& path)
    {
        std::string p = path;
        std::transform(p.begin(), p.end(), p.begin(), [](unsigned char c) { return c == '\\' ? '/' : char(std::tolower(c)); });
        return p.find("/include/rayengine/") != std::string::npos || p.find("/microsoft visual studio/") != std::string::npos
            || p.find("/windows kits/") != std::string::npos;
    }

#if defined(_MSC_VER)
    namespace
    {
        // The project's line the crash happened on: the stack walked from where it stopped, the first
        // frame in the project's code (inlined ones included) whose file is its own, not a header it
        // called into. Symbols loaded for this lookup only and let go after it, so the debug file isn't
        // held open when the code is rebuilt.
        void FindLine(const CONTEXT& crashed, const void* codeAddress, CrashDetails& details)
        {
            static std::mutex lookups;   // (DbgHelp is single-threaded)
            const std::lock_guard<std::mutex> lock(lookups);
            HMODULE code = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    static_cast<LPCWSTR>(codeAddress), &code))
                return;
            HANDLE process = GetCurrentProcess();
            HANDLE thread = GetCurrentThread();
            SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
            if (!SymInitialize(process, nullptr, TRUE))
                return;
            const DWORD64 codeBase = reinterpret_cast<DWORD64>(code);

            CONTEXT context = crashed;
            STACKFRAME_EX frame = {};
            frame.StackFrameSize = sizeof(frame);
            frame.AddrPC.Offset = context.Rip;
            frame.AddrPC.Mode = AddrModeFlat;
            frame.AddrFrame.Offset = context.Rbp;
            frame.AddrFrame.Mode = AddrModeFlat;
            frame.AddrStack.Offset = context.Rsp;
            frame.AddrStack.Mode = AddrModeFlat;
            bool found = false, inCode = false;
            DWORD64 previous = 0;
            for (int depth = 0; depth < 48 && !found; ++depth)
            {
                if (!StackWalkEx(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, nullptr, SymFunctionTableAccess64,
                        SymGetModuleBase64, nullptr, SYM_STKWALK_DEFAULT) || frame.AddrPC.Offset == 0)
                    break;
                const DWORD64 pc = frame.AddrPC.Offset;
                const bool here = SymGetModuleBase64(process, pc) == codeBase;
                if (!here)
                {
                    if (inCode)
                        break;   // (out of the project's code again: the engine that ran the system)
                    previous = pc;
                    continue;    // (the engine, called from the project's code: on to its caller)
                }
                inCode = true;
                // A return address is the instruction after the call: one byte back is the call's line.
                // (An inlined frame shares its pc with the frame before it, and needs no step back.)
                const DWORD64 address = depth > 0 && pc != previous ? pc - 1 : pc;
                previous = pc;
                IMAGEHLP_LINE64 line = {};
                line.SizeOfStruct = sizeof(line);
                DWORD displacement = 0;
                if (!SymGetLineFromInlineContext(process, address, frame.InlineFrameContext, 0, &displacement, &line) || !line.FileName)
                    continue;
                const std::string file = line.FileName;
                if (!details.file[0] || !IsLibraryFile(file))
                {
                    const size_t slash = file.find_last_of("/\\");
                    const std::string name = slash == std::string::npos ? file : file.substr(slash + 1);
                    strncpy_s(details.file, name.c_str(), _TRUNCATE);
                    details.line = int(line.LineNumber);
                    found = !IsLibraryFile(file);
                }
            }
            SymCleanup(process);
        }
    }

    long CrashFilter(void* pointers, const void* codeAddress, CrashDetails& details)
    {
        const EXCEPTION_POINTERS* info = static_cast<const EXCEPTION_POINTERS*>(pointers);
        if (!info || !info->ExceptionRecord)
            return EXCEPTION_EXECUTE_HANDLER;
        const EXCEPTION_RECORD& record = *info->ExceptionRecord;
        details.code = uint32_t(record.ExceptionCode);
        if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2)
        {
            details.badMemory = true;
            details.nullPointer = record.ExceptionInformation[1] < 0x10000;   // (the first 64 KB are never mapped)
        }
        // (Not with the stack used up: the lookup needs stack of its own.)
        if (record.ExceptionCode != EXCEPTION_STACK_OVERFLOW && info->ContextRecord)
            FindLine(*info->ContextRecord, codeAddress, details);
        return EXCEPTION_EXECUTE_HANDLER;
    }
#endif
}

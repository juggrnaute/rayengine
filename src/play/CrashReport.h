// RayEngine - what a crash in a project's system was, for its Console message: the line in the
// project's code it happened on (looked up in the code's debug file, Code.pdb, only when one happens:
// nothing is spent while systems run), and whether it went through a null pointer (an address near
// zero: often a Get that found nothing, used without checking). The lookup is Windows-only; the
// message is plain text, tested on its own.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>

namespace ray
{
    // Filled in while a crash is caught (CrashFilter). Plain data: it's written inside the handler.
    struct CrashDetails
    {
        uint32_t code = 0;              // Windows' exception code (0: not known)
        bool badMemory = false;         // an access violation: memory read or written that it shouldn't
        bool nullPointer = false;       // ...at an address near zero (through a null pointer)
        char file[260] = {};            // where in the project's code, its file name alone ("" not known)
        int line = 0;
    };

    // The Console's message for a crashed system: `name` and `where` (its RAY_SYSTEM line, "Turn.cpp:12"),
    // and what the crash was.
    std::string CrashMessage(const std::string& name, const std::string& where, const CrashDetails& details);

    // Whether a source file is the engine's or the compiler's (a header the project's code calls into,
    // Object.h's Get), not the project's own: the line named is the project's that called it.
    bool IsLibraryFile(const std::string& path);

#if defined(_MSC_VER)
    // The filter of a __except around a project's system: fills `details` (the stack is still there
    // while a filter runs) and says to handle it. `pointers` is GetExceptionInformation(); `codeAddress`
    // any address in the project's code (the system's function), to tell its frames from the engine's.
    long CrashFilter(void* pointers, const void* codeAddress, CrashDetails& details);
#endif
}

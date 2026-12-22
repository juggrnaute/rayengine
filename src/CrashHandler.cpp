// RayEngine - crash reports.
// Copyright (c) 2026 RayEngine contributors.

#include "CrashHandler.h"
#include "ProgramFolder.h"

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
#elif defined(__linux__)
#include "LogFile.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cxxabi.h>
#include <dlfcn.h>
#include <elf.h>
#include <execinfo.h>
#include <fcntl.h>
#include <link.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>
#include <vector>

// How it works: a crash arrives as a signal, in the middle of anything, perhaps while memory is being
// allocated, when almost nothing is safe to call. So the crashed program only walks its own stack, then makes
// a copy of itself (_Fork) to find the names and write the report. If that copy gets stuck or crashes too, the
// program writes the bare addresses itself.
namespace ray
{
    namespace
    {
        constexpr int kMostFrames = 64;
        constexpr int kShownFrames = 32;
        constexpr int kSignals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };

        alignas(16) char g_stack[256 * 1024];   // the handler's own: after a stack overflow the program's has no room
        std::atomic_flag g_crashing = ATOMIC_FLAG_INIT;
        void* g_frames[kMostFrames];

        const char* SignalName(int signal)
        {
            switch (signal)
            {
            case SIGSEGV: return "access violation (a bad pointer, or the stack ran out)";
            case SIGBUS: return "bus error (a bad address, or a file that shrank while it was read)";
            case SIGILL: return "illegal instruction";
            case SIGFPE: return "integer divide by zero";
            case SIGABRT: return "aborted (often an assertion or an unhandled C++ exception)";
            default: return "signal";
            }
        }

        // To the terminal and the log file, with nothing but write().
        void Put(const char* text, size_t length)
        {
            const int log = LogFileHandle() ? fileno(LogFileHandle()) : -1;
            for (const int file : { STDERR_FILENO, log })
                for (size_t done = 0; file >= 0 && done < length;)
                {
                    const ssize_t count = write(file, text + done, length - done);
                    if (count <= 0 && errno != EINTR)
                        break;
                    done += count > 0 ? size_t(count) : 0;
                }
        }
        void Put(const char* text) { Put(text, std::strlen(text)); }

        void PutHex(uintptr_t value)
        {
            char digits[2 + 2 * sizeof value];
            size_t at = sizeof digits;
            do
                digits[--at] = "0123456789abcdef"[value & 15];
            while ((value >>= 4) != 0);
            digits[--at] = 'x';
            digits[--at] = '0';
            Put(digits + at, sizeof digits - at);
        }

        // ---- In the copy only, from here ----

        // The functions of an ELF file's own symbol table: static ones too, which the system can't name.
        struct Symbols
        {
            struct Function { uint64_t start, size; const char* name; };
            std::vector<Function> functions;

            explicit Symbols(const char* path)
            {
                const int file = open(path, O_RDONLY | O_CLOEXEC);
                struct stat info = {};
                if (file < 0 || fstat(file, &info) != 0 || size_t(info.st_size) < sizeof(Elf64_Ehdr))
                    return;
                const size_t size = size_t(info.st_size);
                void* mapped = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0);   // (given back when the copy ends)
                if (mapped == MAP_FAILED)
                    return;
                const char* bytes = static_cast<const char*>(mapped);
                const auto* header = reinterpret_cast<const Elf64_Ehdr*>(bytes);
                if (std::memcmp(header->e_ident, ELFMAG, SELFMAG) != 0 || header->e_ident[EI_CLASS] != ELFCLASS64
                    || header->e_shoff + uint64_t(header->e_shnum) * sizeof(Elf64_Shdr) > size)
                    return;
                const auto* sections = reinterpret_cast<const Elf64_Shdr*>(bytes + header->e_shoff);
                for (int i = 0; i < header->e_shnum; ++i)
                {
                    if (sections[i].sh_type != SHT_SYMTAB || sections[i].sh_link >= header->e_shnum)
                        continue;
                    const Elf64_Shdr& names = sections[sections[i].sh_link];
                    if (sections[i].sh_offset + sections[i].sh_size > size || names.sh_offset + names.sh_size > size)
                        continue;
                    const auto* symbols = reinterpret_cast<const Elf64_Sym*>(bytes + sections[i].sh_offset);
                    for (size_t s = 0; s < sections[i].sh_size / sizeof(Elf64_Sym); ++s)
                        if (ELF64_ST_TYPE(symbols[s].st_info) == STT_FUNC && symbols[s].st_value && symbols[s].st_name < names.sh_size)
                            functions.push_back({ symbols[s].st_value, symbols[s].st_size, bytes + names.sh_offset + symbols[s].st_name });
                }
                std::sort(functions.begin(), functions.end(), [](const Function& a, const Function& b) { return a.start < b.start; });
            }

            const char* Name(uint64_t address) const
            {
                const auto after = std::upper_bound(functions.begin(), functions.end(), address,
                    [](uint64_t at, const Function& function) { return at < function.start; });
                if (after == functions.begin())
                    return nullptr;
                const Function& function = *(after - 1);
                return address < function.start + std::max<uint64_t>(function.size, 1) ? function.name : nullptr;
            }
        };

        std::string Readable(const char* name)
        {
            int status = 0;
            char* plain = abi::__cxa_demangle(name, nullptr, nullptr, &status);
            return status == 0 && plain ? plain : name;
        }

        // Source lines ("Viewer.cpp:120"), where the machine has addr2line (it comes with the compiler) and the
        // program its debug information; empty for the rest.
        std::vector<std::string> SourceLines(const std::string& program, const std::vector<uintptr_t>& addresses)
        {
            std::vector<std::string> lines(addresses.size());
            std::string command = "addr2line -e '";
            for (const char c : program)
                command += c == '\'' ? std::string("'\\''") : std::string(1, c);
            command += "'";
            for (const uintptr_t address : addresses)
            {
                char text[32];
                std::snprintf(text, sizeof text, " 0x%lx", static_cast<unsigned long>(address));
                command += text;
            }
            std::FILE* output = popen((command + " 2>/dev/null").c_str(), "r");
            if (!output)
                return lines;
            char line[4096];
            for (size_t i = 0; i < lines.size() && std::fgets(line, sizeof line, output); ++i)
                if (line[0] != '?' && !std::strstr(line, ":?"))
                {
                    lines[i] = line;
                    if (const size_t end = lines[i].find_first_of("\n ("); end != std::string::npos && end > 0)
                        lines[i].resize(end);
                }
            pclose(output);
            return lines;
        }

        void WriteReport(void* const* frames, int count)
        {
            struct Frame { std::string module; uintptr_t offset = 0; bool own = false; const char* name = nullptr; };
            const std::string program = ProgramPath().string();
            Dl_info self = {};
            dladdr(reinterpret_cast<void*>(&WriteReport), &self);
            std::vector<Frame> found;
            std::vector<uintptr_t> own;
            for (int i = 0; i < count; ++i)
            {
                // (Every address but the first is where a call returns to: one back is the call itself.)
                const uintptr_t address = reinterpret_cast<uintptr_t>(frames[i]) - (i > 0 ? 1 : 0);
                Frame frame;
                Dl_info info = {};
                if (dladdr(reinterpret_cast<void*>(address), &info) && info.dli_fname)
                {
                    frame.own = info.dli_fbase == self.dli_fbase;
                    frame.module = frame.own ? program : info.dli_fname;
                    frame.offset = address - reinterpret_cast<uintptr_t>(info.dli_fbase);
                    frame.name = info.dli_sname;
                }
                else
                    frame.offset = address;
                if (frame.own)
                    own.push_back(frame.offset);
                found.push_back(frame);
            }
            const Symbols symbols(program.c_str());
            const std::vector<std::string> lines = SourceLines(program, own);
            size_t nextOwn = 0;
            for (const Frame& frame : found)
            {
                const size_t slash = frame.module.rfind('/');
                const std::string module = frame.module.empty() ? "?" : slash == std::string::npos ? frame.module : frame.module.substr(slash + 1);
                const std::string line = frame.own ? lines[nextOwn++] : std::string();
                const char* name = frame.own ? symbols.Name(frame.offset) : frame.name;
                char offset[32];
                std::snprintf(offset, sizeof offset, "+0x%lx", static_cast<unsigned long>(frame.offset));
                std::string text = "  " + (name ? Readable(name) + "  " : std::string());
                text += !line.empty() ? "(" + line + ")" : name ? "[" + module + offset + "]" : module + offset;
                text += "\n";
                Put(text.c_str(), text.size());
            }
        }

        // ---- In the crashed program ----

        void OnCrash(int signal, siginfo_t*, void* state)
        {
            if (g_crashing.test_and_set())
                for (;;)
                    pause();   // (another thread is reporting; it ends the program)

            Put("\nRayEngine crashed: ");
            Put(SignalName(signal));
            Put(".\nWhere it happened (most recent first):\n");

            // The stack as it was when it crashed: the frames above that are this handler's.
            int count = backtrace(g_frames, kMostFrames);
            int first = 0;
            void* at = nullptr;
#if defined(__x86_64__)
            at = reinterpret_cast<void*>(static_cast<ucontext_t*>(state)->uc_mcontext.gregs[REG_RIP]);
#elif defined(__aarch64__)
            at = reinterpret_cast<void*>(static_cast<ucontext_t*>(state)->uc_mcontext.pc);
#endif
            for (int i = 0; i < count; ++i)
                if (g_frames[i] == at)
                    first = i;
            count = std::min(count - first, kShownFrames);

            bool written = false;
            const pid_t copy = _Fork();
            if (copy == 0)
            {
                for (const int each : kSignals)
                    std::signal(each, SIG_DFL);
                WriteReport(g_frames + first, count);
                _exit(0);
            }
            if (copy > 0)
            {
                int status = 0;
                pid_t ended = 0;
                for (int tenths = 0; tenths < 150 && (ended = waitpid(copy, &status, WNOHANG)) == 0; ++tenths)
                    usleep(100000);
                if (ended == 0)
                {
                    kill(copy, SIGKILL);
                    waitpid(copy, &status, 0);
                }
                written = ended == copy && WIFEXITED(status) && WEXITSTATUS(status) == 0;
            }
            if (!written)
                for (int i = 0; i < count; ++i)
                {
                    Dl_info info = {};
                    const bool known = dladdr(g_frames[first + i], &info) && info.dli_fname;
                    Put("  ");
                    Put(known ? info.dli_fname : "?");
                    Put("+");
                    PutHex(reinterpret_cast<uintptr_t>(g_frames[first + i]) - (known ? reinterpret_cast<uintptr_t>(info.dli_fbase) : 0));
                    Put("\n");
                }
            Put("(If this system keeps core dumps, `coredumpctl list` shows this one.)\n");

            // Crash as it would have without this: the system makes its core dump, and whoever started the
            // program sees that it crashed.
            std::signal(signal, SIG_DFL);
            sigset_t only;
            sigemptyset(&only);
            sigaddset(&only, signal);
            raise(signal);
            pthread_sigmask(SIG_UNBLOCK, &only, nullptr);
            _exit(128 + signal);
        }
    }

    void InstallCrashHandler()
    {
        // (The first call loads a library: now, not in the middle of a crash.)
        void* unused[2];
        backtrace(unused, 2);

        stack_t stack = {};
        stack.ss_sp = g_stack;
        stack.ss_size = sizeof g_stack;
        sigaltstack(&stack, nullptr);   // (the main thread's; a worker's stack overflow goes unreported)
        struct sigaction action = {};
        action.sa_sigaction = OnCrash;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        for (const int signal : kSignals)
            sigaction(signal, &action, nullptr);
    }
}
#elif defined(__APPLE__)
#include "LogFile.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <execinfo.h>
#include <unistd.h>

// macOS writes a full report of its own for every crash, with every function named, so this only puts what happened and
// the stack into our log, with calls that are safe in the middle of a crash, and lets macOS do the rest.
namespace ray
{
    namespace
    {
        constexpr int kSignals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
        alignas(16) char g_stack[256 * 1024];   // the handler's own: after a stack overflow the program's has no room
        std::atomic_flag g_crashing = ATOMIC_FLAG_INIT;

        const char* SignalName(int signal)
        {
            switch (signal)
            {
            case SIGSEGV: return "access violation (a bad pointer, or the stack ran out)";
            case SIGBUS: return "bus error (a bad address, or a file that shrank while it was read)";
            case SIGILL: return "illegal instruction";
            case SIGFPE: return "arithmetic error";
            case SIGABRT: return "aborted (often an assertion or an unhandled C++ exception)";
            case SIGTRAP: return "stopped itself (a check in the program or a library failed; the lines before this may say which)";
            default: return "signal";
            }
        }

        void Put(int file, const char* text)
        {
            const ssize_t written = write(file, text, std::strlen(text));
            (void)written;
        }

        void OnCrash(int signal, siginfo_t*, void*)
        {
            if (g_crashing.test_and_set())
                for (;;)
                    pause();   // (another thread is reporting; it ends the program)
            WriteCrashStack(signal, STDERR_FILENO);
            if (std::FILE* log = LogFileHandle())
                WriteCrashStack(signal, fileno(log));
            // Crash as it would have without this, for macOS's own report.
            std::signal(signal, SIG_DFL);
            sigset_t only;
            sigemptyset(&only);
            sigaddset(&only, signal);
            raise(signal);
            pthread_sigmask(SIG_UNBLOCK, &only, nullptr);
            _exit(128 + signal);
        }
    }

    void WriteCrashStack(int signal, int file)
    {
        Put(file, "\nRayEngine crashed: ");
        Put(file, SignalName(signal));
        Put(file, ".\nWhere it happened (most recent first; the first few are this report's own):\n");
        void* frames[48];
        backtrace_symbols_fd(frames, backtrace(frames, 48), file);
        Put(file, "(macOS's own report names more: Console > Crash Reports, or ~/Library/Logs/DiagnosticReports.)\n");
    }

    void InstallCrashHandler()
    {
        // (The first call loads a library: now, not in the middle of a crash.)
        void* unused[2];
        backtrace(unused, 2);

        stack_t stack = {};
        stack.ss_sp = g_stack;
        stack.ss_size = sizeof g_stack;
        sigaltstack(&stack, nullptr);   // (the main thread's; a worker's stack overflow goes unreported)
        struct sigaction action = {};
        action.sa_sigaction = OnCrash;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        for (const int signal : kSignals)
            sigaction(signal, &action, nullptr);
    }
}
#else
namespace ray
{
    void InstallCrashHandler() {}
}
#endif

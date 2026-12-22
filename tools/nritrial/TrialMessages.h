// Counts and prints what NVRHI's and NRI's checks report. One problem fails a test.
#pragma once

#include <cstdio>

#include <nvrhi/nvrhi.h>

namespace trial
{
struct Messages final : nvrhi::IMessageCallback
{
    int problems = 0;
    void message(nvrhi::MessageSeverity severity, const char* text) override
    {
        if (severity != nvrhi::MessageSeverity::Info)
            problems++;
        std::fprintf(stderr, "[%s] %s\n", severity == nvrhi::MessageSeverity::Info ? "info" : "problem", text);
    }
};

inline int Fail(const char* what)
{
    std::fprintf(stderr, "FAILED: %s\n", what);
    return 1;
}
}

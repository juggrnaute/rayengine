// RayEngine - tests: a crashed system's Console message (play/CrashReport). The line lookup itself is
// Windows' (DbgHelp, from the code's debug file), checked by hand there.
// Copyright (c) 2026 RayEngine contributors.
#include <doctest/doctest.h>

#include "play/CrashReport.h"

#include <cstring>

using namespace ray;

TEST_CASE("Crash messages: a null pointer names the line and says what usually causes it")
{
    CrashDetails crash;
    crash.code = 0xC0000005u;
    crash.badMemory = crash.nullPointer = true;
    std::strcpy(crash.file, "UITest.cpp");
    crash.line = 37;
    const std::string message = CrashMessage("UiTestControls", "UITest.cpp:28", crash);
    CHECK(message.find("The system UiTestControls (UITest.cpp:28) crashed at UITest.cpp:37:") == 0);
    CHECK(message.find("null pointer") != std::string::npos);
    CHECK(message.find("a Get that found nothing") != std::string::npos);
    CHECK(message.find("the other systems go on") != std::string::npos);
}

TEST_CASE("Crash messages: other bad memory, a divide by zero, and no line known")
{
    CrashDetails memory;
    memory.code = 0xC0000005u;
    memory.badMemory = true;
    const std::string bad = CrashMessage("Walk", "Walk.cpp:5", memory);
    CHECK(bad.find("crashed: it read or wrote memory") != std::string::npos);   // (no " at ": not known)
    CHECK(bad.find("null") == std::string::npos);

    CrashDetails divide;
    divide.code = 0xC0000094u;
    CHECK(CrashMessage("Score", "Score.cpp:9", divide).find("divided a whole number by zero") != std::string::npos);

    CrashDetails other;
    other.code = 0xC000001Du;
    CHECK(CrashMessage("Odd", "Odd.cpp:1", other).find("0xC000001D") != std::string::npos);
}

TEST_CASE("Crash messages: the engine's and the compiler's headers aren't the project's line")
{
    CHECK(IsLibraryFile("C:\\Users\\you\\dev\\rayengine\\include\\rayengine\\Object.h"));
    CHECK(IsLibraryFile("C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC/14.50/include/vector"));
    CHECK(IsLibraryFile("C:\\Program Files (x86)\\Windows Kits\\10\\Include\\ucrt\\stdio.h"));
    CHECK_FALSE(IsLibraryFile("C:\\Users\\you\\dev\\NamingTest\\Code\\UITest.cpp"));
    CHECK_FALSE(IsLibraryFile("C:\\Users\\you\\dev\\NamingTest\\Code\\include\\Shared.h"));
}

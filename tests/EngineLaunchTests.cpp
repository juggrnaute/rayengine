// RayEngine - tests: a project switch's new editor waiting for the old (EngineLaunch.h).

#include <doctest/doctest.h>
#include "EngineLaunch.h"

#include <chrono>
#include <string>
#include <vector>

using namespace ray;

TEST_CASE("Project switch (2026-11-17): --after <process> is taken out of the arguments; a process that's gone isn't waited for")
{
    std::vector<std::string> words = { "RayEngine", "--project", "C:/Projects/My Project", "--after", "999999", "--frames", "3" };
    std::vector<char*> argv;
    for (std::string& word : words)
        argv.push_back(word.data());
    argv.push_back(nullptr);
    int argc = int(words.size());
    const auto start = std::chrono::steady_clock::now();
    WaitForEarlierEngine(argc, argv.data(), 5.0);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
    REQUIRE(argc == 5);
    CHECK(std::string(argv[1]) == "--project");
    CHECK(std::string(argv[2]) == "C:/Projects/My Project");
    CHECK(std::string(argv[3]) == "--frames");
    CHECK(std::string(argv[4]) == "3");
    CHECK(argv[5] == nullptr);
    // Without it: unchanged.
    WaitForEarlierEngine(argc, argv.data(), 5.0);
    CHECK(argc == 5);
    CHECK(CurrentProcessId() != 0);
}

// The engine's version (src/Version.h) and its release notes (docs/release-notes.md). No GPU.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <fstream>
#include <sstream>
#include <string>
#include "Version.h"

using namespace ray;

namespace
{
    std::string ReadText(const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }
}

TEST_CASE("Version: main's builds are the number alone; a branch's says which branch and commit; no git says so")
{
    // (2026-11-26: "version numbers for the engine, and release notes, e.g. 0.1.1234".)
    EngineVersionInfo v;
    v.major = 0;
    v.minor = 1;
    v.build = 1234;
    v.branch = "main";
    v.commit = "a1b2c3d";
    CHECK(EngineVersionNumber(v) == "0.1.1234");
    CHECK(EngineVersionText(v) == "0.1.1234");
    // A branch built before it's merged: a picture or a report says what it came from.
    v.branch = "stars";
    CHECK(EngineVersionText(v) == "0.1.1234 (stars, a1b2c3d)");
    CHECK(EngineVersionNumber(v) == "0.1.1234");   // (what a project's file records: the number alone)
    // No branch checked out (a commit on its own): the commit alone.
    v.branch = "HEAD";
    CHECK(EngineVersionText(v) == "0.1.1234 (a1b2c3d)");
    v.commit.clear();
    CHECK(EngineVersionText(v) == "0.1.1234 (not main)");
    // Built from a copy without git: no build number to give.
    EngineVersionInfo none;
    none.minor = 1;
    CHECK(EngineVersionText(none) == "0.1 (built without git)");
    CHECK(EngineVersionNumber(none) == "0.1.0");
    // A shallow copy of the repository holds only its newest commits: counting them would give a number
    // that isn't the build's (the author's full copy: 1645; a shallow one at the same commit: 651). It says so.
    EngineVersionInfo shallow;
    shallow.minor = 1;
    shallow.shallow = true;
    shallow.branch = "main";
    shallow.commit = "5e316ed";
    CHECK(EngineVersionText(shallow) == "0.1 (5e316ed, a shallow copy: no build number)");
}

TEST_CASE("Version: this build's is the VERSION file's, and the release notes' newest section is that version's")
{
    std::string wanted = ReadText(std::string(RAY_SOURCE_DIR) + "/VERSION");
    while (!wanted.empty() && (wanted.back() == '\n' || wanted.back() == '\r' || wanted.back() == ' '))
        wanted.pop_back();
    const EngineVersionInfo& v = EngineVersion();
    CHECK(std::to_string(v.major) + "." + std::to_string(v.minor) == wanted);
    CHECK(v.build >= 0);
    CHECK(EngineVersionNumber().rfind(wanted + ".", 0) == 0);
    // Bumping VERSION without opening its section in the notes (or the other way round) fails here.
    const std::string notes = ReadText(std::string(RAY_SOURCE_DIR) + "/docs/release-notes.md");
    const size_t first = notes.find("\n## ");
    REQUIRE(first != std::string::npos);
    const std::string heading = notes.substr(first + 4, notes.find('\n', first + 1) - first - 4);
    CHECK(heading.rfind(wanted, 0) == 0);
    CHECK((heading.size() == wanted.size() || heading[wanted.size()] == ' ' || heading[wanted.size()] == ':'));
}

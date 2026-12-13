// RayEngine - the engine's version (2026-11-26: "version numbers for the engine, and release
// notes, e.g. 0.1.1234"). MAJOR.MINOR.BUILD: MAJOR.MINOR from the VERSION file at the repository's
// root, bumped by hand; BUILD the number of commits the built commit has behind it, worked out at each
// build (cmake/WriteVersion.cmake). What changed in each: docs/release-notes.md.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include <string>

namespace ray
{
    struct EngineVersionInfo
    {
        int major = 0;
        int minor = 0;
        int build = 0;          // commits behind the built one; 0: built without git
        std::string branch;     // "main", a branch's name, "HEAD" when none is checked out; "" without git
        std::string commit;     // its first seven characters; "" without git
        bool shallow = false;   // a shallow copy of the repository: its commits can't be counted, so no build number
    };

    // This build's.
    const EngineVersionInfo& EngineVersion();

    // "0.1.1234": the number alone (what a project's file records).
    inline std::string EngineVersionNumber(const EngineVersionInfo& v)
    {
        return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.build);
    }

    // As shown to people: "0.1.1234" for main's builds; "0.1.1234 (stars, a1b2c3d)" for a branch's, so a
    // picture or a report says what it was built from; "0.1 (built without git)" when there was none.
    inline std::string EngineVersionText(const EngineVersionInfo& v)
    {
        if (v.build <= 0 && v.shallow)
            return std::to_string(v.major) + "." + std::to_string(v.minor) + " (" + (v.commit.empty() ? std::string() : v.commit + ", ")
                + "a shallow copy: no build number)";
        if (v.build <= 0)
            return std::to_string(v.major) + "." + std::to_string(v.minor) + " (built without git)";
        std::string text = EngineVersionNumber(v);
        if (v.branch == "main" || (v.branch.empty() && v.commit.empty()))
            return text;
        text += " (";
        if (!v.branch.empty() && v.branch != "HEAD")
            text += v.branch + (v.commit.empty() ? "" : ", ");
        text += v.commit.empty() ? std::string() : v.commit;
        if (text.back() == '(')
            text += "not main";
        return text + ")";
    }

    inline std::string EngineVersionNumber() { return EngineVersionNumber(EngineVersion()); }
    inline std::string EngineVersionText() { return EngineVersionText(EngineVersion()); }
}

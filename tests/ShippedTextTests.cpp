// RayEngine tests - what ships to users names no other engine (2026-10-18; CLAUDE.md).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "project/AgentGuide.h"
#include "play/CodeBuild.h"
#include "scene/ValueComponents.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace ray;

namespace
{
    const char* const kNames[] = { "Unity", "Unreal", "HDRP", "URP", "MonoBehaviour" };

    // The first other engine's name in `text`, or "".
    std::string NamedEngine(const std::string& text)
    {
        for (const char* name : kNames)
            if (text.find(name) != std::string::npos)
                return name;
        return {};
    }

    void CheckFields(const std::vector<ValueField>& fields, const std::string& where)
    {
        for (const ValueField& field : fields)
        {
            const std::string at = where + "." + field.name;
            CHECK_MESSAGE(NamedEngine(field.label).empty(), at, " label");
            CHECK_MESSAGE(NamedEngine(field.tooltip).empty(), at, " tooltip names ", NamedEngine(field.tooltip));
            if (field.entries)
                CheckFields(*field.entries, at);
        }
    }
}

TEST_CASE("No component field's label or tooltip names another engine")
{
    for (const ValueType& type : ValueTypes())
        CheckFields(type.fields, type.type);
}

TEST_CASE("No shipped shader or user doc names another engine")
{
    const std::filesystem::path root = RAY_SOURCE_DIR;
    std::vector<std::filesystem::path> files = { root / "README.md", root / "docs" / "welcome.md", root / "docs" / "getting-started.md",
        root / "docs" / "path-tracing.md", root / "docs" / "assets.md", root / "docs" / "shaders.md",
        root / "docs" / "code.md", root / "docs" / "editor.md", root / "docs" / "reference.html", root / "cmake" / "ProjectCode.cmake",
        root / "cmake" / "ProjectCodeEntry.cpp", root / "docs" / "legal" / "package-readme.txt" };   // (editor.md: the guide since 2026-10-20; its record, editor-log.md, is internal)
    // The shaders, and the headers a project's code uses (gameplay G2: they are its reference).
    for (const char* folder : { "shaders", "include" })
        for (const auto& item : std::filesystem::recursive_directory_iterator(root / folder))
            if (item.is_regular_file())
                files.push_back(item.path());
    // What Create > Component writes into projects.
    const std::filesystem::path project = std::filesystem::temp_directory_path() / "RayEngineTests" / "ShippedCode";
    std::error_code ec;
    std::filesystem::remove_all(project, ec);
    std::string error;
    const std::filesystem::path component = CodeBuild::CreateComponentFile(project / "Assets", "ShippedThing", error);
    REQUIRE_MESSAGE(!component.empty(), error);
    files.push_back(component);
    // A project's AGENTS.md (agents A1).
    if (WriteAgentGuide(project, root, root / "RayEngine", true, error))
        files.push_back(project / kAgentGuideFile);
    for (const std::filesystem::path& file : files)
    {
        std::ifstream in(file, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        CHECK_MESSAGE(NamedEngine(text.str()).empty(), file.string(), " names ", NamedEngine(text.str()));
    }
}

TEST_CASE("RayEngine's licence and notice: Apache 2.0, its owner named, nothing left to fill in")
{
    // Shipped beside the editor as LICENSE.txt and NOTICE.txt, and in every licenses/ folder (cmake/Packaging.cmake).
    auto read = [](const char* name) {
        std::ifstream in(std::filesystem::path(RAY_SOURCE_DIR) / name);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    };
    const std::string licence = read("LICENSE"), notice = read("NOTICE");
    CHECK(licence.find("Apache License") != std::string::npos);
    CHECK(licence.find("Version 2.0, January 2004") != std::string::npos);
    CHECK(notice.find("Copyright 2026 Tyler Ray") != std::string::npos);
    CHECK(notice.find("Open Image Denoise") != std::string::npos);
    CHECK(notice.find('[') == std::string::npos);   // (no "[name of copyright owner]" left to fill in)
}

TEST_CASE("A shared build's read-me names the same drivers as README.md")
{
    // docs/legal/package-readme.txt ships as README.txt; its driver list is copied from README.md's
    // Requirements by hand, so a new driver there fails this until both say it.
    const std::filesystem::path root = RAY_SOURCE_DIR;
    auto read = [](const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    };
    const std::string readme = read(root / "README.md");
    const std::string shipped = read(root / "docs" / "legal" / "package-readme.txt");
    REQUIRE(!shipped.empty());
    for (const char* driver : { "635.05", "26.20.12.04", "32.0.101.9261", "Shader Model 6.10" })
    {
        INFO(driver);
        CHECK(readme.find(driver) != std::string::npos);
        CHECK(shipped.find(driver) != std::string::npos);
    }
}

// RayEngine tests - Help > About's list of the software the engine is built on, kept in step with
// THIRD_PARTY.md (the record of where each comes from and its licence).
// Copyright (c) 2026 RayEngine contributors.

#include "project/ThirdParty.h"

#include <doctest/doctest.h>

#include <fstream>
#include <sstream>
#include <string>

TEST_CASE("Help > About names everything THIRD_PARTY.md records as shipped, and nothing else")
{
    std::ifstream file(std::string(RAY_SOURCE_DIR) + "/THIRD_PARTY.md");
    REQUIRE(file);
    std::stringstream text;
    text << file.rdbuf();
    // The table rows: "| Name ... | path | source | licence |".
    std::vector<std::string> rows;
    std::string line;
    while (std::getline(text, line))
        if (line.rfind("| ", 0) == 0 && line.rfind("| Component", 0) != 0 && line.rfind("| ---", 0) != 0)
            rows.push_back(line.substr(2));
    for (const ray::ThirdPartyComponent& c : ray::ThirdPartyComponents())
    {
        CAPTURE(c.name);
        bool found = false;
        for (const std::string& row : rows)
            found = found || row.rfind(c.name, 0) == 0;
        CHECK(found);
        CHECK(std::string(c.use).size() > 0);
        CHECK(std::string(c.licence).size() > 0);
    }
    for (const std::string& row : rows)
    {
        if (row.find("tests only, not shipped") != std::string::npos)
            continue;
        CAPTURE(row);
        bool listed = false;
        for (const ray::ThirdPartyComponent& c : ray::ThirdPartyComponents())
            listed = listed || row.rfind(c.name, 0) == 0;
        CHECK(listed);
    }
}

TEST_CASE("Help > About names no vendor's proprietary SDK: of NVIDIA's, only what is MIT")
{
    // (NRD and RTXDI left 2026-12-08; DLSS is a plugin's, installed by the user. Donut and Streamline are NVIDIA's
    // and MIT.)
    for (const ray::ThirdPartyComponent& c : ray::ThirdPartyComponents())
    {
        CHECK(std::string(c.name).find("DLSS") == std::string::npos);
        if (std::string(c.name).find("NVIDIA") != std::string::npos)
            CHECK(std::string(c.licence) == "MIT");
    }
    for (const ray::ThirdPartyComponent& c : ray::ThirdPartyComponents())
        CHECK(std::string(c.name).find("RTXDI") == std::string::npos);
    CHECK(std::string(ray::FreeTypeAttribution()).find("The FreeType Project") != std::string::npos);
}

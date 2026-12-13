// RayEngine - the reference page (docs/reference.html, tools/docs/ReferencePage): made from the user
// docs, the public headers and the components, and committed; this checks the committed copy is
// what they make now (RAY_UPDATE_GENERATED=1 rewrites it), and that the page holds together.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "ReferencePage.h"
#include "scene/ComponentReflection.h"
#include "scene/ValueComponents.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

using namespace ray;

TEST_CASE("Reference page: headings' anchors as the guides' links write them")
{
    CHECK(HeadingAnchor("Kick a ball") == "kick-a-ball");
    CHECK(HeadingAnchor("Physics (`Physics.h`, `Rigidbody.h`)") == "physics-physicsh-rigidbodyh");
    CHECK(HeadingAnchor("Limits, and what comes next") == "limits-and-what-comes-next");
}

TEST_CASE("Reference page: the committed docs/reference.html is current (RAY_UPDATE_GENERATED=1 rewrites it)")
{
    const std::filesystem::path source = RAY_SOURCE_DIR;
    std::vector<std::string> problems;
    const std::string page = BuildReferencePage(source, problems);
    for (const std::string& problem : problems)
        FAIL_CHECK(problem);

    // What it holds: every guide, every public header, every engine component.
    for (const char* part : { "id=\"editor\"", "id=\"code\"", "id=\"api\"", "id=\"components\"", "id=\"assets\"", "id=\"shaders\"" })
        CHECK_MESSAGE(page.find(part) != std::string::npos, part);
    for (const char* header : { "Object.h", "Physics.h", "Character.h", "Rigidbody.h", "Input.h", "Scene.h" })
        CHECK_MESSAGE(page.find(std::string("<code>") + header + "</code></h2>") != std::string::npos, header);
    CHECK(page.find("<code>ray::Physics</code></h3>") != std::string::npos);   // (a namespace's functions under its name...)
    CHECK(page.find("RayHit Raycast(const Vec3&amp; from") != std::string::npos);   // (... and the declaration its signature)
    for (const auto& [type, label] : AddableComponents())
        if (const ValueType* value = FindValueType(type); !value || !value->fromProjectCode)   // (the engine's, not a test library's)
            CHECK_MESSAGE(page.find("<p class=\"file\">In files: <code>" + type + "</code></p>") != std::string::npos, type);
    CHECK(page.find("<code>pushStrength</code>") != std::string::npos);
    // The shader functions the library shaders call, with their declarations (water's among them).
    CHECK(page.find("id=\"shader-functions\"") != std::string::npos);
    CHECK(page.find("float3 OceanOffset(float2 position, float time, float footprint);") != std::string::npos);
    CHECK(page.find("float4 SampleTexture(SurfaceTexture map, SurfaceInput input);") != std::string::npos);
    // The headers' workings (their detail namespace) and private members aren't listed.
    CHECK(page.find("g_api") == std::string::npos);
    CHECK(page.find("m_object") == std::string::npos);

    const std::filesystem::path path = source / "docs" / "reference.html";
    const char* update = std::getenv("RAY_UPDATE_GENERATED");
    if (update && std::string(update) == "1")
    {
        std::ofstream out(path, std::ios::binary);
        out << page;
    }
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    INFO("docs/reference.html is out of date: run the tests with RAY_UPDATE_GENERATED=1");
    CHECK(text.str() == page);
}

// RayEngine - the engine's settings components offered to a project's code as plain structs
// (docs/plans/engine-components-in-code.md): the public header current, and what it offers.
// Copyright (c) 2026 RayEngine contributors.

#include "play/EngineComponentsHeader.h"
#include "rayengine/Component.h"
#include "rayengine/EngineComponents.generated.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <iterator>
#include <string>

using namespace ray;

TEST_CASE("Engine components: the committed public header is current (RAY_UPDATE_GENERATED=1 rewrites it)")
{
    const std::string generated = MakeEngineComponentsHeader();
    const std::string path = std::string(RAY_SOURCE_DIR) + "/include/rayengine/EngineComponents.generated.h";
    const char* update = std::getenv("RAY_UPDATE_GENERATED");
    if (update && std::string(update) == "1")
    {
        std::ofstream out(path, std::ios::binary);
        out << generated;
    }
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    INFO("include/rayengine/EngineComponents.generated.h is out of date: run the tests with RAY_UPDATE_GENERATED=1");
    CHECK(text.str() == generated);
}

TEST_CASE("Engine components: what's offered")
{
    // Components by their own name, those with calls too (their fields as detail::<Name>Fields); Terrain
    // left out.
    REQUIRE(FindEngineComponentType("PointLight"));
    CHECK(FindEngineComponentType("PointLight")->structName == "PointLight");
    CHECK(FindEngineComponentType("Rigidbody")->structName == "Rigidbody");
    CHECK(FindEngineComponentType("Rigidbody")->hasCalls);
    CHECK_FALSE(FindEngineComponentType("PointLight")->hasCalls);
    CHECK(FindEngineComponentType("Terrain") == nullptr);
    // Asset fields left out; Water's fields that remake it left out.
    const EngineComponentType* sky = FindEngineComponentType("Sky");
    REQUIRE(sky);
    for (const EngineField& f : sky->fields)
        CHECK(std::string(f.field->name) != "shader");
    const EngineComponentType* water = FindEngineComponentType("Water");
    REQUIRE(water);
    for (const EngineField& f : water->fields)
        CHECK((std::string(f.field->name) != "mode" && std::string(f.field->name) != "width"));
    // Physics shapes read only while playing; a Rigidbody's mass live.
    for (const EngineField& f : FindEngineComponentType("Collider")->fields)
        CHECK_FALSE(f.live);
    for (const EngineField& f : FindEngineComponentType("Rigidbody")->fields)
        CHECK(f.live == (std::string(f.field->name) != "motion"));

    // The structs as a project sees them: defaults as the Inspector's, choices as enums.
    const PointLight light;
    CHECK(light.enabled);
    CHECK(light.intensity == doctest::Approx(10.f));
    CHECK(light.colour.r == doctest::Approx(1.f));
    const HeightFog fog;
    CHECK(fog.quality == HeightFog::Quality::Global);
    const detail::RigidbodyFields body;
    CHECK(body.motion == detail::RigidbodyFields::Motion::Moving);
    CHECK(std::string(detail::ComponentName<PointLight>()) == "engine:PointLight");
    CHECK(RayComponentDesc(static_cast<PointLight*>(nullptr))->fieldCount == FindEngineComponentType("PointLight")->fields.size());

    // The engine's idea of each struct's layout is the compiler's.
    REQUIRE(std::size(detail::kEngineComponents) == EngineComponentTypes().size());
    for (size_t i = 0; i < EngineComponentTypes().size(); ++i)
    {
        const EngineComponentType& t = EngineComponentTypes()[i];
        const detail::ComponentDesc& desc = *detail::kEngineComponents[i];
        INFO(t.structName);
        CHECK(std::string(desc.name) == std::string("engine:") + t.type->type);
        CHECK(desc.size == t.size);
        REQUIRE(desc.fieldCount == t.fields.size());
        for (size_t f = 0; f < t.fields.size(); ++f)
        {
            CHECK(std::string(desc.fields[f].name) == t.fields[f].field->name);
            CHECK(desc.fields[f].offset == t.fields[f].offset);
        }
    }
}

TEST_CASE("Engine components: choice names as enum names")
{
    ValueField field{ "f", "F", ValueKind::Choice, { 0.f } };
    field.choices = "Moved By Code|Moving";
    const std::vector<std::string> names = EngineChoiceEnumNames(field);
    REQUIRE(names.size() == 2);
    CHECK(names[0] == "MovedByCode");
    field.choices = "Global|1|2";
    CHECK(EngineChoiceEnumNames(field).empty());   // (an int instead)
}

// RayEngine - tests: a colour temperature as a colour (render/ColourTemperature.h), and the lights'
// Temperature (2026-11-18).

#include <doctest/doctest.h>
#include "render/ColourTemperature.h"
#include "scene/Components.h"
#include "scene/ValueComponents.h"

#include <fstream>
#include <sstream>
#include <string>

using namespace ray;
using namespace donut::math;

TEST_CASE("Colour temperature: white at 6,500 K, warmer below, bluer above; only the hue changes")
{
    const float3 white = TemperatureColour(6500.f);
    CHECK(white.x == doctest::Approx(1.f));
    CHECK(white.y == doctest::Approx(1.f));
    CHECK(white.z == doctest::Approx(1.f));
    const float3 bulb = TemperatureColour(2700.f), sky = TemperatureColour(12000.f), candle = TemperatureColour(1900.f);
    CHECK(bulb.x > bulb.y);
    CHECK(bulb.y > bulb.z);
    CHECK(sky.z > sky.y);
    CHECK(sky.y > sky.x);
    CHECK(candle.z < bulb.z);   // (warmer still)
    for (const float3& c : { bulb, sky, candle, TemperatureColour(500.f), TemperatureColour(90000.f) })
    {
        CHECK(dot(c, float3(0.2126f, 0.7152f, 0.0722f)) == doctest::Approx(1.f));
        CHECK(c.x >= 0.f);
        CHECK(c.z >= 0.f);
    }
}

TEST_CASE("Colour temperature: every light has a Temperature, 6,500 K (white) by default, so lights look as before")
{
    for (const char* name : { "DirectionalLight", "PointLight", "SpotLight" })
    {
        const ValueType* type = FindValueType(name);
        REQUIRE(type);
        bool found = false;
        for (const ValueField& field : type->fields)
            if (std::string(field.name) == "temperature")
            {
                found = true;
                CHECK(field.defaults[0] == 6500.f);
            }
        CHECK(found);
    }
    CHECK(PointLight().temperature == 6500.f);
    CHECK(SpotLight().temperature == 6500.f);
    CHECK(DirectionalLight().temperature == 6500.f);
}

TEST_CASE("Colour temperature: the surface shaders' TemperatureColour is the same formula as the lights'")
{
    // (Kept in step by hand: the HLSL's constants checked against the C++'s.)
    auto read = [](const char* path) {
        std::ifstream file(std::string(RAY_SOURCE_DIR) + "/" + path);
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    };
    const std::string hlsl = read("shaders/surface/Surface.hlsli"), cpp = read("src/render/ColourTemperature.cpp");
    for (const char* constant : { "0.2661239e9", "3.0258469e9", "2.1070379e6", "1.34811020", "1.37418593", "5.87338670", "3.75112997",
             "0.37001483", "3.2406", "1.8758", "1.0570" })
    {
        CHECK_MESSAGE(hlsl.find(constant) != std::string::npos, constant);
        CHECK_MESSAGE(cpp.find(constant) != std::string::npos, constant);
    }
}

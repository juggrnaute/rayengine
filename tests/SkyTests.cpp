// RayEngine - the procedural sky (lights and sky K2): the air (Atmosphere.h: how much sunlight gets
// through, the table's coordinates), the environment map's layout, the Sky component, and what the
// sky does to the sun.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/Zeroed.h"
#include <cmath>
#include "render/SceneSky.h"
#include "render/SceneSun.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kSkyPrefab = Guid::Parse("6b6b6b6ba1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData SkyPrefab()
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "f2a15d3c";
        root.name = "Settings";
        ComponentData sky{ "Sky#6b6b" };
        sky.fields["intensity"] = 2.0;
        root.components.push_back(sky);
        prefab.entities.push_back(root);
        return prefab;
    }

    float3 Overhead(const shader::AtmosphereConstants& a)
    {
        return shader::AtmosphereTransmittanceToTop(a, a.bottomRadius + a.viewHeight, 1.f, 64);
    }
}

TEST_CASE("The air: the sun overhead loses a little, blue most; near the horizon far more")
{
    const shader::AtmosphereConstants a = shader::MakeAtmosphere(1.f, float3(0.3f));
    const float3 overhead = Overhead(a);
    // Earth's clear sky lets roughly 70 to 95% of the sun through overhead, blue the least.
    CHECK(overhead.x > 0.85f);
    CHECK(overhead.x < 0.99f);
    CHECK(overhead.z > 0.6f);
    CHECK(overhead.z < overhead.y);
    CHECK(overhead.y < overhead.x);
    const float3 low = shader::AtmosphereTransmittanceToTop(a, a.bottomRadius + a.viewHeight, 0.05f, 64);
    CHECK(low.x < overhead.x);
    CHECK(low.z < 0.2f * low.x);   // (sunset: the blue gone, the red left)
    // More haze lets less through; none, more.
    CHECK(Overhead(shader::MakeAtmosphere(5.f, float3(0.3f))).x < overhead.x);
    CHECK(Overhead(shader::MakeAtmosphere(0.f, float3(0.3f))).x > overhead.x);
}

TEST_CASE("The transmittance table's coordinates go there and back")
{
    const shader::AtmosphereConstants a = shader::MakeAtmosphere(1.f, float3(0.3f));
    for (float height : { 0.001f, 1.f, 10.f, 60.f, 99.f })
        for (float mu : { -0.2f, -0.01f, 0.f, 0.1f, 0.5f, 1.f })
        {
            const float r = a.bottomRadius + height;
            if (shader::AtmosphereDistanceToGround(a, r, mu) >= 0.f)
                continue;   // (rays into the ground aren't in the table)
            const float2 uv = shader::AtmosphereTransmittanceUv(a, r, mu);
            CHECK(uv.x >= -1e-4f);
            CHECK(uv.x <= 1.0001f);
            CHECK(uv.y >= 0.f);
            CHECK(uv.y <= 1.0001f);
            float r2 = 0.f, mu2 = 0.f;
            shader::AtmosphereFromTransmittanceUv(a, uv, r2, mu2);
            CHECK(r2 == doctest::Approx(r).epsilon(1e-5));
            CHECK(mu2 == doctest::Approx(mu).epsilon(2e-3).scale(1.0));
        }
}

TEST_CASE("The sun through the air: as set overhead, orange and dim at sunset, gone below the horizon")
{
    const shader::AtmosphereConstants a = shader::MakeAtmosphere(1.f, float3(0.3f));
    const float3 overhead = shader::AtmosphereSunTint(a, 1.f);
    CHECK(overhead.x == doctest::Approx(1.f));
    CHECK(overhead.z == doctest::Approx(1.f));
    const float3 sunset = shader::AtmosphereSunTint(a, 0.05f);
    CHECK(sunset.x > sunset.y);
    CHECK(sunset.y > sunset.z);
    CHECK(sunset.x < 0.8f);
    const float3 below = shader::AtmosphereSunTint(a, -0.1f);
    CHECK(below.x == 0.f);
}

TEST_CASE("The environment map's layout: every direction to a point of the map and back; -Z in the middle, up at the top")
{
    const float2 forward = shader::SkyDirectionToUv(float3(0.f, 0.f, -1.f));
    CHECK(forward.x == doctest::Approx(0.5f));
    CHECK(forward.y == doctest::Approx(0.5f));
    CHECK(shader::SkyDirectionToUv(float3(0.f, 1.f, 0.f)).y == doctest::Approx(0.f));
    CHECK(shader::SkyDirectionToUv(float3(0.f, -1.f, 0.f)).y == doctest::Approx(1.f));
    for (float3 d : { float3(1.f, 0.f, 0.f), float3(0.3f, 0.5f, 0.8f), float3(-0.6f, -0.2f, 0.4f), float3(0.1f, 0.9f, -0.3f) })
    {
        d = normalize(d);
        const float3 back = shader::SkyUvToDirection(shader::SkyDirectionToUv(d));
        CHECK(back.x == doctest::Approx(d.x).epsilon(1e-4).scale(1.0));
        CHECK(back.y == doctest::Approx(d.y).epsilon(1e-4).scale(1.0));
        CHECK(back.z == doctest::Approx(d.z).epsilon(1e-4).scale(1.0));
    }
}

TEST_CASE("Sky: a value component following the sun, its look in a material (the air's settings there too)")
{
    const ValueType* type = FindValueType("Sky");
    REQUIRE(type);
    CHECK(ComponentLabel("Sky") == "Sky");
    const Json::Value fields = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(fields["intensity"].asFloat() == doctest::Approx(1.f));
    // Haze and Ground Colour are the Sky Atmosphere shader's (2026-10-15): everything left on
    // the component applies whatever the sky.
    CHECK_FALSE(FindValueField(*type, "haze"));
    CHECK_FALSE(FindValueField(*type, "groundColour"));
    CHECK_FALSE(FindValueField(*type, "material"));   // (decision 0006: a Shader and its settings instead)
    REQUIRE(FindValueField(*type, "shader"));
    CHECK(fields["sunThroughAir"].asBool());
    CHECK(fields["enabled"].asBool());
}

TEST_CASE("The renderer's sky: the first Sky on and drawn; lit by a sun above the air that gives Intensity overhead")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kSkyPrefab, "Settings.prefab", SkyPrefab());
    size_t count = 0;
    CHECK_FALSE(SceneSky(world, &count).enabled);
    const flecs::entity a = document.AddInstance(kSkyPrefab, float3(0.f));
    SceneSkySettings sky = SceneSky(world, &count);
    CHECK(count == 1);
    REQUIRE(sky.enabled);
    CHECK(sky.intensity == doctest::Approx(2.f));

    const shader::SunConstants sun = shader::MakeSunConstants(float3(0.f, 1.f, 1.f), float3(1.f, 0.5f, 0.25f), 10.f, 0.53f);
    const shader::SkyPassConstants c = MakeSkyPassConstants(sky, sun);
    CHECK(c.environmentSize.x == SKY_ENVIRONMENT_WIDTH);
    CHECK(c.sunDirection.y == doctest::Approx(sun.direction.y));
    // Above the air, times what the air lets through overhead, is the light's own; the sky's
    // Intensity scales the whole sky after (K3: a Sky shader's too), not the sun.
    const float3 overhead = Overhead(SkyAtmosphere(sky));
    CHECK(c.sunIrradiance.x * overhead.x == doctest::Approx(10.f));
    CHECK(c.sunIrradiance.z * overhead.z == doctest::Approx(2.5f));
    CHECK(c.intensity == doctest::Approx(2.f));
    CHECK(c.skyShader == SKY_SHADER_NONE);
    // No sun: no atmosphere. The sky off: black (no Intensity).
    CHECK(MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>()).sunIrradiance.x == 0.f);
    std::string error;
    REQUIRE(document.SetOverride(a, "Sky#6b6b", "enabled", false, error));
    CHECK_FALSE(SceneSky(world).enabled);
    CHECK(MakeSkyPassConstants(SceneSky(world), sun).sunIrradiance.x == 0.f);
    CHECK(MakeSkyPassConstants(SceneSky(world), sun).intensity == 0.f);
}

TEST_CASE("The sky and the sun: Sun Through Air dims and reddens a low sun and puts it out below the horizon")
{
    SceneSkySettings sky;
    sky.enabled = true;
    const shader::SunConstants overhead = shader::MakeSunConstants(float3(0.f, 1.f, 0.f), float3(1.f), 10.f, 0.53f);
    CHECK(SunThroughSky(sky, overhead).irradiance.x == doctest::Approx(10.f));
    const shader::SunConstants low = SunThroughSky(sky, shader::MakeSunConstants(float3(0.f, 0.05f, -1.f), float3(1.f), 10.f, 0.53f));
    REQUIRE(shader::SunEnabled(low));
    CHECK(low.irradiance.x > low.irradiance.z);
    CHECK(low.irradiance.x < 10.f);
    CHECK_FALSE(shader::SunEnabled(SunThroughSky(sky, shader::MakeSunConstants(float3(0.f, -0.3f, 1.f), float3(1.f), 10.f, 0.53f))));
    // Off, or without a sky: the light as set.
    sky.sunThroughAir = false;
    CHECK(SunThroughSky(sky, shader::MakeSunConstants(float3(0.f, -0.3f, 1.f), float3(1.f), 10.f, 0.53f)).irradiance.x == doctest::Approx(10.f));
    sky.sunThroughAir = true;
    sky.enabled = false;
    CHECK(SunThroughSky(sky, low).irradiance.x == doctest::Approx(low.irradiance.x));
}

TEST_CASE("A direction drawn evenly within a cell of the sky's brightness table: its chance per steradian adds up to one over the cell")
{
    // Sum pdf x solid angle over a fine grid inside a few cells (near the pole, the middle, low).
    for (int cellY : { 2, 60, 128, 250 })
    {
        const int cellX = 17;
        const int n = 64;
        double total = 0.0;
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
            {
                const float2 uv((cellX + (i + 0.5f) / n) / SKY_PDF_SIZE, (cellY + (j + 0.5f) / n) / SKY_PDF_SIZE);
                const double du = 1.0 / SKY_PDF_SIZE / n, dv = 1.0 / SKY_PDF_SIZE / n;
                const double solidAngle = (2.0 * 3.14159265 * du) * (3.14159265 * dv) * std::sin(uv.y * 3.14159265);
                total += shader::SkyCellSolidAnglePdf(uv) * solidAngle;
            }
        CHECK(total == doctest::Approx(1.0).epsilon(2e-3));
    }
}

TEST_CASE("The sky pass draws again only what changed, and remakes the air's tables even if the air changed while the sky was dark")
{
    SceneSkySettings sky;
    sky.enabled = true;
    const shader::SunConstants sun = shader::MakeSunConstants(float3(0.f, 1.f, 1.f), float3(1.f), 10.f, 0.53f);
    const shader::SkyPassConstants lit = MakeSkyPassConstants(sky, sun);
    SkyRedraw r = DecideSkyRedraw(lit, nullptr, nullptr);
    CHECK(r.anything);
    CHECK(r.lit);
    CHECK(r.tables);
    shader::AtmosphereConstants tables = lit.atmosphere;
    // Nothing changed: nothing to do. The sun moved: the map, not the tables.
    CHECK_FALSE(DecideSkyRedraw(lit, &lit, &tables).anything);
    const shader::SkyPassConstants moved = MakeSkyPassConstants(sky, shader::MakeSunConstants(float3(1.f, 1.f, 0.f), float3(1.f), 10.f, 0.53f));
    r = DecideSkyRedraw(moved, &lit, &tables);
    CHECK(r.anything);
    CHECK_FALSE(r.tables);
    // The sun off (dark), the haze changed meanwhile, the sun back on: the tables are remade.
    const shader::SkyPassConstants dark = MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>());
    r = DecideSkyRedraw(dark, &lit, &tables);
    CHECK(r.anything);
    CHECK_FALSE(r.lit);
    CHECK_FALSE(r.tables);
    sky.haze = 8.f;
    const shader::SkyPassConstants hazyDark = MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>());
    CHECK_FALSE(DecideSkyRedraw(hazyDark, &dark, &tables).tables);
    const shader::SkyPassConstants hazyLit = MakeSkyPassConstants(sky, sun);
    r = DecideSkyRedraw(hazyLit, &hazyDark, &tables);
    CHECK(r.lit);
    CHECK(r.tables);
}

TEST_CASE("Sky switched off and on again: the renderer's sky comes back")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kSkyPrefab, "Settings.prefab", SkyPrefab());
    const flecs::entity a = document.AddInstance(kSkyPrefab, float3(0.f));
    std::string error;
    REQUIRE(SceneSky(world).enabled);
    REQUIRE(document.SetOverride(a, "Sky#6b6b", "enabled", false, error));
    CHECK_FALSE(SceneSky(world).enabled);
    REQUIRE(document.SetOverride(a, "Sky#6b6b", "enabled", true, error));
    CHECK(SceneSky(world).enabled);
    REQUIRE(document.SetOverride(a, "Sky#6b6b", "enabled", false, error));
    document.RevertOverride(a, "Sky#6b6b", "enabled");
    CHECK(SceneSky(world).enabled);
}

TEST_CASE("Sky removed from an instance and restored: the renderer's sky comes back")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kSkyPrefab, "Settings.prefab", SkyPrefab());
    const flecs::entity a = document.AddInstance(kSkyPrefab, float3(0.f));
    REQUIRE(SceneSky(world).enabled);
    document.RemoveComponent(a, "Sky#6b6b");
    CHECK_FALSE(SceneSky(world).enabled);
    REQUIRE(document.RestoreComponent(a, "Sky#6b6b"));
    CHECK(SceneSky(world).enabled);
    document.SetActive(a, false);
    CHECK_FALSE(SceneSky(world).enabled);
    document.SetActive(a, true);
    CHECK(SceneSky(world).enabled);
}

TEST_CASE("Sky shaders (K3): drawn without a sun, again when their material or (animated) the time changes")
{
    SceneSkySettings sky;
    sky.enabled = true;
    SkyShaderChoice choice;
    choice.shader = 4;
    choice.materialVersion = 1;
    // A night sky: no sun, but a Sky shader to draw it. No air to light, so no tables.
    const shader::SkyPassConstants night = MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>(), Zeroed<shader::SunConstants>(), choice);
    CHECK(night.skyShader == 4u);
    SkyRedraw r = DecideSkyRedraw(night, nullptr, nullptr);
    CHECK(r.lit);
    CHECK_FALSE(r.sunLit);
    CHECK_FALSE(r.tables);
    // Without a shader it's black; with Intensity 0, black too.
    CHECK_FALSE(DecideSkyRedraw(MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>()), nullptr, nullptr).lit);
    SceneSkySettings dim = sky;
    dim.intensity = 0.f;
    CHECK_FALSE(DecideSkyRedraw(MakeSkyPassConstants(dim, Zeroed<shader::SunConstants>(), Zeroed<shader::SunConstants>(), choice), nullptr, nullptr).lit);
    // The material's values changed: drawn again.
    SkyShaderChoice edited = choice;
    edited.materialVersion = 2;
    CHECK(DecideSkyRedraw(MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>(), Zeroed<shader::SunConstants>(), edited), &night, nullptr).anything);
    // Time moves only an `animated` shader's sky.
    SkyShaderChoice later = choice;
    later.time = 5.f;
    CHECK_FALSE(DecideSkyRedraw(MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>(), Zeroed<shader::SunConstants>(), later), &night, nullptr).anything);
    SkyShaderChoice moving = choice;
    moving.animated = true;
    const shader::SkyPassConstants first = MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>(), Zeroed<shader::SunConstants>(), moving);
    moving.time = 5.f;
    CHECK(DecideSkyRedraw(MakeSkyPassConstants(sky, Zeroed<shader::SunConstants>(), Zeroed<shader::SunConstants>(), moving), &first, nullptr).anything);
    // The sun as the ground gets it, for SkyInput.sunColor.
    const shader::SunConstants sun = shader::MakeSunConstants(float3(0.f, 1.f, 1.f), float3(1.f), 10.f, 0.53f);
    const shader::SkyPassConstants day = MakeSkyPassConstants(sky, sun, SunThroughSky(sky, sun), choice);
    CHECK(day.sunColor.y > 0.f);
    CHECK(day.sunColor.y < 10.f);   // (through the air: a little less than the light's own)
}

TEST_CASE("The Sky's Shader and its settings (decision 0006): a shader's GUID, the settings as shader.* fields")
{
    const ValueType* type = FindValueType("Sky");
    REQUIRE(type);
    const ValueField* shader = FindValueField(*type, "shader");
    REQUIRE(shader);
    CHECK(shader->kind == ValueKind::Shader);
    CHECK(std::string(shader->choices) == "Sky");
    CHECK(DefaultValue(*shader).asString().empty());
    CHECK(HoldsShaderSettings(*type));
    CHECK_FALSE(HoldsShaderSettings(*FindValueType("HeightFog")));
    std::string error;
    CHECK(CheckValueField(*type, "shader", Json::Value("0123456789abcdef0123456789abcdef"), error));
    CHECK_FALSE(CheckValueField(*type, "shader", Json::Value("not a guid"), error));
    // A setting: a number, a switch, a colour or a texture's GUID; nothing else, and only on a
    // component that holds a shader.
    CHECK(CheckValueField(*type, "shader.Haze", Json::Value(0.8), error));
    CHECK(CheckValueField(*type, "shader.Stars", Json::Value(true), error));
    Json::Value colour(Json::arrayValue);
    colour.append(0.1); colour.append(0.2); colour.append(0.3);
    CHECK(CheckValueField(*type, "shader.GroundColor", colour, error));
    CHECK(CheckValueField(*type, "shader.Clouds", Json::Value("0123456789abcdef0123456789abcdef"), error));
    CHECK_FALSE(CheckValueField(*type, "shader.Haze", Json::Value("lots"), error));
    CHECK_FALSE(CheckValueField(*type, "shader.", Json::Value(1.0), error));
    CHECK_FALSE(CheckValueField(*FindValueType("HeightFog"), "shader.Haze", Json::Value(1.0), error));

    // The component: its shader, and its settings without the prefix.
    Json::Value fields(Json::objectValue);
    fields["shader"] = "0123456789abcdef0123456789abcdef";
    fields["shader.Haze"] = 0.8;
    fields["intensity"] = 2.0;
    CHECK(ShaderField(fields, "shader") == *Guid::Parse("0123456789abcdef0123456789abcdef"));
    const Json::Value settings = ShaderSettings(fields);
    CHECK(settings.size() == 1);
    CHECK(settings["Haze"].asFloat() == doctest::Approx(0.8f));
    // WithDefaults keeps the settings (they are the shader's, not the component's own fields).
    CHECK(WithDefaults(*type, fields)["shader.Haze"].asFloat() == doctest::Approx(0.8f));
}

TEST_CASE("The sky's air comes from its material: Sky Atmosphere's Haze and Ground Color; none for a sky without `atmosphere`")
{
    ShaderHeader atmosphere, gradient;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Air\" model Sky atmosphere\n"
                              "// [Property] float Haze = 1 range(0, 20) \"Haze\"\n"
                              "// [Property] color GroundColor = (0.3, 0.3, 0.3) \"Ground Color\"\n", atmosphere, errors));
    CHECK(atmosphere.atmosphere);
    REQUIRE(ParseShaderHeader("// [Shader] name \"Gradient\" model Sky\n", gradient, errors));
    CHECK_FALSE(gradient.atmosphere);
    ShaderHeader rock;
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"Rock\" model Standard atmosphere\n", rock, errors));   // (skies only)

    SceneSkySettings sky;
    MaterialValues values;
    SkyMaterialAir(sky, &atmosphere, values);   // the shader's defaults
    CHECK(sky.atmosphere);
    CHECK(sky.haze == doctest::Approx(1.f));
    CHECK(sky.groundColour.x == doctest::Approx(0.3f));
    values["Haze"] = MaterialValue::MakeFloat(6.f);
    values["GroundColor"] = MaterialValue::MakeColor(float3(0.1f, 0.2f, 0.3f));
    SkyMaterialAir(sky, &atmosphere, values);   // the material's
    CHECK(sky.haze == doctest::Approx(6.f));
    CHECK(sky.groundColour.z == doctest::Approx(0.3f));
    CHECK(sky.groundColour.x == doctest::Approx(0.1f));
    SkyMaterialAir(sky, &gradient, values);     // a sky without Earth's air: none drawn, a clear day for the sun
    CHECK_FALSE(sky.atmosphere);
    CHECK(sky.haze == doctest::Approx(1.f));
    SkyMaterialAir(sky, nullptr, values);        // no material: Earth's air on a clear day
    CHECK(sky.atmosphere);
    CHECK(sky.haze == doctest::Approx(1.f));

    // Without the atmosphere, the sky pass draws none, but the shader still knows where the sun is.
    sky.enabled = true;
    sky.atmosphere = false;
    const shader::SunConstants sun = shader::MakeSunConstants(float3(0.f, 1.f, 1.f), float3(1.f), 10.f, 0.53f);
    SkyShaderChoice choice;
    choice.shader = 4;
    const shader::SkyPassConstants c = MakeSkyPassConstants(sky, sun, sun, choice);
    CHECK(c.sunIrradiance.x == 0.f);
    CHECK(c.sunDirection.y > 0.f);
    const SkyRedraw r = DecideSkyRedraw(c, nullptr, nullptr);
    CHECK(r.lit);
    CHECK_FALSE(r.tables);
    // The library's Sky Atmosphere asks for the air, with Haze 1 and a grey ground by default.
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    const SurfaceShader* skyAtmosphere = library.Find(kSkyAtmosphereShader);
    REQUIRE(skyAtmosphere);
    CHECK(skyAtmosphere->header.atmosphere);
    CHECK(skyAtmosphere->header.Find("Haze")->defaults.x == doctest::Approx(1.f));
    REQUIRE(skyAtmosphere->header.Find("GroundColor"));
}

TEST_CASE("The Sky's shader settings (decision 0006): the prefab's, an instance's override of one, its Inspector fields from the shader")
{
    SceneWorld world;
    SceneDocument document(world);
    PrefabFileData prefab = SkyPrefab();
    const Guid gradient = Guid::Parse("0123456789abcdef0123456789abcdef").value();
    prefab.entities[0].components[0].fields["shader"] = gradient.ToString();
    prefab.entities[0].components[0].fields["shader.Brightness"] = 2.0;
    document.SetPrefab(kSkyPrefab, "Settings.prefab", prefab);
    const flecs::entity a = document.AddInstance(kSkyPrefab, float3(0.f));
    const flecs::entity b = document.AddInstance(kSkyPrefab, float3(0.f));
    world.UpdateTransforms();
    REQUIRE(a.try_get<Sky>());
    CHECK(a.try_get<Sky>()->shader == gradient);
    CHECK(a.try_get<Sky>()->settings["Brightness"].asFloat() == doctest::Approx(2.f));

    // One instance's own value: only that one changes (a scene's sky, not every scene's).
    std::string error;
    REQUIRE(document.SetOverride(a, "Sky#6b6b", "shader.Brightness", 5.0, error));
    Json::Value zenith(Json::arrayValue);
    zenith.append(0.1);
    zenith.append(0.2);
    zenith.append(0.9);
    REQUIRE(document.SetOverride(a, "Sky#6b6b", "shader.ZenithColor", zenith, error));
    CHECK(a.try_get<Sky>()->settings["Brightness"].asFloat() == doctest::Approx(5.f));
    CHECK(a.try_get<Sky>()->settings["ZenithColor"][2].asFloat() == doctest::Approx(0.9f));
    CHECK(b.try_get<Sky>()->settings["Brightness"].asFloat() == doctest::Approx(2.f));
    CHECK_FALSE(document.SetOverride(a, "Sky#6b6b", "shader.Brightness", "bright", error));   // (checked as a setting)

    // The Inspector: the Sky's own fields, then its shader's settings, from the shader's header.
    const ShaderFieldSpecs specs = [&](const std::string& type, const Guid& shader) {
        std::vector<ShaderFieldSpec> list;
        CHECK(type == "Sky");
        CHECK(shader == gradient);
        ShaderFieldSpec brightness;
        brightness.property = "Brightness";
        brightness.label = "Brightness";
        brightness.defaultValue = 1.0;
        brightness.min = 0.f;
        brightness.max = 10.f;
        list.push_back(brightness);
        ShaderFieldSpec horizon;
        horizon.property = "HorizonSharpness";
        horizon.label = "Horizon Sharpness";
        horizon.defaultValue = 4.0;
        horizon.ignoredWhen = "Night";   // (a made-up toggle: unused while it's on)
        list.push_back(horizon);
        return list;
    };
    const std::vector<ComponentView> views = InspectInstance(a, {}, specs);
    REQUIRE(views.size() == 1);
    const ComponentView& sky = views[0];
    REQUIRE(sky.fields.size() >= 2);
    const FieldView& last = sky.fields.back();
    CHECK(last.name == "shader.HorizonSharpness");
    CHECK(last.label == "Horizon Sharpness");
    CHECK(last.value.asFloat() == doctest::Approx(4.f));        // (never set: the shader's default)
    CHECK_FALSE(last.overridden);
    CHECK(last.ignoredBecause.empty());   // (no Night setting: not ignored)
    REQUIRE(last.spec);
    const FieldView& brightness = sky.fields[sky.fields.size() - 2];
    CHECK(brightness.name == "shader.Brightness");
    CHECK(brightness.value.asFloat() == doctest::Approx(5.f));  // (this instance's)
    CHECK(brightness.prefabValue.asFloat() == doctest::Approx(2.f));
    CHECK(brightness.overridden);
    REQUIRE(brightness.spec);
    CHECK(brightness.spec->max == doctest::Approx(10.f));
    CHECK(std::string(brightness.spec->label) == "Brightness");
    // The Shader field itself comes before them.
    bool shaderField = false;
    for (const FieldView& field : sky.fields)
        shaderField = shaderField || (field.name == "shader" && field.kind == FieldKind::Shader);
    CHECK(shaderField);

    // A setting another leaves unused (ignoredWhen: a toggle that's on) is greyed out, saying why.
    const ShaderFieldSpecs withToggle = [&](const std::string&, const Guid&) {
        std::vector<ShaderFieldSpec> list;
        ShaderFieldSpec night;
        night.property = "Brightness";   // (standing in for a toggle: this instance's 5 counts as on)
        night.label = "Night";
        night.kind = FieldKind::Toggle;
        night.defaultValue = false;
        list.push_back(night);
        ShaderFieldSpec horizon;
        horizon.property = "HorizonSharpness";
        horizon.label = "Horizon Sharpness";
        horizon.defaultValue = 4.0;
        horizon.ignoredWhen = "Brightness";
        list.push_back(horizon);
        return list;
    };
    const std::vector<ComponentView> greyed = InspectInstance(a, {}, withToggle);
    REQUIRE(greyed.size() == 1);
    CHECK(greyed[0].fields.back().ignoredBecause == "Not used while Night is on.");
    CHECK(greyed[0].fields[greyed[0].fields.size() - 2].ignoredBecause.empty());

    // And one a toggle that's off leaves unused (ignoredUnless).
    const ShaderFieldSpecs withOff = [&](const std::string& type, const Guid& shader) {
        std::vector<ShaderFieldSpec> list = withToggle(type, shader);
        list.back().ignoredWhen.clear();
        list.back().ignoredUnless = "Brightness";   // (on, 5: so not greyed)
        ShaderFieldSpec day;
        day.property = "Exposure";   // (not set on this instance: its default, off)
        day.label = "Day";
        day.kind = FieldKind::Toggle;
        day.defaultValue = false;
        list.push_back(day);
        ShaderFieldSpec glow;
        glow.property = "Glow";
        glow.label = "Glow";
        glow.defaultValue = 1.0;
        glow.ignoredUnless = "Exposure";
        list.push_back(glow);
        return list;
    };
    const std::vector<ComponentView> off = InspectInstance(a, {}, withOff);
    REQUIRE(off.size() == 1);
    CHECK(off[0].fields.back().ignoredBecause == "Not used while Day is off.");
    CHECK(off[0].fields[off[0].fields.size() - 3].ignoredBecause.empty());
}

namespace
{
    // Fills a stretch of the stack with junk, so a value left unset afterwards shows it.
#if defined(_MSC_VER)
    __declspec(noinline) float DirtyStack()
#else
    __attribute__((noinline)) float DirtyStack()
#endif
    {
        volatile float junk[256];
        for (int i = 0; i < 256; ++i)
            junk[i] = -1.0e25f;
        return junk[7];
    }
}

TEST_CASE("Sun: an absent or set sun is all zeros, not whatever the memory held (the sky white after sunset on some starts)")
{
    // (2026-10-24: `SunConstants{}` kept Donut's vectors as they were; the panorama took an
    // "off" sun's leftover brightness of millions.)
    DirtyStack();
    SceneSkySettings sky;
    sky.enabled = true;
    sky.sunThroughAir = true;
    const shader::SunConstants below = SunThroughSky(sky, shader::MakeSunConstants(float3(0.8f, -0.5f, 0.3f), float3(1.f), 10.f, 0.53f));
    CHECK_FALSE(shader::SunEnabled(below));
    CHECK(below.irradiance.x == 0.f);
    CHECK(below.irradiance.y == 0.f);
    CHECK(below.irradiance.z == 0.f);
    CHECK(below.direction.x == 0.f);
    CHECK(below.direction.z == 0.f);
    DirtyStack();
    const shader::SunConstants dark = shader::MakeSunConstants(float3(0.f, 1.f, 0.f), float3(1.f), 0.f, 0.53f);
    CHECK(dark.irradiance.x == 0.f);
    CHECK(dark.direction.y == 0.f);
    SceneWorld world;
    DirtyStack();
    const shader::SunConstants none = SceneSun(world);
    CHECK(none.irradiance.x == 0.f);
    CHECK(none.direction.z == 0.f);
}

TEST_CASE("Sky: the ground straight down is as far as it is, in every direction (no streaks round the point below)")
{
    // (Seen from 1 m up, the ground is a metre or so away; worked out as the difference of two numbers
    // of 6360 km, single precision's rounding made every direction a different distance: the author,
    // 2026-11-04, streaks radiating from straight down.)
    const shader::AtmosphereConstants a = shader::MakeAtmosphere(1.f, float3(0.3f));
    const float r = a.bottomRadius + a.viewHeight;
    for (int i = 0; i <= 200; ++i)
    {
        const float mu = -1.f + 0.4f * float(i) / 200.f;   // straight down to about 66 degrees from it
        // (Flat ground, near enough so close; r - R as single precision holds it: about 0.98 m.)
        const float expected = float(double(r - a.bottomRadius) / -double(mu));
        const float distance = shader::AtmosphereDistanceToGround(a, r, mu);
        INFO("mu " << mu);
        CHECK(distance == doctest::Approx(expected).epsilon(0.01).scale(0.0));
    }
    CHECK(shader::AtmosphereDistanceToGround(a, r, 0.1f) < 0.f);   // (looking up: no ground)
}

// RayEngine - the scene's sky, as the renderers take it (lights and sky K2): the first Sky that is
// on, on an entity that is drawn, and what it does to the sun. No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "SkyParameters.h"
#include "SunParameters.h"
#include "scene/SceneWorld.h"
#include "assets/SurfaceShaders.h"
#include "render/Zeroed.h"

namespace ray
{
    struct SceneSkySettings
    {
        bool enabled = false;               // false: no sky (black, lighting nothing)
        Guid shader;                        // its Sky shader (lights and sky K3); null: Sky Atmosphere
        Json::Value settings;               // the shader's settings the Sky holds (decision 0006), by property name
        float intensity = 1.f;
        bool sunThroughAir = true;
        // The air (SkyMaterialAir): from its settings when its shader asks for the atmosphere,
        // otherwise a clear day's, which only the sun goes through (`atmosphere` false: none drawn).
        bool atmosphere = true;
        float haze = 1.f;
        donut::math::float3 groundColour = { 0.3f, 0.3f, 0.3f };
    };

    // No sky (enabled false) when there is none. `count` (optional) gets how many are on.
    SceneSkySettings SceneSky(SceneWorld& world, size_t* count = nullptr);

    // The air from the sky's material (2026-10-15: the atmosphere's settings are the Sky
    // Atmosphere shader's, not the component's): with `atmosphere` on the shader's [Shader] line,
    // its Haze and GroundColor (the material's values, or the shader's defaults) and an atmosphere
    // drawn; a shader without it, none drawn and a clear day's air for the sun; no shader (no
    // material), Earth's air on a clear day.
    void SkyMaterialAir(SceneSkySettings& sky, const ShaderHeader* shader, const MaterialValues& values);

    // The air the sky is made of.
    shader::AtmosphereConstants SkyAtmosphere(const SceneSkySettings& sky);

    // What draws the sky (lights and sky K3): a Sky shader by its number (SKY_SHADER_NONE: the
    // atmosphere), whether it moves with Time, the time, and a number that changes with its
    // material's values.
    struct SkyShaderChoice
    {
        uint32_t shader = SKY_SHADER_NONE;
        bool animated = false;
        float time = 0.f;
        uint32_t materialVersion = 0;
    };

    // The sky pass's constants for this sky and sun (`sun`: as its Directional Light gives it, before
    // the air; `sunGround`: as the renderers light with it, through the air, SunThroughSky): the
    // atmosphere is lit by a sun above the air bright enough that, overhead, the ground gets the
    // light's Colour x Intensity. No sun: no atmosphere (black, unless a Sky shader draws something).
    // No sky: black.
    shader::SkyPassConstants MakeSkyPassConstants(const SceneSkySettings& sky, const shader::SunConstants& sun,
        const shader::SunConstants& sunGround = Zeroed<shader::SunConstants>(), const SkyShaderChoice& choice = {});

    // What the sky pass has to draw again for `next`, given what it drew last (`last`: null the first
    // time) and the air its tables were made for (`tables`: null if never).
    struct SkyRedraw
    {
        bool anything = false;      // false: nothing changed
        bool lit = false;           // true: draw the sky; false: clear it to black (no light in it)
        bool sunLit = false;        // the atmosphere has a sun to light it (the air's tables are needed)
        bool tables = false;        // the air's tables too (only drawn while the sun lights the air)
    };
    SkyRedraw DecideSkyRedraw(const shader::SkyPassConstants& next, const shader::SkyPassConstants* last,
        const shader::AtmosphereConstants* tables);

    // The sun as the renderers light with it: with the sky on and Sun Through Air, dimmed and
    // coloured by the air it crosses (orange at sunset, gone below the horizon: then no sun at all).
    shader::SunConstants SunThroughSky(const SceneSkySettings& sky, const shader::SunConstants& sun);
}

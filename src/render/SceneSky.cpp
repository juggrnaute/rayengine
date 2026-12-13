// RayEngine - the scene's sky.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneSky.h"
#include "render/Zeroed.h"

#include "scene/Components.h"

#include <algorithm>
#include <cstring>

using namespace donut::math;

namespace ray
{
    SceneSkySettings SceneSky(SceneWorld& world, size_t* count)
    {
        // The one with the lowest entity ID, so the choice doesn't change from frame to frame.
        flecs::entity_t chosen = 0;
        SceneSkySettings result;
        size_t on = 0;
        world.World().each([&](flecs::entity entity, const Sky& sky) {
            if (!sky.enabled || !sky.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            ++on;
            if (chosen != 0 && entity.id() > chosen)
                return;
            chosen = entity.id();
            result.enabled = true;
            result.shader = sky.shader;
            result.settings = sky.settings;
            result.intensity = std::max(sky.intensity, 0.f);
            result.sunThroughAir = sky.sunThroughAir;
        });
        if (count)
            *count = on;
        return result;
    }

    void SkyMaterialAir(SceneSkySettings& sky, const ShaderHeader* shader, const MaterialValues& values)
    {
        sky.atmosphere = !shader || shader->atmosphere;
        sky.haze = 1.f;
        sky.groundColour = float3(0.3f);
        if (!shader || !shader->atmosphere)
            return;
        if (const ShaderProperty* haze = shader->Find("Haze"); haze && haze->type == ShaderPropertyType::Float)
        {
            const auto value = values.find("Haze");
            sky.haze = std::max(value != values.end() && value->second.type == ShaderPropertyType::Float ? value->second.number.x
                                                                                                         : haze->defaults.x, 0.f);
        }
        if (const ShaderProperty* ground = shader->Find("GroundColor"); ground && ground->type == ShaderPropertyType::Color)
        {
            const auto value = values.find("GroundColor");
            sky.groundColour = value != values.end() && value->second.type == ShaderPropertyType::Color ? value->second.number
                                                                                                         : ground->defaults;
        }
    }

    shader::AtmosphereConstants SkyAtmosphere(const SceneSkySettings& sky)
    {
        return shader::MakeAtmosphere(sky.haze, sky.groundColour);
    }

    shader::SkyPassConstants MakeSkyPassConstants(const SceneSkySettings& sky, const shader::SunConstants& sun,
        const shader::SunConstants& sunGround, const SkyShaderChoice& choice)
    {
        // Every byte zero first: the sky pass compares the whole struct to decide what to draw again,
        // and donut's vectors aren't zeroed by `= {}` (a sun's direction left as garbage made the sky
        // look changed every frame).
        shader::SkyPassConstants c;
        std::memset(&c, 0, sizeof(c));
        c.atmosphere = SkyAtmosphere(sky);
        c.environmentSize = uint2(SKY_ENVIRONMENT_WIDTH, SKY_ENVIRONMENT_HEIGHT);
        c.skyShader = SKY_SHADER_NONE;
        if (!sky.enabled)
            return c;   // (no sky: black)
        c.intensity = sky.intensity;
        c.skyShader = choice.shader;
        c.time = choice.shader != SKY_SHADER_NONE && choice.animated ? choice.time : 0.f;
        c.materialVersion = choice.shader != SKY_SHADER_NONE ? choice.materialVersion : 0u;
        if (shader::SunEnabled(sunGround))
            c.sunColor = sunGround.irradiance;
        if (!shader::SunEnabled(sun))
            return c;   // (no sun: no atmosphere)
        c.sunDirection = sun.direction;
        if (!sky.atmosphere)
            return c;   // (a sky without Earth's air: no atmosphere drawn, the shader alone)
        // Above the air, the sun is brighter by what the air takes overhead.
        const shader::AtmosphereConstants& a = c.atmosphere;
        const float3 overhead = shader::AtmosphereTransmittanceToTop(a, a.bottomRadius + a.viewHeight, 1.f, 64);
        c.sunIrradiance = sun.irradiance / max(overhead, float3(1e-4f));
        return c;
    }

    SkyRedraw DecideSkyRedraw(const shader::SkyPassConstants& next, const shader::SkyPassConstants* last,
        const shader::AtmosphereConstants* tables)
    {
        SkyRedraw redraw;
        redraw.anything = !last || std::memcmp(&next, last, sizeof(next)) != 0;
        if (!redraw.anything)
            return redraw;
        redraw.sunLit = next.sunIrradiance.x > 0.f || next.sunIrradiance.y > 0.f || next.sunIrradiance.z > 0.f;
        // Something to draw: the atmosphere (a sun), or a Sky shader (a night sky needs no sun); and
        // a sky at all (Intensity 0, or none: black).
        redraw.lit = next.intensity > 0.f && (redraw.sunLit || next.skyShader != SKY_SHADER_NONE);
        // Against the air the tables were made for, not the last frame's (the air can change while
        // the sky is dark, and the tables aren't made then).
        redraw.tables = redraw.sunLit && (!tables || std::memcmp(&next.atmosphere, tables, sizeof(next.atmosphere)) != 0);
        return redraw;
    }

    shader::SunConstants SunThroughSky(const SceneSkySettings& sky, const shader::SunConstants& sun)
    {
        if (!sky.enabled || !sky.sunThroughAir || !shader::SunEnabled(sun))
            return sun;
        shader::SunConstants result = sun;
        const float3 tint = shader::AtmosphereSunTint(SkyAtmosphere(sky), sun.direction.y);
        if (!(tint.x > 0.f || tint.y > 0.f || tint.z > 0.f))
            return Zeroed<shader::SunConstants>();   // below the horizon: no sun
        result.irradiance = sun.irradiance * tint;
        return result;
    }
}

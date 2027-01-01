// RayEngine - value components.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/ValueComponents.h"

#include "assets/TextureChannels.h"
#include "scene/UiComponents.h"
#include "scene/SoundComponents.h"

#include "scene/Components.h"

#include <algorithm>
#include <set>
#include <unordered_map>
#include <functional>
#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace donut::math;

namespace ray
{
    namespace
    {
        float3 ColourField(const ValueType& type, const Json::Value& fields, const char* name)
        {
            // Just this field, checked as WithDefaults checks it (which remade every field of the
            // component: most of the cost of a light changed from code each frame, 2026-11-08).
            const Json::Value* given = fields.isObject() ? fields.find(name, name + std::strlen(name)) : nullptr;
            std::string error;
            if (given && CheckValueField(type, name, *given, error))
                return float3((*given)[0].asFloat(), (*given)[1].asFloat(), (*given)[2].asFloat());
            const ValueField* field = FindValueField(type, name);
            return field ? float3(field->defaults[0], field->defaults[1], field->defaults[2]) : float3(0.f);
        }

        const ValueType& HeightFogType();

        void SetHeightFog(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = HeightFogType();
            HeightFog fog;
            fog.enabled = ToggleField(type, fields, "enabled");
            fog.attenuationDistance = NumberField(type, fields, "attenuationDistance");
            fog.baseHeight = NumberField(type, fields, "baseHeight");
            fog.maximumHeight = std::max(NumberField(type, fields, "maximumHeight"), fog.baseHeight + 0.01f);
            fog.albedo = ColourField(type, fields, "albedo");
            fog.anisotropy = NumberField(type, fields, "anisotropy");
            fog.glow = NumberField(type, fields, "glow");
            fog.maxDistance = NumberField(type, fields, "maxDistance");
            fog.quality = HeightFog::Quality(ChoiceField(type, fields, "quality"));
            fog.cellSize = WholeField(type, fields, "cellSize");
            fog.sliceCount = WholeField(type, fields, "sliceCount");
            fog.raysPerCell = WholeField(type, fields, "raysPerCell");
            fog.shader = ShaderField(fields, "shader");
            fog.settings = ShaderSettings(fields);
            fog.present = present;
            entity.set<HeightFog>(fog);
        }

        const ValueType& HeightFogType()
        {
            // Names and meanings follow Unity HDRP's Fog, which environment artists know.
            static const ValueType type = {
                "HeightFog",
                "Fog",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the fog on or off." },
                    { "attenuationDistance", "Fog Attenuation Distance", ValueKind::Number, { 200.f }, 0.1f, 100000.f, 0.25f, "%.1f m",
                        "How far you can see through the fog below Base Height (metres): smaller is thicker." },
                    { "baseHeight", "Base Height", ValueKind::Number, { 0.f }, -100000.f, 100000.f, 0.05f, "%.2f m",
                        "Below this height the fog is at its thickest; above it, it thins out." },
                    { "maximumHeight", "Maximum Height", ValueKind::Number, { 50.f }, -100000.f, 100000.f, 0.05f, "%.2f m",
                        "Above this height there is almost no fog left (about 2% of its thickness at Base Height)." },
                    { "albedo", "Albedo", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "The fog's colour: how much of each colour of light it scatters (the colour of light shafts)." },
                    { "anisotropy", "Anisotropy", ValueKind::Number, { 0.6f }, -0.95f, 0.95f, 0.005f, "%.2f",
                        "How the fog scatters light: 0 evenly; towards 1 mostly forward, so it glows around lights you look "
                        "towards (light shafts); below 0 back towards the light." },
                    { "glow", "Sun Glow", ValueKind::Number, { 0.5f }, 0.f, 1.f, 0.005f, "%.2f",
                        "A bright glow right round the sun, on top of Anisotropy's broader one (the sun only: Point and Spot "
                        "lights keep Anisotropy alone). More: a bigger blowout. 0: none." },
                    { "maxDistance", "Max Distance", ValueKind::Number, { 128.f }, 1.f, 100000.f, 0.5f, "%.0f m",
                        "How far from the camera the fog is lit by the scene's lights and the sky, with shadows (light shafts). "
                        "Beyond, it is lit by the sun and the sky without shadows, out to the horizon." },
                    { "quality", "Quality", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "How finely the lit fog is computed, trading frame time and memory for detail. Global (the "
                        "default): the game's graphics settings' Fog Quality (Edit > Graphics Settings > Fog Quality in the editor; "
                        "a game's settings page changes it), so players choose. The others are this fog's own, whatever the "
                        "player chooses. Low: coarse, about a quarter of Medium's frame time; about 30 MB of video memory "
                        "rendering 1920 x 1080. Medium: half High's slices along the view, about half its frame time; "
                        "about 110 MB. High: sharp shafts and fog edges along the view; about 225 MB. Ultra: High with "
                        "cells half the size on screen (4 px), the sharpest edges, at about four times High's frame time; "
                        "about 900 MB. The memory falls with the pixels rendered: about a third of these at Balanced "
                        "Resolution. Each takes one light sample per cell per frame, averaged over the frames. Custom: set "
                        "each below (more Rays per Cell for moving or flickering lights).",
                        "Global|Low|Medium|High|Ultra|Custom" },
                    { "cellSize", "Cell Size", ValueKind::Whole, { 8.f }, 4.f, 32.f, 0.05f, "%d px",
                        "Screen pixels per fog cell, across and down. Smaller: sharper shafts and fog edges on screen; "
                        "halving it costs four times the frame time and memory.",
                        "", "quality=Custom" },
                    { "sliceCount", "Slice Count", ValueKind::Whole, { 64.f }, 16.f, 256.f, 0.25f, "%d",
                        "Fog cells in depth, from the camera to Max Distance (thin near the camera, thick far away). "
                        "More: sharper shafts and fog edges along the view; frame time and memory grow with it.",
                        "", "quality=Custom" },
                    { "raysPerCell", "Rays per Cell", ValueKind::Whole, { 4.f }, 1.f, 16.f, 0.05f, "%d",
                        "Light samples per fog cell each frame, each with its own shadow ray (the presets take 1). More: "
                        "less grain, and moving or flickering lights settle faster; the lighting pass's frame time grows "
                        "with it (memory doesn't).",
                        "", "quality=Custom" },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Gives the fog a shape of its own. None (the default): even fog, thinning with height. Mist, the "
                        "engine's: drifting patches with clearer air between. Or a shader file of the project's with "
                        "`model Volume` (the shader guide, \"Volume shaders\"), which says how thick the fog is at each point, "
                        "its colour and its glow. Large, soft shapes: detail smaller than the fog's cells (Quality) blurs away. It "
                        "shows up to Max Distance, in what the camera sees directly: beyond, and in mirrors, the fog is even. "
                        "Its settings show below and belong to this component (decision 0006); code changes them while playing "
                        "(SetShaderValue). Its cost is the Stats row \"Fog: its shader\".",
                        "Volume" },
                },
                &SetHeightFog,
                [](flecs::entity entity) { entity.remove<HeightFog>(); },
                [](flecs::entity entity) { return entity.owns<HeightFog>(); },
            };
            return type;
        }
    }

    namespace
    {
        // (Every light's, 2026-11-18; "Color temperature setting for light components".)
        const ValueField kLightTemperature = { "temperature", "Temperature", ValueKind::Number, { 6500.f }, 1700.f, 20000.f, 10.f, "%.0f K",
            "Its colour temperature, in Kelvin, as lighting is specified: 1,900 a candle, 2,700 a household bulb, "
            "4,000 an office, 5,500 to 6,500 daylight, 10,000 and up a clear blue sky. 6,500 (the default) is white: "
            "the light as its Colour alone. Colour tints it on top, as a coloured gel in front of the lamp; only the "
            "hue changes, never the brightness." };

        const ValueType& DirectionalLightType();

        void SetDirectionalLight(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = DirectionalLightType();
            DirectionalLight light;
            light.enabled = ToggleField(type, fields, "enabled");
            light.colour = ColourField(type, fields, "colour");
            light.temperature = NumberField(type, fields, "temperature");
            light.intensity = NumberField(type, fields, "intensity");
            light.angularDiameter = NumberField(type, fields, "angularDiameter");
            light.shadowAngle = NumberField(type, fields, "shadowAngle");
            light.present = present;
            entity.set<DirectionalLight>(light);
        }

        const ValueType& DirectionalLightType()
        {
            // Unity's Directional Light, in the engine's relative units (decision 0005).
            static const ValueType type = {
                "DirectionalLight",
                "Directional Light",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the light on or off." },
                    { "colour", "Colour", ValueKind::Colour, { 1.f, 0.96f, 0.9f }, 0.f, 1.f, 0.f, "",
                        "The light's colour (a warm white by default, as late-morning sun), on top of its Temperature." },
                    kLightTemperature,
                    { "intensity", "Intensity", ValueKind::Number, { 10.f }, 0.f, 100000.f, 0.05f, "%.2f",
                        "How bright: what a surface facing the light receives, on the same scale as emissive "
                        "materials and lamps (relative units). 10 lights a white wall brightly without blowing it out." },
                    { "angularDiameter", "Angular Diameter", ValueKind::Number, { 0.53f }, 0.1f, 20.f, 0.01f, "%.2f deg",
                        "How big the sun looks in the sky, and in mirrors, glass and water. 0.53 is the real sun's. "
                        "Its shadows follow it unless Shadow Angle is set." },
                    { "shadowAngle", "Shadow Angle", ValueKind::Number, { 0.f }, 0.f, 30.f, 0.01f, "%.2f deg",
                        "How soft the sun's shadows are, as if it were this wide, without a bigger sun in the sky: sunlight "
                        "scattered by haze. Bigger: softer shadows, blurrier further from what casts them. 0: as wide as "
                        "Angular Diameter. Costs nothing extra." },
                },
                &SetDirectionalLight,
                [](flecs::entity entity) { entity.remove<DirectionalLight>(); },
                [](flecs::entity entity) { return entity.owns<DirectionalLight>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueField kLightEnabled = { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the light on or off." };
        const ValueField kLightColour = { "colour", "Colour", ValueKind::Colour, { 1.f, 0.92f, 0.8f }, 0.f, 1.f, 0.f, "",
            "The light's colour (a warm bulb by default), on top of its Temperature." };
        const ValueField kLightIntensity = { "intensity", "Intensity", ValueKind::Number, { 10.f }, 0.f, 100000.f, 0.05f, "%.2f",
            "How bright: what a surface facing the light 1 m away receives (a quarter of it at 2 m), on the same scale "
            "as the sun and emissive materials (relative units)." };
        const ValueField kLightRadius = { "radius", "Radius", ValueKind::Number, { 0.05f }, 0.001f, 10.f, 0.002f, "%.3f m",
            "The size of the glowing sphere the light comes from: bigger gives softer shadows and broader highlights. "
            "The sphere itself isn't drawn (give the lamp a mesh for that)." };

        const ValueType& PointLightType();
        const ValueType& SpotLightType();

        void SetPointLight(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = PointLightType();
            PointLight light;
            light.enabled = ToggleField(type, fields, "enabled");
            light.colour = ColourField(type, fields, "colour");
            light.temperature = NumberField(type, fields, "temperature");
            light.intensity = NumberField(type, fields, "intensity");
            light.radius = NumberField(type, fields, "radius");
            light.present = present;
            entity.set<PointLight>(light);
        }

        void SetSpotLight(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = SpotLightType();
            SpotLight light;
            light.enabled = ToggleField(type, fields, "enabled");
            light.colour = ColourField(type, fields, "colour");
            light.temperature = NumberField(type, fields, "temperature");
            light.intensity = NumberField(type, fields, "intensity");
            light.radius = NumberField(type, fields, "radius");
            light.spotAngle = NumberField(type, fields, "spotAngle");
            light.innerAngle = std::min(NumberField(type, fields, "innerAngle"), light.spotAngle);
            light.present = present;
            entity.set<SpotLight>(light);
        }

        const ValueType& PointLightType()
        {
            static const ValueType type = {
                "PointLight",
                "Point Light",
                { kLightEnabled, kLightColour, kLightTemperature, kLightIntensity, kLightRadius },
                &SetPointLight,
                [](flecs::entity entity) { entity.remove<PointLight>(); },
                [](flecs::entity entity) { return entity.owns<PointLight>(); },
            };
            return type;
        }

        const ValueType& SpotLightType()
        {
            static const ValueType type = {
                "SpotLight",
                "Spot Light",
                {
                    kLightEnabled, kLightColour, kLightTemperature, kLightIntensity, kLightRadius,
                    { "spotAngle", "Spot Angle", ValueKind::Number, { 45.f }, 1.f, 179.f, 0.25f, "%.1f deg",
                        "How wide the cone of light is, edge to edge. It shines along its forward (+Z)." },
                    { "innerAngle", "Inner Angle", ValueKind::Number, { 30.f }, 0.f, 179.f, 0.25f, "%.1f deg",
                        "Inside this cone the light is full; between it and Spot Angle it fades out. Equal to Spot Angle: "
                        "a hard edge." },
                },
                &SetSpotLight,
                [](flecs::entity entity) { entity.remove<SpotLight>(); },
                [](flecs::entity entity) { return entity.owns<SpotLight>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueType& CloudsType();

        void SetClouds(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = CloudsType();
            Clouds clouds;
            clouds.enabled = ToggleField(type, fields, "enabled");
            clouds.shader = ShaderField(fields, "shader");
            clouds.settings = ShaderSettings(fields);
            clouds.altitude = NumberField(type, fields, "altitude");
            clouds.thickness = NumberField(type, fields, "thickness");
            clouds.shadows = NumberField(type, fields, "shadows");
            clouds.present = present;
            entity.set<Clouds>(clouds);
        }

        const ValueType& CloudsType()
        {
            static const ValueType type = {
                "Clouds",
                "Clouds",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the clouds on or off." },
                    { "altitude", "Altitude", ValueKind::Number, { 2000.f }, 100.f, 20000.f, 10.f, "%.0f m",
                        "How high the cloud layer is, in metres above the scene's ground level (y = 0). Higher clouds "
                        "look smaller and move more slowly across the sky; their shadows fall further from under them "
                        "when the sun is low. With the Clouds shader (volumetric), where their bases are." },
                    { "thickness", "Thickness", ValueKind::Number, { 2500.f }, 100.f, 15000.f, 10.f, "%.0f m",
                        "With the Clouds shader (or another volumetric one): how deep the sky the clouds fill is, in "
                        "metres above Altitude; towering clouds reach up to its top. Clouds Simple, a flat layer, "
                        "ignores it." },
                    { "shadows", "Shadows", ValueKind::Number, { 0.f }, 0.f, 1.f, 0.01f, "%.2f",
                        "How much of the sun the clouds' shadows take: 1 as thick as the clouds are, 0 no shadows (the default). "
                        "They fall on everything the sun lights, the fog included, and drift with the clouds." },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What shapes the clouds: Clouds Simple (noise: puffy heaps, soft sheets or streaks, drifting with "
                        "its wind), or a clouds shader of your own (one with `model Clouds`). Its settings show below "
                        "and belong to these Clouds (decision 0006); switching shader keeps them, for switching back.",
                        "Clouds" },
                },
                &SetClouds,
                [](flecs::entity entity) { entity.remove<Clouds>(); },
                [](flecs::entity entity) { return entity.owns<Clouds>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueType& SurfaceEffectType();

        void SetSurfaceEffect(flecs::entity entity, const Json::Value& fields, bool present)
        {
            SurfaceEffect effect;
            effect.enabled = ToggleField(SurfaceEffectType(), fields, "enabled");
            effect.shader = ShaderField(fields, "shader");
            effect.settings = ShaderSettings(fields);
            effect.present = present;
            entity.set<SurfaceEffect>(effect);
        }

        const ValueType& SurfaceEffectType()
        {
            static const ValueType type = {
                "SurfaceEffect",
                "Surface Effect",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Switch the effect on or off. Off, it costs nothing." },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What the effect does. An effect runs after every surface's own shader, on what that shader worked out "
                        "(its colour, roughness, normal), on everything in the scene at once. Weather, the engine's own: rain "
                        "wetting everything and filling puddles, snow settling on what faces up. Or a shader file of the "
                        "project's with `model SurfaceEffect` (dust, moss, a spreading effect: the shader guide, \"Surface "
                        "effects\"); writing one makes the editor compile the project's shaders, Weather doesn't. Not on water "
                        "or glass, nor on materials with Ignore Surface Effect ticked. Its settings show below and belong to "
                        "this component (decision 0006); code changes them while playing (SetShaderValue). It runs wherever a "
                        "ray reaches a surface, so it costs what its shader does, everywhere.",
                        "SurfaceEffect" },
                },
                &SetSurfaceEffect,
                [](flecs::entity entity) { entity.remove<SurfaceEffect>(); },
                [](flecs::entity entity) { return entity.owns<SurfaceEffect>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueType& PostShaderType();

        void SetPostShader(flecs::entity entity, const Json::Value& fields, bool present)
        {
            PostShader post;
            post.enabled = ToggleField(PostShaderType(), fields, "enabled");
            post.shader = ShaderField(fields, "shader");
            post.settings = ShaderSettings(fields);
            post.present = present;
            entity.set<PostShader>(post);
        }

        const ValueType& PostShaderType()
        {
            static const ValueType type = {
                "PostShader",
                "Post Shader",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the effect on or off." },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "A full-screen effect of your own: a shader file in the project with `model Post`, run on every pixel "
                        "of the finished picture (after exposure, bloom, tone mapping and grading; before the game's UI). "
                        "The engine has none of its own; the shader guide has three to start from (pixellate, dither, a "
                        "painterly blur). Its settings show below and belong to this component (decision 0006).",
                        "Post" },
                },
                &SetPostShader,
                [](flecs::entity entity) { entity.remove<PostShader>(); },
                [](flecs::entity entity) { return entity.owns<PostShader>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueType& ComputePassType();

        void SetComputePass(flecs::entity entity, const Json::Value& fields, bool present)
        {
            ComputePass pass;
            pass.enabled = ToggleField(ComputePassType(), fields, "enabled");
            pass.when = ComputePass::When(ChoiceField(ComputePassType(), fields, "when"));
            pass.shader = ShaderField(fields, "shader");
            pass.settings = ShaderSettings(fields);
            pass.present = present;
            entity.set<ComputePass>(pass);
        }

        const ValueType& ComputePassType()
        {
            static const ValueType type = {
                "ComputePass",
                "Compute Pass",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Switch the pass on or off. Off, it runs nothing and keeps what it made; on again, its `once` kernels run again." },
                    { "when", "When", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Where in the frame its kernels run. Before Rendering (the default): before anything is drawn, so "
                        "every shader reads what it makes this frame (a simulation). Before Post: after the picture is lit "
                        "and cleaned of noise, before exposure, bloom and tone mapping: its kernels can read and change "
                        "the light (ReadPicture, WritePicture) and see what each pixel shows (FrameSurfaceAt). After Post: "
                        "the finished picture, before the project's Post shader and the interface. Every point can trace "
                        "rays into the scene (TraceScene). The two after rendering run only in the final picture (not in "
                        "the debug views), and Before Post not in the reference renderer.",
                        "Before Rendering|Before Post|After Post" },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "GPU work of your own: a shader file in the project with `model Compute`. Its kernels run every "
                        "frame at its When, on textures and buffers the engine keeps for this pass; every "
                        "shader of the project can read its textures with ComputeTexture(Name). The shader guide's "
                        "\"Compute shaders\" has complete ones to start from. Its settings show below "
                        "and belong to this component.",
                        "Compute" },
                },
                &SetComputePass,
                [](flecs::entity entity) { entity.remove<ComputePass>(); },
                [](flecs::entity entity) { return entity.owns<ComputePass>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueType& SkyType();

        void SetSky(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = SkyType();
            Sky sky;
            sky.enabled = ToggleField(type, fields, "enabled");
            sky.shader = ShaderField(fields, "shader");
            sky.settings = ShaderSettings(fields);
            sky.intensity = NumberField(type, fields, "intensity");
            sky.sunThroughAir = ToggleField(type, fields, "sunThroughAir");
            sky.present = present;
            entity.set<Sky>(sky);
        }

        const ValueType& SkyType()
        {
            // A physically based sky, as HDRP's Physically Based Sky, in fewer settings.
            static const ValueType type = {
                "Sky",
                "Sky",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the sky on or off (off: black)." },
                    { "intensity", "Intensity", ValueKind::Number, { 1.f }, 0.f, 100.f, 0.01f, "%.2f",
                        "How bright the sky is: times whatever its Shader draws. Earth's air follows the "
                        "Directional Light: turn the sun down and it dims with it." },
                    { "sunThroughAir", "Sun Through Air", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "The Directional Light shines through the air as the sky does: dimmer and redder low in the "
                        "sky, gone below the horizon (Sky Atmosphere's air, its Haze; a clear day's "
                        "for any other sky). Off: the light keeps its Colour and Intensity wherever it is." },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What draws the sky: Sky Atmosphere (Earth's air, the usual), Sky Gradient, or a sky shader of "
                        "your own (one with `model Sky`). Its settings show below and belong to this Sky (decision 0006); "
                        "switching shader keeps them, for switching back.",
                        "Sky" },
                },
                &SetSky,
                [](flecs::entity entity) { entity.remove<Sky>(); },
                [](flecs::entity entity) { return entity.owns<Sky>(); },
            };
            return type;
        }
    }

    namespace
    {
        // Post effects (2026-10-15), as HDRP's Volume overrides: one component each.
        const ValueType& ExposureType();
        const ValueType& ToneMappingType();
        const ValueType& BloomType();
        const ValueType& WindType();

        void SetExposure(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = ExposureType();
            Exposure exposure;
            exposure.enabled = ToggleField(type, fields, "enabled");
            exposure.mode = Exposure::Mode(ChoiceField(type, fields, "mode"));
            exposure.exposure = NumberField(type, fields, "exposure");
            exposure.minimum = NumberField(type, fields, "minimum");
            exposure.maximum = std::max(NumberField(type, fields, "maximum"), exposure.minimum);
            exposure.adaptToLight = NumberField(type, fields, "adaptToLight");
            exposure.adaptToDark = NumberField(type, fields, "adaptToDark");
            exposure.present = present;
            entity.set<Exposure>(exposure);
        }

        void SetToneMapping(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = ToneMappingType();
            ToneMapping toneMapping;
            toneMapping.enabled = ToggleField(type, fields, "enabled");
            toneMapping.mode = ToneMapping::Mode(ChoiceField(type, fields, "mode"));
            toneMapping.present = present;
            entity.set<ToneMapping>(toneMapping);
        }

        void SetBloom(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = BloomType();
            Bloom bloom;
            bloom.enabled = ToggleField(type, fields, "enabled");
            bloom.intensity = NumberField(type, fields, "intensity");
            bloom.scatter = NumberField(type, fields, "scatter");
            bloom.tint = ColourField(type, fields, "tint");
            bloom.threshold = NumberField(type, fields, "threshold");
            bloom.dirt = TextField(fields, "dirt");
            bloom.dirtIntensity = NumberField(type, fields, "dirtIntensity");
            bloom.halation = NumberField(type, fields, "halation");
            bloom.halationColour = ColourField(type, fields, "halationColour");
            bloom.present = present;
            entity.set<Bloom>(bloom);
        }

        void SetWind(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = WindType();
            Wind wind;
            wind.enabled = ToggleField(type, fields, "enabled");
            wind.direction = NumberField(type, fields, "direction");
            wind.strength = NumberField(type, fields, "strength");
            wind.gustStrength = NumberField(type, fields, "gustStrength");
            wind.gustSize = NumberField(type, fields, "gustSize");
            wind.gustSpeed = NumberField(type, fields, "gustSpeed");
            wind.turbulence = NumberField(type, fields, "turbulence");
            wind.swayDistance = NumberField(type, fields, "swayDistance");
            wind.present = present;
            entity.set<Wind>(wind);
        }

        const ValueType& ExposureType()
        {
            static const ValueType type = {
                "Exposure",
                "Exposure",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off (off: exposure 0)." },
                    { "mode", "Mode", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Fixed: the Exposure as set. Automatic: measured from the image every frame, so a dark cave and a "
                        "sunny field both look right, changing over a moment as eyes adapt; the Exposure is then added to "
                        "what's measured (+1: everything a stop brighter than it would be).",
                        "Fixed|Automatic" },
                    { "exposure", "Exposure", ValueKind::Number, { 0.f }, -16.f, 16.f, 0.01f, "%.2f EV",
                        "How bright the image is made, in stops: +1 twice as bright, -1 half. Light is in relative units "
                        "(the sun's Intensity, emissive materials), so 0 suits most scenes; a night scene might want +2, a "
                        "blinding desert -1. With Mode Automatic: added to what's measured." },
                    { "minimum", "Minimum", ValueKind::Number, { -6.f }, -16.f, 16.f, 0.05f, "%.1f EV",
                        "Automatic: the least exposure it uses, in stops (the brightest scene's).", "", "mode=Automatic" },
                    { "maximum", "Maximum", ValueKind::Number, { 6.f }, -16.f, 16.f, 0.05f, "%.1f EV",
                        "Automatic: the most exposure it uses, in stops (the darkest scene's: lower it to keep night dark).",
                        "", "mode=Automatic" },
                    { "adaptToLight", "Adapt to Light", ValueKind::Number, { 3.f }, 0.05f, 20.f, 0.01f, "%.2f",
                        "Automatic: how fast it darkens when the scene gets brighter (walking out of a cave). Higher: quicker.",
                        "", "mode=Automatic" },
                    { "adaptToDark", "Adapt to Dark", ValueKind::Number, { 1.f }, 0.05f, 20.f, 0.01f, "%.2f",
                        "Automatic: how fast it brightens when the scene gets darker (walking into one). Eyes are slower "
                        "at this.", "", "mode=Automatic" },
                },
                &SetExposure,
                [](flecs::entity entity) { entity.remove<Exposure>(); },
                [](flecs::entity entity) { return entity.owns<Exposure>(); },
            };
            return type;
        }

        const ValueType& ToneMappingType()
        {
            static const ValueType type = {
                "ToneMapping",
                "Tone Mapping",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off (off: AgX)." },
                    { "mode", "Mode", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "How the scene's light becomes what the screen shows. AgX (the default, as Blender's): bright, "
                        "saturated lights fade gracefully to white instead of clipping to a flat colour. Neutral (Khronos "
                        "PBR Neutral): colours stay exactly as authored up to the highlights, for judging materials. ACES: "
                        "the familiar filmic look, more contrast and saturation. None: clipped at white. Reinhard: the "
                        "engine's first curve, soft and flat in the highlights.",
                        "AgX|Neutral|ACES|None|Reinhard" },
                },
                &SetToneMapping,
                [](flecs::entity entity) { entity.remove<ToneMapping>(); },
                [](flecs::entity entity) { return entity.owns<ToneMapping>(); },
            };
            return type;
        }

        const ValueType& BloomType()
        {
            static const ValueType type = {
                "Bloom",
                "Bloom",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off (off: no bloom)." },
                    { "intensity", "Intensity", ValueKind::Number, { 0.1f }, 0.f, 1.f, 0.005f, "%.3f",
                        "How strong the glow is: how much of the image is the blurred glow, so bright things glow most "
                        "(the sun, lamps, emissive surfaces). 0: none." },
                    { "scatter", "Scatter", ValueKind::Number, { 0.7f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How far the glow spreads: low keeps it tight around bright things, high spreads a wide haze." },
                    { "tint", "Tint", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "The glow's colour." },
                    { "threshold", "Threshold", ValueKind::Number, { 0.f }, 0.f, 100.f, 0.01f, "%.2f",
                        "Only light brighter than this glows. 0 (the default): everything glows a little, in proportion "
                        "to its brightness, as through a real lens. Raise it to keep the glow to the brightest things." },
                    { "dirt", "Lens Dirt", ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "",
                        "A picture of smudges and dust on the lens (dark with lighter specks), stretched over the screen: "
                        "the glow lights it up where bright things are. None: a clean lens." },
                    { "dirtIntensity", "Lens Dirt Intensity", ValueKind::Number, { 0.f }, 0.f, 20.f, 0.01f, "%.2f",
                        "How strongly the Lens Dirt shows in the glow. 0: not at all." },
                    { "halation", "Halation", ValueKind::Number, { 0.f }, 0.f, 4.f, 0.005f, "%.3f",
                        "A tight reddish glow around the brightest edges (the sun against a dune, a lamp), as film gives "
                        "when light bounces off its back and exposes its red layer again. 0: none; 0.3 to 1 for a film look." },
                    { "halationColour", "Halation Colour", ValueKind::Colour, { 1.f, 0.25f, 0.08f }, 0.f, 1.f, 0.f, "",
                        "The halation's colour: film's is red to orange." },
                },
                &SetBloom,
                [](flecs::entity entity) { entity.remove<Bloom>(); },
                [](flecs::entity entity) { return entity.owns<Bloom>(); },
            };
            return type;
        }

        // ---- Colour grading and lens effects (2026-10-27) ------------------------------------------
        const ValueType& WhiteBalanceType();
        const ValueType& ColourAdjustmentsType();
        const ValueType& ChannelMixerType();
        const ValueType& LiftGammaGainType();
        const ValueType& ShadowsMidtonesHighlightsType();
        const ValueType& SplitToningType();
        const ValueType& ColourLookupType();
        const ValueType& VignetteType();
        const ValueType& ChromaticAberrationType();
        const ValueType& FilmGrainType();
        const ValueType& LensDistortionType();
        const ValueType& DepthOfFieldType();
        const ValueType& AspectRatioType();
        const ValueType& HeatHazeType();
        const ValueType& LensFlareType();

        const ValueType& AspectRatioType()
        {
            static const ValueType type = {
                "AspectRatio",
                "Aspect Ratio",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off (off: the screen's shape)." },
                    { "shape", "Shape", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The picture's width to its height. Wider than the screen: black bars above and below (a wide film's "
                        "look); narrower: at the sides. 2.20 : 1 is 70 mm film's, 2.39 : 1 today's wide cinema, 1.85 : 1 most "
                        "other films, 4 : 3 old television. A game draws only the picture, so a wide one is a little faster; "
                        "the editor's Scene view shows the bars over the whole picture (dimmed while editing).",
                        "2.20 : 1 (70 mm)|2.39 : 1 (wide cinema)|1.85 : 1|16 : 9|4 : 3|Custom" },
                    { "custom", "Custom", ValueKind::Number, { 2.2f }, 0.5f, 4.f, 0.005f, "%.3f : 1",
                        "Custom: the picture's width over its height.", "", "shape=Custom" },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = AspectRatioType();
                    AspectRatio c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.shape = AspectRatio::Shape(ChoiceField(t, fields, "shape"));
                    c.custom = NumberField(t, fields, "custom");
                    c.present = present;
                    entity.set<AspectRatio>(c);
                },
                [](flecs::entity entity) { entity.remove<AspectRatio>(); },
                [](flecs::entity entity) { return entity.owns<AspectRatio>(); },
            };
            return type;
        }

        const ValueType& HeatHazeType()
        {
            static const ValueType type = {
                "HeatHaze",
                "Heat Haze",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "intensity", "Intensity", ValueKind::Number, { 0.3f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much the far scene shimmers, as air over hot ground bends light. 0: none." },
                    { "startDistance", "Start Distance", ValueKind::Number, { 20.f }, 0.f, 10000.f, 0.5f, "%.0f m",
                        "Nearer than this, no shimmer." },
                    { "fullDistance", "Full Distance", ValueKind::Number, { 400.f }, 1.f, 20000.f, 1.f, "%.0f m",
                        "From this far on, the shimmer is at its strongest (the horizon wobbles most)." },
                    { "size", "Size", ValueKind::Number, { 1.f }, 0.1f, 10.f, 0.01f, "%.2f",
                        "The ripples' size: 1 about a hundredth of the screen's height." },
                    { "speed", "Speed", ValueKind::Number, { 1.f }, 0.f, 10.f, 0.01f, "%.2f",
                        "How fast the ripples rise and change." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = HeatHazeType();
                    HeatHaze c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.intensity = NumberField(t, fields, "intensity");
                    c.startDistance = NumberField(t, fields, "startDistance");
                    c.fullDistance = NumberField(t, fields, "fullDistance");
                    c.size = NumberField(t, fields, "size");
                    c.speed = NumberField(t, fields, "speed");
                    c.present = present;
                    entity.set<HeatHaze>(c);
                },
                [](flecs::entity entity) { entity.remove<HeatHaze>(); },
                [](flecs::entity entity) { return entity.owns<HeatHaze>(); },
            };
            return type;
        }

        const ValueType& LensFlareType()
        {
            static const ValueType type = {
                "LensFlare",
                "Lens Flare",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "intensity", "Intensity", ValueKind::Number, { 0.1f }, 0.f, 2.f, 0.005f, "%.2f",
                        "How strong the sun's flare is: faint shapes of the lens's iris along a line from the sun through the "
                        "middle of the screen, swinging round as the view turns, a haze and rays round the sun. Faded as "
                        "trees, rocks or hills cover the sun. A photograph's is faint: 0.1 to 0.4. 0: none." },
                    { "ghosts", "Ghosts", ValueKind::Whole, { 6.f }, 0.f, 8.f, 0.05f, "%d",
                        "How many shapes along the line (reflections between the lens's glass). 0: only the haze and rays." },
                    { "ghostSize", "Ghost Size", ValueKind::Number, { 1.f }, 0.2f, 3.f, 0.005f, "%.2f",
                        "Times the ghosts' sizes." },
                    { "blades", "Blades", ValueKind::Whole, { 9.f }, 0.f, 9.f, 0.05f, "%d",
                        "The lens's iris: its ghosts are its shape. 0: round (a lens wide open); 5 to 9: a polygon with that "
                        "many sides (stopped down). The rays round the sun come from the same blades." },
                    { "coating", "Coating Colour", ValueKind::Number, { 0.6f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How coloured the ghosts are: a lens's coatings tint each reflection (greens, purples, ambers). 0: "
                        "the sun's colour only." },
                    { "colourFringe", "Colour Fringe", ValueKind::Number, { 0.5f }, 0.f, 1.f, 0.005f, "%.2f",
                        "Red and blue edges on each ghost, as glass bends colours differently. 0: none." },
                    { "glow", "Glow", ValueKind::Number, { 0.3f }, 0.f, 2.f, 0.005f, "%.2f",
                        "A haze round the sun, as light scattered inside the lens." },
                    { "starburst", "Starburst", ValueKind::Number, { 0.5f }, 0.f, 2.f, 0.005f, "%.2f",
                        "Thin rays from the sun, two for each blade of the iris (none with Blades 0). 0: none." },
                    { "tint", "Tint", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "The flare's colour, on top of the sun's own." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = LensFlareType();
                    LensFlare c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.intensity = NumberField(t, fields, "intensity");
                    c.ghosts = WholeField(t, fields, "ghosts");
                    c.ghostSize = NumberField(t, fields, "ghostSize");
                    c.blades = WholeField(t, fields, "blades");
                    c.coating = NumberField(t, fields, "coating");
                    c.colourFringe = NumberField(t, fields, "colourFringe");
                    c.glow = NumberField(t, fields, "glow");
                    c.starburst = NumberField(t, fields, "starburst");
                    c.tint = ColourField(t, fields, "tint");
                    c.present = present;
                    entity.set<LensFlare>(c);
                },
                [](flecs::entity entity) { entity.remove<LensFlare>(); },
                [](flecs::entity entity) { return entity.owns<LensFlare>(); },
            };
            return type;
        }

        const ValueType& DepthOfFieldType()
        {
            static const ValueType type = {
                "DepthOfField",
                "Depth of Field",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Switch it on or off. It costs about 0.2 to 0.4 ms at 1440p (Quality Medium), shown in the Stats "
                        "panel's Post effects: depth of field." },
                    { "focus", "Focus", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Manual: sharp at the Focus Distance. Centre: sharp on whatever is in the middle of the screen, the "
                        "focus following it smoothly (as a camera's autofocus).",
                        "Manual|Centre" },
                    { "focusDistance", "Focus Distance", ValueKind::Number, { 5.f }, 0.1f, 10000.f, 0.05f, "%.2f m",
                        "How far away things are sharp, in metres.", "", "focus=Manual" },
                    { "focusSpeed", "Focus Speed", ValueKind::Number, { 4.f }, 0.1f, 30.f, 0.05f, "%.2f",
                        "Centre: how quickly the focus follows what's in the middle. Higher: quicker.", "", "focus=Centre" },
                    { "aperture", "Aperture", ValueKind::Number, { 1.8f }, 0.7f, 32.f, 0.01f, "f/%.1f",
                        "The lens's f-number: lower blurs more and keeps less in focus (f/1.4 a portrait's soft background, "
                        "f/16 almost everything sharp)." },
                    { "focalLength", "Focal Length", ValueKind::Number, { 50.f }, 10.f, 300.f, 0.1f, "%.0f mm",
                        "The lens's focal length, as on a camera with a full-frame sensor: longer blurs the background "
                        "more. The view's width stays the camera's own field of view." },
                    { "maxBlur", "Max Blur", ValueKind::Number, { 1.5f }, 0.1f, 5.f, 0.01f, "%.2f %%",
                        "The largest blur, in percent of the screen's height. Larger costs more." },
                    { "quality", "Quality", ValueKind::Choice, { 1.f }, 0.f, 0.f, 0.f, "",
                        "How many neighbours each pixel's blur gathers: Low 16 (grainier large blurs), Medium 32, High 64 "
                        "(smoothest, about twice Medium's cost).",
                        "Low|Medium|High" },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = DepthOfFieldType();
                    DepthOfField c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.focus = DepthOfField::Focus(ChoiceField(t, fields, "focus"));
                    c.focusDistance = NumberField(t, fields, "focusDistance");
                    c.focusSpeed = NumberField(t, fields, "focusSpeed");
                    c.aperture = NumberField(t, fields, "aperture");
                    c.focalLength = NumberField(t, fields, "focalLength");
                    c.maxBlur = NumberField(t, fields, "maxBlur");
                    c.quality = DepthOfField::Quality(ChoiceField(t, fields, "quality"));
                    c.present = present;
                    entity.set<DepthOfField>(c);
                },
                [](flecs::entity entity) { entity.remove<DepthOfField>(); },
                [](flecs::entity entity) { return entity.owns<DepthOfField>(); },
            };
            return type;
        }

        float3 VectorField(const ValueType& type, const Json::Value& fields, const char* name)
        {
            return ColourField(type, fields, name);   // (three numbers, as a colour's)
        }

        const ValueType& WhiteBalanceType()
        {
            static const ValueType type = {
                "WhiteBalance",
                "White Balance",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "temperature", "Temperature", ValueKind::Number, { 0.f }, -100.f, 100.f, 0.1f, "%.1f",
                        "Warmer (yellower, as late afternoon light) above 0, cooler (bluer) below." },
                    { "tint", "Tint", ValueKind::Number, { 0.f }, -100.f, 100.f, 0.1f, "%.1f",
                        "More magenta above 0, greener below: for evening out a green or pink cast." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = WhiteBalanceType();
                    WhiteBalance c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.temperature = NumberField(t, fields, "temperature");
                    c.tint = NumberField(t, fields, "tint");
                    c.present = present;
                    entity.set<WhiteBalance>(c);
                },
                [](flecs::entity entity) { entity.remove<WhiteBalance>(); },
                [](flecs::entity entity) { return entity.owns<WhiteBalance>(); },
            };
            return type;
        }

        const ValueType& ColourAdjustmentsType()
        {
            static const ValueType type = {
                "ColourAdjustments",
                "Colour Adjustments",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "contrast", "Contrast", ValueKind::Number, { 0.f }, -100.f, 100.f, 0.1f, "%.1f",
                        "Spreads the brights and darks further from middle grey (above 0) or draws them in (below)." },
                    { "colourFilter", "Colour Filter", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "Multiplies the light, as a coloured filter over the lens. White: none." },
                    { "hueShift", "Hue Shift", ValueKind::Number, { 0.f }, -180.f, 180.f, 0.1f, "%.1f deg",
                        "Turns every colour around the colour wheel by this many degrees (greys stay grey)." },
                    { "saturation", "Saturation", ValueKind::Number, { 0.f }, -100.f, 100.f, 0.1f, "%.1f",
                        "How colourful: -100 is black and white, 100 twice as colourful." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = ColourAdjustmentsType();
                    ColourAdjustments c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.contrast = NumberField(t, fields, "contrast");
                    c.colourFilter = ColourField(t, fields, "colourFilter");
                    c.hueShift = NumberField(t, fields, "hueShift");
                    c.saturation = NumberField(t, fields, "saturation");
                    c.present = present;
                    entity.set<ColourAdjustments>(c);
                },
                [](flecs::entity entity) { entity.remove<ColourAdjustments>(); },
                [](flecs::entity entity) { return entity.owns<ColourAdjustments>(); },
            };
            return type;
        }

        const ValueType& ChannelMixerType()
        {
            static const ValueType type = {
                "ChannelMixer",
                "Channel Mixer",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "red", "Red", ValueKind::Vector, { 1.f, 0.f, 0.f }, -2.f, 2.f, 0.005f, "%.3f",
                        "How much of the light's red, green and blue makes the red shown. 1, 0, 0: as it is." },
                    { "green", "Green", ValueKind::Vector, { 0.f, 1.f, 0.f }, -2.f, 2.f, 0.005f, "%.3f",
                        "How much of the light's red, green and blue makes the green shown. 0, 1, 0: as it is." },
                    { "blue", "Blue", ValueKind::Vector, { 0.f, 0.f, 1.f }, -2.f, 2.f, 0.005f, "%.3f",
                        "How much of the light's red, green and blue makes the blue shown. 0, 0, 1: as it is." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = ChannelMixerType();
                    ChannelMixer c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.red = VectorField(t, fields, "red");
                    c.green = VectorField(t, fields, "green");
                    c.blue = VectorField(t, fields, "blue");
                    c.present = present;
                    entity.set<ChannelMixer>(c);
                },
                [](flecs::entity entity) { entity.remove<ChannelMixer>(); },
                [](flecs::entity entity) { return entity.owns<ChannelMixer>(); },
            };
            return type;
        }

        const ValueType& LiftGammaGainType()
        {
            static const ValueType type = {
                "LiftGammaGain",
                "Lift Gamma Gain",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "lift", "Lift", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "Tints the darks most (white: none)." },
                    { "liftOffset", "Lift Offset", ValueKind::Number, { 0.f }, -1.f, 1.f, 0.002f, "%.3f",
                        "Raises the darks (above 0: blacks become grey) or crushes them (below)." },
                    { "gamma", "Gamma", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "Tints the midtones most (white: none)." },
                    { "gammaOffset", "Gamma Offset", ValueKind::Number, { 0.f }, -1.f, 1.f, 0.002f, "%.3f",
                        "Brightens the midtones (above 0) or darkens them, black and white staying put." },
                    { "gain", "Gain", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "Tints the brights most (white: none)." },
                    { "gainOffset", "Gain Offset", ValueKind::Number, { 0.f }, -1.f, 1.f, 0.002f, "%.3f",
                        "Brightens everything, the brights most (above 0), or darkens it." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = LiftGammaGainType();
                    LiftGammaGain c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.lift = ColourField(t, fields, "lift");
                    c.liftOffset = NumberField(t, fields, "liftOffset");
                    c.gamma = ColourField(t, fields, "gamma");
                    c.gammaOffset = NumberField(t, fields, "gammaOffset");
                    c.gain = ColourField(t, fields, "gain");
                    c.gainOffset = NumberField(t, fields, "gainOffset");
                    c.present = present;
                    entity.set<LiftGammaGain>(c);
                },
                [](flecs::entity entity) { entity.remove<LiftGammaGain>(); },
                [](flecs::entity entity) { return entity.owns<LiftGammaGain>(); },
            };
            return type;
        }

        const ValueType& ShadowsMidtonesHighlightsType()
        {
            static const ValueType type = {
                "ShadowsMidtonesHighlights",
                "Shadows Midtones Highlights",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "shadows", "Shadows", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "Tints the dark part of the image (below about 30% brightness on screen). White: none." },
                    { "shadowsOffset", "Shadows Offset", ValueKind::Number, { 0.f }, -2.f, 2.f, 0.005f, "%.2f",
                        "Brightens (above 0) or darkens the dark part, in stops." },
                    { "midtones", "Midtones", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "Tints the middle of the range. White: none." },
                    { "midtonesOffset", "Midtones Offset", ValueKind::Number, { 0.f }, -2.f, 2.f, 0.005f, "%.2f",
                        "Brightens (above 0) or darkens the middle of the range, in stops." },
                    { "highlights", "Highlights", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                        "Tints the bright part (above about 55% brightness on screen). White: none." },
                    { "highlightsOffset", "Highlights Offset", ValueKind::Number, { 0.f }, -2.f, 2.f, 0.005f, "%.2f",
                        "Brightens (above 0) or darkens the bright part, in stops." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = ShadowsMidtonesHighlightsType();
                    ShadowsMidtonesHighlights c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.shadows = ColourField(t, fields, "shadows");
                    c.shadowsOffset = NumberField(t, fields, "shadowsOffset");
                    c.midtones = ColourField(t, fields, "midtones");
                    c.midtonesOffset = NumberField(t, fields, "midtonesOffset");
                    c.highlights = ColourField(t, fields, "highlights");
                    c.highlightsOffset = NumberField(t, fields, "highlightsOffset");
                    c.present = present;
                    entity.set<ShadowsMidtonesHighlights>(c);
                },
                [](flecs::entity entity) { entity.remove<ShadowsMidtonesHighlights>(); },
                [](flecs::entity entity) { return entity.owns<ShadowsMidtonesHighlights>(); },
            };
            return type;
        }

        const ValueType& SplitToningType()
        {
            static const ValueType type = {
                "SplitToning",
                "Split Toning",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "shadows", "Shadows", ValueKind::Colour, { 0.2140f, 0.2140f, 0.2140f }, 0.f, 1.f, 0.f, "",
                        "The colour the darks lean towards (a soft light blend). Middle grey: none." },
                    { "highlights", "Highlights", ValueKind::Colour, { 0.2140f, 0.2140f, 0.2140f }, 0.f, 1.f, 0.f, "",
                        "The colour the brights lean towards. Middle grey: none." },
                    { "balance", "Balance", ValueKind::Number, { 0.f }, -100.f, 100.f, 0.1f, "%.1f",
                        "Where one colour gives way to the other: above 0 the shadows' colour reaches further up, below "
                        "the highlights' further down." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = SplitToningType();
                    SplitToning c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.shadows = ColourField(t, fields, "shadows");
                    c.highlights = ColourField(t, fields, "highlights");
                    c.balance = NumberField(t, fields, "balance");
                    c.present = present;
                    entity.set<SplitToning>(c);
                },
                [](flecs::entity entity) { entity.remove<SplitToning>(); },
                [](flecs::entity entity) { return entity.owns<SplitToning>(); },
            };
            return type;
        }

        const ValueType& ColourLookupType()
        {
            static const ValueType type = {
                "ColourLookup",
                "Colour Lookup",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "lookup", "Lookup", ValueKind::Lookup, { 0.f }, 0.f, 0.f, 0.f, "",
                        "A colour lookup table made in an image editor or grading program (a .cube file, 3D, up to 64 "
                        "a side), applied to the finished picture after the other grading. None: nothing." },
                    { "contribution", "Contribution", ValueKind::Number, { 1.f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much of the lookup's colours to use: 1 all, 0 none." },
                    { "input", "Input", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What the table expects. Screen Colours: a finished picture's (most looks made for video, Rec709). "
                        "Film Log (Cineon): film scanned to log, as print film emulations (Kodak 2383 and the like) and "
                        "tables named \"Cineon\" or \"log\" expect; the table then stands in for the tone curve. If a table "
                        "looks far too dark and contrasty, it wants Film Log.",
                        "Screen Colours|Film Log (Cineon)" },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = ColourLookupType();
                    ColourLookup c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.lookup = TextField(fields, "lookup");
                    c.contribution = NumberField(t, fields, "contribution");
                    c.input = ColourLookup::Input(ChoiceField(t, fields, "input"));
                    c.present = present;
                    entity.set<ColourLookup>(c);
                },
                [](flecs::entity entity) { entity.remove<ColourLookup>(); },
                [](flecs::entity entity) { return entity.owns<ColourLookup>(); },
            };
            return type;
        }

        const ValueType& VignetteType()
        {
            static const ValueType type = {
                "Vignette",
                "Vignette",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "intensity", "Intensity", ValueKind::Number, { 0.3f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much the edges and corners darken, as through a real lens. 0: none." },
                    { "smoothness", "Smoothness", ValueKind::Number, { 0.2f }, 0.01f, 1.f, 0.005f, "%.2f",
                        "How gradual the darkening is: low a soft wide falloff, high a firmer edge." },
                    { "colour", "Colour", ValueKind::Colour, { 0.f, 0.f, 0.f }, 0.f, 1.f, 0.f, "",
                        "What the edges darken towards. Black: plain darkening." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = VignetteType();
                    Vignette c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.intensity = NumberField(t, fields, "intensity");
                    c.smoothness = NumberField(t, fields, "smoothness");
                    c.colour = ColourField(t, fields, "colour");
                    c.present = present;
                    entity.set<Vignette>(c);
                },
                [](flecs::entity entity) { entity.remove<Vignette>(); },
                [](flecs::entity entity) { return entity.owns<Vignette>(); },
            };
            return type;
        }

        const ValueType& ChromaticAberrationType()
        {
            static const ValueType type = {
                "ChromaticAberration",
                "Chromatic Aberration",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "intensity", "Intensity", ValueKind::Number, { 0.2f }, 0.f, 1.f, 0.005f, "%.2f",
                        "Colour fringes towards the edges of the screen, as a cheap lens bends red and blue light by "
                        "different amounts. 0: none." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = ChromaticAberrationType();
                    ChromaticAberration c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.intensity = NumberField(t, fields, "intensity");
                    c.present = present;
                    entity.set<ChromaticAberration>(c);
                },
                [](flecs::entity entity) { entity.remove<ChromaticAberration>(); },
                [](flecs::entity entity) { return entity.owns<ChromaticAberration>(); },
            };
            return type;
        }

        const ValueType& FilmGrainType()
        {
            static const ValueType type = {
                "FilmGrain",
                "Film Grain",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "intensity", "Intensity", ValueKind::Number, { 0.2f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How strong the grain is: fine noise over the picture, new every frame, as film's. 0: none." },
                    { "size", "Size", ValueKind::Number, { 1.5f }, 1.f, 8.f, 0.01f, "%.2f px",
                        "How big each speck is, in pixels." },
                    { "response", "Response", ValueKind::Number, { 0.8f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much less grain the bright parts get: 0 the same everywhere, 1 none in white (as film)." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = FilmGrainType();
                    FilmGrain c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.intensity = NumberField(t, fields, "intensity");
                    c.size = NumberField(t, fields, "size");
                    c.response = NumberField(t, fields, "response");
                    c.present = present;
                    entity.set<FilmGrain>(c);
                },
                [](flecs::entity entity) { entity.remove<FilmGrain>(); },
                [](flecs::entity entity) { return entity.owns<FilmGrain>(); },
            };
            return type;
        }

        const ValueType& LensDistortionType()
        {
            static const ValueType type = {
                "LensDistortion",
                "Lens Distortion",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off." },
                    { "intensity", "Intensity", ValueKind::Number, { 0.25f }, -1.f, 1.f, 0.005f, "%.2f",
                        "Above 0, straight lines bow outward towards the edges (a wide lens's barrel distortion); below, "
                        "inward (pincushion). 0: none." },
                    { "scale", "Scale", ValueKind::Number, { 1.f }, 0.5f, 2.f, 0.005f, "%.2f",
                        "Zooms in (above 1) to hide the stretched edges strong distortion leaves." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = LensDistortionType();
                    LensDistortion c;
                    c.enabled = ToggleField(t, fields, "enabled");
                    c.intensity = NumberField(t, fields, "intensity");
                    c.scale = NumberField(t, fields, "scale");
                    c.present = present;
                    entity.set<LensDistortion>(c);
                },
                [](flecs::entity entity) { entity.remove<LensDistortion>(); },
                [](flecs::entity entity) { return entity.owns<LensDistortion>(); },
            };
            return type;
        }

        const ValueType& WindType()
        {
            static const ValueType type = {
                "Wind",
                "Wind",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off (off: still air)." },
                    { "direction", "Direction", ValueKind::Number, { 45.f }, 0.f, 360.f, 1.f, "%.0f deg",
                        "Which way it blows, in degrees around the up axis: 0 towards +Z, 90 towards +X." },
                    { "strength", "Strength", ValueKind::Number, { 3.f }, 0.f, 30.f, 0.05f, "%.2f",
                        "Its steady strength: 2 to 4 a gentle breeze, 10 a strong wind. Shaders' Lean and Deform "
                        "decide how much each thing moves for it." },
                    { "gustStrength", "Gust Strength", ValueKind::Number, { 3.f }, 0.f, 30.f, 0.05f, "%.2f",
                        "How much stronger gusts make it, on top of Strength." },
                    { "gustSize", "Gust Size", ValueKind::Number, { 12.f }, 0.5f, 500.f, 0.1f, "%.1f m",
                        "How big a gust is: the patches you see travelling across a field of grass." },
                    { "gustSpeed", "Gust Speed", ValueKind::Number, { 6.f }, 0.f, 100.f, 0.1f, "%.1f m/s",
                        "How fast gusts travel along the wind." },
                    { "turbulence", "Turbulence", ValueKind::Number, { 0.3f }, 0.f, 1.f, 0.01f, "%.2f",
                        "Quick, small changes of strength and direction on top of the gusts (0: smooth)." },
                    { "swayDistance", "Sway Distance", ValueKind::Number, { 60.f }, 0.f, 2000.f, 1.f, "%.0f m",
                        "How far from the camera grass, trees and other leaning things sway. Past it they stand still, "
                        "fading out over the last fifth, which saves frame time (Stats: Lean): far away the sway is "
                        "smaller than a pixel. 0: everywhere." },
                },
                &SetWind,
                [](flecs::entity entity) { entity.remove<Wind>(); },
                [](flecs::entity entity) { return entity.owns<Wind>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueType& WaterType();

        void SetWater(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = WaterType();
            Water water;
            water.enabled = ToggleField(type, fields, "enabled");
            water.mode = Water::Mode(ChoiceField(type, fields, "mode"));
            water.shader = ShaderField(fields, "shader");
            water.settings = ShaderSettings(fields);
            water.width = NumberField(type, fields, "width");
            water.length = NumberField(type, fields, "length");
            water.underwaterBounces = uint32_t(ChoiceField(type, fields, "underwaterBounces"));   // (index 0: Global)
            water.present = present;
            entity.set<Water>(water);
        }

        const ValueType& WaterType()
        {
            // As Unity HDRP's Water Surface, in fewer settings (2026-10-16).
            static const ValueType type = [] {
            ValueType made = {
                "Water",
                "Water",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the water on or off." },
                    { "mode", "Mode", ValueKind::Choice, { 1.f }, 0.f, 0.f, 0.f, "",   // (Ocean by default: 2026-10-17)
                        "Plane: a patch of water Width by Length metres around this entity (ponds, pools, a lake), turned "
                        "and scaled with it; as many as you like. Ocean: water to the horizon around the camera, level at "
                        "this entity's height (one per scene; the default). The engine makes the water's tiles itself.",
                        "Plane|Ocean" },
                    { "width", "Width", ValueKind::Number, { 20.f }, 0.1f, 100000.f, 0.1f, "%.1f m",
                        "Plane: how wide the water is along this entity's X, in metres, times its X scale. The tiles are "
                        "made again to fit, so the waves never stretch." },
                    { "length", "Length", ValueKind::Number, { 20.f }, 0.1f, 100000.f, 0.1f, "%.1f m",
                        "Plane: how long the water is along this entity's Z, in metres, times its Z scale." },
                    { "underwaterBounces", "Underwater Bounces", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "How many times light bounces on its way from what you see through the water (the seabed, "
                        "rocks under it): fewer is faster and darker in the bounce light under water, where the water "
                        "dims it anyway. Global follows Edit > Graphics Settings > Bounces; a number is never more than that "
                        "(higher ones are greyed out). With several Waters, the lowest set counts. Also counts for "
                        "what's seen through solid glass.",
                        "Global|1|2|3|4" },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What the water looks like: Water (waves simulated from a swell and the wind; new Waters start on it), Water Simple "
                        "(a few waves set by hand), or a copy of either of your own. Its settings show "
                        "below and belong to this Water (decision 0006); switching shader keeps them.",
                        "Water" },
                },
                &SetWater,
                [](flecs::entity entity) { entity.remove<Water>(); },
                [](flecs::entity entity) { return entity.owns<Water>(); },
            };
            // A new Water starts on the Water shader (2026-10-21); one saved with no shader is
            // still Water Simple, as it always was. (kWaterRealisticShader: the scene library
            // doesn't see the shaders'; a test holds them equal.)
            for (ValueField& field : made.fields)
            {
                if (std::strcmp(field.name, "shader") == 0)
                    field.makeDefault = [] { return Json::Value(kNewWaterShader); };
                if (std::strcmp(field.name, "underwaterBounces") == 0)
                    field.upToGlobalBounces = true;
            }
            return made;
            }();
            return type;
        }
    }

    namespace
    {
        const ValueType& ParticleEmitterType();

        void SetParticleEmitter(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = ParticleEmitterType();
            ParticleEmitter emitter;
            emitter.enabled = ToggleField(type, fields, "enabled");
            emitter.shader = ShaderField(fields, "shader");
            emitter.settings = ShaderSettings(fields);
            emitter.rate = NumberField(type, fields, "rate");
            emitter.burst = uint32_t(std::max(WholeField(type, fields, "burst"), 0));
            emitter.burstEvery = NumberField(type, fields, "burstEvery");
            emitter.burstAtStart = ToggleField(type, fields, "burstAtStart");
            emitter.lifetime = NumberField(type, fields, "lifetime");
            emitter.lifetimeVariety = NumberField(type, fields, "lifetimeVariety");
            emitter.radius = NumberField(type, fields, "radius");
            emitter.speed = NumberField(type, fields, "speed");
            emitter.speedVariety = NumberField(type, fields, "speedVariety");
            emitter.spread = NumberField(type, fields, "spread");
            emitter.gravity = NumberField(type, fields, "gravity");
            emitter.drag = NumberField(type, fields, "drag");
            emitter.wind = NumberField(type, fields, "wind");
            emitter.turbulence = NumberField(type, fields, "turbulence");
            emitter.moveWithEmitter = NumberField(type, fields, "moveWithEmitter");
            emitter.maxDistance = NumberField(type, fields, "maxDistance");
            emitter.lights = ParticleEmitter::Lights(ChoiceField(type, fields, "lights"));
            emitter.lightStrength = NumberField(type, fields, "lightStrength");
            emitter.maxLights = uint32_t(WholeField(type, fields, "maxLights"));
            emitter.prefab = MaterialField(fields, "prefab");
            emitter.present = present;
            entity.set<ParticleEmitter>(emitter);
        }

        const ValueType& ParticleEmitterType()
        {
            // Particles P1 (docs/plans/particles.md): how many and how they move here; how they look
            // in the Shader's settings below.
            static const ValueType type = {
                "ParticleEmitter",
                "Particle Emitter",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Switch the emitter on or off (off: its particles are gone, and it costs nothing)." },
                    { "rate", "Rate", ValueKind::Number, { 40.f }, 0.f, 10000.f, 0.5f, "%.1f a second",
                        "How many particles it gives off a second. With Lifetime it sets how many are alive at once "
                        "(Rate times Lifetime), which is what they cost." },
                    { "burst", "Burst", ValueKind::Whole, { 0.f }, 0.f, 10000.f, 0.25f, "%d",
                        "How many it gives off at once when it starts (an explosion's debris, a puff of dust), on top of "
                        "Rate; and again every Burst Every seconds if that's above 0. 0: no bursts. For a burst alone, "
                        "set Rate to 0." },
                    { "burstEvery", "Burst Every", ValueKind::Number, { 0.f }, 0.f, 600.f, 0.01f, "%.2f s",
                        "Seconds between bursts: 0 only one, when the emitter starts (switched on, or the scene "
                        "starts playing, or the camera comes within Max Distance); 2 a burst every two seconds." },
                    { "burstAtStart", "Burst At Start", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "On: a burst when the emitter starts (then every Burst Every seconds, if above 0). Off: none "
                        "when it starts, only every Burst Every seconds after (if above 0), and when game code asks "
                        "(Burst()): Burst is then the size of game code's burst, and the room kept for it (an "
                        "explosion fired by code: Rate 0, Burst 40, Burst At Start off)." },
                    { "lifetime", "Lifetime", ValueKind::Number, { 1.f }, 0.02f, 60.f, 0.01f, "%.2f s",
                        "How long each particle lives, in seconds. Its shader's looks over its life (colour, size, "
                        "fading) are spread over this." },
                    { "lifetimeVariety", "Lifetime Variety", ValueKind::Number, { 0.3f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much lifetimes differ: 0 all live the whole Lifetime; 0.5 some die at half of it." },
                    { "radius", "Radius", ValueKind::Number, { 0.1f }, 0.f, 100.f, 0.005f, "%.3f m",
                        "They start anywhere within this distance of the object's position (0: all from its centre)." },
                    { "speed", "Speed", ValueKind::Number, { 1.f }, 0.f, 1000.f, 0.01f, "%.2f m/s",
                        "How fast they leave, in metres a second, along the object's up axis (its green arrow), within "
                        "Spread of it." },
                    { "speedVariety", "Speed Variety", ValueKind::Number, { 0.3f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much starting speeds differ: 0 all at Speed; 1 anywhere from standing still to Speed." },
                    { "spread", "Spread", ValueKind::Number, { 20.f }, 0.f, 180.f, 0.25f, "%.1f deg",
                        "How far from the up axis they may leave, in degrees: 0 a thin jet straight up, 90 a "
                        "half-sphere, 180 every way." },
                    { "gravity", "Gravity", ValueKind::Number, { 0.f }, -10.f, 10.f, 0.01f, "%.2f",
                        "How strongly they fall: 1 as a stone does, 0 they float on, negative they rise (flames, hot "
                        "air). Sparks: about 0.3 with some Drag." },
                    { "drag", "Drag", ValueKind::Number, { 0.f }, 0.f, 50.f, 0.01f, "%.2f",
                        "How quickly the air slows them: 0 never, 1 they lose most of their speed in about a second." },
                    { "wind", "Wind", ValueKind::Number, { 0.f }, 0.f, 10.f, 0.01f, "%.2f",
                        "How quickly the scene's Wind carries them along: 0 not at all, 1 they take on the wind's "
                        "speed in about a second (gusts included)." },
                    { "turbulence", "Turbulence", ValueKind::Number, { 0.f }, 0.f, 100.f, 0.05f, "%.2f",
                        "How much they wander off their paths, as if pushed about by swirling air: 0 smooth paths; "
                        "flames and sparks look livelier with 1 to 5." },
                    { "moveWithEmitter", "Move With Emitter", ValueKind::Number, { 0.f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much the living particles move along when the emitter moves. 0: they stay where they were born, "
                        "so a moving emitter leaves a trail (sparks, smoke, dust behind a runner). 1: they keep their place "
                        "beside it (a carried torch's flame). Between: they lag a little, as a flame bends back when it's "
                        "carried at a run (0.8). Its turning isn't followed, only its moving." },
                    { "maxDistance", "Max Distance", ValueKind::Number, { 100.f }, 1.f, 100000.f, 0.5f, "%.0f m",
                        "Beyond this distance from the camera the emitter is neither simulated nor drawn (it costs "
                        "nothing); it fades out over the last fifth of it. Keep it short for small effects." },
                    { "lights", "Lights", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Whether its glow lights the scene (the ground round a fire, the walls, the fog), with shadows. "
                        "None: it only glows. One for the Emitter: one light at the middle of the glowing particles, as "
                        "bright as all of them and flickering as they do; steady, so the cheapest and least noisy. One per "
                        "Particle: each glowing particle its own light (up to Max Lights), the truest flicker and "
                        "shadows, but busier for the denoiser: compare the two by eye.",
                        "None|One for the Emitter|One per Particle" },
                    { "lightStrength", "Light Strength", ValueKind::Number, { 1.f }, 0.f, 100.f, 0.01f, "%.2f",
                        "How brightly its lights light the scene: 1 as bright as the particles look (their Brightness and "
                        "size), more or less to taste.",
                        "", "lights=One for the Emitter|One per Particle" },
                    { "maxLights", "Max Lights", ValueKind::Whole, { 32.f }, 1.f, 1024.f, 0.25f, "%d",
                        "One per Particle: the most lights it adds; with more particles alive, the lights are spread over "
                        "them and the rest's light shared among them. Each light costs a little in every lighting pass.",
                        "", "lights=One per Particle" },
                    { "prefab", "Prefab", ValueKind::Prefab, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Solid shaders only (Particles Solid and other `solid` ones: debris, pebbles, leaves): what each "
                        "particle is, a copy of this prefab's first mesh with its materials, in the scene for real (lit, "
                        "shadowed, in mirrors). Up to 512 alive at once per emitter; each costs about what a small object "
                        "does. Empty: none given off." },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "How each particle looks: Particles Sharp (small glowing sprites: sparks, flames, embers, "
                        "magic), Particles Soft (smoke), Particles Solid (meshes: debris, pebbles), or a particles shader of your own (one with `model Particles`). Its settings show "
                        "below and belong to this emitter (decision 0006); switching shader keeps them.",
                        "Particles" },
                },
                &SetParticleEmitter,
                [](flecs::entity entity) { entity.remove<ParticleEmitter>(); },
                [](flecs::entity entity) { return entity.owns<ParticleEmitter>(); },
            };
            return type;
        }
    }

    namespace
    {
        const ValueType& TerrainType();
        const ValueType& DecalType();

        void SetDecal(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = DecalType();
            Decal decal;
            decal.material = MaterialField(fields, "material");
            decal.size = ColourField(type, fields, "size");
            decal.opacity = NumberField(type, fields, "opacity");
            decal.angleFade = NumberField(type, fields, "angleFade");
            decal.priority = int(std::lround(NumberField(type, fields, "priority")));
            decal.present = present;
            entity.set<Decal>(decal);
        }

        const ValueType& DecalType()
        {
            static const ValueType type = {
                "Decal",
                "Decal",
                {
                    { "material", "Material", ValueKind::Material, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What it puts on the surfaces inside its box: a material on a Decal shader (the library's "
                        "Decal, or one of your own). None: nothing is drawn." },
                    { "size", "Size", ValueKind::Vector, { 1.f, 1.f, 0.5f }, 0.f, 0.f, 0.01f, "%.3f",
                        "The box, in metres along the object's own directions (scaled with the object): its width, "
                        "its height, and its depth: how far it reaches, in front of and behind the object, along the "
                        "way it faces. Surfaces inside the box take the decal; keep the depth small so it doesn't "
                        "reach things behind a wall." },
                    { "opacity", "Opacity", ValueKind::Number, { 1.f }, 0.f, 1.f, 0.01f, "%.2f",
                        "How strongly it shows, over the material's own: 0 not at all, 1 fully." },
                    { "angleFade", "Angle Fade", ValueKind::Number, { 75.f }, 0.f, 90.f, 1.f, "%.0f deg",
                        "Surfaces turned further than this from facing the decal take none of it, fading out a little "
                        "before: it keeps a decal on a wall's face from smearing down the side of the wall's end. 90: "
                        "every surface in the box takes it, whichever way it faces." },
                    { "priority", "Priority", ValueKind::Number, { 0.f }, -100.f, 100.f, 1.f, "%.0f",
                        "Where decals overlap, the one with the higher Priority is on top. The same Priority: the one "
                        "later in the scene. At most 8 are drawn over one point: the ones on top." },
                },
                &SetDecal,
                [](flecs::entity entity) { entity.remove<Decal>(); },
                [](flecs::entity entity) { return entity.owns<Decal>(); },
            };
            return type;
        }

        const ValueType& VolumeType();

        void SetVolume(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = VolumeType();
            Volume volume;
            volume.enabled = ToggleField(type, fields, "enabled");
            volume.shader = ShaderField(fields, "shader");
            volume.settings = ShaderSettings(fields);
            volume.color = ColourField(type, fields, "color");
            volume.density = NumberField(type, fields, "density");
            volume.edgeFade = NumberField(type, fields, "edgeFade");
            static constexpr uint32_t kDetails[] = { 48, 96, 128 };
            volume.detail = kDetails[std::clamp(ChoiceField(type, fields, "detail"), 0, 2)];
            volume.maxDistance = NumberField(type, fields, "maxDistance");
            volume.lightsScene = ToggleField(type, fields, "lightsScene");
            volume.present = present;
            entity.set<Volume>(volume);
        }

        const ValueType& CameraPathType();
        const ValueType& CameraKeyType();

        void SetCameraPath(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = CameraPathType();
            static constexpr uint32_t kSizes[][2] = { { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 }, { 1080, 1920 } };
            static constexpr uint32_t kRates[] = { 24, 30, 60 };
            static constexpr uint32_t kSamples[] = { 64, 256, 1024, 4096 };
            const int size = std::clamp(ChoiceField(type, fields, "size"), 0, 4);
            CameraPath path;
            path.width = kSizes[size][0];
            path.height = kSizes[size][1];
            path.frameRate = kRates[std::clamp(ChoiceField(type, fields, "frameRate"), 0, 2)];
            path.movie = ChoiceField(type, fields, "saveAs") == 0;
            if (ChoiceField(type, fields, "quality") == 1)
                path.finalSamples = kSamples[std::clamp(ChoiceField(type, fields, "samples"), 0, 3)];
            path.easeEnds = ToggleField(type, fields, "easeEnds");
            path.present = present;
            entity.set<CameraPath>(path);
        }

        void SetCameraKey(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = CameraKeyType();
            CameraKey key;
            key.seconds = NumberField(type, fields, "seconds");
            key.fieldOfView = NumberField(type, fields, "fieldOfView");
            key.present = present;
            entity.set<CameraKey>(key);
        }

        const ValueType& CameraPathType()
        {
            static const ValueType type = {
                "CameraPath",
                "Camera Path",
                {
                    { "size", "Size", ValueKind::Choice, { 1.f }, 0.f, 0.f, 0.f, "",
                        "How big the film is, in pixels. Bigger takes longer and more video memory: 3840 x 2160 may not fit a card with "
                        "8 GB. The last one is upright, for phones.",
                        "1280 x 720|1920 x 1080|2560 x 1440|3840 x 2160|1080 x 1920" },
                    { "frameRate", "Frame Rate", ValueKind::Choice, { 1.f }, 0.f, 0.f, 0.f, "",
                        "Pictures a second in the film. 24 looks like cinema, 60 like a game. However slowly they're made, it plays at this.",
                        "24|30|60" },
                    { "saveAs", "Save As", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Video: one MP4 file, made with the system's own encoder (Windows and Mac). Pictures: a folder of numbered PNGs, "
                        "without any loss, for a video editor; on Linux it's always these.",
                        "Video|Pictures" },
                    { "quality", "Quality", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "As Played: the picture a game shows, denoised. Final: each moment is held still while the Reference Path Tracer adds up "
                        "Samples, with no denoiser, so hair, leaves and reflections come out as they are. Far slower: from seconds to minutes a "
                        "picture. It has no depth of field, heat haze or surf spray.",
                        "As Played|Final" },
                    { "samples", "Samples", ValueKind::Choice, { 1.f }, 0.f, 0.f, 0.f, "",
                        "Final's light samples for each pixel. Four times as many halve the grain and take four times as long. 64 to try a move, "
                        "256 for daylight, more for rooms lit through a window, mist and glass.",
                        "64|256|1024|4096" },
                    { "easeEnds", "Ease Ends", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "The camera starts and stops gently. Off: it's already moving at the first key and still moving at the last." },
                },
                &SetCameraPath,
                [](flecs::entity entity) { entity.remove<CameraPath>(); },
                [](flecs::entity entity) { return entity.owns<CameraPath>(); },
            };
            return type;
        }

        const ValueType& CameraKeyType()
        {
            static const ValueType type = {
                "CameraKey",
                "Camera Key",
                {
                    { "seconds", "Time", ValueKind::Number, { 0.f }, 0.f, 3600.f, 0.02f, "%.2f s",
                        "When the camera is here, in seconds from the start of the film. Two keys in the same place hold it still between them." },
                    { "fieldOfView", "Field of View", ValueKind::Number, { 50.f }, 5.f, 150.f, 0.1f, "%.1f deg",
                        "How wide it sees, from the top of the picture to the bottom: small is a long lens, large a wide one. Different from "
                        "key to key, it zooms." },
                },
                &SetCameraKey,
                [](flecs::entity entity) { entity.remove<CameraKey>(); },
                [](flecs::entity entity) { return entity.owns<CameraKey>(); },
            };
            return type;
        }

        const ValueType& VolumeType()
        {
            static const ValueType type = {
                "Volume",
                "Volume",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the volume on or off." },
                    { "color", "Color", ValueKind::Colour, { 0.8f, 0.8f, 0.8f }, 0.f, 1.f, 0.f, "",
                        "How much of each color of light it scatters: near white for mist and steam, dark grey for smoke." },
                    { "density", "Density", ValueKind::Number, { 0.5f }, 0.f, 100.f, 0.005f, "%.3f /m",
                        "How thick it is, per metre: at 0.5 you see about 2 m into it, at 0.1 about 10 m." },
                    { "edgeFade", "Edge Fade", ValueKind::Number, { 0.5f }, 0.f, 100.f, 0.01f, "%.2f m",
                        "How far in from each side of the box it thins away to nothing, in metres, so the box itself doesn't show. "
                        "The inner box drawn in the Scene view is where it's at full strength. 0: it ends at the sides." },
                    { "detail", "Detail", ValueKind::Choice, { 1.f }, 0.f, 0.f, 0.f, "",
                        "How fine it is: cells along the box's longest side. Low: 48; Medium: 96; High: 128. Finer takes more frame "
                        "time to fill and to draw, and more video memory: a cube takes about 1, 7 and 17 MB, twice that if its "
                        "shader glows. A big box has big cells: at Medium, a 20 m one's are 20 cm.",
                        "Low|Medium|High" },
                    { "maxDistance", "Max Distance", ValueKind::Number, { 100.f }, 1.f, 1000.f, 0.5f, "%.0f m",
                        "Further than this from the camera it isn't there, and costs nothing; it fades out over the last part of the way." },
                    { "lightsScene", "Lights the Scene", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Whether its glow, if its shader gives it one, lights what's round it, with shadows. Off: it's only seen. "
                        "(The Reference renderer always lights with it.)" },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What fills the box. None: even mist. Mist, the engine's: drifting patches with clearer air between. Or a "
                        "shader file of the project's with `model Volume` (the shader guide, \"Volume shaders\"), which says how thick "
                        "it is at each point, its color and its glow. Its settings show below and belong to this component; code "
                        "changes them while playing (SetShaderValue). A glow lights what's round it (Lights the Scene).",
                        "Volume" },
                },
                &SetVolume,
                [](flecs::entity entity) { entity.remove<Volume>(); },
                [](flecs::entity entity) { return entity.owns<Volume>(); },
            };
            return type;
        }

        const ValueType& SavedType()
        {
            static const ValueType type = {
                "Saved",
                "Saved",
                {
                    { "position", "Position", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "A save keeps where it stands, its turn and its size (the player, a pushed crate). Off: it's "
                        "where the scene has it when a save loads (a door that only opens and closes)." },
                    { "rememberWhenLeft", "Remember When Left", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Leaving the scene and coming back finds it as it was left (and a save keeps it). Off: as the "
                        "scene has it on every visit: an enemy that comes back, destroyed or not." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& type = SavedType();
                    Saved saved;
                    saved.position = ToggleField(type, fields, "position");
                    saved.rememberWhenLeft = ToggleField(type, fields, "rememberWhenLeft");
                    saved.present = present;
                    entity.set<Saved>(saved);
                },
                [](flecs::entity entity) { entity.remove<Saved>(); },
                [](flecs::entity entity) { return entity.owns<Saved>(); },
            };
            return type;
        }

        const ValueType& MaterialPreviewType()
        {
            static const ValueType type = {
                "MaterialPreview",
                "Material Preview",
                {},
                [](flecs::entity entity, const Json::Value&, bool present) { entity.set<MaterialPreview>({ present }); },
                [](flecs::entity entity) { entity.remove<MaterialPreview>(); },
                [](flecs::entity entity) { return entity.owns<MaterialPreview>(); },
            };
            return type;
        }

        const ValueType& ColliderType();
        const ValueType& RigidbodyType();
        const ValueType& CharacterType();
        const ValueType& NavAgentValueType();
        const ValueType& CameraType();
        const ValueType& AnimatorType();
        const ValueType& SocketType();
        const ValueType& BlendShapesType();

        void SetAnimator(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = AnimatorType();
            Animator animator;
            animator.enabled = ToggleField(type, fields, "enabled");
            animator.clip = TextField(fields, "clip");
            animator.speed = NumberField(type, fields, "speed");
            animator.loop = ToggleField(type, fields, "loop");
            animator.mode = Animator::Mode(ChoiceField(type, fields, "mode"));
            animator.animateInEditor = ToggleField(type, fields, "animateInEditor");
            animator.moment = NumberField(type, fields, "moment");
            animator.rootMotion = Animator::RootMotion(ChoiceField(type, fields, "rootMotion"));
            animator.present = present;
            entity.set<Animator>(animator);
        }

        void SetCharacter(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = CharacterType();
            Character character;
            character.height = NumberField(type, fields, "height");
            character.radius = NumberField(type, fields, "radius");
            character.stepHeight = NumberField(type, fields, "stepHeight");
            character.maxSlope = NumberField(type, fields, "maxSlope");
            character.pushStrength = NumberField(type, fields, "pushStrength");
            character.present = present;
            entity.set<Character>(character);
        }

        void SetNavAgent(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = NavAgentValueType();
            NavAgent agent;
            agent.agentType = TextField(fields, "agentType");
            agent.speed = NumberField(type, fields, "speed");
            agent.acceleration = NumberField(type, fields, "acceleration");
            agent.stoppingDistance = NumberField(type, fields, "stoppingDistance");
            agent.turnSharpness = NumberField(type, fields, "turnSharpness");
            agent.avoidOthers = ToggleField(type, fields, "avoidOthers");
            agent.driveCharacter = ToggleField(type, fields, "driveCharacter");
            agent.present = present;
            entity.set<NavAgent>(agent);
        }

        void SetCamera(flecs::entity entity, const Json::Value& fields, bool present)
        {
            GameCamera camera;
            camera.fieldOfView = NumberField(CameraType(), fields, "fieldOfView");
            camera.present = present;
            entity.set<GameCamera>(camera);
        }

        void SetCollider(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = ColliderType();
            Collider collider;
            collider.shape = Collider::Shape(ChoiceField(type, fields, "shape"));
            collider.mesh = MaterialField(fields, "mesh");   // (any asset's GUID)
            collider.size = ColourField(type, fields, "size");
            collider.radius = NumberField(type, fields, "radius");
            collider.height = NumberField(type, fields, "height");
            collider.offset = ColourField(type, fields, "offset");
            collider.trigger = ToggleField(type, fields, "trigger");
            collider.present = present;
            entity.set<Collider>(collider);
        }

        void SetRigidbody(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = RigidbodyType();
            Rigidbody body;
            body.motion = Rigidbody::Motion(ChoiceField(type, fields, "motion"));
            body.mass = NumberField(type, fields, "mass");
            body.friction = NumberField(type, fields, "friction");
            body.bounciness = NumberField(type, fields, "bounciness");
            body.damping = NumberField(type, fields, "damping");
            body.present = present;
            entity.set<Rigidbody>(body);
        }

        const ValueType& ColliderType()
        {
            static const ValueType type = {
                "Collider",
                "Collider",
                {
                    { "shape", "Shape", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The shape it collides with. Alone, a Collider is fixed in place (a wall, the floor); add a "
                        "Rigidbody to make it move. Box, Sphere and Capsule are cheap. Mesh: the object's own Static Mesh "
                        "(or the Collision Mesh, if it has one), exactly (walls, buildings, arches); on a moving Rigidbody, its "
                        "outer hull instead (no hollows). Convex: that mesh's outer hull always, as if shrink-wrapped (rocks, "
                        "barrels, columns): cheaper than Mesh, and walks over smoothly. Used while playing.",
                        "Box|Sphere|Capsule|Mesh|Convex" },
                    { "mesh", "Collision Mesh", ValueKind::Mesh, { 0.f }, 0.f, 0.f, 0.f, "",
                        "A simpler mesh to collide with instead of the Static Mesh (a low-poly version of a detailed rock "
                        "or building): quicker to make and to collide with. It sits where the Static Mesh does, scaled "
                        "with the object. None: the Static Mesh itself.",
                        "", "shape=Mesh|Convex" },
                    { "size", "Size", ValueKind::Vector, { 1.f, 1.f, 1.f }, 0.f, 0.f, 0.01f, "%.3f",
                        "The box's width, height and depth in metres, along the object's own directions (scaled with "
                        "the object).",
                        "", "shape=Box" },
                    { "radius", "Radius", ValueKind::Number, { 0.5f }, 0.001f, 1000.f, 0.01f, "%.3f m",
                        "The sphere's or capsule's radius (scaled with the object).", "", "shape=Sphere|Capsule" },
                    { "height", "Height", ValueKind::Number, { 2.f }, 0.001f, 1000.f, 0.01f, "%.3f m",
                        "The capsule's height end to end, along the object's own up (scaled with the object). A capsule "
                        "no taller than twice its radius is a sphere.",
                        "", "shape=Capsule" },
                    { "offset", "Offset", ValueKind::Vector, { 0.f, 0.f, 0.f }, 0.f, 0.f, 0.01f, "%.3f",
                        "Where the shape's centre is from the object's pivot, in metres along its own directions (a "
                        "crate with its pivot at the bottom: Y half its height)." },
                    { "trigger", "Is Trigger", ValueKind::Toggle, { 0.f }, 0.f, 1.f, 0.f, "",
                        "Things pass through it instead of hitting it: an area that notices what enters it (a pickup's "
                        "reach, a door's sensor; the project's code is told, coming next)." },
                },
                &SetCollider,
                [](flecs::entity entity) { entity.remove<Collider>(); },
                [](flecs::entity entity) { return entity.owns<Collider>(); },
            };
            return type;
        }

        const ValueType& RigidbodyType()
        {
            static const ValueType type = {
                "Rigidbody",
                "Rigidbody",
                {
                    { "motion", "Motion", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Moving: physics moves it (it falls, gets pushed, bounces). Moved By Code: it goes where its "
                        "Transform says (the project's code moves it) and pushes moving things out of the way: a lift, a "
                        "door. Needs a Collider on the same object.",
                        "Moving|Moved By Code" },
                    { "mass", "Mass", ValueKind::Number, { 1.f }, 0.001f, 1000000.f, 0.05f, "%.3f kg",
                        "How heavy it is: a heavier one pushes lighter ones aside more easily.", "", "motion=Moving" },
                    { "friction", "Friction", ValueKind::Number, { 0.5f }, 0.f, 2.f, 0.005f, "%.2f",
                        "How much it grips what it slides on: 0 like ice, 1 like rubber." },
                    { "bounciness", "Bounciness", ValueKind::Number, { 0.f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much it bounces: 0 stops dead, 1 bounces back as high as it fell." },
                    { "damping", "Damping", ValueKind::Number, { 0.05f }, 0.f, 10.f, 0.005f, "%.2f",
                        "How quickly it slows down by itself, as through air or water: 0 never, higher sooner.", "",
                        "motion=Moving" },
                },
                &SetRigidbody,
                [](flecs::entity entity) { entity.remove<Rigidbody>(); },
                [](flecs::entity entity) { return entity.owns<Rigidbody>(); },
            };
            return type;
        }

        const ValueType& NavAgentValueType()
        {
            static const ValueType type = {
                "NavAgent",
                "Nav Agent",
                {
                    { "agentType", "Agent Type", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Which of the project's agent types it is, by name (View > Navigation, Agent Types): the size it "
                        "walks as. Empty: the first. The project's code tells it where to go (SetDestination); it only "
                        "walks while playing, with View > Navigation > Use Navigation on." },
                    { "speed", "Speed", ValueKind::Number, { 3.5f }, 0.f, 100.f, 0.05f, "%.2f m/s", "How fast it walks at most." },
                    { "acceleration", "Acceleration", ValueKind::Number, { 8.f }, 0.1f, 1000.f, 0.1f, "%.1f m/s\xC2\xB2",
                        "How quickly it gets up to speed, slows and changes direction. Low: it drifts wide round corners." },
                    { "stoppingDistance", "Stopping Distance", ValueKind::Number, { 0.5f }, 0.05f, 100.f, 0.01f, "%.2f m",
                        "How near its destination counts as there: it stops and reports Arrived. Larger for something "
                        "that should stop short (an archer, a talker)." },
                    { "turnSharpness", "Turn Sharpness", ValueKind::Number, { 10.f }, 0.f, 100.f, 0.1f, "%.1f",
                        "How quickly it turns to face the way it's walking (10: half of any turn in about 0.07 s). "
                        "0: it doesn't turn its object; the project's code can." },
                    { "avoidOthers", "Avoid Others", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Steers round the other Nav Agents, and round Rigidbodies and Characters standing in its way (a "
                        "crate, the player), so a group doesn't pile into one spot. Off: it walks its path as if alone." },
                    { "driveCharacter", "Drive Character", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "On: it moves the object itself, through its Character when it has one (falling, steps and walls "
                        "as any Character), else by placing it on the ground. Off: it only works out the way, and the "
                        "project's code reads DesiredVelocity and moves the object its own way." },
                },
                &SetNavAgent,
                [](flecs::entity entity) { entity.remove<NavAgent>(); },
                [](flecs::entity entity) { return entity.owns<NavAgent>(); },
            };
            return type;
        }

        const ValueType& CharacterType()
        {
            static const ValueType type = {
                "Character",
                "Character",
                {
                    { "height", "Height", ValueKind::Number, { 1.8f }, 0.1f, 20.f, 0.01f, "%.2f m",
                        "How tall it is, from its feet (the object's pivot) to the top of its head. The project's code "
                        "moves it (Move); it keeps to the ground, walks up steps and slopes, and slides along walls." },
                    { "radius", "Radius", ValueKind::Number, { 0.3f }, 0.05f, 5.f, 0.01f, "%.2f m",
                        "How wide it is: the radius of its capsule. It fits through gaps wider than twice this." },
                    { "stepHeight", "Step Height", ValueKind::Number, { 0.3f }, 0.f, 2.f, 0.01f, "%.2f m",
                        "The highest step or kerb it walks up without jumping; also how far down it follows the ground "
                        "(walking down stairs and slopes instead of floating off them)." },
                    { "maxSlope", "Max Slope", ValueKind::Number, { 45.f }, 0.f, 89.f, 0.5f, "%.1f deg",
                        "The steepest ground it walks up, in degrees; steeper, it slides back down." },
                    { "pushStrength", "Push Strength", ValueKind::Number, { 100.f }, 0.f, 100000.f, 1.f, "%.0f N",
                        "How hard it pushes Rigidbodies it walks into, in newtons at most: a crate slides, a heavy one "
                        "barely moves." },
                },
                &SetCharacter,
                [](flecs::entity entity) { entity.remove<Character>(); },
                [](flecs::entity entity) { return entity.owns<Character>(); },
            };
            return type;
        }

        const ValueType& CameraType()
        {
            static const ValueType type = {
                "Camera",
                "Camera",
                {
                    { "fieldOfView", "Field Of View", ValueKind::Number, { 60.f }, 5.f, 150.f, 0.1f, "%.1f deg",
                        "How much it sees, top to bottom, in degrees. While playing, the game looks through the "
                        "switched-on Camera, from this object along its forward (its +Z); put it on the player's head, "
                        "or on an object that follows them. Without one, play keeps the editor's view." },
                },
                &SetCamera,
                [](flecs::entity entity) { entity.remove<GameCamera>(); },
                [](flecs::entity entity) { return entity.owns<GameCamera>(); },
            };
            return type;
        }

        const ValueType& AnimatorType()
        {
            static const ValueType type = {
                "Animator",
                "Animator",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch it on or off. Off: its meshes stand in their rest pose." },
                    { "clip", "Clip", ValueKind::Clip, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The animation to play, on the skinned meshes of this object and of everything under it. A clip "
                        "from any mesh file (the character's own, or a file of animations only) plays on any skeleton whose "
                        "bones have the same names, and on any other humanoid through its body parts (its file's Inspector, "
                        "Humanoid); bones the clip doesn't move keep their rest pose. Drop a file of animations here to take "
                        "its first clip." },
                    { "speed", "Speed", ValueKind::Number, { 1.f }, -10.f, 10.f, 0.01f, "%.2f",
                        "How fast it plays: 1 as made, 0.5 half speed, 2 twice as fast; below 0, backwards." },
                    { "loop", "Loop", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Start again from the beginning when it ends. Off: it stops on its last frame." },
                    { "mode", "Mode", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Play Clip: plays the clip (in Play from its start; game code can change what plays). Hold Pose: "
                        "holds the clip at Moment, in the editor and in Play, so a character can be placed in a pose "
                        "(sitting on a chair, leaning on a wall) and stays in it until game code says otherwise. A skinned "
                        "mesh whose Static Mesh isn't Animated is bent into the held pose once and shared by every "
                        "placement: a still figure that costs nothing each frame.",
                        "Play Clip|Hold Pose" },
                    { "animateInEditor", "Animate in Editor", ValueKind::Toggle, { 0.f }, 0.f, 1.f, 0.f, "",
                        "Play the clip while you edit too (idle characters stay alive while you set the scene). Off: the rest "
                        "pose until Play.",
                        "", "mode=Play Clip" },
                    { "moment", "Moment", ValueKind::Number, { 0.f }, 0.f, 3600.f, 0.01f, "%.2f s",
                        "How far into the clip to hold, in seconds (the mesh Inspector lists each clip's length). Past the "
                        "end, a looping clip goes round again; one that doesn't loop holds its last frame.",
                        "", "mode=Hold Pose" },
                    { "rootMotion", "Root Motion", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The clip's own travel along the ground and turning (a vault, a roll, a lunge, a walk made moving "
                        "forward). Off: it plays as made, the character springing back where it started each time round. "
                        "Move the Object: the travel is taken out of the pose and moves this object instead, through its "
                        "Character when it or an object above it has one (walls and slopes still stop it). Report Only: "
                        "taken out of the pose, moving nothing: game code reads it (the Animator's RootMotion) and moves "
                        "the character itself. In the editor the clip plays in place.",
                        "Off|Move the Object|Report Only", "mode=Play Clip" },
                },
                &SetAnimator,
                [](flecs::entity entity) { entity.remove<Animator>(); },
                [](flecs::entity entity) { return entity.owns<Animator>(); },
            };
            return type;
        }

        const ValueType& BlendShapesType()
        {
            static const ValueType type = {
                "BlendShapes",
                "Blend Shapes",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Switch these weights on or off. Off: the face moves only by the Animator's clip. Below, each blend "
                        "shape of the mesh on this object (or the first below it that has any): 0 not at all, 1 fully. What "
                        "the clip does is added to it." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    BlendShapes shapes;
                    shapes.enabled = ToggleField(BlendShapesType(), fields, "enabled");
                    const size_t prefix = std::strlen(kShapeFieldPrefix);
                    if (fields.isObject())
                        for (const std::string& name : fields.getMemberNames())
                            if (name.size() > prefix && name.rfind(kShapeFieldPrefix, 0) == 0 && fields[name].isNumeric())
                                if (const float weight = fields[name].asFloat(); std::isfinite(weight) && weight != 0.f)
                                    shapes.weights[name.substr(prefix)] = std::clamp(weight, -1.f, 2.f);
                    shapes.present = present;
                    entity.set<BlendShapes>(shapes);
                },
                [](flecs::entity entity) { entity.remove<BlendShapes>(); },
                [](flecs::entity entity) { return entity.owns<BlendShapes>(); },
            };
            return type;
        }

        const ValueType& SocketType()
        {
            static const ValueType type = {
                "Socket",
                "Socket",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Switch it on or off. Off: the object stays where its Transform puts it, as any child." },
                    { "bone", "Bone", ValueKind::Bone, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The bone this object follows, from the skeleton of the skinned mesh it hangs under (on the object "
                        "above it, or the first below that). Its Transform is then its offset from the bone: move and turn it "
                        "with the gizmo to set the grip. Anything under it (a sword, a torch) follows too, in a held pose and "
                        "while playing." },
                },
                [](flecs::entity entity, const Json::Value& fields, bool present) {
                    const ValueType& t = SocketType();
                    Socket socket;
                    socket.enabled = ToggleField(t, fields, "enabled");
                    socket.bone = TextField(fields, "bone");
                    socket.present = present;
                    entity.set<Socket>(socket);
                },
                [](flecs::entity entity) { entity.remove<Socket>(); },
                [](flecs::entity entity) { return entity.owns<Socket>(); },
            };
            return type;
        }

        int ResolutionField(const ValueType& type, const Json::Value& fields, const char* name)
        {
            const ValueField* field = FindValueField(type, name);
            const std::vector<std::string> names = field ? ChoiceNames(*field) : std::vector<std::string>();
            const int index = ChoiceField(type, fields, name);
            return index >= 0 && size_t(index) < names.size() ? std::atoi(names[size_t(index)].c_str()) : 513;
        }

        void SetTerrain(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& type = TerrainType();
            Terrain terrain;
            terrain.enabled = ToggleField(type, fields, "enabled");
            terrain.width = NumberField(type, fields, "width");
            terrain.length = NumberField(type, fields, "length");
            terrain.height = NumberField(type, fields, "height");
            terrain.heightResolution = ResolutionField(type, fields, "heightResolution");
            terrain.splatResolution = ResolutionField(type, fields, "splatResolution");
            terrain.detailResolution = ResolutionField(type, fields, "detailResolution");
            terrain.heightSteps = ListField(type, fields, "heightSteps");
            terrain.layers = ListField(type, fields, "layers");
            terrain.detailDistance = NumberField(type, fields, "detailDistance");
            terrain.grassThinFrom = NumberField(type, fields, "grassThinFrom");
            terrain.grassMaxWiden = NumberField(type, fields, "grassMaxWiden");
            terrain.grass = ListField(type, fields, "grass");
            terrain.trees = ListField(type, fields, "trees");
            terrain.shader = ShaderField(fields, "shader");
            terrain.settings = ShaderSettings(fields);
            terrain.data = TextField(fields, "data");
            terrain.present = present;
            entity.set<Terrain>(terrain);
        }

        // A height step (decision 0007): T1 an imported heightmap; T3 noise and terraces. One
        // list of fields for every type, each shown only for the types it belongs to.
        const std::vector<ValueField>& HeightStepFields()
        {
            static const std::vector<ValueField> fields = {
                { "type", "Type", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Heightmap: an image's grey levels as heights, white the highest (16-bit PNG or RAW from Gaea, World "
                    "Machine or another terrain tool). Noise: hills or mountains made from a seed. Terraces: the height "
                    "so far cut into steps.",
                    "Heightmap|Noise|Terraces" },
                { "blend", "Blend", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "How this step meets the steps above it in the list (the height so far). Add raises it; Subtract "
                    "lowers it (carving valleys); Max keeps the higher of the two (peaks rising out of a plain); Min keeps "
                    "the lower (cutting the tops off).",
                    "Add|Subtract|Max|Min", "type=Heightmap|Noise" },
                { "texture", "Heightmap", ValueKind::Heightmap, { 0.f }, 0.f, 0.f, 0.f, "",
                    "The image: a PNG (8 or 16 bits), TGA or JPG in the project, or a .raw or .r16 file (16-bit, square, "
                    "as terrain tools export). Stretched over the whole terrain, lying as the image does in the Top view (1): "
                    "its top edge along the far side, the way the editor's camera first looks (+Z). Re-exporting it updates "
                    "the terrain.",
                    "", "type=Heightmap" },
                { "style", "Style", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Fractal: rolling hills, detail on detail. Ridged: sharp crests with valleys between (mountain "
                    "ranges). Billow: rounded lumps with creases between (dunes, soft hills).",
                    "Fractal|Ridged|Billow", "type=Noise" },
                { "seed", "Seed", ValueKind::Whole, { 0.f }, 0.f, 99999.f, 0.2f, "%d",
                    "Which ground this noise makes: the same seed always makes the same ground; another seed, other "
                    "ground with the same character.",
                    "", "type=Noise" },
                { "size", "Size", ValueKind::Number, { 400.f }, 1.f, 100000.f, 1.f, "%.0f m",
                    "Metres across the largest hills or mountains. Finer detail is added on top of them (Octaves).",
                    "", "type=Noise" },
                { "octaves", "Octaves", ValueKind::Whole, { 6.f }, 1.f, 12.f, 0.05f, "%d",
                    "How many layers of finer detail, each half the size of the one before (1: smooth blobs; 6 to 8: "
                    "detail down to a few metres). Each costs about the same to make; layers finer than two height "
                    "samples apart are left out (they'd only add speckle).",
                    "", "type=Noise" },
                { "roughness", "Roughness", ValueKind::Number, { 0.5f }, 0.f, 1.f, 0.005f, "%.2f",
                    "How much the finer layers count: low is smooth and rolling, high is rough and rocky.",
                    "", "type=Noise" },
                { "warp", "Warp", ValueKind::Number, { 0.f }, 0.f, 1.f, 0.005f, "%.2f",
                    "Pushes the noise around by noise of its own, so shapes swirl and stretch (folded, eroded-looking "
                    "ground) instead of sitting round. As a share of Size.",
                    "", "type=Noise" },
                { "strength", "Strength", ValueKind::Number, { 1.f }, -4.f, 4.f, 0.005f, "%.3f",
                    "How much of the terrain's Height the heightmap's white reaches (1: all of it; 0.5: half).",
                    "", "type=Heightmap" },
                // (The noise's own, since 2026-11-03: the author, "set ... noise - strength to 0.050 and make that
                // value the new 1.0". Older noise steps' "strength" is read as this, times 20: MendList.)
                { "noiseStrength", "Strength", ValueKind::Number, { 1.f }, -80.f, 80.f, 0.01f, "%.2f",
                    "How high the noise's tops reach, in twentieths of the terrain's Height (1: a twentieth, gentle "
                    "rolling ground; 20: all of it). Noise spreads from 0 to this, its ends eased in.",
                    "", "type=Noise" },
                { "offset", "Offset", ValueKind::Number, { 0.f }, -100000.f, 100000.f, 0.1f, "%.1f m",
                    "Metres added to this step everywhere (raises or lowers the whole step).",
                    "", "type=Heightmap|Noise" },
                { "spacing", "Spacing", ValueKind::Number, { 20.f }, 0.1f, 10000.f, 0.1f, "%.1f m",
                    "Metres from one terrace to the next, upwards.",
                    "", "type=Terraces" },
                { "sharpness", "Sharpness", ValueKind::Number, { 0.7f }, 0.f, 1.f, 0.005f, "%.2f",
                    "0: gentle rounded steps (a ripple); 1: flat treads with sheer edges between.",
                    "", "type=Terraces" },
                { "amount", "Amount", ValueKind::Number, { 1.f }, 0.f, 1.f, 0.005f, "%.2f",
                    "How fully the height is cut into steps: 0 not at all, 1 completely; in between, softened.",
                    "", "type=Terraces" },
            };
            return fields;
        }

        // A rule's filter (decision 0008): one input shaped by a range with soft edges, combined with
        // the filters above it. Its range suits the input it reads (RuleInputChanged).
        void RuleInputChanged(Json::Value& entry)
        {
            const std::string input = entry["input"].isString() ? entry["input"].asString() : std::string();
            struct Range { const char* input; double min, max, fade; };
            static const Range ranges[] = {
                { "Height", 100.0, 1000.0, 20.0 },      // metres
                { "Slope", 30.0, 90.0, 5.0 },           // degrees: steep ground
                { "Direction", 135.0, 225.0, 30.0 },    // degrees: facing +Z ("south", sunny in the north)
                { "Curvature", 0.2, 1.0, 0.2 },         // ridges and edges
                { "Noise", 0.5, 1.0, 0.1 },             // half of it
                { "Map", 0.5, 1.0, 0.25 },              // where the image is light
                { "Layer", 0.5, 1.0, 0.25 },            // where the layer mostly shows (grass, decision 0009)
            };
            for (const Range& r : ranges)
                if (input == r.input)
                {
                    entry["min"] = r.min;
                    entry["max"] = r.max;
                    entry["fade"] = r.fade;
                }
        }

        const std::vector<ValueField>& RuleFields()
        {
            static const std::vector<ValueField> fields = [] {
                std::vector<ValueField> f = {
                    { "input", "Input", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What this filter reads at each spot. Height: metres above the Terrain's position. Slope: degrees "
                        "(0 flat, 90 sheer). Direction: the way the slope faces, in degrees (0 towards -Z, the bottom of the "
                        "Top view and of a heightmap; 90 towards +X; 180 towards +Z). Curvature: -1 in hollows and gullies to 1 on ridges and "
                        "edges. Noise: 0 to 1, made from a seed. Map: an image stretched over the terrain, 0 black to 1 white.",
                        "Height|Slope|Direction|Curvature|Noise|Map" },
                    { "min", "Min", ValueKind::Number, { 100.f }, -100000.f, 100000.f, 0.1f, "%.2f",
                        "The low end of the range that counts fully, in the input's units." },
                    { "max", "Max", ValueKind::Number, { 1000.f }, -100000.f, 100000.f, 0.1f, "%.2f",
                        "The high end of the range that counts fully, in the input's units." },
                    { "fade", "Fade", ValueKind::Number, { 20.f }, 0.f, 100000.f, 0.05f, "%.2f",
                        "How far outside the range it fades to nothing, in the input's units: the soft edge (0: hard)." },
                    { "invert", "Invert", ValueKind::Toggle, { 0.f }, 0.f, 1.f, 0.f, "",
                        "Everything outside the range instead (not steep, not high)." },
                    { "combine", "Combine", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "How this filter meets the ones above it: Multiply only where both are (and), Max where either "
                        "is (or), Min the lesser, Add the two together, Subtract this one taken away. The first filter "
                        "starts the result.",
                        "Multiply|Max|Min|Add|Subtract" },
                    { "strength", "Strength", ValueKind::Number, { 1.f }, 0.f, 1.f, 0.005f, "%.2f",
                        "How much this filter counts: 1 fully, 0 as if it weren't there." },
                    { "style", "Style", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The noise's look, as a height step's: Fractal, Ridged or Billow.", "Fractal|Ridged|Billow", "input=Noise" },
                    { "size", "Size", ValueKind::Number, { 20.f }, 0.1f, 100000.f, 0.1f, "%.1f m",
                        "Noise: metres across its largest blobs. Curvature: metres it's measured over (small finds "
                        "rocks and creases, large finds whole ridges and valleys; at most 500 m).",
                        "", "input=Noise|Curvature" },
                    { "seed", "Seed", ValueKind::Whole, { 0.f }, 0.f, 99999.f, 0.2f, "%d",
                        "Which noise: another seed, another pattern with the same look.", "", "input=Noise" },
                    { "octaves", "Octaves", ValueKind::Whole, { 4.f }, 1.f, 12.f, 0.05f, "%d",
                        "Layers of finer detail in the noise, each half the size of the one before.", "", "input=Noise" },
                    { "map", "Map", ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The image, stretched over the whole terrain as a heightmap is (its top along +Z, as in the Top view). Its first "
                        "channel is read: white 1, black 0.",
                        "", "input=Map" },
                };
                f[0].choiceChanged = &RuleInputChanged;
                return f;
            }();
            return fields;
        }

        // A grass type's rule filter (decision 0009): a layer's, plus the Layer input (how much of one
        // of the terrain's layers shows there). Layers can't read layers (a loop), so only grass has it.
        const std::vector<ValueField>& GrassRuleFields()
        {
            static const std::vector<ValueField> fields = [] {
                std::vector<ValueField> f = RuleFields();
                f[0].tooltip = "What this filter reads at each spot. Height: metres above the Terrain's position. Slope: degrees "
                    "(0 flat, 90 sheer). Direction: the way the slope faces, in degrees (0 towards -Z, 90 towards +X). "
                    "Curvature: -1 in hollows to 1 on ridges. Noise: 0 to 1, made from a seed. Map: an image stretched over "
                    "the terrain. Layer: how much of one of the terrain's layers shows there, 0 to 1 (covered by the layers "
                    "above it counts as not showing).";
                f[0].choices = "Height|Slope|Direction|Curvature|Noise|Map|Layer";
                f.push_back({ "layer", "Layer", ValueKind::LayerRef, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Which of the terrain's layers: kept by the layer itself, so renaming or reordering layers keeps "
                    "the rule. A removed layer reads as 0.",
                    "", "input=Layer" });
                return f;
            }();
            return fields;
        }

        // A grass type (decision 0009): what grows (a prefab), how thickly, and where (its rules).
        const std::vector<ValueField>& GrassFields()
        {
            static const std::vector<ValueField> fields = {
                { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                    "Whether this grass grows: off keeps its settings and hides it (to compare, or to see the cost)." },
                { "name", "Name", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "", "What to call it (Meadow, Ferns)." },
                { "prefab", "Prefab", ValueKind::Prefab, { 0.f }, 0.f, 0.f, 0.f, "",
                    "What grows: every mesh in this prefab, placed as in it, with its materials (wind and all)." },
                { "density", "Density", ValueKind::Number, { 2.f }, 0.f, 100.f, 0.02f, "%.2f /m²",
                    "Clumps per square metre where the rules say fully yes. Cost grows with it: about 20,000 clumps "
                    "per 1 /m² at a Detail Distance of 80 m." },
                { "seed", "Seed", ValueKind::Whole, { 0.f }, 0.f, 99999.f, 0.2f, "%d",
                    "Which scatter: another seed, the clumps in other spots with the same density." },
                { "minScale", "Min Scale", ValueKind::Number, { 0.8f }, 0.01f, 100.f, 0.005f, "%.2f",
                    "The smallest a clump is, times the prefab's size. Each clump's size is picked between Min and Max." },
                { "maxScale", "Max Scale", ValueKind::Number, { 1.2f }, 0.01f, 100.f, 0.005f, "%.2f",
                    "The largest a clump is, times the prefab's size." },
                { "followSlope", "Follow Slope", ValueKind::Number, { 0.5f }, 0.f, 1.f, 0.005f, "%.2f",
                    "0: clumps stand upright; 1: they lean with the ground; in between, part way." },
                { "rules", "Rules", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where it grows and how thickly (0 to 1 of its Density), worked out from the ground as a layer's "
                    "rules, plus Layer (only where a layer shows). No rules: it grows everywhere.",
                    "", "", &GrassRuleFields(), "Rule" },
            };
            return fields;
        }

        // A tree type (T6b, decision 0010): what stands (a prefab) and where (one in each Spacing-sized
        // cell of a grid over the terrain, where its rules say yes). Every tree is drawn, at any distance.
        const std::vector<ValueField>& TreeFields()
        {
            static const std::vector<ValueField> fields = {
                { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                    "Whether these trees stand: off keeps their settings and hides them (to compare, or to see the cost)." },
                { "name", "Name", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "", "What to call it (Oaks, Pines)." },
                { "prefab", "Prefab", ValueKind::Prefab, { 0.f }, 0.f, 0.f, 0.f, "",
                    "What stands: every mesh in this prefab, placed as in it, with its materials (Tree Bark and Tree Leaves "
                    "sway in the wind)." },
                { "spacing", "Spacing", ValueKind::Number, { 10.f }, 1.f, 1000.f, 0.1f, "%.1f m",
                    "Metres between trees where the rules say fully yes: the terrain is cut into squares this size and "
                    "each can hold one tree, somewhere inside it. A tree's spot never moves when rules change or the "
                    "ground is sculpted; the rules only decide whether it stands. About 10,000 trees per km² at 10 m." },
                { "seed", "Seed", ValueKind::Whole, { 0.f }, 0.f, 99999.f, 0.2f, "%d",
                    "Which spots: another seed, the trees in other places with the same spacing." },
                { "minScale", "Min Scale", ValueKind::Number, { 0.8f }, 0.01f, 100.f, 0.005f, "%.2f",
                    "The smallest a tree is, times the prefab's size. Each tree's size is picked between Min and Max." },
                { "maxScale", "Max Scale", ValueKind::Number, { 1.2f }, 0.01f, 100.f, 0.005f, "%.2f",
                    "The largest a tree is, times the prefab's size." },
                { "followSlope", "Follow Slope", ValueKind::Number, { 0.f }, 0.f, 1.f, 0.005f, "%.2f",
                    "0: trees stand upright (as real ones do); 1: they lean with the ground." },
                { "rules", "Rules", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where trees stand (0 to 1: how likely a spot holds one), worked out from the ground as a layer's "
                    "rules, plus Layer (only where a layer shows). No rules: everywhere.",
                    "", "", &GrassRuleFields(), "Rule" },
            };
            return fields;
        }

        // A layer's single-value map (roughness, metallic, height: texture packing C, 2026-11-18): a texture
        // with a Channel and Invert after it, shown once it's set, and the names of packed textures
        // filling the others (TextureChannels.h), as a material's slots.
        const char* LayerMapProperty(const char* field)
        {
            const std::string name = field;
            return name == "roughness" ? kRoughnessMapProperty : name == "metallic" ? kMetallicMapProperty : "HeightMap";
        }

        void LayerTextureChanged(Json::Value& entry, const char* field, const std::string& before, const std::string& fileName)
        {
            const std::string chosen = entry[field].isString() ? entry[field].asString() : std::string();
            const std::string own = field;
            entry[own + "Channel"] = "Red";
            entry[own + "Invert"] = false;
            if (chosen.empty())
                return;
            static const char* kNames[] = { "Red", "Green", "Blue", "Alpha" };
            for (const ChannelPick& pick : ChannelPicksForTexture(fileName, LayerMapProperty(field)))
            {
                const std::string other = pick.property == kRoughnessMapProperty ? "roughness" : pick.property == kMetallicMapProperty ? "metallic" : "height";
                if (other != own)
                {
                    const std::string held = entry[other].isString() ? entry[other].asString() : std::string();
                    if (!held.empty() && (before.empty() || held != before))
                        continue;   // (the other slot keeps a texture of its own)
                    entry[other] = chosen;
                }
                entry[other + "Channel"] = kNames[pick.channel & 3u];
                entry[other + "Invert"] = pick.invert;
            }
        }

        ValueField LayerMapField(const char* name, const char* label, const char* tooltip)
        {
            ValueField field{ name, label, ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "", tooltip };
            field.textureChanged = LayerTextureChanged;
            return field;
        }

        ValueField LayerChannelField(const char* name, const char* shownWhen)
        {
            ValueField field{ name, "    Channel", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                "Which of the texture's channels holds it: red for a black-and-white map; an ORM's roughness is green and its "
                "metallic blue; a Mask Map's metallic is red and its smoothness alpha (Invert on, for roughness).",
                "Red|Green|Blue|Alpha" };
            field.shownWhen = shownWhen;
            return field;
        }

        ValueField LayerInvertField(const char* name, const char* shownWhen, const char* tooltip)
        {
            ValueField field{ name, "    Invert", ValueKind::Toggle, { 0.f }, 0.f, 0.f, 0.f, "", tooltip };
            field.shownWhen = shownWhen;
            return field;
        }

        // A material layer (decision 0007): the library's usual textures, a Weight Map for where it
        // covers the layers below (T1: an image), its Rules (T4, decision 0008), and how it is laid on.
        const std::vector<ValueField>& LayerFields()
        {
            static const std::vector<ValueField> fields = {
                { "name", "Name", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "", "What to call the layer (Grass, Rock)." },
                { "color", "Color Map", ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "", "Its colour (albedo), as the library's materials." },
                { "normal", "Normal Map", ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "", "Its normal map (OpenGL-style, green up)." },
                LayerMapField("roughness", "Roughness Map",
                    "Its roughness (0 smooth, 1 rough; 0.8 without one), from the Channel below: red for a black-and-white "
                    "map. An ORM or ARM put here fills Metallic Map too (green and blue); a Mask Map, metallic from red and "
                    "roughness from alpha, inverted."),
                LayerChannelField("roughnessChannel", "roughness!="),
                LayerInvertField("roughnessInvert", "roughness!=", "Read it the other way up: a smoothness or gloss map."),
                LayerMapField("metallic", "Metallic Map", "Where it's metal (white) or not (black; none without one), from the Channel below."),
                LayerChannelField("metallicChannel", "metallic!="),
                LayerInvertField("metallicInvert", "metallic!=", "Read it the other way up."),
                LayerMapField("height", "Height Map",
                    "White high, black low, from the Channel below. Decides how this layer meets the ones below (its high "
                    "parts show first) and gives parallax."),
                LayerChannelField("heightChannel", "height!="),
                LayerInvertField("heightInvert", "height!=", "Read it the other way up: a depth map (black high)."),
                { "weight", "Weight Map", ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where this layer covers the layers below: white covers, black shows them. Stretched over the whole "
                    "terrain (as the heightmap). The first layer covers everywhere and ignores it. With Rules too, it "
                    "comes first and the rules meet it by their Combine (Multiply: within the white)." },
                { "rules", "Rules", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where this layer covers the layers below, worked out from the ground: each rule reads one thing "
                    "(height, slope, the way it faces, curvature, noise, an image) and says yes in a range, softly at "
                    "its edges; rules combine top to bottom. A layer after the first with no rules and no Weight Map "
                    "covers nothing. The first layer covers everywhere and ignores them.",
                    "", "", &RuleFields(), "Rule" },
                { "tiling", "Tiling", ValueKind::Number, { 4.f }, 0.05f, 1000.f, 0.01f, "%.2f m",
                    "How many metres one repeat of its textures covers." },
                { "heightBlend", "Height Blend", ValueKind::Number, { 0.5f }, 0.f, 1.f, 0.005f, "%.2f",
                    "How much its Height Map decides where it meets the layers below: 0 a soft crossfade, 1 sharp edges "
                    "following its stones and cracks." },
                { "parallaxDepth", "Parallax Depth", ValueKind::Number, { 0.f }, 0.f, 0.5f, 0.001f, "%.3f m",
                    "How deep its Height Map's black looks, in metres (0: flat). Seen up close; shadows and the outline stay flat." },
            };
            return fields;
        }

        Json::Value DefaultLayers()
        {
            static const ValueField list = { "layers", "Layers", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "", "", "", "",
                &LayerFields(), "Layer" };
            Json::Value layers(Json::arrayValue);
            Json::Value first = NewListEntry(list);
            first["id"] = "ground";   // (the same every time: a default is compared with what files hold)
            first["name"] = "Ground";
            layers.append(first);
            return layers;
        }

        const ValueType& TerrainType()
        {
            // Unity's Terrain sizes to start (2026-10-17); decision 0007.
            static const ValueType type = {
                "Terrain",
                "Terrain",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "", "Switch the terrain on or off." },
                    { "width", "Width", ValueKind::Number, { 1000.f }, 1.f, 100000.f, 1.f, "%.0f m",
                        "Metres along X, from this entity's position (its rotation and scale don't apply)." },
                    { "length", "Length", ValueKind::Number, { 1000.f }, 1.f, 100000.f, 1.f, "%.0f m", "Metres along Z, from this entity's position." },
                    { "height", "Height", ValueKind::Number, { 600.f }, 1.f, 10000.f, 1.f, "%.0f m",
                        "Metres from the lowest possible point (this entity's height) to the highest: a heightmap's white." },
                    { "heightResolution", "Heightmap Resolution", ValueKind::Choice, { 3.f }, 0.f, 0.f, 0.f, "",
                        "Height samples along each side. 1025 over 1 km is a sample every metre (the default; 513, a sample "
                        "every 2 m, looks coarse next to detailed rocks and props and shadows itself in "
                        "steep creases). Each step up is four times the triangles and memory: 1025 about 2 million "
                        "triangles, 2049 about 8 million.",
                        "129|257|513|1025|2049|4097" },
                    { "splatResolution", "Splat Resolution", ValueKind::Choice, { 2.f }, 0.f, 0.f, 0.f, "",
                        "Texels along each side of the layers' rule and paint weights (used once layers have rules).",
                        "128|256|512|1024|2048|4096" },
                    { "detailResolution", "Detail Resolution", ValueKind::Choice, { 3.f }, 0.f, 0.f, 0.f, "",
                        "Texels along each side of each grass type's painted density (used once there is grass).",
                        "128|256|512|1024|2048|4096" },
                    { "heightSteps", "Height", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The terrain's height, built up in steps from the bottom (empty: flat). Each adds to the ones before.",
                        "", "", &HeightStepFields(), "Step" },
                    { "layers", "Layers", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The ground's materials, bottom first: the first covers everything, each one after covers the "
                        "ones before where its Weight Map is white (as Photoshop's or Gaea's layers).",
                        "", "", &LayerFields(), "Layer", &DefaultLayers },
                    { "trees", "Trees", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What stands on the terrain: each type a prefab, a Spacing and rules for where (decision 0010). "
                        "Every tree is drawn at any distance (shadows and outlines far away); the same spot always holds the "
                        "same tree.",
                        "", "", &TreeFields(), "Tree" },
                    { "detailDistance", "Detail Distance", ValueKind::Number, { 300.f }, 1.f, 1000.f, 0.5f, "%.0f m",
                        "Metres from the camera grass grows to (300 by default: far grass thins and widens past Thin From, so it costs a fraction of near grass). It thins over the last 30%, so "
                        "there's no line; beyond it the terrain's layers carry the colour. Cost grows with its square." },
                    { "grassThinFrom", "Thin From", ValueKind::Number, { 100.f }, 1.f, 1000.f, 0.5f, "%.0f m",
                        "Past this distance grass thins out (as the square of the distance: about as many clumps to a "
                        "patch of screen as here) and each clump gets wider to keep the ground covered, up to Widen Up "
                        "To; so far grass costs a fraction of near grass." },
                    { "grassMaxWiden", "Widen Up To", ValueKind::Number, { 3.f }, 1.f, 8.f, 0.01f, "%.2fx",
                        "How much wider far clumps get at most (only wider, never taller); past that they keep the same "
                        "share to the Detail Distance. 1: no thinning but at the Detail Distance's edge." },
                    { "grass", "Grass", ValueKind::List, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What grows on the terrain near the camera: each type a prefab, a density and rules for where "
                        "(decision 0009). The same spot always grows the same clump.",
                        "", "", &GrassFields(), "Grass" },
                    { "shader", "Shader", ValueKind::Shader, { 0.f }, 0.f, 0.f, 0.f, "",
                        "How the layers come together: the Terrain shader, or a copy of it of your own. Its settings show "
                        "below and belong to this Terrain (decision 0006).",
                        "Terrain" },
                    { "data", "Data", ValueKind::Id, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The terrain's hand edits' file (decision 0007): the engine names it when there are any." },
                },
                &SetTerrain,
                [](flecs::entity entity) { entity.remove<Terrain>(); },
                [](flecs::entity entity) { return entity.owns<Terrain>(); },
            };
            return type;
        }
    }

    namespace
    {
        // The values each engine component on an entity was last given (CurrentValues): its own only,
        // never copied to instances (they look at their prefab's).
        struct ValueRecord
        {
            std::unordered_map<std::string, RecordedValues> entries;
        };

        void Record(flecs::entity entity, const char* type, const Json::Value* fields, bool present)
        {
            flecs::world world = entity.world();
            const flecs::entity component = world.component<ValueRecord>();
            if (!component.has(flecs::OnInstantiate, flecs::DontInherit))
                component.add(flecs::OnInstantiate, flecs::DontInherit);
            if (!fields)
            {
                if (ValueRecord* record = entity.try_get_mut<ValueRecord>())
                    record->entries.erase(type);
                return;
            }
            RecordedValues& entry = entity.ensure<ValueRecord>().entries[type];
            entry.present = present;
            if (&entry.fields != fields)   // (edited in place: OwnRecord)
                entry.fields = *fields;
            entry.packed.clear();
        }

        using ComponentIdOf = flecs::entity_t (*)(flecs::world&);
        const std::unordered_map<std::string, ComponentIdOf>& EngineComponentIds()
        {
            static const std::unordered_map<std::string, ComponentIdOf> ids = {
            { "Animator", [](flecs::world& w) { return w.component<Animator>().id(); } },
            { "Screen", [](flecs::world& w) { return w.component<Screen>().id(); } },   // game UI (docs/plans/ui.md)
            { "UiRect", [](flecs::world& w) { return w.component<UiRect>().id(); } },
            { "Panel", [](flecs::world& w) { return w.component<Panel>().id(); } },
            { "UiImage", [](flecs::world& w) { return w.component<UiImage>().id(); } },
            { "Label", [](flecs::world& w) { return w.component<Label>().id(); } },
            { "Button", [](flecs::world& w) { return w.component<Button>().id(); } },
            { "Toggle", [](flecs::world& w) { return w.component<Toggle>().id(); } },
            { "Slider", [](flecs::world& w) { return w.component<Slider>().id(); } },
            { "ProgressBar", [](flecs::world& w) { return w.component<ProgressBar>().id(); } },
            { "ScrollView", [](flecs::world& w) { return w.component<ScrollView>().id(); } },
            { "UiFollow", [](flecs::world& w) { return w.component<UiFollow>().id(); } },
            { "TextField", [](flecs::world& w) { return w.component<UiTextField>().id(); } },
            { "SoundSource", [](flecs::world& w) { return w.component<SoundSource>().id(); } },
            { "SoundListener", [](flecs::world& w) { return w.component<SoundListener>().id(); } },
            { "UiList", [](flecs::world& w) { return w.component<UiList>().id(); } },
            { "ListRow", [](flecs::world& w) { return w.component<ListRow>().id(); } },
            { "GameCredits", [](flecs::world& w) { return w.component<GameCredits>().id(); } },
            { "AspectRatio", [](flecs::world& w) { return w.component<AspectRatio>().id(); } },
            { "Bloom", [](flecs::world& w) { return w.component<Bloom>().id(); } },
            { "PostShader", [](flecs::world& w) { return w.component<PostShader>().id(); } },
            { "ComputePass", [](flecs::world& w) { return w.component<ComputePass>().id(); } },
            { "SurfaceEffect", [](flecs::world& w) { return w.component<SurfaceEffect>().id(); } },
            { "ChannelMixer", [](flecs::world& w) { return w.component<ChannelMixer>().id(); } },
            { "Character", [](flecs::world& w) { return w.component<Character>().id(); } },
            { "NavAgent", [](flecs::world& w) { return w.component<NavAgent>().id(); } },
            { "ChromaticAberration", [](flecs::world& w) { return w.component<ChromaticAberration>().id(); } },
            { "Clouds", [](flecs::world& w) { return w.component<Clouds>().id(); } },
            { "Collider", [](flecs::world& w) { return w.component<Collider>().id(); } },
            { "ColourAdjustments", [](flecs::world& w) { return w.component<ColourAdjustments>().id(); } },
            { "ColourLookup", [](flecs::world& w) { return w.component<ColourLookup>().id(); } },
            { "DepthOfField", [](flecs::world& w) { return w.component<DepthOfField>().id(); } },
            { "DirectionalLight", [](flecs::world& w) { return w.component<DirectionalLight>().id(); } },
            { "Exposure", [](flecs::world& w) { return w.component<Exposure>().id(); } },
            { "FilmGrain", [](flecs::world& w) { return w.component<FilmGrain>().id(); } },
            { "Camera", [](flecs::world& w) { return w.component<GameCamera>().id(); } },
            { "HeatHaze", [](flecs::world& w) { return w.component<HeatHaze>().id(); } },
            { "LensFlare", [](flecs::world& w) { return w.component<LensFlare>().id(); } },
            { "HeightFog", [](flecs::world& w) { return w.component<HeightFog>().id(); } },
            { "LensDistortion", [](flecs::world& w) { return w.component<LensDistortion>().id(); } },
            { "LiftGammaGain", [](flecs::world& w) { return w.component<LiftGammaGain>().id(); } },
            { "ParticleEmitter", [](flecs::world& w) { return w.component<ParticleEmitter>().id(); } },
            { "PointLight", [](flecs::world& w) { return w.component<PointLight>().id(); } },
            { "Rigidbody", [](flecs::world& w) { return w.component<Rigidbody>().id(); } },
            { "ShadowsMidtonesHighlights", [](flecs::world& w) { return w.component<ShadowsMidtonesHighlights>().id(); } },
            { "Sky", [](flecs::world& w) { return w.component<Sky>().id(); } },
            { "Socket", [](flecs::world& w) { return w.component<Socket>().id(); } },
            { "BlendShapes", [](flecs::world& w) { return w.component<BlendShapes>().id(); } },
            { "SplitToning", [](flecs::world& w) { return w.component<SplitToning>().id(); } },
            { "SpotLight", [](flecs::world& w) { return w.component<SpotLight>().id(); } },
            { "Terrain", [](flecs::world& w) { return w.component<Terrain>().id(); } },
            { "ToneMapping", [](flecs::world& w) { return w.component<ToneMapping>().id(); } },
            { "CameraPath", [](flecs::world& w) { return w.component<CameraPath>().id(); } },
            { "CameraKey", [](flecs::world& w) { return w.component<CameraKey>().id(); } },
            { "Volume", [](flecs::world& w) { return w.component<Volume>().id(); } },
            { "Vignette", [](flecs::world& w) { return w.component<Vignette>().id(); } },
            { "Water", [](flecs::world& w) { return w.component<Water>().id(); } },
            { "WhiteBalance", [](flecs::world& w) { return w.component<WhiteBalance>().id(); } },
            { "Wind", [](flecs::world& w) { return w.component<Wind>().id(); } },
            };
            return ids;
        }

        // An engine type whose `set` and `remove` also keep the values (Record).
        ValueType Recorded(ValueType type)
        {
            auto set = type.set;
            auto remove = type.remove;
            const char* name = type.type;
            type.set = [set, name](flecs::entity entity, const Json::Value& fields, bool present) {
                set(entity, fields, present);
                Record(entity, name, &fields, present);
            };
            type.remove = [remove, name](flecs::entity entity) {
                remove(entity);
                Record(entity, name, nullptr, false);
            };
            return type;
        }
    }

    static std::deque<ValueType>& AllValueTypes()
    {
        static std::deque<ValueType> types = [] {
            std::deque<ValueType> list = { HeightFogType(), DirectionalLightType(), PointLightType(), SpotLightType(), SkyType(),
                CloudsType(), ExposureType(), ToneMappingType(), BloomType(), PostShaderType(), ComputePassType(), SurfaceEffectType(), WhiteBalanceType(), ColourAdjustmentsType(), ChannelMixerType(),
                LiftGammaGainType(), ShadowsMidtonesHighlightsType(), SplitToningType(), ColourLookupType(), VignetteType(),
                ChromaticAberrationType(), FilmGrainType(), LensDistortionType(), DepthOfFieldType(), AspectRatioType(), HeatHazeType(), LensFlareType(), WindType(),
                WaterType(), ParticleEmitterType(), TerrainType(), DecalType(), VolumeType(), CameraPathType(), CameraKeyType(), MaterialPreviewType(), SavedType(), ColliderType(), RigidbodyType(), CharacterType(), NavAgentValueType(), CameraType(), AnimatorType(),
                SocketType(), BlendShapesType(), ScreenType(), UiRectType(), PanelType(), UiImageType(), LabelType(), ButtonType(), ToggleType(),
                SliderType(), ProgressBarType(), ScrollViewType(), UiListType(), ListRowType(), UiFollowType(), TextFieldType(),
                GameCreditsType(), SoundSourceType(), SoundListenerType() };
            for (ValueType& type : list)
                if (std::string(type.type) != "Terrain")   // (left out of project code; its lists are big)
                    type = Recorded(std::move(type));
            return list;
        }();
        return types;
    }

    const Json::Value* CurrentValues(flecs::entity entity, const ValueType& type)
    {
        flecs::entity e = entity;
        for (int depth = 0; e && depth < 32; ++depth)
        {
            if (const ValueRecord* record = e.try_get<ValueRecord>())
                if (const auto found = record->entries.find(type.type); found != record->entries.end())
                    return found->second.present ? &found->second.fields : nullptr;
            e = e.target(flecs::IsA);
        }
        return nullptr;
    }

    const RecordedValues* CurrentRecord(flecs::entity entity, const ValueType& type)
    {
        flecs::entity e = entity;
        for (int depth = 0; e && depth < 32; ++depth)
        {
            if (const ValueRecord* record = e.try_get<ValueRecord>())
                if (const auto found = record->entries.find(type.type); found != record->entries.end())
                    return found->second.present ? &found->second : nullptr;
            e = e.target(flecs::IsA);
        }
        return nullptr;
    }

    RecordedValues* OwnRecord(flecs::entity entity, const ValueType& type)
    {
        ValueRecord* record = entity.try_get_mut<ValueRecord>();
        if (!record)
            return nullptr;
        const auto found = record->entries.find(type.type);
        return found != record->entries.end() && found->second.present ? &found->second : nullptr;
    }

    flecs::entity_t EngineComponentId(flecs::world& world, const ValueType& type)
    {
        if (type.fromProjectCode)
            return 0;
        const auto found = EngineComponentIds().find(type.type);
        return found == EngineComponentIds().end() ? 0 : found->second(world);
    }

    const std::deque<ValueType>& ValueTypes()
    {
        return AllValueTypes();
    }

    bool RegisterValueType(ValueType type)
    {
        for (ValueType& existing : AllValueTypes())
            if (std::string(existing.type) == type.type)
            {
                if (!existing.fromProjectCode)
                    return false;
                existing = std::move(type);
                return true;
            }
        AllValueTypes().push_back(std::move(type));
        return true;
    }

    void RetireValueType(const std::string& type)
    {
        for (ValueType& existing : AllValueTypes())
            if (existing.fromProjectCode && std::string(existing.type) == type)
            {
                existing.retired = true;
                existing.set = [](flecs::entity, const Json::Value&, bool) {};
                existing.remove = [](flecs::entity) {};
                existing.owns = [](flecs::entity) { return false; };
            }
    }

    const ValueType* FindValueType(const std::string& type)
    {
        for (const ValueType& t : ValueTypes())
            if (!t.retired && type == t.type)
                return &t;
        return nullptr;
    }

    const ValueField* FindValueField(const ValueType& type, const std::string& field)
    {
        for (const ValueField& f : type.fields)
            if (field == f.name)
                return &f;
        return nullptr;
    }

    Json::Value DefaultValue(const ValueField& field)
    {
        switch (field.kind)
        {
        case ValueKind::Toggle:
            return field.defaults[0] != 0.f;
        case ValueKind::Whole:
            return int(field.defaults[0]);
        case ValueKind::Choice:
        {
            const std::vector<std::string> names = ChoiceNames(field);
            const size_t i = size_t(field.defaults[0]);
            return i < names.size() ? names[i] : std::string();
        }
        case ValueKind::Shader:
            return field.makeDefault ? field.makeDefault() : Json::Value(std::string());   // (a new component's shader)
        case ValueKind::Text:
            return std::string(field.defaultText ? field.defaultText : "");
        case ValueKind::Material:
        case ValueKind::Id:
        case ValueKind::Texture:
        case ValueKind::Heightmap:
        case ValueKind::Prefab:
        case ValueKind::Scene:
        case ValueKind::Sound:
        case ValueKind::Mesh:
        case ValueKind::Lookup:
        case ValueKind::Clip:
        case ValueKind::Font:
        case ValueKind::Object:
        case ValueKind::Bone:
        case ValueKind::LayerRef:
            return std::string();
        case ValueKind::List:
            return field.makeDefault ? field.makeDefault() : Json::Value(Json::arrayValue);
        case ValueKind::Colour:
        case ValueKind::Vector:
        {
            Json::Value colour(Json::arrayValue);
            for (int i = 0; i < 3; ++i)
                colour.append(field.defaults[i]);
            return colour;
        }
        case ValueKind::Number:
        default:
            return field.defaults[0];
        }
    }

    Json::Value WithDefaults(const ValueType& type, const Json::Value& fields)
    {
        Json::Value out(Json::objectValue);
        for (const ValueField& field : type.fields)
        {
            std::string error;
            const bool has = fields.isObject() && fields.isMember(field.name);
            out[field.name] = has && CheckValueField(type, field.name, fields[field.name], error) ? fields[field.name] : DefaultValue(field);
        }
        // Fields this engine doesn't know are kept (a newer engine's).
        if (fields.isObject())
            for (const std::string& name : fields.getMemberNames())
                if (!FindValueField(type, name))
                    out[name] = fields[name];
        return out;
    }

    bool CheckValueField(const ValueType& type, const std::string& name, const Json::Value& value, std::string& error)
    {
        const ValueField* field = FindValueField(type, name);
        // A shader setting (decision 0006): a number, true or false, a colour, or a texture's GUID;
        // which kind the shader wants is its header's business (a mismatch reads as its default).
        if (!field && HoldsShaderSettings(type) && name.rfind(kShaderFieldPrefix, 0) == 0 && name.size() > std::strlen(kShaderFieldPrefix))
        {
            const bool colour = value.isArray() && value.size() == 3 && value[0].isNumeric() && value[1].isNumeric() && value[2].isNumeric();
            const bool texture = value.isString() && (value.asString().empty() || Guid::Parse(value.asString()));
            if (value.isNumeric() || value.isBool() || colour || texture)
                return true;
            error = name.substr(std::strlen(kShaderFieldPrefix)) + " is a number, true or false, three numbers, or a texture's GUID";
            return false;
        }
        // A blend shape's weight, by the shape's name.
        if (!field && type.type == std::string("BlendShapes") && name.rfind(kShapeFieldPrefix, 0) == 0 && name.size() > std::strlen(kShapeFieldPrefix))
        {
            if (value.isNumeric())
                return true;
            error = name.substr(std::strlen(kShapeFieldPrefix)) + " is a number, 0 to 1";
            return false;
        }
        // A link to a Theme value (game UI U4b, scene/Theme.h): "<field>@theme", the link or "" (none).
        static const std::string linkSuffix = "@theme";
        if (!field && name.size() > linkSuffix.size() && name.compare(name.size() - linkSuffix.size(), linkSuffix.size(), linkSuffix) == 0)
        {
            const ValueField* linked = FindValueField(type, name.substr(0, name.size() - linkSuffix.size()));
            if (linked && value.isString())
                return true;
            error = linked ? name + " is a Theme value's link (\"<theme GUID>/<value id>\") or \"\"" : std::string(type.label) + " has no field \"" + name + "\"";
            return false;
        }
        if (!field)
        {
            // With the names it does have: whoever asked (an agent, most often) guessed one, and
            // would guess again ("color" for "colour": the author's agentTest, 2026-11-26).
            error = std::string(type.label) + " has no field \"" + name + "\"";
            std::string names;
            for (const ValueField& known : type.fields)
                names += (names.empty() ? "" : ", ") + std::string(known.name);
            if (!names.empty())
                error += ". Its fields: " + names;
            if (HoldsShaderSettings(type))
                error += std::string(names.empty() ? ". " : "; ") + "its shader's settings as \"" + kShaderFieldPrefix + "<Name>\"";
            if (type.type == std::string("BlendShapes"))
                error += std::string(", and its mesh's shapes as \"") + kShapeFieldPrefix + "<Name>\"";
            return false;
        }
        return CheckFieldValue(*field, value, error);
    }

    bool CheckFieldValue(const ValueField& f, const Json::Value& value, std::string& error)
    {
        const ValueField* field = &f;
        switch (field->kind)
        {
        case ValueKind::Toggle:
            if (!value.isBool())
            {
                error = std::string(field->label) + " is true or false";
                return false;
            }
            return true;
        case ValueKind::Colour:
        case ValueKind::Vector:
            if (!value.isArray() || value.size() != 3 || !value[0].isNumeric() || !value[1].isNumeric() || !value[2].isNumeric())
            {
                error = std::string(field->label) + " is three numbers, like [1, 1, 1]";
                return false;
            }
            return true;
        case ValueKind::Whole:
            if (!value.isNumeric() || value.asDouble() != double(int64_t(value.asDouble())))
            {
                error = std::string(field->label) + " is a whole number";
                return false;
            }
            return true;
        case ValueKind::Material:
            if (value.isString() && (value.asString().empty() || Guid::Parse(value.asString())))
                return true;
            error = std::string(field->label) + " is a material asset's GUID, or \"\" for none";
            return false;
        case ValueKind::Shader:
            if (value.isString() && (value.asString().empty() || Guid::Parse(value.asString())))
                return true;
            error = std::string(field->label) + " is a shader's GUID, or \"\" for the usual one";
            return false;
        case ValueKind::Text:
        case ValueKind::Id:
        case ValueKind::LayerRef:
        case ValueKind::Bone:
            if (value.isString())
                return true;
            error = std::string(field->label) + " is a text in quotes";
            return false;
        case ValueKind::Texture:
        case ValueKind::Heightmap:
        case ValueKind::Prefab:
        case ValueKind::Scene:
        case ValueKind::Sound:
        case ValueKind::Mesh:
        case ValueKind::Lookup:
        case ValueKind::Clip:
        case ValueKind::Font:
            if (value.isString() && (value.asString().empty() || Guid::Parse(value.asString())))
                return true;
            error = std::string(field->label) + " is an asset's GUID, or \"\" for none";
            return false;
        case ValueKind::Object:
            if (value.isString())
                return true;
            error = std::string(field->label) + " is an object's reference (\"~/<part>\" in the same instance, else its address), or \"\" for none";
            return false;
        case ValueKind::List:
        {
            if (!value.isArray())
            {
                error = std::string(field->label) + " is a list: [ {...}, {...} ]";
                return false;
            }
            for (Json::ArrayIndex i = 0; i < value.size(); ++i)
            {
                const Json::Value& entry = value[i];
                if (!entry.isObject())
                {
                    error = std::string(field->label) + ": entry " + std::to_string(i + 1) + " isn't an object {...}";
                    return false;
                }
                if (entry.isMember("id") && !entry["id"].isString())
                {
                    error = std::string(field->label) + ": entry " + std::to_string(i + 1) + "'s id is a text";
                    return false;
                }
                // (Each entry's own fields aren't checked here: one unreadable field, or a choice
                // a newer engine added, mustn't throw the whole list away. ListField mends entries
                // one by one when the component is read.)
            }
            return true;
        }
        case ValueKind::Choice:
        {
            const std::vector<std::string> names = ChoiceNames(*field);
            if (value.isString() && std::find(names.begin(), names.end(), value.asString()) != names.end())
                return true;
            error = std::string(field->label) + " is one of:";
            for (size_t i = 0; i < names.size(); ++i)
                error += (i ? ", " : " ") + names[i];
            return false;
        }
        case ValueKind::Number:
        default:
            if (!value.isNumeric())
            {
                error = std::string(field->label) + " is a number";
                return false;
            }
            return true;
        }
    }

    std::vector<std::string> ChoiceNames(const ValueField& field)
    {
        std::vector<std::string> names;
        std::string name;
        for (const char* c = field.choices; *c; ++c)
        {
            if (*c == '|')
            {
                names.push_back(name);
                name.clear();
            }
            else
                name += *c;
        }
        if (!name.empty() || !names.empty())
            names.push_back(name);
        return names;
    }

    namespace
    {
        // "field=A|B": whether `value` (the other field's) is one of them; "field!=A|B", whether it's
        // none of them ("field!=": not empty); true without a condition.
        bool Satisfies(const std::string& condition, const std::function<Json::Value(const std::string&)>& valueOf)
        {
            const size_t equals = condition.find('=');
            if (condition.empty() || equals == std::string::npos)
                return true;
            if (equals > 0 && condition[equals - 1] == '!')
            {
                const std::string positive = condition.substr(0, equals - 1) + condition.substr(equals);
                Json::Value value = valueOf(condition.substr(0, equals - 1));
                if (value.isNull())
                    value = std::string();
                return !Satisfies(positive, [&](const std::string&) { return value; });
            }
            Json::Value value = valueOf(condition.substr(0, equals));
            if (value.isBool())
                value = value.asBool() ? "On" : "Off";   // (a toggle: "shrinkToFit=On")
            if (!value.isString())
                return true;
            const std::string wanted = condition.substr(equals + 1);
            for (size_t start = 0; start <= wanted.size();)
            {
                const size_t bar = wanted.find('|', start);
                const size_t end = bar == std::string::npos ? wanted.size() : bar;
                if (wanted.compare(start, end - start, value.asString()) == 0)
                    return true;
                start = end + 1;
            }
            return false;
        }
    }

    bool FieldShown(const ValueType& type, const ValueField& field, const Json::Value& fields)
    {
        const Json::Value filled = WithDefaults(type, fields);
        return Satisfies(field.shownWhen, [&](const std::string& other) { return filled[other]; });
    }

    bool EntryFieldShown(const ValueField& list, const ValueField& field, const Json::Value& entry)
    {
        return Satisfies(field.shownWhen, [&](const std::string& other) {
            if (entry.isObject() && entry.isMember(other))
                return entry[other];
            if (list.entries)
                for (const ValueField& sub : *list.entries)
                    if (other == sub.name)
                        return DefaultValue(sub);
            return Json::Value();
        });
    }

    float NumberField(const ValueType& type, const Json::Value& fields, const char* name)
    {
        const ValueField* field = FindValueField(type, name);
        if (!field)
            return 0.f;
        const Json::Value value = fields.isObject() && fields.isMember(name) ? fields[name] : Json::Value();
        const float v = value.isNumeric() ? value.asFloat() : field->defaults[0];
        return std::clamp(v, field->min, field->max);
    }

    int WholeField(const ValueType& type, const Json::Value& fields, const char* name)
    {
        const ValueField* field = FindValueField(type, name);
        if (!field)
            return 0;
        const Json::Value value = fields.isObject() && fields.isMember(name) ? fields[name] : Json::Value();
        const double v = value.isNumeric() ? value.asDouble() : double(field->defaults[0]);
        return int(std::clamp(std::round(v), double(field->min), double(field->max)));
    }

    int ChoiceField(const ValueType& type, const Json::Value& fields, const char* name)
    {
        const ValueField* field = FindValueField(type, name);
        if (!field)
            return 0;
        const Json::Value value = fields.isObject() && fields.isMember(name) ? fields[name] : Json::Value();
        if (value.isString())
        {
            const std::vector<std::string> names = ChoiceNames(*field);
            for (size_t i = 0; i < names.size(); ++i)
                if (names[i] == value.asString())
                    return int(i);
        }
        return int(field->defaults[0]);   // missing, or a name this engine doesn't know
    }

    Guid MaterialField(const Json::Value& fields, const char* name)
    {
        const Json::Value value = fields.isObject() && fields.isMember(name) ? fields[name] : Json::Value();
        if (!value.isString() || value.asString().empty())
            return Guid();
        return Guid::Parse(value.asString()).value_or(Guid());
    }

    bool ToggleField(const ValueType& type, const Json::Value& fields, const char* name)
    {
        const ValueField* field = FindValueField(type, name);
        const Json::Value value = fields.isObject() && fields.isMember(name) ? fields[name] : Json::Value();
        return value.isBool() ? value.asBool() : (field && field->defaults[0] != 0.f);
    }

    std::string TextField(const Json::Value& fields, const char* field)
    {
        return fields.isObject() && fields[field].isString() ? fields[field].asString() : std::string();
    }

    Json::Value NewListEntry(const ValueField& list)
    {
        Json::Value entry(Json::objectValue);
        if (list.entries)
            for (const ValueField& sub : *list.entries)
                entry[sub.name] = DefaultValue(sub);
        // Unique within its list is what matters; 12 random hex digits make a clash vanishingly
        // unlikely even across lists copied into each other.
        entry["id"] = Guid::Generate().ToString().substr(0, 12);
        return entry;
    }

    Json::Value ListField(const ValueType& type, const Json::Value& fields, const char* name)
    {
        const ValueField* field = FindValueField(type, name);
        if (!field)
            return Json::Value(Json::arrayValue);
        return MendList(*field, fields.isObject() && fields.isMember(name) ? fields[name] : Json::Value());
    }

    Json::Value MendList(const ValueField& list, const Json::Value& given)
    {
        const ValueField* field = &list;
        Json::Value out(Json::arrayValue);
        std::string error;
        const Json::Value value = !given.isNull() && CheckFieldValue(*field, given, error) ? given : DefaultValue(*field);
        for (Json::ArrayIndex i = 0; i < value.size(); ++i)
        {
            Json::Value entry = value[i];
            // A Terrain's Noise step from before 2026-11-03: its "strength" (in the terrain's Heights) is
            // read as Strength's twentieths (kNoiseStrengthUnit), so its ground stays as it was.
            if (std::strcmp(list.name, "heightSteps") == 0 && entry.isObject() && entry["type"] == "Noise"
                && !entry.isMember("noiseStrength") && entry["strength"].isNumeric())
                entry["noiseStrength"] = entry["strength"].asDouble() / double(kNoiseStrengthUnit);
            Json::Value filled(Json::objectValue);
            if (field->entries)
                for (const ValueField& sub : *field->entries)
                {
                    // A choice this engine doesn't know (a newer engine's step type) is kept as it
                    // is, for whatever reads the entry to skip; anything else unreadable takes its default.
                    const bool unknownChoice = sub.kind == ValueKind::Choice && entry[sub.name].isString();
                    if (sub.kind == ValueKind::List)   // (a list inside: mended the same way, entry by entry)
                        filled[sub.name] = MendList(sub, entry.isMember(sub.name) ? entry[sub.name] : Json::Value());
                    else
                        filled[sub.name] = entry.isMember(sub.name) && (unknownChoice || CheckFieldValue(sub, entry[sub.name], error))
                            ? entry[sub.name] : DefaultValue(sub);
                }
            for (const std::string& member : entry.getMemberNames())
                if (!filled.isMember(member))
                    filled[member] = entry[member];   // (kept: a newer engine's)
            if (!filled["id"].isString() || filled["id"].asString().empty())
                filled["id"] = "entry" + std::to_string(i + 1);
            out.append(filled);
        }
        return out;
    }

    void GiveListIds(const ValueField& list, Json::Value& entries)
    {
        if (!entries.isArray())
            return;
        std::set<std::string> taken;
        for (const Json::Value& entry : entries)
            if (entry.isObject() && entry["id"].isString())
                taken.insert(entry["id"].asString());
        for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
        {
            Json::Value& entry = entries[i];
            if (!entry.isObject() || (entry["id"].isString() && !entry["id"].asString().empty()))
                continue;
            const std::string place = "entry" + std::to_string(i + 1);
            entry["id"] = taken.insert(place).second ? Json::Value(place) : NewListEntry(list)["id"];
        }
    }

    Guid ShaderField(const Json::Value& fields, const char* field)
    {
        if (!fields.isObject() || !fields[field].isString())
            return Guid();
        const std::optional<Guid> guid = Guid::Parse(fields[field].asString());
        return guid ? *guid : Guid();
    }

    bool HoldsShaderSettings(const ValueType& type)
    {
        for (const ValueField& field : type.fields)
            if (field.kind == ValueKind::Shader)
                return true;
        return false;
    }

    const char* NamedFieldPrefix(const ValueType& type)
    {
        return HoldsShaderSettings(type) ? kShaderFieldPrefix : type.type == std::string("BlendShapes") ? kShapeFieldPrefix : nullptr;
    }

    Json::Value ShaderSettings(const Json::Value& fields)
    {
        Json::Value settings(Json::objectValue);
        const size_t prefix = std::strlen(kShaderFieldPrefix);
        if (fields.isObject())
            for (const std::string& name : fields.getMemberNames())
                if (name.size() > prefix && name.rfind(kShaderFieldPrefix, 0) == 0)
                    settings[name.substr(prefix)] = fields[name];
        return settings;
    }
}

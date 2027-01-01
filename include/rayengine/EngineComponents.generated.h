// RayEngine - the engine's own settings components as plain structs: read and change them while
// playing as a project's own components are, `self.Get<ray::PointLight>()`, `ray::Find<ray::Vignette>()`,
// or a system's parameter (`ray::PointLight& light`). The engine copies each one's values in when
// asked for and writes changes back after each system (clamped to the Inspector's ranges); Stop
// puts them back. Fields are named as in scene files and the reference page (Help > Documentation,
// Components). Rigidbody, Character, Animator and Particle Emitter have calls of their own too
// (AddForce, Move, Play, Burst): their fields are here, the calls in their own headers.
// Made by the engine from its own components (src/play/EngineComponentsHeader.cpp): don't edit.
#pragma once

#include "rayengine/Math.h"
#include "rayengine/Text.h"
#include "rayengine/detail/Api.h"

#include <cstddef>
#include <cstdint>

namespace ray
{
    // The Fog component (in files: HeightFog).
    struct HeightFog
    {
        // Enabled. Switch the fog on or off.
        bool enabled = true;
        // Fog Attenuation Distance. How far you can see through the fog below Base Height (metres):
        // smaller is thicker. (0.1 to 100000)
        float attenuationDistance = 200.0f;
        // Base Height. Below this height the fog is at its thickest; above it, it thins out. (-100000
        // to 100000)
        float baseHeight = 0.0f;
        // Maximum Height. Above this height there is almost no fog left (about 2% of its thickness at
        // Base Height). (-100000 to 100000)
        float maximumHeight = 50.0f;
        // Albedo. The fog's colour: how much of each colour of light it scatters (the colour of light
        // shafts).
        Color albedo = { 1.0f, 1.0f, 1.0f };
        // Anisotropy. How the fog scatters light: 0 evenly; towards 1 mostly forward, so it glows
        // around lights you look towards (light shafts); below 0 back towards the light. (-0.95 to
        // 0.95)
        float anisotropy = 0.600000024f;
        // Sun Glow. A bright glow right round the sun, on top of Anisotropy's broader one (the sun
        // only: Point and Spot lights keep Anisotropy alone). More: a bigger blowout. 0: none. (0 to 1)
        float glow = 0.5f;
        // Max Distance. How far from the camera the fog is lit by the scene's lights and the sky, with
        // shadows (light shafts). Beyond, it is lit by the sun and the sky without shadows, out to the
        // horizon. (1 to 100000)
        float maxDistance = 128.0f;
        // The choices for Quality.
        enum class Quality : int32_t { Global, Low, Medium, High, Ultra, Custom };
        // Quality. How finely the lit fog is computed, trading frame time and memory for detail. Global
        // (the default): the game's graphics settings' Fog Quality (Edit > Graphics Settings > Fog
        // Quality in the editor; a game's settings page changes it), so players choose. The others are
        // this fog's own, whatever the player chooses. Low: coarse, about a quarter of Medium's frame
        // time; about 30 MB of video memory rendering 1920 x 1080. Medium: half High's slices along the
        // view, about half its frame time; about 110 MB. High: sharp shafts and fog edges along the
        // view; about 225 MB. Ultra: High with cells half the size on screen (4 px), the sharpest
        // edges, at about four times High's frame time; about 900 MB. The memory falls with the pixels
        // rendered: about a third of these at Balanced Resolution. Each takes one light sample per cell
        // per frame, averaged over the frames. Custom: set each below (more Rays per Cell for moving or
        // flickering lights).
        Quality quality = Quality::Global;
        // Cell Size. Screen pixels per fog cell, across and down. Smaller: sharper shafts and fog edges
        // on screen; halving it costs four times the frame time and memory. (4 to 32)
        int cellSize = 8;
        // Slice Count. Fog cells in depth, from the camera to Max Distance (thin near the camera, thick
        // far away). More: sharper shafts and fog edges along the view; frame time and memory grow with
        // it. (16 to 256)
        int sliceCount = 64;
        // Rays per Cell. Light samples per fog cell each frame, each with its own shadow ray (the
        // presets take 1). More: less grain, and moving or flickering lights settle faster; the
        // lighting pass's frame time grows with it (memory doesn't). (1 to 16)
        int raysPerCell = 4;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc HeightFog_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::HeightFog, enabled)) },
        { "attenuationDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeightFog, attenuationDistance)) },
        { "baseHeight", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeightFog, baseHeight)) },
        { "maximumHeight", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeightFog, maximumHeight)) },
        { "albedo", FieldType::Color, static_cast<uint32_t>(offsetof(ray::HeightFog, albedo)) },
        { "anisotropy", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeightFog, anisotropy)) },
        { "glow", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeightFog, glow)) },
        { "maxDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeightFog, maxDistance)) },
        { "quality", FieldType::Int, static_cast<uint32_t>(offsetof(ray::HeightFog, quality)) },
        { "cellSize", FieldType::Int, static_cast<uint32_t>(offsetof(ray::HeightFog, cellSize)) },
        { "sliceCount", FieldType::Int, static_cast<uint32_t>(offsetof(ray::HeightFog, sliceCount)) },
        { "raysPerCell", FieldType::Int, static_cast<uint32_t>(offsetof(ray::HeightFog, raysPerCell)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::HeightFog) == 64 && offsetof(ray::HeightFog, rayObject) == 56, "the engine lays HeightFog out this way");
    inline ComponentDesc HeightFog_rayDesc = { "engine:HeightFog", static_cast<uint32_t>(sizeof(ray::HeightFog)),
        static_cast<uint32_t>(alignof(ray::HeightFog)), nullptr, HeightFog_rayFields, 12, nullptr };
    }
    // (The engine's: what HeightFog is, for Get<HeightFog>.)
    inline detail::ComponentDesc* RayComponentDesc(HeightFog*) { return &detail::HeightFog_rayDesc; }

    // The Directional Light component (in files: DirectionalLight).
    struct DirectionalLight
    {
        // Enabled. Switch the light on or off.
        bool enabled = true;
        // Colour. The light's colour (a warm white by default, as late-morning sun), on top of its
        // Temperature.
        Color colour = { 1.0f, 0.959999979f, 0.899999976f };
        // Temperature. Its colour temperature, in Kelvin, as lighting is specified: 1,900 a candle,
        // 2,700 a household bulb, 4,000 an office, 5,500 to 6,500 daylight, 10,000 and up a clear blue
        // sky. 6,500 (the default) is white: the light as its Colour alone. Colour tints it on top, as
        // a coloured gel in front of the lamp; only the hue changes, never the brightness. (1700 to
        // 20000)
        float temperature = 6500.0f;
        // Intensity. How bright: what a surface facing the light receives, on the same scale as
        // emissive materials and lamps (relative units). 10 lights a white wall brightly without
        // blowing it out. (0 to 100000)
        float intensity = 10.0f;
        // Angular Diameter. How big the sun looks in the sky, and in mirrors, glass and water. 0.53 is
        // the real sun's. Its shadows follow it unless Shadow Angle is set. (0.1 to 20)
        float angularDiameter = 0.529999971f;
        // Shadow Angle. How soft the sun's shadows are, as if it were this wide, without a bigger sun
        // in the sky: sunlight scattered by haze. Bigger: softer shadows, blurrier further from what
        // casts them. 0: as wide as Angular Diameter. Costs nothing extra. (0 to 30)
        float shadowAngle = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc DirectionalLight_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::DirectionalLight, enabled)) },
        { "colour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::DirectionalLight, colour)) },
        { "temperature", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DirectionalLight, temperature)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DirectionalLight, intensity)) },
        { "angularDiameter", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DirectionalLight, angularDiameter)) },
        { "shadowAngle", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DirectionalLight, shadowAngle)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::DirectionalLight) == 40 && offsetof(ray::DirectionalLight, rayObject) == 32, "the engine lays DirectionalLight out this way");
    inline ComponentDesc DirectionalLight_rayDesc = { "engine:DirectionalLight", static_cast<uint32_t>(sizeof(ray::DirectionalLight)),
        static_cast<uint32_t>(alignof(ray::DirectionalLight)), nullptr, DirectionalLight_rayFields, 6, nullptr };
    }
    // (The engine's: what DirectionalLight is, for Get<DirectionalLight>.)
    inline detail::ComponentDesc* RayComponentDesc(DirectionalLight*) { return &detail::DirectionalLight_rayDesc; }

    // The Point Light component (in files: PointLight).
    struct PointLight
    {
        // Enabled. Switch the light on or off.
        bool enabled = true;
        // Colour. The light's colour (a warm bulb by default), on top of its Temperature.
        Color colour = { 1.0f, 0.920000017f, 0.800000012f };
        // Temperature. Its colour temperature, in Kelvin, as lighting is specified: 1,900 a candle,
        // 2,700 a household bulb, 4,000 an office, 5,500 to 6,500 daylight, 10,000 and up a clear blue
        // sky. 6,500 (the default) is white: the light as its Colour alone. Colour tints it on top, as
        // a coloured gel in front of the lamp; only the hue changes, never the brightness. (1700 to
        // 20000)
        float temperature = 6500.0f;
        // Intensity. How bright: what a surface facing the light 1 m away receives (a quarter of it at
        // 2 m), on the same scale as the sun and emissive materials (relative units). (0 to 100000)
        float intensity = 10.0f;
        // Radius. The size of the glowing sphere the light comes from: bigger gives softer shadows and
        // broader highlights. The sphere itself isn't drawn (give the lamp a mesh for that). (0.001 to
        // 10)
        float radius = 0.0500000007f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc PointLight_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::PointLight, enabled)) },
        { "colour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::PointLight, colour)) },
        { "temperature", FieldType::Float, static_cast<uint32_t>(offsetof(ray::PointLight, temperature)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::PointLight, intensity)) },
        { "radius", FieldType::Float, static_cast<uint32_t>(offsetof(ray::PointLight, radius)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::PointLight) == 40 && offsetof(ray::PointLight, rayObject) == 32, "the engine lays PointLight out this way");
    inline ComponentDesc PointLight_rayDesc = { "engine:PointLight", static_cast<uint32_t>(sizeof(ray::PointLight)),
        static_cast<uint32_t>(alignof(ray::PointLight)), nullptr, PointLight_rayFields, 5, nullptr };
    }
    // (The engine's: what PointLight is, for Get<PointLight>.)
    inline detail::ComponentDesc* RayComponentDesc(PointLight*) { return &detail::PointLight_rayDesc; }

    // The Spot Light component (in files: SpotLight).
    struct SpotLight
    {
        // Enabled. Switch the light on or off.
        bool enabled = true;
        // Colour. The light's colour (a warm bulb by default), on top of its Temperature.
        Color colour = { 1.0f, 0.920000017f, 0.800000012f };
        // Temperature. Its colour temperature, in Kelvin, as lighting is specified: 1,900 a candle,
        // 2,700 a household bulb, 4,000 an office, 5,500 to 6,500 daylight, 10,000 and up a clear blue
        // sky. 6,500 (the default) is white: the light as its Colour alone. Colour tints it on top, as
        // a coloured gel in front of the lamp; only the hue changes, never the brightness. (1700 to
        // 20000)
        float temperature = 6500.0f;
        // Intensity. How bright: what a surface facing the light 1 m away receives (a quarter of it at
        // 2 m), on the same scale as the sun and emissive materials (relative units). (0 to 100000)
        float intensity = 10.0f;
        // Radius. The size of the glowing sphere the light comes from: bigger gives softer shadows and
        // broader highlights. The sphere itself isn't drawn (give the lamp a mesh for that). (0.001 to
        // 10)
        float radius = 0.0500000007f;
        // Spot Angle. How wide the cone of light is, edge to edge. It shines along its forward (+Z). (1
        // to 179)
        float spotAngle = 45.0f;
        // Inner Angle. Inside this cone the light is full; between it and Spot Angle it fades out.
        // Equal to Spot Angle: a hard edge. (0 to 179)
        float innerAngle = 30.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc SpotLight_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::SpotLight, enabled)) },
        { "colour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::SpotLight, colour)) },
        { "temperature", FieldType::Float, static_cast<uint32_t>(offsetof(ray::SpotLight, temperature)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::SpotLight, intensity)) },
        { "radius", FieldType::Float, static_cast<uint32_t>(offsetof(ray::SpotLight, radius)) },
        { "spotAngle", FieldType::Float, static_cast<uint32_t>(offsetof(ray::SpotLight, spotAngle)) },
        { "innerAngle", FieldType::Float, static_cast<uint32_t>(offsetof(ray::SpotLight, innerAngle)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::SpotLight) == 48 && offsetof(ray::SpotLight, rayObject) == 40, "the engine lays SpotLight out this way");
    inline ComponentDesc SpotLight_rayDesc = { "engine:SpotLight", static_cast<uint32_t>(sizeof(ray::SpotLight)),
        static_cast<uint32_t>(alignof(ray::SpotLight)), nullptr, SpotLight_rayFields, 7, nullptr };
    }
    // (The engine's: what SpotLight is, for Get<SpotLight>.)
    inline detail::ComponentDesc* RayComponentDesc(SpotLight*) { return &detail::SpotLight_rayDesc; }

    // The Sky component (in files: Sky).
    struct Sky
    {
        // Enabled. Switch the sky on or off (off: black).
        bool enabled = true;
        // Intensity. How bright the sky is: times whatever its Shader draws. Earth's air follows the
        // Directional Light: turn the sun down and it dims with it. (0 to 100)
        float intensity = 1.0f;
        // Sun Through Air. The Directional Light shines through the air as the sky does: dimmer and
        // redder low in the sky, gone below the horizon (Sky Atmosphere's air, its Haze; a clear day's
        // for any other sky). Off: the light keeps its Colour and Intensity wherever it is.
        bool sunThroughAir = true;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Sky_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Sky, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Sky, intensity)) },
        { "sunThroughAir", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Sky, sunThroughAir)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Sky) == 24 && offsetof(ray::Sky, rayObject) == 16, "the engine lays Sky out this way");
    inline ComponentDesc Sky_rayDesc = { "engine:Sky", static_cast<uint32_t>(sizeof(ray::Sky)),
        static_cast<uint32_t>(alignof(ray::Sky)), nullptr, Sky_rayFields, 3, nullptr };
    }
    // (The engine's: what Sky is, for Get<Sky>.)
    inline detail::ComponentDesc* RayComponentDesc(Sky*) { return &detail::Sky_rayDesc; }

    // The Clouds component (in files: Clouds).
    struct Clouds
    {
        // Enabled. Switch the clouds on or off.
        bool enabled = true;
        // Altitude. How high the cloud layer is, in metres above the scene's ground level (y = 0).
        // Higher clouds look smaller and move more slowly across the sky; their shadows fall further
        // from under them when the sun is low. With the Clouds shader (volumetric), where their bases
        // are. (100 to 20000)
        float altitude = 2000.0f;
        // Thickness. With the Clouds shader (or another volumetric one): how deep the sky the clouds
        // fill is, in metres above Altitude; towering clouds reach up to its top. Clouds Simple, a flat
        // layer, ignores it. (100 to 15000)
        float thickness = 2500.0f;
        // Shadows. How much of the sun the clouds' shadows take: 1 as thick as the clouds are, 0 no
        // shadows (the default). They fall on everything the sun lights, the fog included, and drift
        // with the clouds. (0 to 1)
        float shadows = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Clouds_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Clouds, enabled)) },
        { "altitude", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Clouds, altitude)) },
        { "thickness", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Clouds, thickness)) },
        { "shadows", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Clouds, shadows)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Clouds) == 24 && offsetof(ray::Clouds, rayObject) == 16, "the engine lays Clouds out this way");
    inline ComponentDesc Clouds_rayDesc = { "engine:Clouds", static_cast<uint32_t>(sizeof(ray::Clouds)),
        static_cast<uint32_t>(alignof(ray::Clouds)), nullptr, Clouds_rayFields, 4, nullptr };
    }
    // (The engine's: what Clouds is, for Get<Clouds>.)
    inline detail::ComponentDesc* RayComponentDesc(Clouds*) { return &detail::Clouds_rayDesc; }

    // The Exposure component (in files: Exposure).
    struct Exposure
    {
        // Enabled. Switch it on or off (off: exposure 0).
        bool enabled = true;
        // The choices for Mode.
        enum class Mode : int32_t { Fixed, Automatic };
        // Mode. Fixed: the Exposure as set. Automatic: measured from the image every frame, so a dark
        // cave and a sunny field both look right, changing over a moment as eyes adapt; the Exposure is
        // then added to what's measured (+1: everything a stop brighter than it would be).
        Mode mode = Mode::Fixed;
        // Exposure. How bright the image is made, in stops: +1 twice as bright, -1 half. Light is in
        // relative units (the sun's Intensity, emissive materials), so 0 suits most scenes; a night
        // scene might want +2, a blinding desert -1. With Mode Automatic: added to what's measured.
        // (-16 to 16)
        float exposure = 0.0f;
        // Minimum. Automatic: the least exposure it uses, in stops (the brightest scene's). (-16 to 16)
        float minimum = -6.0f;
        // Maximum. Automatic: the most exposure it uses, in stops (the darkest scene's: lower it to
        // keep night dark). (-16 to 16)
        float maximum = 6.0f;
        // Adapt to Light. Automatic: how fast it darkens when the scene gets brighter (walking out of a
        // cave). Higher: quicker. (0.05 to 20)
        float adaptToLight = 3.0f;
        // Adapt to Dark. Automatic: how fast it brightens when the scene gets darker (walking into
        // one). Eyes are slower at this. (0.05 to 20)
        float adaptToDark = 1.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Exposure_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Exposure, enabled)) },
        { "mode", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Exposure, mode)) },
        { "exposure", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Exposure, exposure)) },
        { "minimum", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Exposure, minimum)) },
        { "maximum", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Exposure, maximum)) },
        { "adaptToLight", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Exposure, adaptToLight)) },
        { "adaptToDark", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Exposure, adaptToDark)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Exposure) == 40 && offsetof(ray::Exposure, rayObject) == 32, "the engine lays Exposure out this way");
    inline ComponentDesc Exposure_rayDesc = { "engine:Exposure", static_cast<uint32_t>(sizeof(ray::Exposure)),
        static_cast<uint32_t>(alignof(ray::Exposure)), nullptr, Exposure_rayFields, 7, nullptr };
    }
    // (The engine's: what Exposure is, for Get<Exposure>.)
    inline detail::ComponentDesc* RayComponentDesc(Exposure*) { return &detail::Exposure_rayDesc; }

    // The Tone Mapping component (in files: ToneMapping).
    struct ToneMapping
    {
        // Enabled. Switch it on or off (off: AgX).
        bool enabled = true;
        // The choices for Mode.
        enum class Mode : int32_t { AgX, Neutral, ACES, None, Reinhard };
        // Mode. How the scene's light becomes what the screen shows. AgX (the default, as Blender's):
        // bright, saturated lights fade gracefully to white instead of clipping to a flat colour.
        // Neutral (Khronos PBR Neutral): colours stay exactly as authored up to the highlights, for
        // judging materials. ACES: the familiar filmic look, more contrast and saturation. None:
        // clipped at white. Reinhard: the engine's first curve, soft and flat in the highlights.
        Mode mode = Mode::AgX;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ToneMapping_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::ToneMapping, enabled)) },
        { "mode", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ToneMapping, mode)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ToneMapping) == 16 && offsetof(ray::ToneMapping, rayObject) == 8, "the engine lays ToneMapping out this way");
    inline ComponentDesc ToneMapping_rayDesc = { "engine:ToneMapping", static_cast<uint32_t>(sizeof(ray::ToneMapping)),
        static_cast<uint32_t>(alignof(ray::ToneMapping)), nullptr, ToneMapping_rayFields, 2, nullptr };
    }
    // (The engine's: what ToneMapping is, for Get<ToneMapping>.)
    inline detail::ComponentDesc* RayComponentDesc(ToneMapping*) { return &detail::ToneMapping_rayDesc; }

    // The Bloom component (in files: Bloom).
    struct Bloom
    {
        // Enabled. Switch it on or off (off: no bloom).
        bool enabled = true;
        // Intensity. How strong the glow is: how much of the image is the blurred glow, so bright
        // things glow most (the sun, lamps, emissive surfaces). 0: none. (0 to 1)
        float intensity = 0.100000001f;
        // Scatter. How far the glow spreads: low keeps it tight around bright things, high spreads a
        // wide haze. (0 to 1)
        float scatter = 0.699999988f;
        // Tint. The glow's colour.
        Color tint = { 1.0f, 1.0f, 1.0f };
        // Threshold. Only light brighter than this glows. 0 (the default): everything glows a little,
        // in proportion to its brightness, as through a real lens. Raise it to keep the glow to the
        // brightest things. (0 to 100)
        float threshold = 0.0f;
        // Lens Dirt Intensity. How strongly the Lens Dirt shows in the glow. 0: not at all. (0 to 20)
        float dirtIntensity = 0.0f;
        // Halation. A tight reddish glow around the brightest edges (the sun against a dune, a lamp),
        // as film gives when light bounces off its back and exposes its red layer again. 0: none; 0.3
        // to 1 for a film look. (0 to 4)
        float halation = 0.0f;
        // Halation Colour. The halation's colour: film's is red to orange.
        Color halationColour = { 1.0f, 0.25f, 0.0799999982f };
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Bloom_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Bloom, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Bloom, intensity)) },
        { "scatter", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Bloom, scatter)) },
        { "tint", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Bloom, tint)) },
        { "threshold", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Bloom, threshold)) },
        { "dirtIntensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Bloom, dirtIntensity)) },
        { "halation", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Bloom, halation)) },
        { "halationColour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Bloom, halationColour)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Bloom) == 56 && offsetof(ray::Bloom, rayObject) == 48, "the engine lays Bloom out this way");
    inline ComponentDesc Bloom_rayDesc = { "engine:Bloom", static_cast<uint32_t>(sizeof(ray::Bloom)),
        static_cast<uint32_t>(alignof(ray::Bloom)), nullptr, Bloom_rayFields, 8, nullptr };
    }
    // (The engine's: what Bloom is, for Get<Bloom>.)
    inline detail::ComponentDesc* RayComponentDesc(Bloom*) { return &detail::Bloom_rayDesc; }

    // The Post Shader component (in files: PostShader).
    struct PostShader
    {
        // Enabled. Switch the effect on or off.
        bool enabled = true;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc PostShader_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::PostShader, enabled)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::PostShader) == 16 && offsetof(ray::PostShader, rayObject) == 8, "the engine lays PostShader out this way");
    inline ComponentDesc PostShader_rayDesc = { "engine:PostShader", static_cast<uint32_t>(sizeof(ray::PostShader)),
        static_cast<uint32_t>(alignof(ray::PostShader)), nullptr, PostShader_rayFields, 1, nullptr };
    }
    // (The engine's: what PostShader is, for Get<PostShader>.)
    inline detail::ComponentDesc* RayComponentDesc(PostShader*) { return &detail::PostShader_rayDesc; }

    namespace detail
    {
        // The Compute Pass component (in files: ComputePass): its fields (ray::ComputePass adds its
        // calls).
        struct ComputePassFields
        {
            // Enabled. Switch the pass on or off. Off, it runs nothing and keeps what it made; on
            // again, its `once` kernels run again.
            bool enabled = true;
            // The choices for When.
            enum class When : int32_t { BeforeRendering, BeforePost, AfterPost };
            // When. Where in the frame its kernels run. Before Rendering (the default): before anything
            // is drawn, so every shader reads what it makes this frame (a simulation). Before Post:
            // after the picture is lit and cleaned of noise, before exposure, bloom and tone mapping:
            // its kernels can read and change the light (ReadPicture, WritePicture) and see what each
            // pixel shows (FrameSurfaceAt). After Post: the finished picture, before the project's Post
            // shader and the interface. Every point can trace rays into the scene (TraceScene). The two
            // after rendering run only in the final picture (not in the debug views), and Before Post
            // not in the reference renderer.
            When when = When::BeforeRendering;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc ComputePassFields_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ComputePassFields, enabled)) },
        { "when", FieldType::Int, static_cast<uint32_t>(offsetof(ComputePassFields, when)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ComputePassFields) == 16 && offsetof(ComputePassFields, rayObject) == 8, "the engine lays ComputePass out this way");
    inline ComponentDesc ComputePassFields_rayDesc = { "engine:ComputePass", static_cast<uint32_t>(sizeof(ComputePassFields)),
        static_cast<uint32_t>(alignof(ComputePassFields)), nullptr, ComputePassFields_rayFields, 2, nullptr };
    }

    // The Surface Effect component (in files: SurfaceEffect).
    struct SurfaceEffect
    {
        // Enabled. Switch the effect on or off. Off, it costs nothing.
        bool enabled = true;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc SurfaceEffect_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::SurfaceEffect, enabled)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::SurfaceEffect) == 16 && offsetof(ray::SurfaceEffect, rayObject) == 8, "the engine lays SurfaceEffect out this way");
    inline ComponentDesc SurfaceEffect_rayDesc = { "engine:SurfaceEffect", static_cast<uint32_t>(sizeof(ray::SurfaceEffect)),
        static_cast<uint32_t>(alignof(ray::SurfaceEffect)), nullptr, SurfaceEffect_rayFields, 1, nullptr };
    }
    // (The engine's: what SurfaceEffect is, for Get<SurfaceEffect>.)
    inline detail::ComponentDesc* RayComponentDesc(SurfaceEffect*) { return &detail::SurfaceEffect_rayDesc; }

    // The White Balance component (in files: WhiteBalance).
    struct WhiteBalance
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Temperature. Warmer (yellower, as late afternoon light) above 0, cooler (bluer) below. (-100
        // to 100)
        float temperature = 0.0f;
        // Tint. More magenta above 0, greener below: for evening out a green or pink cast. (-100 to
        // 100)
        float tint = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc WhiteBalance_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::WhiteBalance, enabled)) },
        { "temperature", FieldType::Float, static_cast<uint32_t>(offsetof(ray::WhiteBalance, temperature)) },
        { "tint", FieldType::Float, static_cast<uint32_t>(offsetof(ray::WhiteBalance, tint)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::WhiteBalance) == 24 && offsetof(ray::WhiteBalance, rayObject) == 16, "the engine lays WhiteBalance out this way");
    inline ComponentDesc WhiteBalance_rayDesc = { "engine:WhiteBalance", static_cast<uint32_t>(sizeof(ray::WhiteBalance)),
        static_cast<uint32_t>(alignof(ray::WhiteBalance)), nullptr, WhiteBalance_rayFields, 3, nullptr };
    }
    // (The engine's: what WhiteBalance is, for Get<WhiteBalance>.)
    inline detail::ComponentDesc* RayComponentDesc(WhiteBalance*) { return &detail::WhiteBalance_rayDesc; }

    // The Colour Adjustments component (in files: ColourAdjustments).
    struct ColourAdjustments
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Contrast. Spreads the brights and darks further from middle grey (above 0) or draws them in
        // (below). (-100 to 100)
        float contrast = 0.0f;
        // Colour Filter. Multiplies the light, as a coloured filter over the lens. White: none.
        Color colourFilter = { 1.0f, 1.0f, 1.0f };
        // Hue Shift. Turns every colour around the colour wheel by this many degrees (greys stay grey).
        // (-180 to 180)
        float hueShift = 0.0f;
        // Saturation. How colourful: -100 is black and white, 100 twice as colourful. (-100 to 100)
        float saturation = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ColourAdjustments_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::ColourAdjustments, enabled)) },
        { "contrast", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ColourAdjustments, contrast)) },
        { "colourFilter", FieldType::Color, static_cast<uint32_t>(offsetof(ray::ColourAdjustments, colourFilter)) },
        { "hueShift", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ColourAdjustments, hueShift)) },
        { "saturation", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ColourAdjustments, saturation)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ColourAdjustments) == 40 && offsetof(ray::ColourAdjustments, rayObject) == 32, "the engine lays ColourAdjustments out this way");
    inline ComponentDesc ColourAdjustments_rayDesc = { "engine:ColourAdjustments", static_cast<uint32_t>(sizeof(ray::ColourAdjustments)),
        static_cast<uint32_t>(alignof(ray::ColourAdjustments)), nullptr, ColourAdjustments_rayFields, 5, nullptr };
    }
    // (The engine's: what ColourAdjustments is, for Get<ColourAdjustments>.)
    inline detail::ComponentDesc* RayComponentDesc(ColourAdjustments*) { return &detail::ColourAdjustments_rayDesc; }

    // The Channel Mixer component (in files: ChannelMixer).
    struct ChannelMixer
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Red. How much of the light's red, green and blue makes the red shown. 1, 0, 0: as it is.
        Vec3 red = { 1.0f, 0.0f, 0.0f };
        // Green. How much of the light's red, green and blue makes the green shown. 0, 1, 0: as it is.
        Vec3 green = { 0.0f, 1.0f, 0.0f };
        // Blue. How much of the light's red, green and blue makes the blue shown. 0, 0, 1: as it is.
        Vec3 blue = { 0.0f, 0.0f, 1.0f };
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ChannelMixer_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::ChannelMixer, enabled)) },
        { "red", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::ChannelMixer, red)) },
        { "green", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::ChannelMixer, green)) },
        { "blue", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::ChannelMixer, blue)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ChannelMixer) == 48 && offsetof(ray::ChannelMixer, rayObject) == 40, "the engine lays ChannelMixer out this way");
    inline ComponentDesc ChannelMixer_rayDesc = { "engine:ChannelMixer", static_cast<uint32_t>(sizeof(ray::ChannelMixer)),
        static_cast<uint32_t>(alignof(ray::ChannelMixer)), nullptr, ChannelMixer_rayFields, 4, nullptr };
    }
    // (The engine's: what ChannelMixer is, for Get<ChannelMixer>.)
    inline detail::ComponentDesc* RayComponentDesc(ChannelMixer*) { return &detail::ChannelMixer_rayDesc; }

    // The Lift Gamma Gain component (in files: LiftGammaGain).
    struct LiftGammaGain
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Lift. Tints the darks most (white: none).
        Color lift = { 1.0f, 1.0f, 1.0f };
        // Lift Offset. Raises the darks (above 0: blacks become grey) or crushes them (below). (-1 to
        // 1)
        float liftOffset = 0.0f;
        // Gamma. Tints the midtones most (white: none).
        Color gamma = { 1.0f, 1.0f, 1.0f };
        // Gamma Offset. Brightens the midtones (above 0) or darkens them, black and white staying put.
        // (-1 to 1)
        float gammaOffset = 0.0f;
        // Gain. Tints the brights most (white: none).
        Color gain = { 1.0f, 1.0f, 1.0f };
        // Gain Offset. Brightens everything, the brights most (above 0), or darkens it. (-1 to 1)
        float gainOffset = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc LiftGammaGain_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::LiftGammaGain, enabled)) },
        { "lift", FieldType::Color, static_cast<uint32_t>(offsetof(ray::LiftGammaGain, lift)) },
        { "liftOffset", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LiftGammaGain, liftOffset)) },
        { "gamma", FieldType::Color, static_cast<uint32_t>(offsetof(ray::LiftGammaGain, gamma)) },
        { "gammaOffset", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LiftGammaGain, gammaOffset)) },
        { "gain", FieldType::Color, static_cast<uint32_t>(offsetof(ray::LiftGammaGain, gain)) },
        { "gainOffset", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LiftGammaGain, gainOffset)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::LiftGammaGain) == 64 && offsetof(ray::LiftGammaGain, rayObject) == 56, "the engine lays LiftGammaGain out this way");
    inline ComponentDesc LiftGammaGain_rayDesc = { "engine:LiftGammaGain", static_cast<uint32_t>(sizeof(ray::LiftGammaGain)),
        static_cast<uint32_t>(alignof(ray::LiftGammaGain)), nullptr, LiftGammaGain_rayFields, 7, nullptr };
    }
    // (The engine's: what LiftGammaGain is, for Get<LiftGammaGain>.)
    inline detail::ComponentDesc* RayComponentDesc(LiftGammaGain*) { return &detail::LiftGammaGain_rayDesc; }

    // The Shadows Midtones Highlights component (in files: ShadowsMidtonesHighlights).
    struct ShadowsMidtonesHighlights
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Shadows. Tints the dark part of the image (below about 30% brightness on screen). White:
        // none.
        Color shadows = { 1.0f, 1.0f, 1.0f };
        // Shadows Offset. Brightens (above 0) or darkens the dark part, in stops. (-2 to 2)
        float shadowsOffset = 0.0f;
        // Midtones. Tints the middle of the range. White: none.
        Color midtones = { 1.0f, 1.0f, 1.0f };
        // Midtones Offset. Brightens (above 0) or darkens the middle of the range, in stops. (-2 to 2)
        float midtonesOffset = 0.0f;
        // Highlights. Tints the bright part (above about 55% brightness on screen). White: none.
        Color highlights = { 1.0f, 1.0f, 1.0f };
        // Highlights Offset. Brightens (above 0) or darkens the bright part, in stops. (-2 to 2)
        float highlightsOffset = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ShadowsMidtonesHighlights_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::ShadowsMidtonesHighlights, enabled)) },
        { "shadows", FieldType::Color, static_cast<uint32_t>(offsetof(ray::ShadowsMidtonesHighlights, shadows)) },
        { "shadowsOffset", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ShadowsMidtonesHighlights, shadowsOffset)) },
        { "midtones", FieldType::Color, static_cast<uint32_t>(offsetof(ray::ShadowsMidtonesHighlights, midtones)) },
        { "midtonesOffset", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ShadowsMidtonesHighlights, midtonesOffset)) },
        { "highlights", FieldType::Color, static_cast<uint32_t>(offsetof(ray::ShadowsMidtonesHighlights, highlights)) },
        { "highlightsOffset", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ShadowsMidtonesHighlights, highlightsOffset)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ShadowsMidtonesHighlights) == 64 && offsetof(ray::ShadowsMidtonesHighlights, rayObject) == 56, "the engine lays ShadowsMidtonesHighlights out this way");
    inline ComponentDesc ShadowsMidtonesHighlights_rayDesc = { "engine:ShadowsMidtonesHighlights", static_cast<uint32_t>(sizeof(ray::ShadowsMidtonesHighlights)),
        static_cast<uint32_t>(alignof(ray::ShadowsMidtonesHighlights)), nullptr, ShadowsMidtonesHighlights_rayFields, 7, nullptr };
    }
    // (The engine's: what ShadowsMidtonesHighlights is, for Get<ShadowsMidtonesHighlights>.)
    inline detail::ComponentDesc* RayComponentDesc(ShadowsMidtonesHighlights*) { return &detail::ShadowsMidtonesHighlights_rayDesc; }

    // The Split Toning component (in files: SplitToning).
    struct SplitToning
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Shadows. The colour the darks lean towards (a soft light blend). Middle grey: none.
        Color shadows = { 0.214000002f, 0.214000002f, 0.214000002f };
        // Highlights. The colour the brights lean towards. Middle grey: none.
        Color highlights = { 0.214000002f, 0.214000002f, 0.214000002f };
        // Balance. Where one colour gives way to the other: above 0 the shadows' colour reaches further
        // up, below the highlights' further down. (-100 to 100)
        float balance = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc SplitToning_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::SplitToning, enabled)) },
        { "shadows", FieldType::Color, static_cast<uint32_t>(offsetof(ray::SplitToning, shadows)) },
        { "highlights", FieldType::Color, static_cast<uint32_t>(offsetof(ray::SplitToning, highlights)) },
        { "balance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::SplitToning, balance)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::SplitToning) == 40 && offsetof(ray::SplitToning, rayObject) == 32, "the engine lays SplitToning out this way");
    inline ComponentDesc SplitToning_rayDesc = { "engine:SplitToning", static_cast<uint32_t>(sizeof(ray::SplitToning)),
        static_cast<uint32_t>(alignof(ray::SplitToning)), nullptr, SplitToning_rayFields, 4, nullptr };
    }
    // (The engine's: what SplitToning is, for Get<SplitToning>.)
    inline detail::ComponentDesc* RayComponentDesc(SplitToning*) { return &detail::SplitToning_rayDesc; }

    // The Colour Lookup component (in files: ColourLookup).
    struct ColourLookup
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Contribution. How much of the lookup's colours to use: 1 all, 0 none. (0 to 1)
        float contribution = 1.0f;
        // The choices for Input.
        enum class Input : int32_t { ScreenColours, FilmLogCineon };
        // Input. What the table expects. Screen Colours: a finished picture's (most looks made for
        // video, Rec709). Film Log (Cineon): film scanned to log, as print film emulations (Kodak 2383
        // and the like) and tables named "Cineon" or "log" expect; the table then stands in for the
        // tone curve. If a table looks far too dark and contrasty, it wants Film Log.
        Input input = Input::ScreenColours;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ColourLookup_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::ColourLookup, enabled)) },
        { "contribution", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ColourLookup, contribution)) },
        { "input", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ColourLookup, input)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ColourLookup) == 24 && offsetof(ray::ColourLookup, rayObject) == 16, "the engine lays ColourLookup out this way");
    inline ComponentDesc ColourLookup_rayDesc = { "engine:ColourLookup", static_cast<uint32_t>(sizeof(ray::ColourLookup)),
        static_cast<uint32_t>(alignof(ray::ColourLookup)), nullptr, ColourLookup_rayFields, 3, nullptr };
    }
    // (The engine's: what ColourLookup is, for Get<ColourLookup>.)
    inline detail::ComponentDesc* RayComponentDesc(ColourLookup*) { return &detail::ColourLookup_rayDesc; }

    // The Vignette component (in files: Vignette).
    struct Vignette
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Intensity. How much the edges and corners darken, as through a real lens. 0: none. (0 to 1)
        float intensity = 0.300000012f;
        // Smoothness. How gradual the darkening is: low a soft wide falloff, high a firmer edge. (0.01
        // to 1)
        float smoothness = 0.200000003f;
        // Colour. What the edges darken towards. Black: plain darkening.
        Color colour = { 0.0f, 0.0f, 0.0f };
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Vignette_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Vignette, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Vignette, intensity)) },
        { "smoothness", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Vignette, smoothness)) },
        { "colour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Vignette, colour)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Vignette) == 32 && offsetof(ray::Vignette, rayObject) == 24, "the engine lays Vignette out this way");
    inline ComponentDesc Vignette_rayDesc = { "engine:Vignette", static_cast<uint32_t>(sizeof(ray::Vignette)),
        static_cast<uint32_t>(alignof(ray::Vignette)), nullptr, Vignette_rayFields, 4, nullptr };
    }
    // (The engine's: what Vignette is, for Get<Vignette>.)
    inline detail::ComponentDesc* RayComponentDesc(Vignette*) { return &detail::Vignette_rayDesc; }

    // The Chromatic Aberration component (in files: ChromaticAberration).
    struct ChromaticAberration
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Intensity. Colour fringes towards the edges of the screen, as a cheap lens bends red and blue
        // light by different amounts. 0: none. (0 to 1)
        float intensity = 0.200000003f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ChromaticAberration_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::ChromaticAberration, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ChromaticAberration, intensity)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ChromaticAberration) == 16 && offsetof(ray::ChromaticAberration, rayObject) == 8, "the engine lays ChromaticAberration out this way");
    inline ComponentDesc ChromaticAberration_rayDesc = { "engine:ChromaticAberration", static_cast<uint32_t>(sizeof(ray::ChromaticAberration)),
        static_cast<uint32_t>(alignof(ray::ChromaticAberration)), nullptr, ChromaticAberration_rayFields, 2, nullptr };
    }
    // (The engine's: what ChromaticAberration is, for Get<ChromaticAberration>.)
    inline detail::ComponentDesc* RayComponentDesc(ChromaticAberration*) { return &detail::ChromaticAberration_rayDesc; }

    // The Film Grain component (in files: FilmGrain).
    struct FilmGrain
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Intensity. How strong the grain is: fine noise over the picture, new every frame, as film's.
        // 0: none. (0 to 1)
        float intensity = 0.200000003f;
        // Size. How big each speck is, in pixels. (1 to 8)
        float size = 1.5f;
        // Response. How much less grain the bright parts get: 0 the same everywhere, 1 none in white
        // (as film). (0 to 1)
        float response = 0.800000012f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc FilmGrain_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::FilmGrain, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::FilmGrain, intensity)) },
        { "size", FieldType::Float, static_cast<uint32_t>(offsetof(ray::FilmGrain, size)) },
        { "response", FieldType::Float, static_cast<uint32_t>(offsetof(ray::FilmGrain, response)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::FilmGrain) == 24 && offsetof(ray::FilmGrain, rayObject) == 16, "the engine lays FilmGrain out this way");
    inline ComponentDesc FilmGrain_rayDesc = { "engine:FilmGrain", static_cast<uint32_t>(sizeof(ray::FilmGrain)),
        static_cast<uint32_t>(alignof(ray::FilmGrain)), nullptr, FilmGrain_rayFields, 4, nullptr };
    }
    // (The engine's: what FilmGrain is, for Get<FilmGrain>.)
    inline detail::ComponentDesc* RayComponentDesc(FilmGrain*) { return &detail::FilmGrain_rayDesc; }

    // The Lens Distortion component (in files: LensDistortion).
    struct LensDistortion
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Intensity. Above 0, straight lines bow outward towards the edges (a wide lens's barrel
        // distortion); below, inward (pincushion). 0: none. (-1 to 1)
        float intensity = 0.25f;
        // Scale. Zooms in (above 1) to hide the stretched edges strong distortion leaves. (0.5 to 2)
        float scale = 1.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc LensDistortion_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::LensDistortion, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensDistortion, intensity)) },
        { "scale", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensDistortion, scale)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::LensDistortion) == 24 && offsetof(ray::LensDistortion, rayObject) == 16, "the engine lays LensDistortion out this way");
    inline ComponentDesc LensDistortion_rayDesc = { "engine:LensDistortion", static_cast<uint32_t>(sizeof(ray::LensDistortion)),
        static_cast<uint32_t>(alignof(ray::LensDistortion)), nullptr, LensDistortion_rayFields, 3, nullptr };
    }
    // (The engine's: what LensDistortion is, for Get<LensDistortion>.)
    inline detail::ComponentDesc* RayComponentDesc(LensDistortion*) { return &detail::LensDistortion_rayDesc; }

    // The Depth of Field component (in files: DepthOfField).
    struct DepthOfField
    {
        // Enabled. Switch it on or off. It costs about 0.2 to 0.4 ms at 1440p (Quality Medium), shown
        // in the Stats panel's Post effects: depth of field.
        bool enabled = true;
        // The choices for Focus.
        enum class Focus : int32_t { Manual, Centre };
        // Focus. Manual: sharp at the Focus Distance. Centre: sharp on whatever is in the middle of the
        // screen, the focus following it smoothly (as a camera's autofocus).
        Focus focus = Focus::Manual;
        // Focus Distance. How far away things are sharp, in metres. (0.1 to 10000)
        float focusDistance = 5.0f;
        // Focus Speed. Centre: how quickly the focus follows what's in the middle. Higher: quicker.
        // (0.1 to 30)
        float focusSpeed = 4.0f;
        // Aperture. The lens's f-number: lower blurs more and keeps less in focus (f/1.4 a portrait's
        // soft background, f/16 almost everything sharp). (0.7 to 32)
        float aperture = 1.79999995f;
        // Focal Length. The lens's focal length, as on a camera with a full-frame sensor: longer blurs
        // the background more. The view's width stays the camera's own field of view. (10 to 300)
        float focalLength = 50.0f;
        // Max Blur. The largest blur, in percent of the screen's height. Larger costs more. (0.1 to 5)
        float maxBlur = 1.5f;
        // The choices for Quality.
        enum class Quality : int32_t { Low, Medium, High };
        // Quality. How many neighbours each pixel's blur gathers: Low 16 (grainier large blurs), Medium
        // 32, High 64 (smoothest, about twice Medium's cost).
        Quality quality = Quality::Medium;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc DepthOfField_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::DepthOfField, enabled)) },
        { "focus", FieldType::Int, static_cast<uint32_t>(offsetof(ray::DepthOfField, focus)) },
        { "focusDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DepthOfField, focusDistance)) },
        { "focusSpeed", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DepthOfField, focusSpeed)) },
        { "aperture", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DepthOfField, aperture)) },
        { "focalLength", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DepthOfField, focalLength)) },
        { "maxBlur", FieldType::Float, static_cast<uint32_t>(offsetof(ray::DepthOfField, maxBlur)) },
        { "quality", FieldType::Int, static_cast<uint32_t>(offsetof(ray::DepthOfField, quality)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::DepthOfField) == 40 && offsetof(ray::DepthOfField, rayObject) == 32, "the engine lays DepthOfField out this way");
    inline ComponentDesc DepthOfField_rayDesc = { "engine:DepthOfField", static_cast<uint32_t>(sizeof(ray::DepthOfField)),
        static_cast<uint32_t>(alignof(ray::DepthOfField)), nullptr, DepthOfField_rayFields, 8, nullptr };
    }
    // (The engine's: what DepthOfField is, for Get<DepthOfField>.)
    inline detail::ComponentDesc* RayComponentDesc(DepthOfField*) { return &detail::DepthOfField_rayDesc; }

    // The Aspect Ratio component (in files: AspectRatio).
    struct AspectRatio
    {
        // Enabled. Switch it on or off (off: the screen's shape).
        bool enabled = true;
        // Shape. The picture's width to its height. Wider than the screen: black bars above and below
        // (a wide film's look); narrower: at the sides. 2.20 : 1 is 70 mm film's, 2.39 : 1 today's wide
        // cinema, 1.85 : 1 most other films, 4 : 3 old television. A game draws only the picture, so a
        // wide one is a little faster; the editor's Scene view shows the bars over the whole picture
        // (dimmed while editing).
        // One of: 0 2.20 : 1 (70 mm), 1 2.39 : 1 (wide cinema), 2 1.85 : 1, 3 16 : 9, 4 4 : 3, 5
        // Custom.
        int shape = 0;
        // Custom. Custom: the picture's width over its height. (0.5 to 4)
        float custom = 2.20000005f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc AspectRatio_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::AspectRatio, enabled)) },
        { "shape", FieldType::Int, static_cast<uint32_t>(offsetof(ray::AspectRatio, shape)) },
        { "custom", FieldType::Float, static_cast<uint32_t>(offsetof(ray::AspectRatio, custom)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::AspectRatio) == 24 && offsetof(ray::AspectRatio, rayObject) == 16, "the engine lays AspectRatio out this way");
    inline ComponentDesc AspectRatio_rayDesc = { "engine:AspectRatio", static_cast<uint32_t>(sizeof(ray::AspectRatio)),
        static_cast<uint32_t>(alignof(ray::AspectRatio)), nullptr, AspectRatio_rayFields, 3, nullptr };
    }
    // (The engine's: what AspectRatio is, for Get<AspectRatio>.)
    inline detail::ComponentDesc* RayComponentDesc(AspectRatio*) { return &detail::AspectRatio_rayDesc; }

    // The Heat Haze component (in files: HeatHaze).
    struct HeatHaze
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Intensity. How much the far scene shimmers, as air over hot ground bends light. 0: none. (0
        // to 1)
        float intensity = 0.300000012f;
        // Start Distance. Nearer than this, no shimmer. (0 to 10000)
        float startDistance = 20.0f;
        // Full Distance. From this far on, the shimmer is at its strongest (the horizon wobbles most).
        // (1 to 20000)
        float fullDistance = 400.0f;
        // Size. The ripples' size: 1 about a hundredth of the screen's height. (0.1 to 10)
        float size = 1.0f;
        // Speed. How fast the ripples rise and change. (0 to 10)
        float speed = 1.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc HeatHaze_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::HeatHaze, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeatHaze, intensity)) },
        { "startDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeatHaze, startDistance)) },
        { "fullDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeatHaze, fullDistance)) },
        { "size", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeatHaze, size)) },
        { "speed", FieldType::Float, static_cast<uint32_t>(offsetof(ray::HeatHaze, speed)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::HeatHaze) == 32 && offsetof(ray::HeatHaze, rayObject) == 24, "the engine lays HeatHaze out this way");
    inline ComponentDesc HeatHaze_rayDesc = { "engine:HeatHaze", static_cast<uint32_t>(sizeof(ray::HeatHaze)),
        static_cast<uint32_t>(alignof(ray::HeatHaze)), nullptr, HeatHaze_rayFields, 6, nullptr };
    }
    // (The engine's: what HeatHaze is, for Get<HeatHaze>.)
    inline detail::ComponentDesc* RayComponentDesc(HeatHaze*) { return &detail::HeatHaze_rayDesc; }

    // The Lens Flare component (in files: LensFlare).
    struct LensFlare
    {
        // Enabled. Switch it on or off.
        bool enabled = true;
        // Intensity. How strong the sun's flare is: faint shapes of the lens's iris along a line from
        // the sun through the middle of the screen, swinging round as the view turns, a haze and rays
        // round the sun. Faded as trees, rocks or hills cover the sun. A photograph's is faint: 0.1 to
        // 0.4. 0: none. (0 to 2)
        float intensity = 0.100000001f;
        // Ghosts. How many shapes along the line (reflections between the lens's glass). 0: only the
        // haze and rays. (0 to 8)
        int ghosts = 6;
        // Ghost Size. Times the ghosts' sizes. (0.2 to 3)
        float ghostSize = 1.0f;
        // Blades. The lens's iris: its ghosts are its shape. 0: round (a lens wide open); 5 to 9: a
        // polygon with that many sides (stopped down). The rays round the sun come from the same
        // blades. (0 to 9)
        int blades = 9;
        // Coating Colour. How coloured the ghosts are: a lens's coatings tint each reflection (greens,
        // purples, ambers). 0: the sun's colour only. (0 to 1)
        float coating = 0.600000024f;
        // Colour Fringe. Red and blue edges on each ghost, as glass bends colours differently. 0: none.
        // (0 to 1)
        float colourFringe = 0.5f;
        // Glow. A haze round the sun, as light scattered inside the lens. (0 to 2)
        float glow = 0.300000012f;
        // Starburst. Thin rays from the sun, two for each blade of the iris (none with Blades 0). 0:
        // none. (0 to 2)
        float starburst = 0.5f;
        // Tint. The flare's colour, on top of the sun's own.
        Color tint = { 1.0f, 1.0f, 1.0f };
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc LensFlare_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::LensFlare, enabled)) },
        { "intensity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensFlare, intensity)) },
        { "ghosts", FieldType::Int, static_cast<uint32_t>(offsetof(ray::LensFlare, ghosts)) },
        { "ghostSize", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensFlare, ghostSize)) },
        { "blades", FieldType::Int, static_cast<uint32_t>(offsetof(ray::LensFlare, blades)) },
        { "coating", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensFlare, coating)) },
        { "colourFringe", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensFlare, colourFringe)) },
        { "glow", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensFlare, glow)) },
        { "starburst", FieldType::Float, static_cast<uint32_t>(offsetof(ray::LensFlare, starburst)) },
        { "tint", FieldType::Color, static_cast<uint32_t>(offsetof(ray::LensFlare, tint)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::LensFlare) == 56 && offsetof(ray::LensFlare, rayObject) == 48, "the engine lays LensFlare out this way");
    inline ComponentDesc LensFlare_rayDesc = { "engine:LensFlare", static_cast<uint32_t>(sizeof(ray::LensFlare)),
        static_cast<uint32_t>(alignof(ray::LensFlare)), nullptr, LensFlare_rayFields, 10, nullptr };
    }
    // (The engine's: what LensFlare is, for Get<LensFlare>.)
    inline detail::ComponentDesc* RayComponentDesc(LensFlare*) { return &detail::LensFlare_rayDesc; }

    // The Wind component (in files: Wind).
    struct Wind
    {
        // Enabled. Switch it on or off (off: still air).
        bool enabled = true;
        // Direction. Which way it blows, in degrees around the up axis: 0 towards +Z, 90 towards +X. (0
        // to 360)
        float direction = 45.0f;
        // Strength. Its steady strength: 2 to 4 a gentle breeze, 10 a strong wind. Shaders' Lean and
        // Deform decide how much each thing moves for it. (0 to 30)
        float strength = 3.0f;
        // Gust Strength. How much stronger gusts make it, on top of Strength. (0 to 30)
        float gustStrength = 3.0f;
        // Gust Size. How big a gust is: the patches you see travelling across a field of grass. (0.5 to
        // 500)
        float gustSize = 12.0f;
        // Gust Speed. How fast gusts travel along the wind. (0 to 100)
        float gustSpeed = 6.0f;
        // Turbulence. Quick, small changes of strength and direction on top of the gusts (0: smooth).
        // (0 to 1)
        float turbulence = 0.300000012f;
        // Sway Distance. How far from the camera grass, trees and other leaning things sway. Past it
        // they stand still, fading out over the last fifth, which saves frame time (Stats: Lean): far
        // away the sway is smaller than a pixel. 0: everywhere. (0 to 2000)
        float swayDistance = 60.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Wind_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Wind, enabled)) },
        { "direction", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Wind, direction)) },
        { "strength", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Wind, strength)) },
        { "gustStrength", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Wind, gustStrength)) },
        { "gustSize", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Wind, gustSize)) },
        { "gustSpeed", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Wind, gustSpeed)) },
        { "turbulence", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Wind, turbulence)) },
        { "swayDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Wind, swayDistance)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Wind) == 40 && offsetof(ray::Wind, rayObject) == 32, "the engine lays Wind out this way");
    inline ComponentDesc Wind_rayDesc = { "engine:Wind", static_cast<uint32_t>(sizeof(ray::Wind)),
        static_cast<uint32_t>(alignof(ray::Wind)), nullptr, Wind_rayFields, 8, nullptr };
    }
    // (The engine's: what Wind is, for Get<Wind>.)
    inline detail::ComponentDesc* RayComponentDesc(Wind*) { return &detail::Wind_rayDesc; }

    // The Water component (in files: Water).
    struct Water
    {
        // Enabled. Switch the water on or off.
        bool enabled = true;
        // Underwater Bounces. How many times light bounces on its way from what you see through the
        // water (the seabed, rocks under it): fewer is faster and darker in the bounce light under
        // water, where the water dims it anyway. Global follows Edit > Graphics Settings > Bounces; a
        // number is never more than that (higher ones are greyed out). With several Waters, the lowest
        // set counts. Also counts for what's seen through solid glass.
        // One of: 0 Global, 1 1, 2 2, 3 3, 4 4.
        int underwaterBounces = 0;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Water_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Water, enabled)) },
        { "underwaterBounces", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Water, underwaterBounces)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Water) == 16 && offsetof(ray::Water, rayObject) == 8, "the engine lays Water out this way");
    inline ComponentDesc Water_rayDesc = { "engine:Water", static_cast<uint32_t>(sizeof(ray::Water)),
        static_cast<uint32_t>(alignof(ray::Water)), nullptr, Water_rayFields, 2, nullptr };
    }
    // (The engine's: what Water is, for Get<Water>.)
    inline detail::ComponentDesc* RayComponentDesc(Water*) { return &detail::Water_rayDesc; }

    namespace detail
    {
        // The Particle Emitter component (in files: ParticleEmitter): its fields (ray::ParticleEmitter
        // adds its calls).
        struct ParticleEmitterFields
        {
            // Enabled. Switch the emitter on or off (off: its particles are gone, and it costs
            // nothing).
            bool enabled = true;
            // Rate. How many particles it gives off a second. With Lifetime it sets how many are alive
            // at once (Rate times Lifetime), which is what they cost. (0 to 10000)
            float rate = 40.0f;
            // Burst. How many it gives off at once when it starts (an explosion's debris, a puff of
            // dust), on top of Rate; and again every Burst Every seconds if that's above 0. 0: no
            // bursts. For a burst alone, set Rate to 0. (0 to 10000)
            int burst = 0;
            // Burst Every. Seconds between bursts: 0 only one, when the emitter starts (switched on, or
            // the scene starts playing, or the camera comes within Max Distance); 2 a burst every two
            // seconds. (0 to 600)
            float burstEvery = 0.0f;
            // Burst At Start. On: a burst when the emitter starts (then every Burst Every seconds, if
            // above 0). Off: none when it starts, only every Burst Every seconds after (if above 0),
            // and when game code asks (Burst()): Burst is then the size of game code's burst, and the
            // room kept for it (an explosion fired by code: Rate 0, Burst 40, Burst At Start off).
            bool burstAtStart = true;
            // Lifetime. How long each particle lives, in seconds. Its shader's looks over its life
            // (colour, size, fading) are spread over this. (0.02 to 60)
            float lifetime = 1.0f;
            // Lifetime Variety. How much lifetimes differ: 0 all live the whole Lifetime; 0.5 some die
            // at half of it. (0 to 1)
            float lifetimeVariety = 0.300000012f;
            // Radius. They start anywhere within this distance of the object's position (0: all from
            // its centre). (0 to 100)
            float radius = 0.100000001f;
            // Speed. How fast they leave, in metres a second, along the object's up axis (its green
            // arrow), within Spread of it. (0 to 1000)
            float speed = 1.0f;
            // Speed Variety. How much starting speeds differ: 0 all at Speed; 1 anywhere from standing
            // still to Speed. (0 to 1)
            float speedVariety = 0.300000012f;
            // Spread. How far from the up axis they may leave, in degrees: 0 a thin jet straight up, 90
            // a half-sphere, 180 every way. (0 to 180)
            float spread = 20.0f;
            // Gravity. How strongly they fall: 1 as a stone does, 0 they float on, negative they rise
            // (flames, hot air). Sparks: about 0.3 with some Drag. (-10 to 10)
            float gravity = 0.0f;
            // Drag. How quickly the air slows them: 0 never, 1 they lose most of their speed in about a
            // second. (0 to 50)
            float drag = 0.0f;
            // Wind. How quickly the scene's Wind carries them along: 0 not at all, 1 they take on the
            // wind's speed in about a second (gusts included). (0 to 10)
            float wind = 0.0f;
            // Turbulence. How much they wander off their paths, as if pushed about by swirling air: 0
            // smooth paths; flames and sparks look livelier with 1 to 5. (0 to 100)
            float turbulence = 0.0f;
            // Move With Emitter. How much the living particles move along when the emitter moves. 0:
            // they stay where they were born, so a moving emitter leaves a trail (sparks, smoke, dust
            // behind a runner). 1: they keep their place beside it (a carried torch's flame). Between:
            // they lag a little, as a flame bends back when it's carried at a run (0.8). Its turning
            // isn't followed, only its moving. (0 to 1)
            float moveWithEmitter = 0.0f;
            // Max Distance. Beyond this distance from the camera the emitter is neither simulated nor
            // drawn (it costs nothing); it fades out over the last fifth of it. Keep it short for small
            // effects. (1 to 100000)
            float maxDistance = 100.0f;
            // The choices for Lights.
            enum class Lights : int32_t { None, OneForTheEmitter, OnePerParticle };
            // Lights. Whether its glow lights the scene (the ground round a fire, the walls, the fog),
            // with shadows. None: it only glows. One for the Emitter: one light at the middle of the
            // glowing particles, as bright as all of them and flickering as they do; steady, so the
            // cheapest and least noisy. One per Particle: each glowing particle its own light (up to
            // Max Lights), the truest flicker and shadows, but busier for the denoiser: compare the two
            // by eye.
            Lights lights = Lights::None;
            // Light Strength. How brightly its lights light the scene: 1 as bright as the particles
            // look (their Brightness and size), more or less to taste. (0 to 100)
            float lightStrength = 1.0f;
            // Max Lights. One per Particle: the most lights it adds; with more particles alive, the
            // lights are spread over them and the rest's light shared among them. Each light costs a
            // little in every lighting pass. (1 to 1024)
            int maxLights = 32;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc ParticleEmitterFields_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ParticleEmitterFields, enabled)) },
        { "rate", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, rate)) },
        { "burst", FieldType::Int, static_cast<uint32_t>(offsetof(ParticleEmitterFields, burst)) },
        { "burstEvery", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, burstEvery)) },
        { "burstAtStart", FieldType::Bool, static_cast<uint32_t>(offsetof(ParticleEmitterFields, burstAtStart)) },
        { "lifetime", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, lifetime)) },
        { "lifetimeVariety", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, lifetimeVariety)) },
        { "radius", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, radius)) },
        { "speed", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, speed)) },
        { "speedVariety", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, speedVariety)) },
        { "spread", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, spread)) },
        { "gravity", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, gravity)) },
        { "drag", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, drag)) },
        { "wind", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, wind)) },
        { "turbulence", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, turbulence)) },
        { "moveWithEmitter", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, moveWithEmitter)) },
        { "maxDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, maxDistance)) },
        { "lights", FieldType::Int, static_cast<uint32_t>(offsetof(ParticleEmitterFields, lights)) },
        { "lightStrength", FieldType::Float, static_cast<uint32_t>(offsetof(ParticleEmitterFields, lightStrength)) },
        { "maxLights", FieldType::Int, static_cast<uint32_t>(offsetof(ParticleEmitterFields, maxLights)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ParticleEmitterFields) == 88 && offsetof(ParticleEmitterFields, rayObject) == 80, "the engine lays ParticleEmitter out this way");
    inline ComponentDesc ParticleEmitterFields_rayDesc = { "engine:ParticleEmitter", static_cast<uint32_t>(sizeof(ParticleEmitterFields)),
        static_cast<uint32_t>(alignof(ParticleEmitterFields)), nullptr, ParticleEmitterFields_rayFields, 20, nullptr };
    }

    // The Decal component (in files: Decal).
    struct Decal
    {
        // Size. The box, in metres along the object's own directions (scaled with the object): its
        // width, its height, and its depth: how far it reaches, in front of and behind the object,
        // along the way it faces. Surfaces inside the box take the decal; keep the depth small so it
        // doesn't reach things behind a wall.
        Vec3 size = { 1.0f, 1.0f, 0.5f };
        // Opacity. How strongly it shows, over the material's own: 0 not at all, 1 fully. (0 to 1)
        float opacity = 1.0f;
        // Angle Fade. Surfaces turned further than this from facing the decal take none of it, fading
        // out a little before: it keeps a decal on a wall's face from smearing down the side of the
        // wall's end. 90: every surface in the box takes it, whichever way it faces. (0 to 90)
        float angleFade = 75.0f;
        // Priority. Where decals overlap, the one with the higher Priority is on top. The same
        // Priority: the one later in the scene. At most 8 are drawn over one point: the ones on top.
        // (-100 to 100)
        float priority = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Decal_rayFields[] = {
        { "size", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::Decal, size)) },
        { "opacity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Decal, opacity)) },
        { "angleFade", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Decal, angleFade)) },
        { "priority", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Decal, priority)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Decal) == 32 && offsetof(ray::Decal, rayObject) == 24, "the engine lays Decal out this way");
    inline ComponentDesc Decal_rayDesc = { "engine:Decal", static_cast<uint32_t>(sizeof(ray::Decal)),
        static_cast<uint32_t>(alignof(ray::Decal)), nullptr, Decal_rayFields, 4, nullptr };
    }
    // (The engine's: what Decal is, for Get<Decal>.)
    inline detail::ComponentDesc* RayComponentDesc(Decal*) { return &detail::Decal_rayDesc; }

    // The Volume component (in files: Volume).
    struct Volume
    {
        // Enabled. Switch the volume on or off.
        bool enabled = true;
        // Color. How much of each color of light it scatters: near white for mist and steam, dark grey
        // for smoke.
        Color color = { 0.800000012f, 0.800000012f, 0.800000012f };
        // Density. How thick it is, per metre: at 0.5 you see about 2 m into it, at 0.1 about 10 m. (0
        // to 100)
        float density = 0.5f;
        // Edge Fade. How far in from each side of the box it thins away to nothing, in metres, so the
        // box itself doesn't show. The inner box drawn in the Scene view is where it's at full
        // strength. 0: it ends at the sides. (0 to 100)
        float edgeFade = 0.5f;
        // The choices for Detail.
        enum class Detail : int32_t { Low, Medium, High };
        // Detail. How fine it is: cells along the box's longest side. Low: 48; Medium: 96; High: 128.
        // Finer takes more frame time to fill and to draw, and more video memory: a cube takes about 1,
        // 7 and 17 MB, twice that if its shader glows. A big box has big cells: at Medium, a 20 m one's
        // are 20 cm.
        Detail detail = Detail::Medium;
        // Max Distance. Further than this from the camera it isn't there, and costs nothing; it fades
        // out over the last part of the way. (1 to 1000)
        float maxDistance = 100.0f;
        // Lights the Scene. Whether its glow, if its shader gives it one, lights what's round it, with
        // shadows. Off: it's only seen. (The Reference renderer always lights with it.)
        bool lightsScene = true;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Volume_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Volume, enabled)) },
        { "color", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Volume, color)) },
        { "density", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Volume, density)) },
        { "edgeFade", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Volume, edgeFade)) },
        { "detail", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Volume, detail)) },
        { "maxDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Volume, maxDistance)) },
        { "lightsScene", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Volume, lightsScene)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Volume) == 48 && offsetof(ray::Volume, rayObject) == 40, "the engine lays Volume out this way");
    inline ComponentDesc Volume_rayDesc = { "engine:Volume", static_cast<uint32_t>(sizeof(ray::Volume)),
        static_cast<uint32_t>(alignof(ray::Volume)), nullptr, Volume_rayFields, 7, nullptr };
    }
    // (The engine's: what Volume is, for Get<Volume>.)
    inline detail::ComponentDesc* RayComponentDesc(Volume*) { return &detail::Volume_rayDesc; }

    // The Camera Path component (in files: CameraPath).
    struct CameraPath
    {
        // Size. How big the film is, in pixels. Bigger takes longer and more video memory: 3840 x 2160
        // may not fit a card with 8 GB. The last one is upright, for phones.
        // One of: 0 1280 x 720, 1 1920 x 1080, 2 2560 x 1440, 3 3840 x 2160, 4 1080 x 1920.
        int size = 1;
        // Frame Rate. Pictures a second in the film. 24 looks like cinema, 60 like a game. However
        // slowly they're made, it plays at this.
        // One of: 0 24, 1 30, 2 60.
        int frameRate = 1;
        // The choices for Save As.
        enum class SaveAs : int32_t { Video, Pictures };
        // Save As. Video: one MP4 file, made with the system's own encoder (Windows and Mac). Pictures:
        // a folder of numbered PNGs, without any loss, for a video editor; on Linux it's always these.
        SaveAs saveAs = SaveAs::Video;
        // The choices for Quality.
        enum class Quality : int32_t { AsPlayed, Final };
        // Quality. As Played: the picture a game shows, denoised. Final: each moment is held still
        // while the Reference Path Tracer adds up Samples, with no denoiser, so hair, leaves and
        // reflections come out as they are. Far slower: from seconds to minutes a picture. It has no
        // depth of field, heat haze or surf spray.
        Quality quality = Quality::AsPlayed;
        // Samples. Final's light samples for each pixel. Four times as many halve the grain and take
        // four times as long. 64 to try a move, 256 for daylight, more for rooms lit through a window,
        // mist and glass.
        // One of: 0 64, 1 256, 2 1024, 3 4096.
        int samples = 1;
        // Ease Ends. The camera starts and stops gently. Off: it's already moving at the first key and
        // still moving at the last.
        bool easeEnds = true;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc CameraPath_rayFields[] = {
        { "size", FieldType::Int, static_cast<uint32_t>(offsetof(ray::CameraPath, size)) },
        { "frameRate", FieldType::Int, static_cast<uint32_t>(offsetof(ray::CameraPath, frameRate)) },
        { "saveAs", FieldType::Int, static_cast<uint32_t>(offsetof(ray::CameraPath, saveAs)) },
        { "quality", FieldType::Int, static_cast<uint32_t>(offsetof(ray::CameraPath, quality)) },
        { "samples", FieldType::Int, static_cast<uint32_t>(offsetof(ray::CameraPath, samples)) },
        { "easeEnds", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::CameraPath, easeEnds)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::CameraPath) == 32 && offsetof(ray::CameraPath, rayObject) == 24, "the engine lays CameraPath out this way");
    inline ComponentDesc CameraPath_rayDesc = { "engine:CameraPath", static_cast<uint32_t>(sizeof(ray::CameraPath)),
        static_cast<uint32_t>(alignof(ray::CameraPath)), nullptr, CameraPath_rayFields, 6, nullptr };
    }
    // (The engine's: what CameraPath is, for Get<CameraPath>.)
    inline detail::ComponentDesc* RayComponentDesc(CameraPath*) { return &detail::CameraPath_rayDesc; }

    // The Camera Key component (in files: CameraKey).
    struct CameraKey
    {
        // Time. When the camera is here, in seconds from the start of the film. Two keys in the same
        // place hold it still between them. (0 to 3600)
        float seconds = 0.0f;
        // Field of View. How wide it sees, from the top of the picture to the bottom: small is a long
        // lens, large a wide one. Different from key to key, it zooms. (5 to 150)
        float fieldOfView = 50.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc CameraKey_rayFields[] = {
        { "seconds", FieldType::Float, static_cast<uint32_t>(offsetof(ray::CameraKey, seconds)) },
        { "fieldOfView", FieldType::Float, static_cast<uint32_t>(offsetof(ray::CameraKey, fieldOfView)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::CameraKey) == 16 && offsetof(ray::CameraKey, rayObject) == 8, "the engine lays CameraKey out this way");
    inline ComponentDesc CameraKey_rayDesc = { "engine:CameraKey", static_cast<uint32_t>(sizeof(ray::CameraKey)),
        static_cast<uint32_t>(alignof(ray::CameraKey)), nullptr, CameraKey_rayFields, 2, nullptr };
    }
    // (The engine's: what CameraKey is, for Get<CameraKey>.)
    inline detail::ComponentDesc* RayComponentDesc(CameraKey*) { return &detail::CameraKey_rayDesc; }

    // The Collider component (in files: Collider).
    struct Collider
    {
        // The choices for Shape.
        enum class Shape : int32_t { Box, Sphere, Capsule, Mesh, Convex };
        // Shape. The shape it collides with. Alone, a Collider is fixed in place (a wall, the floor);
        // add a Rigidbody to make it move. Box, Sphere and Capsule are cheap. Mesh: the object's own
        // Static Mesh (or the Collision Mesh, if it has one), exactly (walls, buildings, arches); on a
        // moving Rigidbody, its outer hull instead (no hollows). Convex: that mesh's outer hull always,
        // as if shrink-wrapped (rocks, barrels, columns): cheaper than Mesh, and walks over smoothly.
        // Used while playing. Read only while playing.
        Shape shape = Shape::Box;
        // Size. The box's width, height and depth in metres, along the object's own directions (scaled
        // with the object). Read only while playing.
        Vec3 size = { 1.0f, 1.0f, 1.0f };
        // Radius. The sphere's or capsule's radius (scaled with the object). (0.001 to 1000) Read only
        // while playing.
        float radius = 0.5f;
        // Height. The capsule's height end to end, along the object's own up (scaled with the object).
        // A capsule no taller than twice its radius is a sphere. (0.001 to 1000) Read only while
        // playing.
        float height = 2.0f;
        // Offset. Where the shape's centre is from the object's pivot, in metres along its own
        // directions (a crate with its pivot at the bottom: Y half its height). Read only while
        // playing.
        Vec3 offset = { 0.0f, 0.0f, 0.0f };
        // Is Trigger. Things pass through it instead of hitting it: an area that notices what enters it
        // (a pickup's reach, a door's sensor; the project's code is told, coming next). Read only while
        // playing.
        bool trigger = false;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Collider_rayFields[] = {
        { "shape", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Collider, shape)) },
        { "size", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::Collider, size)) },
        { "radius", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Collider, radius)) },
        { "height", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Collider, height)) },
        { "offset", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::Collider, offset)) },
        { "trigger", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Collider, trigger)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Collider) == 48 && offsetof(ray::Collider, rayObject) == 40, "the engine lays Collider out this way");
    inline ComponentDesc Collider_rayDesc = { "engine:Collider", static_cast<uint32_t>(sizeof(ray::Collider)),
        static_cast<uint32_t>(alignof(ray::Collider)), nullptr, Collider_rayFields, 6, nullptr };
    }
    // (The engine's: what Collider is, for Get<Collider>.)
    inline detail::ComponentDesc* RayComponentDesc(Collider*) { return &detail::Collider_rayDesc; }

    namespace detail
    {
        // The Rigidbody component (in files: Rigidbody): its fields (ray::Rigidbody adds its calls).
        struct RigidbodyFields
        {
            // The choices for Motion.
            enum class Motion : int32_t { Moving, MovedByCode };
            // Motion. Moving: physics moves it (it falls, gets pushed, bounces). Moved By Code: it goes
            // where its Transform says (the project's code moves it) and pushes moving things out of
            // the way: a lift, a door. Needs a Collider on the same object. Read only while playing.
            Motion motion = Motion::Moving;
            // Mass. How heavy it is: a heavier one pushes lighter ones aside more easily. (0.001 to
            // 1e+06)
            float mass = 1.0f;
            // Friction. How much it grips what it slides on: 0 like ice, 1 like rubber. (0 to 2)
            float friction = 0.5f;
            // Bounciness. How much it bounces: 0 stops dead, 1 bounces back as high as it fell. (0 to
            // 1)
            float bounciness = 0.0f;
            // Damping. How quickly it slows down by itself, as through air or water: 0 never, higher
            // sooner. (0 to 10)
            float damping = 0.0500000007f;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc RigidbodyFields_rayFields[] = {
        { "motion", FieldType::Int, static_cast<uint32_t>(offsetof(RigidbodyFields, motion)) },
        { "mass", FieldType::Float, static_cast<uint32_t>(offsetof(RigidbodyFields, mass)) },
        { "friction", FieldType::Float, static_cast<uint32_t>(offsetof(RigidbodyFields, friction)) },
        { "bounciness", FieldType::Float, static_cast<uint32_t>(offsetof(RigidbodyFields, bounciness)) },
        { "damping", FieldType::Float, static_cast<uint32_t>(offsetof(RigidbodyFields, damping)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(RigidbodyFields) == 32 && offsetof(RigidbodyFields, rayObject) == 24, "the engine lays Rigidbody out this way");
    inline ComponentDesc RigidbodyFields_rayDesc = { "engine:Rigidbody", static_cast<uint32_t>(sizeof(RigidbodyFields)),
        static_cast<uint32_t>(alignof(RigidbodyFields)), nullptr, RigidbodyFields_rayFields, 5, nullptr };
    }

    namespace detail
    {
        // The Character component (in files: Character): its fields (ray::Character adds its calls).
        struct CharacterFields
        {
            // Height. How tall it is, from its feet (the object's pivot) to the top of its head. The
            // project's code moves it (Move); it keeps to the ground, walks up steps and slopes, and
            // slides along walls. (0.1 to 20) Read only while playing.
            float height = 1.79999995f;
            // Radius. How wide it is: the radius of its capsule. It fits through gaps wider than twice
            // this. (0.05 to 5) Read only while playing.
            float radius = 0.300000012f;
            // Step Height. The highest step or kerb it walks up without jumping; also how far down it
            // follows the ground (walking down stairs and slopes instead of floating off them). (0 to
            // 2) Read only while playing.
            float stepHeight = 0.300000012f;
            // Max Slope. The steepest ground it walks up, in degrees; steeper, it slides back down. (0
            // to 89) Read only while playing.
            float maxSlope = 45.0f;
            // Push Strength. How hard it pushes Rigidbodies it walks into, in newtons at most: a crate
            // slides, a heavy one barely moves. (0 to 100000) Read only while playing.
            float pushStrength = 100.0f;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc CharacterFields_rayFields[] = {
        { "height", FieldType::Float, static_cast<uint32_t>(offsetof(CharacterFields, height)) },
        { "radius", FieldType::Float, static_cast<uint32_t>(offsetof(CharacterFields, radius)) },
        { "stepHeight", FieldType::Float, static_cast<uint32_t>(offsetof(CharacterFields, stepHeight)) },
        { "maxSlope", FieldType::Float, static_cast<uint32_t>(offsetof(CharacterFields, maxSlope)) },
        { "pushStrength", FieldType::Float, static_cast<uint32_t>(offsetof(CharacterFields, pushStrength)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(CharacterFields) == 32 && offsetof(CharacterFields, rayObject) == 24, "the engine lays Character out this way");
    inline ComponentDesc CharacterFields_rayDesc = { "engine:Character", static_cast<uint32_t>(sizeof(CharacterFields)),
        static_cast<uint32_t>(alignof(CharacterFields)), nullptr, CharacterFields_rayFields, 5, nullptr };
    }

    namespace detail
    {
        // The Nav Agent component (in files: NavAgent): its fields (ray::NavAgent adds its calls).
        struct NavAgentFields
        {
            // Agent Type. Which of the project's agent types it is, by name (View > Navigation, Agent
            // Types): the size it walks as. Empty: the first. The project's code tells it where to go
            // (SetDestination); it only walks while playing, with View > Navigation > Use Navigation
            // on.
            Text agentType = "";
            // Speed. How fast it walks at most. (0 to 100)
            float speed = 3.5f;
            // Acceleration. How quickly it gets up to speed, slows and changes direction. Low: it
            // drifts wide round corners. (0.1 to 1000)
            float acceleration = 8.0f;
            // Stopping Distance. How near its destination counts as there: it stops and reports
            // Arrived. Larger for something that should stop short (an archer, a talker). (0.05 to 100)
            float stoppingDistance = 0.5f;
            // Turn Sharpness. How quickly it turns to face the way it's walking (10: half of any turn
            // in about 0.07 s). 0: it doesn't turn its object; the project's code can. (0 to 100)
            float turnSharpness = 10.0f;
            // Avoid Others. Steers round the other Nav Agents, and round Rigidbodies and Characters
            // standing in its way (a crate, the player), so a group doesn't pile into one spot. Off: it
            // walks its path as if alone.
            bool avoidOthers = true;
            // Drive Character. On: it moves the object itself, through its Character when it has one
            // (falling, steps and walls as any Character), else by placing it on the ground. Off: it
            // only works out the way, and the project's code reads DesiredVelocity and moves the object
            // its own way.
            bool driveCharacter = true;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc NavAgentFields_rayFields[] = {
        { "agentType", FieldType::Text, static_cast<uint32_t>(offsetof(NavAgentFields, agentType)) },
        { "speed", FieldType::Float, static_cast<uint32_t>(offsetof(NavAgentFields, speed)) },
        { "acceleration", FieldType::Float, static_cast<uint32_t>(offsetof(NavAgentFields, acceleration)) },
        { "stoppingDistance", FieldType::Float, static_cast<uint32_t>(offsetof(NavAgentFields, stoppingDistance)) },
        { "turnSharpness", FieldType::Float, static_cast<uint32_t>(offsetof(NavAgentFields, turnSharpness)) },
        { "avoidOthers", FieldType::Bool, static_cast<uint32_t>(offsetof(NavAgentFields, avoidOthers)) },
        { "driveCharacter", FieldType::Bool, static_cast<uint32_t>(offsetof(NavAgentFields, driveCharacter)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(NavAgentFields) == 96 && offsetof(NavAgentFields, rayObject) == 88, "the engine lays NavAgent out this way");
    inline ComponentDesc NavAgentFields_rayDesc = { "engine:NavAgent", static_cast<uint32_t>(sizeof(NavAgentFields)),
        static_cast<uint32_t>(alignof(NavAgentFields)), nullptr, NavAgentFields_rayFields, 7, nullptr };
    }

    // The Camera component (in files: Camera).
    struct Camera
    {
        // Field Of View. How much it sees, top to bottom, in degrees. While playing, the game looks
        // through the switched-on Camera, from this object along its forward (its +Z); put it on the
        // player's head, or on an object that follows them. Without one, play keeps the editor's view.
        // (5 to 150)
        float fieldOfView = 60.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Camera_rayFields[] = {
        { "fieldOfView", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Camera, fieldOfView)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Camera) == 16 && offsetof(ray::Camera, rayObject) == 8, "the engine lays Camera out this way");
    inline ComponentDesc Camera_rayDesc = { "engine:Camera", static_cast<uint32_t>(sizeof(ray::Camera)),
        static_cast<uint32_t>(alignof(ray::Camera)), nullptr, Camera_rayFields, 1, nullptr };
    }
    // (The engine's: what Camera is, for Get<Camera>.)
    inline detail::ComponentDesc* RayComponentDesc(Camera*) { return &detail::Camera_rayDesc; }

    namespace detail
    {
        // The Animator component (in files: Animator): its fields (ray::Animator adds its calls).
        struct AnimatorFields
        {
            // Enabled. Switch it on or off. Off: its meshes stand in their rest pose. Read only while
            // playing.
            bool enabled = true;
            // Speed. How fast it plays: 1 as made, 0.5 half speed, 2 twice as fast; below 0, backwards.
            // (-10 to 10) Read only while playing.
            float speed = 1.0f;
            // Loop. Start again from the beginning when it ends. Off: it stops on its last frame. Read
            // only while playing.
            bool loop = true;
            // The choices for Mode.
            enum class Mode : int32_t { PlayClip, HoldPose };
            // Mode. Play Clip: plays the clip (in Play from its start; game code can change what
            // plays). Hold Pose: holds the clip at Moment, in the editor and in Play, so a character
            // can be placed in a pose (sitting on a chair, leaning on a wall) and stays in it until
            // game code says otherwise. A skinned mesh whose Static Mesh isn't Animated is bent into
            // the held pose once and shared by every placement: a still figure that costs nothing each
            // frame. Read only while playing.
            Mode mode = Mode::PlayClip;
            // Animate in Editor. Play the clip while you edit too (idle characters stay alive while you
            // set the scene). Off: the rest pose until Play. Read only while playing.
            bool animateInEditor = false;
            // Moment. How far into the clip to hold, in seconds (the mesh Inspector lists each clip's
            // length). Past the end, a looping clip goes round again; one that doesn't loop holds its
            // last frame. (0 to 3600) Read only while playing.
            float moment = 0.0f;
            // The choices for Root Motion.
            enum class RootMotionMode : int32_t { Off, MoveTheObject, ReportOnly };
            // Root Motion. The clip's own travel along the ground and turning (a vault, a roll, a
            // lunge, a walk made moving forward). Off: it plays as made, the character springing back
            // where it started each time round. Move the Object: the travel is taken out of the pose
            // and moves this object instead, through its Character when it or an object above it has
            // one (walls and slopes still stop it). Report Only: taken out of the pose, moving nothing:
            // game code reads it (the Animator's RootMotion) and moves the character itself. In the
            // editor the clip plays in place. Read only while playing.
            RootMotionMode rootMotion = RootMotionMode::Off;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc AnimatorFields_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(AnimatorFields, enabled)) },
        { "speed", FieldType::Float, static_cast<uint32_t>(offsetof(AnimatorFields, speed)) },
        { "loop", FieldType::Bool, static_cast<uint32_t>(offsetof(AnimatorFields, loop)) },
        { "mode", FieldType::Int, static_cast<uint32_t>(offsetof(AnimatorFields, mode)) },
        { "animateInEditor", FieldType::Bool, static_cast<uint32_t>(offsetof(AnimatorFields, animateInEditor)) },
        { "moment", FieldType::Float, static_cast<uint32_t>(offsetof(AnimatorFields, moment)) },
        { "rootMotion", FieldType::Int, static_cast<uint32_t>(offsetof(AnimatorFields, rootMotion)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(AnimatorFields) == 40 && offsetof(AnimatorFields, rayObject) == 32, "the engine lays Animator out this way");
    inline ComponentDesc AnimatorFields_rayDesc = { "engine:Animator", static_cast<uint32_t>(sizeof(AnimatorFields)),
        static_cast<uint32_t>(alignof(AnimatorFields)), nullptr, AnimatorFields_rayFields, 7, nullptr };
    }

    namespace detail
    {
        // The Blend Shapes component (in files: BlendShapes): its fields (ray::BlendShapes adds its
        // calls).
        struct BlendShapesFields
        {
            // Enabled. Switch these weights on or off. Off: the face moves only by the Animator's clip.
            // Below, each blend shape of the mesh on this object (or the first below it that has any):
            // 0 not at all, 1 fully. What the clip does is added to it.
            bool enabled = true;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc BlendShapesFields_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(BlendShapesFields, enabled)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(BlendShapesFields) == 16 && offsetof(BlendShapesFields, rayObject) == 8, "the engine lays BlendShapes out this way");
    inline ComponentDesc BlendShapesFields_rayDesc = { "engine:BlendShapes", static_cast<uint32_t>(sizeof(BlendShapesFields)),
        static_cast<uint32_t>(alignof(BlendShapesFields)), nullptr, BlendShapesFields_rayFields, 1, nullptr };
    }

    // The Screen component (in files: Screen).
    struct Screen
    {
        // Order. Which Screen draws on top: higher over lower (a pause menu over the HUD). Everything
        // under this object with a Rect is laid out over the whole screen (1080 points tall, as wide as
        // the screen's shape) and drawn over the finished picture. Switch the object off to hide all of
        // it. (-100 to 100)
        int order = 0;
        // The choices for Shows On.
        enum class ShowsOn : int32_t { ThePicture, ATexture };
        // Shows On. The Picture: over the finished picture (a HUD, a menu). A Texture: drawn into a
        // texture, so any material using that texture shows it on its surfaces, lit, reflected and seen
        // through glass like anything else (a TV, a sign, a terminal); as a material's Emission Map it
        // glows and lights the room. The player can't click it there.
        ShowsOn showsOn = ShowsOn::ThePicture;
        // Width. How many pixels wide it is drawn. Its shape (width to height) should be that of the
        // surface showing it. More is sharper from close up and costs memory (1024 x 576: about 3 MB).
        // (16 to 4096)
        int textureWidth = 1024;
        // Height. How many pixels tall. The layout is still 1080 points tall, as on the picture: text
        // sized for a HUD is small on a 576-pixel texture. (16 to 4096)
        int textureHeight = 576;
        // The choices for Redraw.
        enum class Redraw : int32_t { WhenItChanges, EveryFrame, SoManyTimesASecond };
        // Redraw. When It Changes: drawn again only on frames where what it shows changed (costs
        // nothing while still). Every Frame. So Many Times a Second: when it changed, but no more often
        // than that.
        Redraw redraw = Redraw::WhenItChanges;
        // Times a Second. The most times a second it is drawn again (a readout that ticks: 10 or fewer
        // saves the drawing in between). (0.1 to 240)
        float redrawRate = 10.0f;
        // Background. What is behind its elements: the texture is filled with this first (a texture has
        // no see-through).
        Color background = { 0.0f, 0.0f, 0.0f };
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Screen_rayFields[] = {
        { "order", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Screen, order)) },
        { "showsOn", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Screen, showsOn)) },
        { "textureWidth", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Screen, textureWidth)) },
        { "textureHeight", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Screen, textureHeight)) },
        { "redraw", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Screen, redraw)) },
        { "redrawRate", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Screen, redrawRate)) },
        { "background", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Screen, background)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Screen) == 48 && offsetof(ray::Screen, rayObject) == 40, "the engine lays Screen out this way");
    inline ComponentDesc Screen_rayDesc = { "engine:Screen", static_cast<uint32_t>(sizeof(ray::Screen)),
        static_cast<uint32_t>(alignof(ray::Screen)), nullptr, Screen_rayFields, 7, nullptr };
    }
    // (The engine's: what Screen is, for Get<Screen>.)
    inline detail::ComponentDesc* RayComponentDesc(Screen*) { return &detail::Screen_rayDesc; }

    // The Rect component (in files: UiRect).
    struct UiRect
    {
        // The choices for Width.
        enum class WidthSize : int32_t { Fixed, Fit, Fill };
        // Width. Fixed: Fixed Width points. Fit: as wide as what's in it (its children, or its
        // picture). Fill: the room its parent leaves (in a row, shared with the other Fill elements by
        // Fill Weight).
        WidthSize widthSize = WidthSize::Fixed;
        // Fixed Width. Points (a Screen is 1080 points tall, whatever the screen). (0 to 20000)
        float width = 100.0f;
        // The choices for Height.
        enum class HeightSize : int32_t { Fixed, Fit, Fill };
        // Height. Fixed: Fixed Height points. Fit: as tall as what's in it. Fill: the room its parent
        // leaves.
        HeightSize heightSize = HeightSize::Fixed;
        // Fixed Height. Points (a Screen is 1080 points tall). (0 to 20000)
        float height = 100.0f;
        // Fill Weight. With Fill, its share of what's left in a row or column against the other Fill
        // elements: 2 takes twice what 1 takes. (0 to 100)
        float fillWeight = 1.0f;
        // The choices for Pin Across.
        enum class PinX : int32_t { Left, Centre, Right, Stretch };
        // Pin Across. Where it sits across its parent when the parent doesn't stack its children (or
        // Ignore Parent's Stack is on): from the left edge, around the centre, from the right edge, or
        // stretched between both.
        PinX pinX = PinX::Left;
        // X. Points from where it's pinned, inward: from the left edge (Left), to the right of the
        // centre (Centre), from the right edge (Right); with Stretch, the gap at the left. (-20000 to
        // 20000)
        float x = 0.0f;
        // Right. Stretch: the gap at the right. (0 to 20000)
        float right = 0.0f;
        // The choices for Pin Down.
        enum class PinY : int32_t { Top, Middle, Bottom, Stretch };
        // Pin Down. Where it sits down its parent when the parent doesn't stack: from the top, around
        // the middle, from the bottom, or stretched between both.
        PinY pinY = PinY::Top;
        // Y. Points from where it's pinned, inward: down from the top (Top), below the middle (Middle),
        // up from the bottom (Bottom); with Stretch, the gap at the top. (-20000 to 20000)
        float y = 0.0f;
        // Bottom. Stretch: the gap at the bottom. (0 to 20000)
        float bottom = 0.0f;
        // The choices for Stack Children.
        enum class Stack : int32_t { None, Row, Column };
        // Stack Children. None: each child is placed by its own pins. Row: side by side, left to right,
        // in the Hierarchy's order. Column: one under another, top to bottom.
        Stack stack = Stack::None;
        // Gap. Points between stacked children (and between rows when they wrap). (0 to 2000)
        float gap = 0.0f;
        // Padding Across. Points kept clear inside its left and right edges: its children stay within.
        // (0 to 2000)
        float paddingX = 0.0f;
        // Padding Down. Points kept clear inside its top and bottom edges. (0 to 2000)
        float paddingY = 0.0f;
        // The choices for Align.
        enum class Align : int32_t { Start, Centre, End, Spread };
        // Align. Where stacked children sit along the stack when there's room left: at its start, in
        // the centre, at its end, or Spread (the room shared out between them). (Fill children take the
        // room instead.)
        Align align = Align::Start;
        // The choices for Align Across.
        enum class Cross : int32_t { Start, Centre, End, Stretch };
        // Align Across. Where stacked children sit across the stack (up and down in a row): at its
        // start, centred, at its end, or Stretch (as tall as the row, unless their size is Fixed).
        Cross cross = Cross::Start;
        // Wrap. When the stack is full, carry on in another row (or column): a grid of inventory slots.
        bool wrap = false;
        // Ignore Parent's Stack. Placed by its own pins even when its parent stacks its children: a
        // badge on a button's corner.
        bool ignoreStack = false;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc UiRect_rayFields[] = {
        { "widthSize", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiRect, widthSize)) },
        { "width", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, width)) },
        { "heightSize", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiRect, heightSize)) },
        { "height", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, height)) },
        { "fillWeight", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, fillWeight)) },
        { "pinX", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiRect, pinX)) },
        { "x", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, x)) },
        { "right", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, right)) },
        { "pinY", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiRect, pinY)) },
        { "y", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, y)) },
        { "bottom", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, bottom)) },
        { "stack", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiRect, stack)) },
        { "gap", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, gap)) },
        { "paddingX", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, paddingX)) },
        { "paddingY", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiRect, paddingY)) },
        { "align", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiRect, align)) },
        { "cross", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiRect, cross)) },
        { "wrap", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::UiRect, wrap)) },
        { "ignoreStack", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::UiRect, ignoreStack)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::UiRect) == 80 && offsetof(ray::UiRect, rayObject) == 72, "the engine lays UiRect out this way");
    inline ComponentDesc UiRect_rayDesc = { "engine:UiRect", static_cast<uint32_t>(sizeof(ray::UiRect)),
        static_cast<uint32_t>(alignof(ray::UiRect)), nullptr, UiRect_rayFields, 19, nullptr };
    }
    // (The engine's: what UiRect is, for Get<UiRect>.)
    inline detail::ComponentDesc* RayComponentDesc(UiRect*) { return &detail::UiRect_rayDesc; }

    // The Panel component (in files: Panel).
    struct Panel
    {
        // Colour. Its fill, drawn at its Rect over the finished picture.
        Color colour = { 0.0900000036f, 0.0900000036f, 0.100000001f };
        // Opacity. 1: solid; 0: invisible (its border and shadow too). (0 to 1)
        float opacity = 1.0f;
        // Corner Radius. Rounded corners, in points (half its height: a pill). (0 to 2000)
        float cornerRadius = 0.0f;
        // Border Width. An outline inside its edge, in points; 0: none. (0 to 200)
        float borderWidth = 0.0f;
        // Border Colour.
        Color borderColour = { 0.400000006f, 0.400000006f, 0.419999987f };
        // Shadow Size. A soft shadow behind it, spreading this many points; 0: none. (0 to 200)
        float shadowSize = 0.0f;
        // Shadow Offset. How far down the shadow falls, in points. (-200 to 200)
        float shadowOffset = 4.0f;
        // Shadow Opacity. (0 to 1)
        float shadowOpacity = 0.5f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Panel_rayFields[] = {
        { "colour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Panel, colour)) },
        { "opacity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Panel, opacity)) },
        { "cornerRadius", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Panel, cornerRadius)) },
        { "borderWidth", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Panel, borderWidth)) },
        { "borderColour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Panel, borderColour)) },
        { "shadowSize", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Panel, shadowSize)) },
        { "shadowOffset", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Panel, shadowOffset)) },
        { "shadowOpacity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Panel, shadowOpacity)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Panel) == 56 && offsetof(ray::Panel, rayObject) == 48, "the engine lays Panel out this way");
    inline ComponentDesc Panel_rayDesc = { "engine:Panel", static_cast<uint32_t>(sizeof(ray::Panel)),
        static_cast<uint32_t>(alignof(ray::Panel)), nullptr, Panel_rayFields, 8, nullptr };
    }
    // (The engine's: what Panel is, for Get<Panel>.)
    inline detail::ComponentDesc* RayComponentDesc(Panel*) { return &detail::Panel_rayDesc; }

    // The Image component (in files: UiImage).
    struct UiImage
    {
        // Tint. Multiplies the picture's colours (white: as it is).
        Color tint = { 1.0f, 1.0f, 1.0f };
        // Opacity. (0 to 1)
        float opacity = 1.0f;
        // Keep Shape. On: as big as fits inside the Rect at the picture's own shape, centred. Off:
        // stretched to the Rect.
        bool keepAspect = true;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc UiImage_rayFields[] = {
        { "tint", FieldType::Color, static_cast<uint32_t>(offsetof(ray::UiImage, tint)) },
        { "opacity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiImage, opacity)) },
        { "keepAspect", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::UiImage, keepAspect)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::UiImage) == 32 && offsetof(ray::UiImage, rayObject) == 24, "the engine lays UiImage out this way");
    inline ComponentDesc UiImage_rayDesc = { "engine:UiImage", static_cast<uint32_t>(sizeof(ray::UiImage)),
        static_cast<uint32_t>(alignof(ray::UiImage)), nullptr, UiImage_rayFields, 3, nullptr };
    }
    // (The engine's: what UiImage is, for Get<UiImage>.)
    inline detail::ComponentDesc* RayComponentDesc(UiImage*) { return &detail::UiImage_rayDesc; }

    // The Text component (in files: Label).
    struct Label
    {
        // Text. What it says (a new line starts a line). Marks inside it: <b>bold</b>, <i>italic</i>,
        // <color=#ffcc00>a colour</color>, <size=48>points</size> or <size=150%>times its Size</size>,
        // <br> a new line. Set from code too: label->text = "Score: 10".
        Text text = "Text";
        // Size. The font's height in points (a Screen is 1080 points tall, so it scales with the
        // screen). (1 to 1000)
        float size = 32.0f;
        // Colour.
        Color colour = { 1.0f, 1.0f, 1.0f };
        // Opacity. (0 to 1)
        float opacity = 1.0f;
        // The choices for Align.
        enum class Align : int32_t { Left, Centre, Right };
        // Align. Where each line sits across its Rect.
        Align align = Align::Left;
        // The choices for Align Down.
        enum class AlignDown : int32_t { Top, Middle, Bottom };
        // Align Down. Where the text sits down its Rect, when the Rect is taller than it.
        AlignDown alignDown = AlignDown::Top;
        // Wrap. On: broken into lines at spaces to fit its Rect's width (a word longer than a line,
        // between its letters). Off: one line for each line of its text, however long.
        bool wrap = true;
        // Line Spacing. How far apart its lines are, times the font's own spacing. (0 to 5)
        float lineSpacing = 1.0f;
        // Shrink to Fit. Smaller until it fits its Rect (with Wrap, broken into lines first), never
        // bigger than Size. For a Rect of a set size: at Fit, the Rect grows to the text instead.
        bool shrinkToFit = false;
        // Smallest Size. Shrink to Fit goes no smaller than this (past it, the text runs past its
        // Rect). (1 to 1000)
        float minSize = 12.0f;
        // Outline. A line round each letter, this many points wide (0: none). At most 8% of the text's
        // size. (0 to 100)
        float outline = 0.0f;
        // Outline Colour.
        Color outlineColour = { 0.0f, 0.0f, 0.0f };
        // Shadow. A soft copy of the text behind it, moved by Shadow Across and Down (its outline too).
        bool shadow = false;
        // Shadow Colour.
        Color shadowColour = { 0.0f, 0.0f, 0.0f };
        // Shadow Opacity. (0 to 1)
        float shadowOpacity = 0.600000024f;
        // Shadow Across. Points to the right (negative: left). (-100 to 100)
        float shadowAcross = 2.0f;
        // Shadow Down. Points down (negative: up). (-100 to 100)
        float shadowDown = 2.0f;
        // Shadow Softness. How far its edge spreads (0: sharp). Up to about a fifth of the text's size,
        // less any outline. (0 to 100)
        float shadowSoftness = 2.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc Label_rayFields[] = {
        { "text", FieldType::Text, static_cast<uint32_t>(offsetof(ray::Label, text)) },
        { "size", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, size)) },
        { "colour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Label, colour)) },
        { "opacity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, opacity)) },
        { "align", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Label, align)) },
        { "alignDown", FieldType::Int, static_cast<uint32_t>(offsetof(ray::Label, alignDown)) },
        { "wrap", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Label, wrap)) },
        { "lineSpacing", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, lineSpacing)) },
        { "shrinkToFit", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Label, shrinkToFit)) },
        { "minSize", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, minSize)) },
        { "outline", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, outline)) },
        { "outlineColour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Label, outlineColour)) },
        { "shadow", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::Label, shadow)) },
        { "shadowColour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::Label, shadowColour)) },
        { "shadowOpacity", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, shadowOpacity)) },
        { "shadowAcross", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, shadowAcross)) },
        { "shadowDown", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, shadowDown)) },
        { "shadowSoftness", FieldType::Float, static_cast<uint32_t>(offsetof(ray::Label, shadowSoftness)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::Label) == 168 && offsetof(ray::Label, rayObject) == 160, "the engine lays Label out this way");
    inline ComponentDesc Label_rayDesc = { "engine:Label", static_cast<uint32_t>(sizeof(ray::Label)),
        static_cast<uint32_t>(alignof(ray::Label)), nullptr, Label_rayFields, 18, nullptr };
    }
    // (The engine's: what Label is, for Get<Label>.)
    inline detail::ComponentDesc* RayComponentDesc(Label*) { return &detail::Label_rayDesc; }

    namespace detail
    {
        // The Button component (in files: Button): its fields (ray::Button adds its calls).
        struct ButtonFields
        {
            // Interactable. Off: it can't be pressed, and it and everything under it (its text too)
            // fade to Disabled Opacity.
            bool interactable = true;
            // Hover Lighten. How much lighter its Panel and Image get while the pointer is over it
            // (towards white). (0 to 1)
            float hoverLighten = 0.119999997f;
            // Press Darken. How much darker while it's pressed (towards black). (0 to 1)
            float pressDarken = 0.200000003f;
            // Press Scale. Its size while pressed, about its centre, everything under it too (1: no
            // change). (0.5 to 1.5)
            float pressScale = 0.959999979f;
            // Disabled Opacity. How visible it and everything under it are while not Interactable. (0
            // to 1)
            float disabledOpacity = 0.400000006f;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc ButtonFields_rayFields[] = {
        { "interactable", FieldType::Bool, static_cast<uint32_t>(offsetof(ButtonFields, interactable)) },
        { "hoverLighten", FieldType::Float, static_cast<uint32_t>(offsetof(ButtonFields, hoverLighten)) },
        { "pressDarken", FieldType::Float, static_cast<uint32_t>(offsetof(ButtonFields, pressDarken)) },
        { "pressScale", FieldType::Float, static_cast<uint32_t>(offsetof(ButtonFields, pressScale)) },
        { "disabledOpacity", FieldType::Float, static_cast<uint32_t>(offsetof(ButtonFields, disabledOpacity)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ButtonFields) == 32 && offsetof(ButtonFields, rayObject) == 24, "the engine lays Button out this way");
    inline ComponentDesc ButtonFields_rayDesc = { "engine:Button", static_cast<uint32_t>(sizeof(ButtonFields)),
        static_cast<uint32_t>(alignof(ButtonFields)), nullptr, ButtonFields_rayFields, 5, nullptr };
    }

    namespace detail
    {
        // The Toggle component (in files: Toggle): its fields (ray::Toggle adds its calls).
        struct ToggleFields
        {
            // On. Ticked: a filled square inside its box (its Panel). The player flips it by clicking
            // it; code reads and sets it.
            bool on = false;
            // Interactable. Off: it can't be flipped by the player, and fades.
            bool interactable = true;
            // Mark Colour.
            Color markColour = { 0.899999976f, 0.899999976f, 0.920000017f };
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc ToggleFields_rayFields[] = {
        { "on", FieldType::Bool, static_cast<uint32_t>(offsetof(ToggleFields, on)) },
        { "interactable", FieldType::Bool, static_cast<uint32_t>(offsetof(ToggleFields, interactable)) },
        { "markColour", FieldType::Color, static_cast<uint32_t>(offsetof(ToggleFields, markColour)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ToggleFields) == 24 && offsetof(ToggleFields, rayObject) == 16, "the engine lays Toggle out this way");
    inline ComponentDesc ToggleFields_rayDesc = { "engine:Toggle", static_cast<uint32_t>(sizeof(ToggleFields)),
        static_cast<uint32_t>(alignof(ToggleFields)), nullptr, ToggleFields_rayFields, 3, nullptr };
    }

    namespace detail
    {
        // The Slider component (in files: Slider): its fields (ray::Slider adds its calls).
        struct SliderFields
        {
            // Value. Where its handle is, from Minimum (left) to Maximum (right). The player drags it;
            // code reads and sets it. (-1e+06 to 1e+06)
            float value = 0.5f;
            // Minimum. (-1e+06 to 1e+06)
            float minimum = 0.0f;
            // Maximum. (-1e+06 to 1e+06)
            float maximum = 1.0f;
            // Whole Numbers. Its value only ever a whole number (a count, a difficulty level).
            bool wholeNumbers = false;
            // Interactable. Off: the player can't drag it, and it fades.
            bool interactable = true;
            // Track Colour. The track across its middle (its Rect can be taller, to be easier to grab).
            Color trackColour = { 0.200000003f, 0.200000003f, 0.219999999f };
            // Track Thickness. (0 to 500)
            float trackThickness = 6.0f;
            // Fill Colour. Its track filled from the left up to the handle.
            Color fillColour = { 0.25f, 0.5f, 0.850000024f };
            // Handle Colour.
            Color handleColour = { 0.899999976f, 0.899999976f, 0.920000017f };
            // Handle Size. The round handle's size across, in points (0: no handle). (0 to 500)
            float handleSize = 20.0f;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc SliderFields_rayFields[] = {
        { "value", FieldType::Float, static_cast<uint32_t>(offsetof(SliderFields, value)) },
        { "minimum", FieldType::Float, static_cast<uint32_t>(offsetof(SliderFields, minimum)) },
        { "maximum", FieldType::Float, static_cast<uint32_t>(offsetof(SliderFields, maximum)) },
        { "wholeNumbers", FieldType::Bool, static_cast<uint32_t>(offsetof(SliderFields, wholeNumbers)) },
        { "interactable", FieldType::Bool, static_cast<uint32_t>(offsetof(SliderFields, interactable)) },
        { "trackColour", FieldType::Color, static_cast<uint32_t>(offsetof(SliderFields, trackColour)) },
        { "trackThickness", FieldType::Float, static_cast<uint32_t>(offsetof(SliderFields, trackThickness)) },
        { "fillColour", FieldType::Color, static_cast<uint32_t>(offsetof(SliderFields, fillColour)) },
        { "handleColour", FieldType::Color, static_cast<uint32_t>(offsetof(SliderFields, handleColour)) },
        { "handleSize", FieldType::Float, static_cast<uint32_t>(offsetof(SliderFields, handleSize)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(SliderFields) == 72 && offsetof(SliderFields, rayObject) == 64, "the engine lays Slider out this way");
    inline ComponentDesc SliderFields_rayDesc = { "engine:Slider", static_cast<uint32_t>(sizeof(SliderFields)),
        static_cast<uint32_t>(alignof(SliderFields)), nullptr, SliderFields_rayFields, 10, nullptr };
    }

    // The Progress Bar component (in files: ProgressBar).
    struct ProgressBar
    {
        // Value. How full: 0 empty, 1 full. Set from code (health, loading). (0 to 1)
        float value = 0.5f;
        // Fill Colour. The full part (the empty part is its Panel).
        Color fillColour = { 0.25f, 0.5f, 0.850000024f };
        // The choices for Direction.
        enum class Direction : int32_t { LeftToRight, RightToLeft, BottomToTop, TopToBottom };
        // Direction. Which way it fills.
        Direction direction = Direction::LeftToRight;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ProgressBar_rayFields[] = {
        { "value", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ProgressBar, value)) },
        { "fillColour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::ProgressBar, fillColour)) },
        { "direction", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ProgressBar, direction)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ProgressBar) == 32 && offsetof(ray::ProgressBar, rayObject) == 24, "the engine lays ProgressBar out this way");
    inline ComponentDesc ProgressBar_rayDesc = { "engine:ProgressBar", static_cast<uint32_t>(sizeof(ray::ProgressBar)),
        static_cast<uint32_t>(alignof(ray::ProgressBar)), nullptr, ProgressBar_rayFields, 3, nullptr };
    }
    // (The engine's: what ProgressBar is, for Get<ProgressBar>.)
    inline detail::ComponentDesc* RayComponentDesc(ProgressBar*) { return &detail::ProgressBar_rayDesc; }

    // The Scroll View component (in files: ScrollView).
    struct ScrollView
    {
        // The choices for Direction.
        enum class Direction : int32_t { UpAndDown, LeftAndRight, Both };
        // Direction. Which way its contents scroll. Its children are its contents (stack them in its
        // Rect); what is outside its Rect isn't drawn.
        Direction direction = Direction::UpAndDown;
        // Position. How far it is scrolled from the top of its contents, in points (0: the top). Set
        // from code to scroll it; while editing, drag it to look through the contents. (0 to 1e+06)
        float positionY = 0.0f;
        // Position Across. How far it is scrolled from its contents' left edge, in points. Set from
        // code to scroll it. (0 to 1e+06)
        float positionX = 0.0f;
        // The choices for Movement.
        enum class Movement : int32_t { Glide, Jump };
        // Movement. Glide: it eases to where the wheel sent it, in about a tenth of a second. Jump: it
        // is there at once.
        Movement movement = Movement::Glide;
        // The choices for At Its Ends.
        enum class Ends : int32_t { Spring, Stop };
        // At Its Ends. Spring: pushed past an end it stretches a little and springs back. Stop: it
        // stops there.
        Ends ends = Ends::Spring;
        // Wheel Speed. How far a step of the mouse wheel scrolls it, in points (a Screen is 1080 tall).
        // (1 to 5000)
        float wheelSpeed = 120.0f;
        // The choices for Scrollbar.
        enum class Scrollbar : int32_t { Always, WhenNeeded, WhileScrolling, Never };
        // Scrollbar. Always: its bar shows even when the contents fit. When Needed: only when they
        // don't. While Scrolling: it fades in as it scrolls and out a moment after. Never: no bar (the
        // wheel still scrolls).
        Scrollbar scrollbar = Scrollbar::Always;
        // Bar Thickness. (1 to 200)
        float barThickness = 8.0f;
        // Bar Colour. The bar's track, along its right edge (and its bottom edge, scrolling left and
        // right).
        Color barColour = { 0.200000003f, 0.200000003f, 0.219999999f };
        // Handle Colour. The part of the bar that moves: as long, against the bar, as what shows is
        // against the contents. Drag it to scroll.
        Color handleColour = { 0.600000024f, 0.600000024f, 0.639999986f };
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ScrollView_rayFields[] = {
        { "direction", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ScrollView, direction)) },
        { "positionY", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ScrollView, positionY)) },
        { "positionX", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ScrollView, positionX)) },
        { "movement", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ScrollView, movement)) },
        { "ends", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ScrollView, ends)) },
        { "wheelSpeed", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ScrollView, wheelSpeed)) },
        { "scrollbar", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ScrollView, scrollbar)) },
        { "barThickness", FieldType::Float, static_cast<uint32_t>(offsetof(ray::ScrollView, barThickness)) },
        { "barColour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::ScrollView, barColour)) },
        { "handleColour", FieldType::Color, static_cast<uint32_t>(offsetof(ray::ScrollView, handleColour)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ScrollView) == 64 && offsetof(ray::ScrollView, rayObject) == 56, "the engine lays ScrollView out this way");
    inline ComponentDesc ScrollView_rayDesc = { "engine:ScrollView", static_cast<uint32_t>(sizeof(ray::ScrollView)),
        static_cast<uint32_t>(alignof(ray::ScrollView)), nullptr, ScrollView_rayFields, 10, nullptr };
    }
    // (The engine's: what ScrollView is, for Get<ScrollView>.)
    inline detail::ComponentDesc* RayComponentDesc(ScrollView*) { return &detail::ScrollView_rayDesc; }

    // The List component (in files: UiList).
    struct UiList
    {
        // Count. How many items the list has. Code sets it (list->count = saves.size();). A list of
        // 10,000 costs what a list of 15 does: only the rows in view exist. (0 to 1e+07)
        int count = 0;
        // Row Height. How tall every row is, in points: all one height, which is what lets the rows out
        // of view not be made. (1 to 2000)
        float rowHeight = 48.0f;
        // Gap. The space between one row and the next. (0 to 500)
        float gap = 0.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc UiList_rayFields[] = {
        { "count", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiList, count)) },
        { "rowHeight", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiList, rowHeight)) },
        { "gap", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiList, gap)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::UiList) == 24 && offsetof(ray::UiList, rayObject) == 16, "the engine lays UiList out this way");
    inline ComponentDesc UiList_rayDesc = { "engine:UiList", static_cast<uint32_t>(sizeof(ray::UiList)),
        static_cast<uint32_t>(alignof(ray::UiList)), nullptr, UiList_rayFields, 3, nullptr };
    }
    // (The engine's: what UiList is, for Get<UiList>.)
    inline detail::ComponentDesc* RayComponentDesc(UiList*) { return &detail::UiList_rayDesc; }

    // The List Row component (in files: ListRow).
    struct ListRow
    {
        // Index. Which of its List's items this row shows now (0: the first). The List sets it while
        // playing; code reads it. (0 to 1e+07)
        int index = 0;
        // Fresh. True on the frame this row was made or given another item to show: when its words need
        // filling in. The List sets it.
        bool fresh = false;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc ListRow_rayFields[] = {
        { "index", FieldType::Int, static_cast<uint32_t>(offsetof(ray::ListRow, index)) },
        { "fresh", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::ListRow, fresh)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::ListRow) == 16 && offsetof(ray::ListRow, rayObject) == 8, "the engine lays ListRow out this way");
    inline ComponentDesc ListRow_rayDesc = { "engine:ListRow", static_cast<uint32_t>(sizeof(ray::ListRow)),
        static_cast<uint32_t>(alignof(ray::ListRow)), nullptr, ListRow_rayFields, 2, nullptr };
    }
    // (The engine's: what ListRow is, for Get<ListRow>.)
    inline detail::ComponentDesc* RayComponentDesc(ListRow*) { return &detail::ListRow_rayDesc; }

    // The Follow in World component (in files: UiFollow).
    struct UiFollow
    {
        // Position. A place in the world, used while Follows is empty. Code sets it (follow->position =
        // enemy.WorldPosition();) for elements made while playing.
        Vec3 position = { 0.0f, 0.0f, 0.0f };
        // Offset. Added to the place, in metres along the world's axes: 0, 2, 0 is two metres above it
        // (over a head).
        Vec3 offset = { 0.0f, 0.0f, 0.0f };
        // The choices for Sits On Its.
        enum class Pivot : int32_t { Bottom, Centre, Top };
        // Sits On Its. Which part of the element is put on the place. Bottom: it stands on it (a name
        // over a head). Centre: a marker on it. Top: it hangs under it.
        Pivot pivot = Pivot::Bottom;
        // The choices for Out of the Picture.
        enum class OffScreen : int32_t { Hide, StayAtTheEdge };
        // Out of the Picture. What it does while the place isn't in the picture. Hide: it isn't drawn.
        // Stay at the Edge: it waits at the picture's edge nearest the place, behind the camera too (a
        // marker for where to go).
        OffScreen offScreen = OffScreen::Hide;
        // Edge Margin. How far in from the picture's edge it is kept. (0 to 500)
        float edgeMargin = 40.0f;
        // Hide Beyond. Hidden when the place is further than this from the camera. 0: shown at any
        // distance. (0 to 100000)
        float maxDistance = 0.0f;
        // Fade Over. It fades out over this many metres before Hide Beyond. (0 to 10000)
        float fadeDistance = 5.0f;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc UiFollow_rayFields[] = {
        { "position", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::UiFollow, position)) },
        { "offset", FieldType::Vec3, static_cast<uint32_t>(offsetof(ray::UiFollow, offset)) },
        { "pivot", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiFollow, pivot)) },
        { "offScreen", FieldType::Int, static_cast<uint32_t>(offsetof(ray::UiFollow, offScreen)) },
        { "edgeMargin", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiFollow, edgeMargin)) },
        { "maxDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiFollow, maxDistance)) },
        { "fadeDistance", FieldType::Float, static_cast<uint32_t>(offsetof(ray::UiFollow, fadeDistance)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::UiFollow) == 56 && offsetof(ray::UiFollow, rayObject) == 48, "the engine lays UiFollow out this way");
    inline ComponentDesc UiFollow_rayDesc = { "engine:UiFollow", static_cast<uint32_t>(sizeof(ray::UiFollow)),
        static_cast<uint32_t>(alignof(ray::UiFollow)), nullptr, UiFollow_rayFields, 7, nullptr };
    }
    // (The engine's: what UiFollow is, for Get<UiFollow>.)
    inline detail::ComponentDesc* RayComponentDesc(UiFollow*) { return &detail::UiFollow_rayDesc; }

    namespace detail
    {
        // The Text Field component (in files: TextField): its fields (ray::TextField adds its calls).
        struct TextFieldFields
        {
            // Text. What it holds: one line, typed by the player while playing. Code reads it
            // (field->text) and can set it. Shown with the font, size and colour of the Text on the
            // same object.
            Text text = "";
            // Placeholder. Shown faint while it holds nothing, to say what goes here (Your name).
            Text placeholder = "";
            // Max Length. The most it takes. Plain letters and digits count one each; accented letters
            // two, and other scripts up to four. (1 to 63)
            int maxLength = 32;
            // The choices for Takes.
            enum class Content : int32_t { Anything, WholeNumber, Number };
            // Takes. Anything: whatever is typed. Whole Number: digits, with a minus first. Number:
            // those and one point.
            Content content = Content::Anything;
            // Interactable. Off: it can't be typed into, and is drawn faded.
            bool interactable = true;
            // Selection Colour. Behind the letters that are selected (dragged over, or with Shift and
            // the arrows).
            Color selectionColour = { 0.25f, 0.5f, 1.0f };
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc TextFieldFields_rayFields[] = {
        { "text", FieldType::Text, static_cast<uint32_t>(offsetof(TextFieldFields, text)) },
        { "placeholder", FieldType::Text, static_cast<uint32_t>(offsetof(TextFieldFields, placeholder)) },
        { "maxLength", FieldType::Int, static_cast<uint32_t>(offsetof(TextFieldFields, maxLength)) },
        { "content", FieldType::Int, static_cast<uint32_t>(offsetof(TextFieldFields, content)) },
        { "interactable", FieldType::Bool, static_cast<uint32_t>(offsetof(TextFieldFields, interactable)) },
        { "selectionColour", FieldType::Color, static_cast<uint32_t>(offsetof(TextFieldFields, selectionColour)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(TextFieldFields) == 160 && offsetof(TextFieldFields, rayObject) == 152, "the engine lays TextField out this way");
    inline ComponentDesc TextFieldFields_rayDesc = { "engine:TextField", static_cast<uint32_t>(sizeof(TextFieldFields)),
        static_cast<uint32_t>(alignof(TextFieldFields)), nullptr, TextFieldFields_rayFields, 6, nullptr };
    }

    namespace detail
    {
        // The Sound Source component (in files: SoundSource): its fields (ray::SoundSource adds its
        // calls).
        struct SoundSourceFields
        {
            // Enabled. Switch it off and it stops (fading out over Fade Out); on again, it plays if
            // Play on Start is on.
            bool enabled = true;
            // The choices for Bus.
            enum class Bus : int32_t { Music, Ambience, Effects, Voice, UI, TheProjectS };
            // Bus. Which volume it's mixed under, so the player's settings and the game's code can turn
            // a whole kind of sound up or down at once (ray::Sound::SetBusVolume, FadeBus, Muffle):
            // Music, Ambience (wind, birds, a room's hum), Effects (most things), Voice (speech) or UI
            // (menus: not paused with the game's sounds). The Project's: one of the project's own buses
            // (Build Settings > Audio), named below.
            Bus bus = Bus::Effects;
            // Own Bus. The name of one of the project's own buses (Build Settings > Audio: Footsteps,
            // Weapons). A name that isn't one plays on Effects, with a Console line.
            Text ownBus = "";
            // Volume. How loud: 1 as recorded, 0 silent, up to 2 (twice as loud: it can distort). (0 to
            // 2)
            float volume = 1.0f;
            // Pitch. 1 as recorded; 2 an octave higher and twice as fast, 0.5 an octave lower and half
            // as fast. (0.1 to 4)
            float pitch = 1.0f;
            // Pitch Variation. Each time it plays, the pitch moves a random amount up or down, up to
            // this share of an octave (0.1: a little), so a sound played again and again doesn't sound
            // copied (footsteps, impacts). (0 to 1)
            float pitchVariation = 0.0f;
            // Loop. Starts again at its end, until stopped (a waterfall, a hum, music).
            bool loop = false;
            // Play on Start. Plays as soon as the game starts, or when the object is spawned or
            // switched on. Off: it waits for the game's code to play it (ray::SoundSource Play).
            bool playOnStart = true;
            // In the World. On: heard from its object's place, louder near and quieter far, from the
            // left or the right as the listener turns. Off: heard the same everywhere (music, the
            // game's UI).
            bool inTheWorld = true;
            // Near. Closer than this, it's at its full volume. Drawn as the inner sphere when selected.
            // (0 to 1000)
            float nearDistance = 1.0f;
            // Far. Past this, it can't be heard. Drawn as the outer sphere when selected. (0.1 to
            // 10000)
            float farDistance = 40.0f;
            // The choices for Falloff.
            enum class Falloff : int32_t { Natural, Linear };
            // Falloff. How it gets quieter between Near and Far. Natural: as sound does in the open,
            // dropping quickly near the source and slowly far off. Linear: evenly all the way.
            Falloff falloff = Falloff::Natural;
            // Fade In. Seconds it takes to rise to its volume each time it starts (0: at once). (0 to
            // 60)
            float fadeIn = 0.0f;
            // Fade Out. Seconds it takes to fall silent when stopped, switched off or removed (0: at
            // once). A sound that simply reaches its end isn't faded. (0 to 60)
            float fadeOut = 0.0f;
            // The engine's: which object these values are (set when it hands them out).
            uint64_t rayObject = 0;
        };
    inline const FieldDesc SoundSourceFields_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(SoundSourceFields, enabled)) },
        { "bus", FieldType::Int, static_cast<uint32_t>(offsetof(SoundSourceFields, bus)) },
        { "ownBus", FieldType::Text, static_cast<uint32_t>(offsetof(SoundSourceFields, ownBus)) },
        { "volume", FieldType::Float, static_cast<uint32_t>(offsetof(SoundSourceFields, volume)) },
        { "pitch", FieldType::Float, static_cast<uint32_t>(offsetof(SoundSourceFields, pitch)) },
        { "pitchVariation", FieldType::Float, static_cast<uint32_t>(offsetof(SoundSourceFields, pitchVariation)) },
        { "loop", FieldType::Bool, static_cast<uint32_t>(offsetof(SoundSourceFields, loop)) },
        { "playOnStart", FieldType::Bool, static_cast<uint32_t>(offsetof(SoundSourceFields, playOnStart)) },
        { "inTheWorld", FieldType::Bool, static_cast<uint32_t>(offsetof(SoundSourceFields, inTheWorld)) },
        { "nearDistance", FieldType::Float, static_cast<uint32_t>(offsetof(SoundSourceFields, nearDistance)) },
        { "farDistance", FieldType::Float, static_cast<uint32_t>(offsetof(SoundSourceFields, farDistance)) },
        { "falloff", FieldType::Int, static_cast<uint32_t>(offsetof(SoundSourceFields, falloff)) },
        { "fadeIn", FieldType::Float, static_cast<uint32_t>(offsetof(SoundSourceFields, fadeIn)) },
        { "fadeOut", FieldType::Float, static_cast<uint32_t>(offsetof(SoundSourceFields, fadeOut)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(SoundSourceFields) == 120 && offsetof(SoundSourceFields, rayObject) == 112, "the engine lays SoundSource out this way");
    inline ComponentDesc SoundSourceFields_rayDesc = { "engine:SoundSource", static_cast<uint32_t>(sizeof(SoundSourceFields)),
        static_cast<uint32_t>(alignof(SoundSourceFields)), nullptr, SoundSourceFields_rayFields, 14, nullptr };
    }

    // The Sound Listener component (in files: SoundListener).
    struct SoundListener
    {
        // Enabled. The ears: placed sounds are heard from here, facing where this object faces, instead
        // of from the camera. For a game whose camera is away from the player (third person, top down):
        // put it on the character. The first one that is on counts; with none, the camera listens.
        bool enabled = true;
        // The engine's: which object these values are (set when it hands them out).
        uint64_t rayObject = 0;
    };
    namespace detail
    {
    inline const FieldDesc SoundListener_rayFields[] = {
        { "enabled", FieldType::Bool, static_cast<uint32_t>(offsetof(ray::SoundListener, enabled)) },
        { nullptr, FieldType::Float, 0 } };
    static_assert(sizeof(ray::SoundListener) == 16 && offsetof(ray::SoundListener, rayObject) == 8, "the engine lays SoundListener out this way");
    inline ComponentDesc SoundListener_rayDesc = { "engine:SoundListener", static_cast<uint32_t>(sizeof(ray::SoundListener)),
        static_cast<uint32_t>(alignof(ray::SoundListener)), nullptr, SoundListener_rayFields, 1, nullptr };
    }
    // (The engine's: what SoundListener is, for Get<SoundListener>.)
    inline detail::ComponentDesc* RayComponentDesc(SoundListener*) { return &detail::SoundListener_rayDesc; }

    namespace detail
    {
        // Every one above, for the engine's tests.
        inline const ComponentDesc* const kEngineComponents[] = {
            &HeightFog_rayDesc,
            &DirectionalLight_rayDesc,
            &PointLight_rayDesc,
            &SpotLight_rayDesc,
            &Sky_rayDesc,
            &Clouds_rayDesc,
            &Exposure_rayDesc,
            &ToneMapping_rayDesc,
            &Bloom_rayDesc,
            &PostShader_rayDesc,
            &ComputePassFields_rayDesc,
            &SurfaceEffect_rayDesc,
            &WhiteBalance_rayDesc,
            &ColourAdjustments_rayDesc,
            &ChannelMixer_rayDesc,
            &LiftGammaGain_rayDesc,
            &ShadowsMidtonesHighlights_rayDesc,
            &SplitToning_rayDesc,
            &ColourLookup_rayDesc,
            &Vignette_rayDesc,
            &ChromaticAberration_rayDesc,
            &FilmGrain_rayDesc,
            &LensDistortion_rayDesc,
            &DepthOfField_rayDesc,
            &AspectRatio_rayDesc,
            &HeatHaze_rayDesc,
            &LensFlare_rayDesc,
            &Wind_rayDesc,
            &Water_rayDesc,
            &ParticleEmitterFields_rayDesc,
            &Decal_rayDesc,
            &Volume_rayDesc,
            &CameraPath_rayDesc,
            &CameraKey_rayDesc,
            &Collider_rayDesc,
            &RigidbodyFields_rayDesc,
            &CharacterFields_rayDesc,
            &NavAgentFields_rayDesc,
            &Camera_rayDesc,
            &AnimatorFields_rayDesc,
            &BlendShapesFields_rayDesc,
            &Screen_rayDesc,
            &UiRect_rayDesc,
            &Panel_rayDesc,
            &UiImage_rayDesc,
            &Label_rayDesc,
            &ButtonFields_rayDesc,
            &ToggleFields_rayDesc,
            &SliderFields_rayDesc,
            &ProgressBar_rayDesc,
            &ScrollView_rayDesc,
            &UiList_rayDesc,
            &ListRow_rayDesc,
            &UiFollow_rayDesc,
            &TextFieldFields_rayDesc,
            &SoundSourceFields_rayDesc,
            &SoundListener_rayDesc,
        };
    }
}

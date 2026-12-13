// RayEngine - the scene's post effects, as the renderer takes them (2026-10-15): the first
// Exposure, Tone Mapping and Bloom components that are on, on entities that are drawn (as the fog:
// SceneFog.h). None: exposure 0, AgX, no bloom. No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>
#include "scene/SceneWorld.h"

#include <string>

namespace ray
{
    struct PostSettings
    {
        float exposure = 1.f;               // the light's multiplier: 2 to the power of Exposure's stops
        // Exposure's Automatic mode (shaders/post/AutoExposure.h): `exposureStops` added to what's
        // measured, within the limits.
        bool autoExposure = false;
        float exposureStops = 0.f;
        float exposureMinimum = -6.f, exposureMaximum = 6.f;
        float adaptToLight = 3.f, adaptToDark = 1.f;
        uint32_t toneMapper = 0;            // TONE_MAPPER_* (shaders/post/ToneCurves.h): AgX by default
        float bloomIntensity = 0.f;         // 0: no bloom
        float bloomScatter = 0.7f;
        donut::math::float3 bloomTint = { 1.f, 1.f, 1.f };
        float bloomThreshold = 0.f;
        std::string bloomDirt;              // a texture's GUID ("": none)
        float bloomDirtIntensity = 0.f;

        // Colour grading (shaders/post/Grading.h), the settings in the shader's terms, and whether
        // any grading component is on (else the tone curve alone: no table).
        bool grading = false;
        donut::math::float3 whiteBalance = { 1.f, 1.f, 1.f };   // LMS multipliers
        donut::math::float3 colourFilter = { 1.f, 1.f, 1.f };
        float contrast = 1.f, hueShift = 0.f, saturation = 1.f;   // contrast and saturation: 1 none; hue in turns
        donut::math::float3 mixRed = { 1.f, 0.f, 0.f }, mixGreen = { 0.f, 1.f, 0.f }, mixBlue = { 0.f, 0.f, 1.f };
        donut::math::float3 lift = { 0.f, 0.f, 0.f }, gamma = { 1.f, 1.f, 1.f }, gain = { 1.f, 1.f, 1.f };
        donut::math::float3 shadows = { 1.f, 1.f, 1.f }, midtones = { 1.f, 1.f, 1.f }, highlights = { 1.f, 1.f, 1.f };
        donut::math::float3 splitShadows = { 0.2140f, 0.2140f, 0.2140f }, splitHighlights = { 0.2140f, 0.2140f, 0.2140f };
        float splitBalance = 0.f;           // -1 to 1
        std::string lookup;                 // a .cube asset's GUID ("": none)
        float lookupContribution = 0.f;
        bool lookupFilmLog = false;         // the table takes film log, in place of the tone curve

        // Lens effects (shaders/post/Lens.h): each 0 is off.
        float vignetteIntensity = 0.f, vignetteSmoothness = 0.2f;
        donut::math::float3 vignetteColour = { 0.f, 0.f, 0.f };
        float chromatic = 0.f;
        float grainIntensity = 0.f, grainSize = 1.5f, grainResponse = 0.8f;
        float distortion = 0.f, distortionScale = 1.f;

        // Depth of field (shaders/post/DepthOfField.h).
        bool depthOfField = false;
        bool autoFocus = false;
        float focusDistance = 5.f;          // metres
        float focusSpeed = 4.f;
        float aperture = 1.8f;              // f-number
        float focalLength = 0.05f;          // metres
        float maxBlur = 0.015f;             // a share of the screen's height
        uint32_t dofSamples = 32;

        // The film look (2026-10-27): the Bloom's halation; the picture's shape (0: the screen's); heat haze.
        float halation = 0.f;
        donut::math::float3 halationColour = { 1.f, 0.25f, 0.08f };
        float aspectRatio = 0.f;
        float hazeIntensity = 0.f, hazeStart = 20.f, hazeFull = 400.f, hazeSize = 1.f, hazeSpeed = 1.f;

        // The sun's lens flare (2026-11-17): 0 intensity is off.
        float flareIntensity = 0.f, flareGhostSize = 1.f, flareCoating = 0.6f, flareFringe = 0.5f, flareGlow = 0.3f;
        float flareStarburst = 0.5f;
        uint32_t flareGhosts = 6, flareBlades = 9;
        donut::math::float3 flareTint = { 1.f, 1.f, 1.f };
    };

    // The Aspect Ratio component's shapes, width over height (Custom last: its own value).
    float AspectRatioOf(int shape, float custom);

    // Where a picture of `aspect` (width over height; 0: the screen's) sits on a `width` x `height`
    // screen: as wide as it fits, centred, the rest the bars. Its vertical field of view, for the same
    // framing as the whole screen's with the bars laid over it (a crop): `fovDegrees` is the screen's.
    struct PictureRect
    {
        uint32_t x = 0, y = 0, width = 0, height = 0;
        float fovDegrees = 0.f;
    };
    PictureRect PictureOnScreen(uint32_t width, uint32_t height, float aspect, float fovDegrees);

    // How many kinds ScenePost counts (`counts`): Exposure, Tone Mapping, Bloom, then the grading and
    // lens components in the order ScenePostNames lists.
    inline constexpr size_t kPostKinds = 18;
    extern const char* const kPostNames[kPostKinds];

    // `counts` (optional, kPostKinds): how many of each are on, so a second one can be reported (only
    // one counts).
    PostSettings ScenePost(SceneWorld& world, size_t* counts = nullptr);

    // The project's own full-screen effect (post shaders, 2026-11-16): the first Post Shader component
    // that is on and drawn (`out`); false: none. `on`: how many are on (only one counts).
    bool ScenePostShader(SceneWorld& world, PostShader& out, size_t* on = nullptr);
    // The scene's Surface Effect: the first that is on and drawn (`on`: how many are).
    bool SceneSurfaceEffect(SceneWorld& world, SurfaceEffect& out, size_t* on = nullptr);

    // White Balance's Temperature and Tint (-100 to 100) as the multipliers of the eye's cone
    // responses (LMS) that the grading applies: 1, 1, 1 at 0, 0. From the colour of daylight at that
    // temperature (CIE's standard illuminant series) adapted to D65 (CAT02).
    donut::math::float3 WhiteBalanceScale(float temperature, float tint);
}

// RayEngine - a game's graphics settings (game builds GB5, docs/plans/game-build.md): one list of the
// engine's knobs a game's own settings page sets through ray::Graphics (include/rayengine/Graphics.h).
// The developer's defaults are in Project.json ("graphics", File > Build Settings); a player's choices
// are remembered between runs, per game (Settings.json in the player's folder for it). No built-in
// menu: the game's own UI decides what to show (2026-10-27). No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace ray
{
    struct GameGraphics
    {
        enum class Display : uint32_t { Fullscreen = 0, Windowed = 1 };
        Display display = Display::Fullscreen;
        bool vsync = true;
        // The upscaler's mode (QualityResolution): 0 Native, 1 Quality, 2 Balanced, 3 Performance.
        uint32_t resolution = 2;
        // The picture's size, as a percentage of the window's width and height (50 to 100), stretched to
        // fill it: below 100 every pass, lighting and all, has fewer pixels; softer (2026-11-09).
        // The Resolution above is of this size.
        uint32_t resolutionScale = 100;
        // Light bouncing between surfaces (ReSTIR PT); off: direct light only (ReSTIR DI), much cheaper.
        uint32_t bounces = 3;           // 0 to 4: how many times light bounces; 0: direct light only (much cheaper)
        // The fog's Quality (Height Fog) wherever its Quality is Global (its default; a Fog with a
        // Quality of its own keeps it): 0 Low, 1 Medium, 2 High, 3 Ultra. High by default (the author,
        // 2026-10-27; a cap on the scene's until 2026-10-31).
        uint32_t fogQuality = 2;
        // Light Picking (2026-12-20: "I'd just call it light sampling ... Give it a range slider 2-32"): how
        // many of the scene's lights each pixel weighs up before it picks one to be lit by: 2, 4, 8, 16 or 32.
        // Fewer is cheaper and noisier, and lights that are picked rarely can come out of a denoiser dimmer.
        uint32_t lightPicking = 8;
        // Texture Quality (2026-11-16; "a global texture resolution ... doesnt affect framerate
        // but rather VRAM"): 0 Full, 1 Half, 2 Quarter. Each step halves every compressed texture's
        // sides (a quarter of its video memory), none below 256 pixels; applied at once, the textures
        // read again (assets/ReducedTextureFiles.h).
        uint32_t textureQuality = 0;
        // (Bounce light's reuse over time and from neighbours was a setting here from 2026-11-05 to
        // 2026-11-07: measured against the reference with DLSS-RR it never paid for itself, so it's a
        // debug switch now, View > Debug > Measurements; 2026-11-07. Its old keys are ignored.)

        // Values out of range brought within it.
        [[nodiscard]] GameGraphics Clamped() const;
        friend bool operator==(const GameGraphics&, const GameGraphics&) = default;
    };

    // Light Picking's five steps, 2, 4, 8, 16, 32, each twice the last (noise falls with the square root of the count;
    // 2026-12-20: a slider of five stops, as Bounces'). The shader takes up to 64; 32 cost 1.2 ms over 8 among
    // 200 lights on a fast card.
    inline constexpr uint32_t kLightSamplesLeast = 2;
    inline constexpr uint32_t kLightSamplesMost = 32;
    inline constexpr uint32_t kLightSamplesSteps = 5;
    // The step (0 to 4) a count falls in, rounded down to a step; and a step's count.
    inline constexpr uint32_t LightSamplesStep(uint32_t samples)
    {
        uint32_t step = 0;
        while (step + 1 < kLightSamplesSteps && (kLightSamplesLeast << (step + 1)) <= samples)
            ++step;
        return step;
    }
    inline constexpr uint32_t LightSamplesAt(uint32_t step)
    {
        return kLightSamplesLeast << (step < kLightSamplesSteps ? step : kLightSamplesSteps - 1);
    }
    inline constexpr uint32_t ClampedLightSamples(uint32_t samples) { return LightSamplesAt(LightSamplesStep(samples)); }

    // A photo's settings (View > Take Photo, ray::Graphics::TakePhoto): `now` with every quality setting at its
    // highest: Native resolution, Resolution Scale 100, 4 bounces, Light Picking 32, Fog Quality Ultra,
    // Texture Quality Full. The display and vsync as they are.
    GameGraphics PhotoGraphics(const GameGraphics& now);
    // How long a photo lets the light settle at them before it's saved (the denoiser's history filled,
    // the light's reuse caught up): at least this many frames and seconds, the game held still.
    inline constexpr int kPhotoSettleFrames = 48;
    inline constexpr float kPhotoSettleSeconds = 1.f;

    // As JSON, the names as ray::Graphics has them ("display": "Fullscreen", "vsync": true, ...).
    Json::Value GraphicsToJson(const GameGraphics& settings);
    // Reads what's there over `settings` (a missing or unknown value keeps it).
    void GraphicsFromJson(const Json::Value& json, GameGraphics& settings);
    // A whole file's text, and reading one back (false if it isn't JSON; `settings` unchanged then).
    std::string FormatGraphicsFile(const GameGraphics& settings);
    bool ParseGraphicsFile(const std::string& text, GameGraphics& settings);
}

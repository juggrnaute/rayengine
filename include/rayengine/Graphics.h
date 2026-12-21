// RayEngine - the graphics settings a game's own settings page changes: full screen or windowed,
// vsync, the rendering resolution and resolution scale, bounces, the fog's quality and the
// textures' size. The engine has no settings menu of its own: show these however the game's UI likes.
// And photos: a picture at the highest quality, ray::Graphics::TakePhoto.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "rayengine/detail/Api.h"

#include <cstdint>

namespace ray
{
    // How the game's window shows.
    enum class DisplayMode : uint32_t
    {
        Fullscreen = 0,     // the whole screen, at its own resolution
        Windowed = 1,       // a window on the desktop
    };

    // How many pixels are rendered before the upscaler (DLSS) makes the full picture: fewer is faster
    // and softer. Native renders every pixel.
    enum class RenderResolution : uint32_t
    {
        Native = 0,         // every pixel (slowest, sharpest)
        Quality = 1,        // about two thirds across and down
        Balanced = 2,       // about three fifths across and down
        Performance = 3,    // half across and down (fastest)
    };

    // How finely the fog is lit, for every Fog whose Quality is Global (its default; a Fog given a
    // Quality of its own keeps it). Its frame time and memory grow with it.
    enum class FogQuality : uint32_t
    {
        Low = 0,            // coarse fog, about a quarter of Medium's cost
        Medium = 1,         // about half High's
        High = 2,
        Ultra = 3,          // sharpest edges, about four times High's
    };

    // How big the textures are in video memory. Each step halves every texture's sides (a quarter of
    // its memory); small textures (256 pixels and under) and the game's UI are left alone. Doesn't
    // change the frame time, unless the textures didn't fit in the video memory: then it is the
    // setting that matters most. Applied at once: the textures are read again (a short pause).
    enum class TextureQuality : uint32_t
    {
        Full = 0,
        Half = 1,           // a quarter of the textures' memory
        Quarter = 2,        // a sixteenth
    };

    // The graphics settings, all together: Get them, change what the player chose, Set them back.
    struct GraphicsSettings
    {
        DisplayMode display = DisplayMode::Fullscreen;   // full screen or in a window
        bool vsync = true;                               // wait for the screen's refresh: no tearing, no faster than the screen
        RenderResolution resolution = RenderResolution::Balanced;   // pixels rendered before upscaling
        // The picture's size, as a percentage of the window's width and height (50 to 100), stretched
        // to fill it. The biggest performance setting: at 75 every pass, the lighting included, has about
        // half the pixels; the picture softens (the game's UI stays sharp). Resolution is of this size.
        int resolutionScale = 100;
        // How many times light bounces between surfaces on its way to what you see, 0 to 4. One of the
        // most expensive settings: each bounce costs about as much again (around a millisecond each on
        // a mid-range card), 0 is direct light only, much the cheapest (shadowed places go dark).
        int bounces = 3;
        // Light Picking, 2, 4, 8, 16 or 32 (another number is taken down to one of them): how many of the scene's lights each pixel weighs up
        // before it picks one to be lit by. Lower is faster and noisier, and small lights among many can
        // look dimmer; with few lights it may not make any difference. The sun, the sky and bounce light
        // don't change with it.
        int lightPicking = 8;
        FogQuality fogQuality = FogQuality::High;        // the fog's quality, where a Fog follows the game's
        TextureQuality textureQuality = TextureQuality::Full;   // the textures' size in video memory
    };

    namespace Graphics
    {
        // The settings now: the player's own (remembered from the last time), or the game's defaults
        // (File > Build Settings > Graphics) the first time. In the editor, its Edit > Graphics Settings.
        inline GraphicsSettings Get()
        {
            GraphicsSettings out;
            if (!detail::g_api)
                return out;
            detail::GraphicsData data{};
            detail::g_api->getGraphics(detail::g_api->engine, &data);
            out.display = DisplayMode(data.display);
            out.vsync = data.vsync != 0;
            out.resolution = RenderResolution(data.resolution);
            out.resolutionScale = int(data.resolutionScale);
            out.bounces = int(data.bounces);
            out.lightPicking = int(data.lightPicking);
            out.fogQuality = FogQuality(data.fogQuality);
            out.textureQuality = TextureQuality(data.textureQuality);
            return out;
        }
        // The game's defaults (File > Build Settings > Graphics): what a player gets the first time.
        // For a settings page's "Reset to defaults": `ray::Graphics::Set(ray::Graphics::Defaults());`.
        inline GraphicsSettings Defaults()
        {
            GraphicsSettings out;
            if (!detail::g_api)
                return out;
            detail::GraphicsData data{};
            detail::g_api->graphicsDefaults(detail::g_api->engine, &data);
            out.display = DisplayMode(data.display);
            out.vsync = data.vsync != 0;
            out.resolution = RenderResolution(data.resolution);
            out.resolutionScale = int(data.resolutionScale);
            out.bounces = int(data.bounces);
            out.lightPicking = int(data.lightPicking);
            out.fogQuality = FogQuality(data.fogQuality);
            out.textureQuality = TextureQuality(data.textureQuality);
            return out;
        }
        // Whether this player has settings of their own: saved from an earlier run, or Set this run.
        // False on a first start, when the game may choose its own starting settings (lower ones on a
        // slower computer, say) without undoing anything the player chose.
        inline bool PlayerChose()
        {
            return detail::g_api && detail::g_api->playerChoseGraphics(detail::g_api->engine) != 0;
        }
        // Changes them, at once (values out of range are brought within it), and remembers them for
        // the player's next start: change one with `auto s = ray::Graphics::Get(); s.vsync = false;
        // ray::Graphics::Set(s);`. In the editor, until Stop (full screen and vsync aren't changed there).
        inline void Set(const GraphicsSettings& settings)
        {
            if (!detail::g_api)
                return;
            detail::GraphicsData data{};
            data.display = uint32_t(settings.display);
            data.vsync = settings.vsync ? 1u : 0u;
            data.resolution = uint32_t(settings.resolution);
            data.resolutionScale = settings.resolutionScale < 50 ? 50u : settings.resolutionScale > 100 ? 100u : uint32_t(settings.resolutionScale);
            data.bounces = settings.bounces < 0 ? 0u : settings.bounces > 4 ? 4u : uint32_t(settings.bounces);
            data.lightPicking = uint32_t(settings.lightPicking < 2 ? 2 : settings.lightPicking > 32 ? 32 : settings.lightPicking);   // (no <algorithm> in a game's headers)
            data.fogQuality = uint32_t(settings.fogQuality);
            data.textureQuality = uint32_t(settings.textureQuality);
            detail::g_api->setGraphics(detail::g_api->engine, &data);
        }
        // Takes a photo: every quality setting raised to its highest for a moment (Native resolution,
        // Resolution Scale 100, 4 bounces, Light Picking 32, Fog Ultra, Texture Quality Full), the game held still while the
        // light settles (about a second: the game's code, physics and animation wait, as with the window in
        // the background), the picture saved as a PNG in the player's Pictures folder, in a folder named
        // after the game, then the settings put back. The game's UI isn't in it. False if one is being
        // taken already. Costs nothing until it's called.
        inline bool TakePhoto()
        {
            return detail::g_api && detail::g_api->takePhoto(detail::g_api->engine) != 0;
        }
        // Whether a photo is settling now (the game is held).
        inline bool TakingPhoto()
        {
            return detail::g_api && detail::g_api->takingPhoto(detail::g_api->engine) != 0;
        }
    }
}

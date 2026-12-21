// RayEngine - what the game's graphics settings cost, in words.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/GraphicsHelp.h"

#include "project/GameGraphics.h"
#include "render/DlssMath.h"
#include "render/SceneFog.h"
#include "stats/EngineStats.h"

#include <algorithm>
#include <cstdio>

namespace ray
{
    const char* FogQualityName(uint32_t quality)
    {
        static const char* const names[] = { "Low", "Medium", "High", "Ultra" };
        return names[std::min(quality, 3u)];
    }

    std::string FogQualityHelp(uint32_t quality, uint32_t width, uint32_t height)
    {
        quality = std::min(quality, 3u);
        static const char* const what[] = {
            "Coarse fog: cells 16 pixels across, 64 slices in depth. About a quarter of Medium's frame time.",
            "Cells 8 pixels across, 64 slices: about half High's frame time and memory.",
            "Cells 8 pixels across, 128 slices: sharp light shafts and fog edges along the view (the default).",
            "Cells 4 pixels across, 128 slices: the sharpest edges, at about four times High's frame time and memory.",
        };
        std::string text = what[quality];
        if (width > 0 && height > 0)
        {
            HeightFog fog;
            fog.quality = HeightFog::Quality(quality + 1);
            text += " Its grid takes about " + FormatBytes(FogGridBytes(FogGridOf(fog), width, height)) + " of video memory at the "
                + std::to_string(width) + " x " + std::to_string(height) + " being rendered now (it grows with the pixels rendered).";
        }
        text += " Every Fog whose Quality is Global follows this; a Fog given a Quality of its own keeps it.";
        return text;
    }

    std::string LightSamplesHelp(uint32_t samples)
    {
        samples = ClampedLightSamples(samples);
        const char* what = samples < 8 ? " Faster and noisier than the default, 8; small lights among many can look dimmer."
                           : samples > 8 ? " Cleaner where there are many lights than the default, 8, for more frame time (32: about a "
                                           "millisecond more on a fast card at 1920 x 1080; more on a slower one)."
                                         : " The default.";
        return "How many of the scene's lights each pixel weighs up before it picks the one it's lit by: " + std::to_string(samples)
            + "." + what
            + " It only changes the frame time and how accurate the light is in scenes with many lights; in a scene with few lights it "
              "may not make any difference. The sun, the sky and bounce light don't follow it (bounce light has a setting of its own, "
              "Bounces).";
    }

    const char* TextureQualityName(uint32_t quality)
    {
        static const char* const names[] = { "Full", "Half", "Quarter" };
        return names[std::min(quality, 2u)];
    }

    std::string TextureQualityHelp(uint32_t quality)
    {
        static const char* const what[] = {
            "Every texture at its own size (the default).",
            "Every texture at half its width and height: a quarter of the textures' video memory. Softer up close.",
            "Every texture at a quarter of its width and height: a sixteenth of the textures' video memory. Blurry up close.",
        };
        return std::string(what[std::min(quality, 2u)])
            + " Doesn't change the frame time, unless the textures didn't fit in the video memory (then the frame rate collapses, and "
              "this is what brings it back). Textures 256 pixels and under, and the game's UI, are never made smaller. Changing it "
              "reads the textures again: a short pause.";
    }

    std::string BouncesHelp(uint32_t bounces)
    {
        // (Says it's expensive whatever it's set to: 2026-11-25.)
        static const char* const cost = " One of the most expensive settings: each bounce costs about as much again (around a "
                                        "millisecond each on a mid-range card); 0 costs nothing.";
        bounces = std::min(bounces, 4u);
        if (bounces == 0)
            return "No bounce light: direct light only, much the cheapest. Places no light shines on directly (rooms lit through a "
                   "window, the shadowed side of things) go dark." + std::string(cost);
        if (bounces == 1)
            return "Light bounces once on its way to the surface you see. Places lit only by light bouncing twice or more (deep "
                   "crevices, rooms off a lit room) come out darker." + std::string(cost);
        if (bounces == 3)
            return "Light bounces up to 3 times on its way to the surface you see (the default)." + std::string(cost);
        if (bounces == 4)
            return "Light bounces up to 4 times on its way to the surface you see: the most accurate, a little brighter indoors "
                   "than 3." + std::string(cost);
        return "Light bounces up to " + std::to_string(bounces) + " times on its way to the surface you see. Outdoors most bounce "
               "light comes from the first one or two." + std::string(cost);
    }

    std::string ResolutionHelp(uint32_t mode, uint32_t width, uint32_t height, bool applies)
    {
        const QualityResolution m = QualityResolution(std::min(mode, 3u));
        if (!applies)
            return "Rendering smaller needs a denoiser that enlarges (Edit > Graphics Settings > Denoiser) and the real-time renderer: it enlarges "
                   "the image back to the Scene view. Native until then. (Resolution Scale works with any denoiser.)";
        char text[512];
        if (m == QualityResolution::Native)
        {
            std::snprintf(text, sizeof(text), "100%%: rendered at the picture's own size (%ux%u); the denoiser cleans it and smooths edges. "
                "The sharpest and the slowest.", width, height);
            return text;
        }
        const float scale = QualityResolutionScale(m);
        const donut::math::uint2 size = ScaledRenderSize(m, width, height);
        std::snprintf(text, sizeof(text), "%.0f%% of the picture's width and height (%.0f%% of its pixels): about %ux%u here, enlarged "
            "by the denoiser to %ux%u. The lighting is worked out at the smaller size too, so most of the frame's cost falls with the "
            "pixels; the denoiser rebuilds the detail, so it softens only a little.%s",
            double(scale * 100.f), double(scale * scale * 100.f), size.x, size.y, width, height,
            m == QualityResolution::Quality ? "" : m == QualityResolution::Balanced ? " Between Quality and Performance."
                                                                                     : " The fastest; softest up close.");
        return text;
    }

    std::string ResolutionScaleHelp(uint32_t percent, uint32_t width, uint32_t height)
    {
        const uint32_t p = std::clamp(percent, kMinResolutionScale, 100u);
        const char* const what = "A major performance setting: the picture is made at this share of the screen's width and height, then "
                                 "stretched to fill it. Every pass, the lighting included, has fewer pixels to work on, so the frame's "
                                 "cost falls about as fast as the pixels do; the picture goes softer (the game's UI stays sharp). "
                                 "Resolution then works within this size.";
        char text[768];
        if (p == 100 || width == 0 || height == 0)
            std::snprintf(text, sizeof(text), "%s%s", what, p == 100 ? " 100%: the screen's own size." : "");
        else
        {
            const donut::math::uint2 size = ResolutionScaledSize(p, width, height);
            std::snprintf(text, sizeof(text), "%s %u%%: %ux%u here, stretched to %ux%u (%.0f%% of the pixels).", what, p, size.x, size.y,
                width, height, double(p * p) / 100.0);
        }
        return text;
    }
}

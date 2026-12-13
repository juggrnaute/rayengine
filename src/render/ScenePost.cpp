// RayEngine - the scene's post effects.
// Copyright (c) 2026 RayEngine contributors.

#include "render/ScenePost.h"
#include "post/ToneCurves.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // The first one on and drawn: the lowest entity ID, so the choice doesn't change from frame to frame.
        template<typename T>
        const T* FirstOn(SceneWorld& world, T& storage, size_t& on)
        {
            flecs::entity_t chosen = 0;
            on = 0;
            world.World().each([&](flecs::entity entity, const T& component) {
                if (!component.enabled || !component.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                    return;
                ++on;
                if (chosen == 0 || entity.id() < chosen)
                {
                    chosen = entity.id();
                    storage = component;
                }
            });
            return chosen ? &storage : nullptr;
        }
    }

    const char* const kPostNames[kPostKinds] = { "Exposure", "Tone Mapping", "Bloom", "White Balance", "Colour Adjustments",
        "Channel Mixer", "Lift Gamma Gain", "Shadows Midtones Highlights", "Split Toning", "Colour Lookup", "Vignette",
        "Chromatic Aberration", "Film Grain", "Lens Distortion", "Depth of Field", "Aspect Ratio", "Heat Haze", "Lens Flare" };

    float AspectRatioOf(int shape, float custom)
    {
        static const float shapes[] = { 2.2f, 2.39f, 1.85f, 16.f / 9.f, 4.f / 3.f };
        return shape >= 0 && shape < 5 ? shapes[shape] : std::clamp(custom, 0.5f, 4.f);
    }

    float3 WhiteBalanceScale(float temperature, float tint)
    {
        // The white point's chromaticity: along the daylight locus for Temperature, across it for Tint.
        const float t1 = temperature / 65.f, t2 = tint / 65.f;
        const float x = 0.31271f - t1 * (t1 < 0.f ? 0.1f : 0.05f);
        const float y = 2.87f * x - 3.f * x * x - 0.27509507f + t2 * 0.05f;
        // To LMS (CAT02), from XYZ with Y = 1.
        const float X = x / y, Y = 1.f, Z = (1.f - x - y) / y;
        const float3 lms(0.7328f * X + 0.4296f * Y - 0.1624f * Z, -0.7036f * X + 1.6975f * Y + 0.0061f * Z,
            0.0030f * X + 0.0136f * Y + 0.9834f * Z);
        const float3 d65(0.949237f, 1.03542f, 1.08728f);   // D65's LMS
        return d65 / lms;
    }

    PictureRect PictureOnScreen(uint32_t width, uint32_t height, float aspect, float fovDegrees)
    {
        PictureRect r;
        r.width = width;
        r.height = height;
        r.fovDegrees = fovDegrees;
        if (aspect <= 0.f || width == 0 || height == 0)
            return r;
        const float screen = float(width) / float(height);
        if (aspect > screen)
            r.height = std::max(1u, uint32_t(std::lround(float(width) / aspect)));   // (bars above and below)
        else
            r.width = std::max(1u, uint32_t(std::lround(float(height) * aspect)));   // (bars at the sides)
        r.x = (width - r.width) / 2;
        r.y = (height - r.height) / 2;
        // (Cropped: the screen's view with the bars over it, so the field of view narrows with the height.)
        const float half = 0.5f * fovDegrees * 3.14159265f / 180.f;
        r.fovDegrees = 2.f * std::atan(std::tan(half) * float(r.height) / float(height)) * 180.f / 3.14159265f;
        return r;
    }

    namespace
    {
        // A tint colour as a multiplier of brightness 1 (white: 1, 1, 1; black: none).
        float3 Tint(const float3& colour)
        {
            const float luma = 0.2126f * colour.x + 0.7152f * colour.y + 0.0722f * colour.z;
            return luma > 1e-4f ? colour / luma : float3(1.f);
        }
    }

    bool ScenePostShader(SceneWorld& world, PostShader& out, size_t* on)
    {
        size_t count = 0;
        const bool found = FirstOn(world, out, count) != nullptr;
        if (on)
            *on = count;
        return found;
    }

    bool SceneSurfaceEffect(SceneWorld& world, SurfaceEffect& out, size_t* on)
    {
        size_t count = 0;
        const bool found = FirstOn(world, out, count) != nullptr;
        if (on)
            *on = count;
        return found;
    }

    PostSettings ScenePost(SceneWorld& world, size_t* counts)
    {
        PostSettings settings;
        size_t on[kPostKinds] = {};
        Exposure exposure;
        if (FirstOn(world, exposure, on[0]))
        {
            settings.exposure = std::exp2(std::clamp(exposure.exposure, -16.f, 16.f));
            settings.autoExposure = exposure.mode == Exposure::Mode::Automatic;
            settings.exposureStops = std::clamp(exposure.exposure, -16.f, 16.f);
            settings.exposureMinimum = std::clamp(exposure.minimum, -16.f, 16.f);
            settings.exposureMaximum = std::clamp(exposure.maximum, settings.exposureMinimum, 16.f);
            settings.adaptToLight = std::max(exposure.adaptToLight, 0.01f);
            settings.adaptToDark = std::max(exposure.adaptToDark, 0.01f);
        }
        ToneMapping toneMapping;
        if (FirstOn(world, toneMapping, on[1]))
        {
            switch (toneMapping.mode)
            {
            case ToneMapping::Mode::Neutral: settings.toneMapper = TONE_MAPPER_NEUTRAL; break;
            case ToneMapping::Mode::ACES: settings.toneMapper = TONE_MAPPER_ACES; break;
            case ToneMapping::Mode::None: settings.toneMapper = TONE_MAPPER_NONE; break;
            case ToneMapping::Mode::Reinhard: settings.toneMapper = TONE_MAPPER_REINHARD; break;
            case ToneMapping::Mode::AgX:
            default: settings.toneMapper = TONE_MAPPER_AGX; break;
            }
        }
        Bloom bloom;
        if (FirstOn(world, bloom, on[2]))
        {
            settings.bloomIntensity = std::clamp(bloom.intensity, 0.f, 1.f);
            settings.bloomScatter = std::clamp(bloom.scatter, 0.f, 1.f);
            settings.bloomTint = bloom.tint;
            settings.bloomThreshold = std::max(bloom.threshold, 0.f);
            settings.bloomDirt = bloom.dirt;
            settings.bloomDirtIntensity = std::max(bloom.dirtIntensity, 0.f);
            settings.halation = std::clamp(bloom.halation, 0.f, 4.f);
            settings.halationColour = max(bloom.halationColour, float3(0.f));
        }

        // Colour grading: each one on turns the table on.
        WhiteBalance whiteBalance;
        if (FirstOn(world, whiteBalance, on[3]))
        {
            settings.grading = true;
            settings.whiteBalance = WhiteBalanceScale(std::clamp(whiteBalance.temperature, -100.f, 100.f), std::clamp(whiteBalance.tint, -100.f, 100.f));
        }
        ColourAdjustments adjustments;
        if (FirstOn(world, adjustments, on[4]))
        {
            settings.grading = true;
            settings.contrast = 1.f + std::clamp(adjustments.contrast, -100.f, 100.f) / 100.f;
            settings.colourFilter = max(adjustments.colourFilter, float3(0.f));
            settings.hueShift = std::clamp(adjustments.hueShift, -180.f, 180.f) / 360.f;
            settings.saturation = 1.f + std::clamp(adjustments.saturation, -100.f, 100.f) / 100.f;
        }
        ChannelMixer mixer;
        if (FirstOn(world, mixer, on[5]))
        {
            settings.grading = true;
            settings.mixRed = mixer.red;
            settings.mixGreen = mixer.green;
            settings.mixBlue = mixer.blue;
        }
        LiftGammaGain lgg;
        if (FirstOn(world, lgg, on[6]))
        {
            settings.grading = true;
            // Lift adds to the darks (a tint's share and the offset); gamma and gain multiply.
            settings.lift = (Tint(lgg.lift) - float3(1.f)) * 0.1f + float3(std::clamp(lgg.liftOffset, -1.f, 1.f) * 0.5f);
            settings.gamma = max(Tint(lgg.gamma) * std::exp2(std::clamp(lgg.gammaOffset, -1.f, 1.f)), float3(0.01f));
            settings.gain = Tint(lgg.gain) * std::exp2(std::clamp(lgg.gainOffset, -1.f, 1.f));
        }
        ShadowsMidtonesHighlights smh;
        if (FirstOn(world, smh, on[7]))
        {
            settings.grading = true;
            settings.shadows = Tint(smh.shadows) * std::exp2(std::clamp(smh.shadowsOffset, -2.f, 2.f));
            settings.midtones = Tint(smh.midtones) * std::exp2(std::clamp(smh.midtonesOffset, -2.f, 2.f));
            settings.highlights = Tint(smh.highlights) * std::exp2(std::clamp(smh.highlightsOffset, -2.f, 2.f));
        }
        SplitToning split;
        if (FirstOn(world, split, on[8]))
        {
            settings.grading = true;
            settings.splitShadows = split.shadows;
            settings.splitHighlights = split.highlights;
            settings.splitBalance = std::clamp(split.balance, -100.f, 100.f) / 100.f;
        }
        ColourLookup lookup;
        if (FirstOn(world, lookup, on[9]) && !lookup.lookup.empty())
        {
            settings.grading = true;
            settings.lookup = lookup.lookup;
            settings.lookupContribution = std::clamp(lookup.contribution, 0.f, 1.f);
            settings.lookupFilmLog = lookup.input == ColourLookup::Input::FilmLog;
        }

        // Lens effects.
        Vignette vignette;
        if (FirstOn(world, vignette, on[10]))
        {
            settings.vignetteIntensity = std::clamp(vignette.intensity, 0.f, 1.f);
            settings.vignetteSmoothness = std::clamp(vignette.smoothness, 0.01f, 1.f);
            settings.vignetteColour = vignette.colour;
        }
        ChromaticAberration chromatic;
        if (FirstOn(world, chromatic, on[11]))
            settings.chromatic = std::clamp(chromatic.intensity, 0.f, 1.f);
        FilmGrain grain;
        if (FirstOn(world, grain, on[12]))
        {
            settings.grainIntensity = std::clamp(grain.intensity, 0.f, 1.f);
            settings.grainSize = std::clamp(grain.size, 1.f, 8.f);
            settings.grainResponse = std::clamp(grain.response, 0.f, 1.f);
        }
        LensDistortion distortion;
        if (FirstOn(world, distortion, on[13]))
        {
            settings.distortion = std::clamp(distortion.intensity, -1.f, 1.f);
            settings.distortionScale = std::clamp(distortion.scale, 0.5f, 2.f);
        }
        DepthOfField dof;
        if (FirstOn(world, dof, on[14]))
        {
            settings.depthOfField = true;
            settings.autoFocus = dof.focus == DepthOfField::Focus::Centre;
            settings.focusDistance = std::clamp(dof.focusDistance, 0.1f, 10000.f);
            settings.focusSpeed = std::clamp(dof.focusSpeed, 0.1f, 30.f);
            settings.aperture = std::clamp(dof.aperture, 0.7f, 32.f);
            settings.focalLength = std::clamp(dof.focalLength, 10.f, 300.f) / 1000.f;
            settings.maxBlur = std::clamp(dof.maxBlur, 0.1f, 5.f) / 100.f;
            settings.dofSamples = dof.quality == DepthOfField::Quality::Low ? 16u : dof.quality == DepthOfField::Quality::High ? 64u : 32u;
        }
        AspectRatio aspect;
        if (FirstOn(world, aspect, on[15]))
            settings.aspectRatio = AspectRatioOf(int(aspect.shape), aspect.custom);
        HeatHaze haze;
        if (FirstOn(world, haze, on[16]))
        {
            settings.hazeIntensity = std::clamp(haze.intensity, 0.f, 1.f);
            settings.hazeStart = std::max(haze.startDistance, 0.f);
            settings.hazeFull = std::max(haze.fullDistance, settings.hazeStart + 0.1f);
            settings.hazeSize = std::clamp(haze.size, 0.1f, 10.f);
            settings.hazeSpeed = std::clamp(haze.speed, 0.f, 10.f);
        }
        LensFlare flare;
        if (FirstOn(world, flare, on[17]))
        {
            settings.flareIntensity = std::clamp(flare.intensity, 0.f, 2.f);
            settings.flareGhosts = uint32_t(std::clamp(flare.ghosts, 0, 8));
            settings.flareGhostSize = std::clamp(flare.ghostSize, 0.2f, 3.f);
            settings.flareBlades = uint32_t(std::clamp(flare.blades, 0, 9));
            if (settings.flareBlades > 0 && settings.flareBlades < 3)
                settings.flareBlades = 3;
            settings.flareCoating = std::clamp(flare.coating, 0.f, 1.f);
            settings.flareFringe = std::clamp(flare.colourFringe, 0.f, 1.f);
            settings.flareGlow = std::clamp(flare.glow, 0.f, 2.f);
            settings.flareStarburst = std::clamp(flare.starburst, 0.f, 2.f);
            settings.flareTint = flare.tint;
        }
        if (counts)
            for (size_t i = 0; i < kPostKinds; ++i)
                counts[i] = on[i];
        return settings;
    }
}

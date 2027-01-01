// RayEngine - colour grading, lens effects and automatic exposure (post effects, 2026-10-27): the
// shaders' own functions (shaders/post/Grading.h, Lens.h, AutoExposure.h) run here, the components
// gathered from a scene (render/ScenePost.h), and .cube tables read (assets/CubeLut.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/Zeroed.h"
#include "assets/CubeLut.h"
#include "post/AutoExposure.h"
#include "post/Grading.h"
#include "post/Lens.h"
#include "post/DepthOfField.h"
#include "project/AssetDatabase.h"
#include "render/ScenePost.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace ray::shader;
using namespace donut::math;

namespace
{
    GradingConstants Neutral(uint32_t toneMapper = TONE_MAPPER_AGX)
    {
        // As the post pass fills it from settings with nothing changed.
        const PostSettings s;
        GradingConstants g = Zeroed<GradingConstants>();
        g.whiteBalance = s.whiteBalance;
        g.contrast = s.contrast;
        g.colourFilter = s.colourFilter;
        g.hueShift = s.hueShift;
        g.mixRed = s.mixRed;
        g.saturation = s.saturation;
        g.mixGreen = s.mixGreen;
        g.toneMapper = toneMapper;
        g.mixBlue = s.mixBlue;
        g.lift = s.lift;
        g.gamma = s.gamma;
        g.gain = s.gain;
        g.shadows = s.shadows;
        g.midtones = s.midtones;
        g.highlights = s.highlights;
        g.splitShadows = s.splitShadows;
        g.splitHighlights = s.splitHighlights;
        return g;
    }

    void CheckClose(const float3& a, const float3& b, float within = 2e-3f)
    {
        CHECK(a.x == doctest::Approx(b.x).epsilon(within));
        CHECK(a.y == doctest::Approx(b.y).epsilon(within));
        CHECK(a.z == doctest::Approx(b.z).epsilon(within));
    }

    const float3 kColours[] = { float3(0.f), float3(0.18f), float3(1.f), float3(0.8f, 0.3f, 0.1f), float3(0.05f, 0.2f, 0.6f), float3(6.f, 4.f, 2.f) };
}

TEST_CASE("Grading: with every setting at its default, only the tone curve is applied")
{
    for (uint32_t mapper : { TONE_MAPPER_AGX, TONE_MAPPER_ACES, TONE_MAPPER_NEUTRAL, TONE_MAPPER_REINHARD })
        for (const float3& c : kColours)
        {
            INFO("mapper " << mapper << ", colour " << c.x << " " << c.y << " " << c.z);
            CheckClose(GradeColour(c, Neutral(mapper)), ToneMapWith(mapper, c), 5e-3f);
        }
    CHECK(WhiteBalanceScale(0.f, 0.f).x == doctest::Approx(1.f).epsilon(2e-3));
    CHECK(WhiteBalanceScale(0.f, 0.f).y == doctest::Approx(1.f).epsilon(2e-3));
    CHECK(WhiteBalanceScale(0.f, 0.f).z == doctest::Approx(1.f).epsilon(2e-3));
}

TEST_CASE("Grading: the table's coordinates keep black black and cover the light's range")
{
    CHECK(GradingLutEncode1(0.f) == 0.f);
    CHECK(GradingLutEncode1(-1.f) == 0.f);
    CHECK(GradingLutEncode1(GRADING_LUT_MAX) == doctest::Approx(1.f));
    CHECK(GradingLutEncode1(1000.f) == 1.f);
    for (float c : { 0.001f, 0.18f, 1.f, 10.f })
        CHECK(GradingLutDecode1(GradingLutEncode1(c)) == doctest::Approx(c).epsilon(1e-3));
    // About half a stop between the table's entries around middle grey (32 a side).
    const float step = 1.f / float(GRADING_LUT_SIZE - 1);
    const float u = GradingLutEncode1(0.18f);
    CHECK(std::log2(GradingLutDecode1(u + step) / 0.18f) < 0.75f);
}

TEST_CASE("Grading: white balance warms or cools, tint greens or pinks; greys stay grey at 0")
{
    const float3 grey(0.18f);
    const float3 warm = GradeWhiteBalance(grey, WhiteBalanceScale(50.f, 0.f));
    CHECK(warm.x > warm.z);   // (warmer: more red than blue)
    const float3 cool = GradeWhiteBalance(grey, WhiteBalanceScale(-50.f, 0.f));
    CHECK(cool.z > cool.x);
    const float3 magenta = GradeWhiteBalance(grey, WhiteBalanceScale(0.f, 50.f));
    CHECK(magenta.y < magenta.x);
    CHECK(magenta.y < magenta.z);
    CheckClose(GradeWhiteBalance(grey, WhiteBalanceScale(0.f, 0.f)), grey);
}

TEST_CASE("Grading: contrast around middle grey, saturation, hue shift and the channel mixer")
{
    // Contrast leaves middle grey where it is and spreads the rest.
    CheckClose(GradeContrast(float3(0.18f), 1.5f), float3(0.18f));
    CHECK(GradeContrast(float3(0.36f), 1.5f).x > 0.36f);
    CHECK(GradeContrast(float3(0.09f), 1.5f).x < 0.09f);
    // Saturation 0: grey of the same brightness.
    const float3 orange(0.8f, 0.3f, 0.1f);
    const float3 grey = GradeSaturation(orange, 0.f);
    CHECK(grey.x == doctest::Approx(grey.y));
    CHECK(grey.y == doctest::Approx(grey.z));
    CHECK(GradeLuma(grey) == doctest::Approx(GradeLuma(orange)));
    // Hue shift: a whole turn is none; half a turn makes red cyan-ish; greys don't move.
    CheckClose(GradeHueShift(orange, 1.f), orange);
    const float3 turned = GradeHueShift(float3(1.f, 0.f, 0.f), 0.5f);
    CHECK(turned.x < turned.y);
    CHECK(turned.x < turned.z);
    CheckClose(GradeHueShift(float3(0.4f), 0.3f), float3(0.4f));
    // The mixer: red made of green.
    CheckClose(GradeChannelMix(float3(0.1f, 0.7f, 0.2f), float3(0.f, 1.f, 0.f), float3(0.f, 1.f, 0.f), float3(0.f, 0.f, 1.f)),
        float3(0.7f, 0.7f, 0.2f));
}

TEST_CASE("Grading: lift, gamma and gain; shadows, midtones and highlights; split toning")
{
    for (float v : { 0.f, 0.2f, 0.5f, 1.f })
    {
        CheckClose(GradeLiftGammaGain(float3(v), float3(0.f), float3(1.f), float3(1.f)), float3(v));
        CheckClose(GradeShadowsMidtonesHighlights(float3(v), float3(1.f), float3(1.f), float3(1.f)), float3(v));
        CheckClose(GradeSplitToning(float3(v), float3(0.2140f), float3(0.2140f), 0.f), float3(v), 1e-2f);
    }
    // Lift raises black and leaves white; gain scales white; gamma moves the middle, not the ends.
    CHECK(GradeLiftGammaGain(float3(0.f), float3(0.2f), float3(1.f), float3(1.f)).x == doctest::Approx(0.2f));
    CHECK(GradeLiftGammaGain(float3(1.f), float3(0.2f), float3(1.f), float3(1.f)).x == doctest::Approx(1.f));
    CHECK(GradeLiftGammaGain(float3(1.f), float3(0.f), float3(1.f), float3(0.5f)).x == doctest::Approx(0.5f));
    CHECK(GradeLiftGammaGain(float3(0.5f), float3(0.f), float3(2.f), float3(1.f)).x > 0.5f);
    // A blue shadows tint touches the darks, not white.
    const float3 dark = GradeShadowsMidtonesHighlights(float3(0.05f), float3(0.5f, 0.5f, 2.f), float3(1.f), float3(1.f));
    CHECK(dark.z > dark.x);
    CheckClose(GradeShadowsMidtonesHighlights(float3(1.f), float3(0.5f, 0.5f, 2.f), float3(1.f), float3(1.f)), float3(1.f));
    // Split toning towards an orange highlight warms a bright grey.
    const float3 toned = GradeSplitToning(float3(0.8f), float3(0.2140f), float3(1.f, 0.4f, 0.05f), 0.f);
    CHECK(toned.x > toned.z);
}

TEST_CASE("Lens effects: the vignette darkens the corners, distortion bends towards them")
{
    const float aspect = 16.f / 9.f;
    CHECK(VignetteMask(float2(0.5f, 0.5f), 0.5f, 0.2f, aspect) == doctest::Approx(1.f));
    CHECK(VignetteMask(float2(0.f, 0.f), 0.5f, 0.2f, aspect) < 0.8f);
    CHECK(VignetteMask(float2(0.f, 0.f), 0.f, 0.2f, aspect) == doctest::Approx(1.f));
    // Round: as far from the centre across as up, the same darkening (in pixels).
    const float across = VignetteMask(float2(0.5f + 0.3f / aspect, 0.5f), 0.5f, 0.2f, aspect);
    const float up = VignetteMask(float2(0.5f, 0.8f), 0.5f, 0.2f, aspect);
    CHECK(across == doctest::Approx(up).epsilon(1e-3));

    const float2 corner(0.05f, 0.05f);
    const float2 same = LensDistort(corner, 0.f, 1.f, aspect);
    CHECK(same.x == doctest::Approx(corner.x));
    CHECK(same.y == doctest::Approx(corner.y));
    // Barrel: the corner reads from further out; pincushion, from further in; the centre doesn't move.
    CHECK(LensDistort(corner, 0.5f, 1.f, aspect).x < corner.x);
    CHECK(LensDistort(corner, -0.5f, 1.f, aspect).x > corner.x);
    CHECK(LensDistort(float2(0.5f, 0.5f), 0.8f, 1.f, aspect).x == doctest::Approx(0.5f));
    // Scale above 1 zooms in: the corner reads from nearer the centre.
    CHECK(LensDistort(corner, 0.f, 1.5f, aspect).x > corner.x);
}

TEST_CASE("Automatic exposure: middle grey at 0, within the limits, adapting faster to light than to dark")
{
    CHECK(ExposureTarget(std::log2(0.18f), 0.f, -6.f, 6.f) == doctest::Approx(0.f).epsilon(1e-4));
    CHECK(ExposureTarget(std::log2(0.18f) - 2.f, 0.f, -6.f, 6.f) == doctest::Approx(2.f));    // (twice as dark: a stop up... two)
    CHECK(ExposureTarget(std::log2(0.18f) - 10.f, 0.f, -6.f, 6.f) == doctest::Approx(6.f));   // (the limit)
    CHECK(ExposureTarget(std::log2(0.18f) - 10.f, 1.f, -6.f, 6.f) == doctest::Approx(7.f));   // (compensation after it)
    CHECK(ExposureTarget(std::log2(0.18f) + 10.f, 0.f, -6.f, 6.f) == doctest::Approx(-6.f));
    // A frame moves part of the way; a long time gets there.
    const float toLight = ExposureAdapt(2.f, 0.f, 0.1f, 3.f, 1.f);
    const float toDark = ExposureAdapt(0.f, 2.f, 0.1f, 3.f, 1.f);
    CHECK(toLight < 2.f);
    CHECK(toLight > 0.f);
    CHECK(2.f - toLight > toDark);   // (eyes adapt to light faster)
    CHECK(ExposureAdapt(0.f, 2.f, 30.f, 3.f, 1.f) == doctest::Approx(2.f));
    CHECK(ExposureBinLog2(0.f) > EXPOSURE_LOG2_MIN);
    CHECK(ExposureBinLog2(float(EXPOSURE_BINS) - 1.f) < EXPOSURE_LOG2_MAX);
}

TEST_CASE("Colour lookups: a .cube file's 3D table read; other kinds refused, saying why")
{
    std::string text = "# made by hand\nTITLE \"Warm\"\nLUT_3D_SIZE 2\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n";
    for (int b = 0; b < 2; ++b)
        for (int g = 0; g < 2; ++g)
            for (int r = 0; r < 2; ++r)
                text += std::to_string(r) + " " + std::to_string(g) + ".0 " + std::to_string(b) + "\r\n";
    CubeLut table;
    std::string error;
    REQUIRE_MESSAGE(ParseCubeLut(text, table, error), error);
    CHECK(table.size == 2);
    REQUIRE(table.rgb.size() == 24);
    CHECK(table.rgb[3] == 1.f);    // (the second entry: red changes fastest)
    CHECK(table.rgb[4] == 0.f);
    CHECK(table.rgb[21] == 1.f);   // (the last: white)

    CHECK_FALSE(ParseCubeLut("LUT_1D_SIZE 4\n0 0 0\n", table, error));
    CHECK(error.find("1D") != std::string::npos);
    CHECK_FALSE(ParseCubeLut("LUT_3D_SIZE 2\n0 0 0\n", table, error));
    CHECK(error.find("not 8") != std::string::npos);
    CHECK_FALSE(ParseCubeLut("LUT_3D_SIZE 2\nDOMAIN_MAX 2 2 2\n", table, error));
    CHECK(error.find("0 to 1") != std::string::npos);
    CHECK_FALSE(ParseCubeLut("LUT_3D_SIZE 2\n0 0 zero\n", table, error));
    CHECK_FALSE(ParseCubeLut("0 0 0\n", table, error));
    CHECK(AssetTypeFromPath("Grades/Warm.CUBE") == AssetType::Lookup);
}

TEST_CASE("Post effects: grading and lens components, their defaults changing nothing until set")
{
    for (const char* name : { "WhiteBalance", "ColourAdjustments", "ChannelMixer", "LiftGammaGain", "ShadowsMidtonesHighlights",
             "SplitToning", "ColourLookup", "Vignette", "ChromaticAberration", "FilmGrain", "LensDistortion" })
    {
        INFO(name);
        CHECK(FindValueType(name) != nullptr);
    }
    CHECK(ComponentLabel("ShadowsMidtonesHighlights") == "Shadows Midtones Highlights");

    const Guid prefabGuid = Guid::Parse("8d8d8d8da1b24c3d8e9f0a1b2c3d4e5f").value();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "b1b2c3d4";
    root.name = "Settings";
    ComponentData exposure{ "Exposure#1111" };
    exposure.fields["mode"] = "Automatic";
    exposure.fields["exposure"] = 0.5;
    exposure.fields["maximum"] = 3.0;
    root.components = { exposure, ComponentData{ "WhiteBalance#2222" }, ComponentData{ "Vignette#3333" }, ComponentData{ "ColourLookup#4444" } };
    prefab.entities.push_back(root);

    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(prefabGuid, "Settings.prefab", prefab);
    const flecs::entity a = document.AddInstance(prefabGuid, float3(0.f));
    size_t counts[kPostKinds] = {};
    PostSettings settings = ScenePost(world, counts);
    CHECK(settings.autoExposure);
    CHECK(settings.exposureStops == doctest::Approx(0.5f));
    CHECK(settings.exposureMaximum == doctest::Approx(3.f));
    CHECK(settings.grading);   // (a White Balance is on, even at 0: the table)
    CheckClose(settings.whiteBalance, float3(1.f));
    CHECK(settings.vignetteIntensity == doctest::Approx(0.3f));   // (a vignette's default shows)
    CHECK(settings.lookup.empty());   // (a Colour Lookup without a table is nothing)
    CHECK(counts[3] == 1);
    CHECK(counts[10] == 1);
    CHECK(std::string(kPostNames[10]) == "Vignette");

    std::string error;
    REQUIRE(document.SetOverride(a, "WhiteBalance#2222", "enabled", false, error));
    REQUIRE(document.SetOverride(a, "Vignette#3333", "enabled", false, error));
    settings = ScenePost(world);
    CHECK_FALSE(settings.grading);   // (none on: the tone curve alone, as before grading)
    CHECK(settings.vignetteIntensity == 0.f);
}

TEST_CASE("Depth of field: a thin lens's blur, none at the focus, more for a wider aperture or a longer lens")
{
    const float pixelsPerUnit = 1440.f / (2.f * std::tan(0.5f * 50.f * 3.14159265f / 180.f));
    auto coc = [&](float distance, float fNumber, float focalMm) {
        const float f = focalMm / 1000.f;
        return CircleOfConfusion(distance, 5.f, f / fNumber, f, pixelsPerUnit);
    };
    CHECK(coc(5.f, 1.8f, 50.f) == doctest::Approx(0.f).epsilon(1e-4));
    CHECK(coc(2.f, 1.8f, 50.f) < 0.f);    // (nearer: negative)
    CHECK(coc(20.f, 1.8f, 50.f) > 0.f);   // (further: positive)
    CHECK(coc(1.0e7f, 1.8f, 50.f) > coc(20.f, 1.8f, 50.f));   // (the sky: the most)
    CHECK(coc(1.0e7f, 1.8f, 50.f) < 40.f);   // (a 50 mm at f/1.8 focused at 5 m: a modest background blur)
    CHECK(coc(1.0e7f, 1.4f, 50.f) > coc(1.0e7f, 2.8f, 50.f));
    CHECK(coc(1.0e7f, 2.8f, 135.f) > coc(1.0e7f, 2.8f, 50.f));

    // The component as the renderer takes it.
    const Guid prefabGuid = Guid::Parse("9e9e9e9ea1b24c3d8e9f0a1b2c3d4e5f").value();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "c1b2c3d4";
    ComponentData dof{ "DepthOfField#5555" };
    dof.fields["focus"] = "Centre";
    dof.fields["quality"] = "High";
    dof.fields["focalLength"] = 85.0;
    root.components = { dof };
    prefab.entities.push_back(root);
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(prefabGuid, "Settings.prefab", prefab);
    document.AddInstance(prefabGuid, float3(0.f));
    const PostSettings settings = ScenePost(world);
    CHECK(settings.depthOfField);
    CHECK(settings.autoFocus);
    CHECK(settings.dofSamples == 64);
    CHECK(settings.focalLength == doctest::Approx(0.085f));
    CHECK(settings.aperture == doctest::Approx(1.8f));
    CHECK(settings.maxBlur == doctest::Approx(0.015f));
}

TEST_CASE("The film look: a wide picture centred with bars, its view cropped; heat haze and halation from the scene")
{
    // 2.20 : 1 on a 16 : 9 screen: as wide as the screen, bars above and below, the view narrower.
    PictureRect r = PictureOnScreen(1920, 1080, 2.2f, 60.f);
    CHECK(r.width == 1920);
    CHECK(r.height == 873);
    CHECK(r.x == 0);
    CHECK(r.y == (1080 - 873) / 2);
    CHECK(r.fovDegrees < 60.f);
    // The same horizontal view as the whole screen's (a crop).
    const float wide = std::atan(std::tan(r.fovDegrees * 0.5f * 3.14159265f / 180.f) * 2.2f);
    const float whole = std::atan(std::tan(30.f * 3.14159265f / 180.f) * 1920.f / 1080.f);
    CHECK(wide == doctest::Approx(whole).epsilon(1e-3));
    // 4 : 3: as tall as the screen, bars at the sides, the view as it was.
    r = PictureOnScreen(1920, 1080, 4.f / 3.f, 60.f);
    CHECK(r.height == 1080);
    CHECK(r.width == 1440);
    CHECK(r.x == 240);
    CHECK(r.fovDegrees == doctest::Approx(60.f));
    // None: the whole screen.
    r = PictureOnScreen(1920, 1080, 0.f, 60.f);
    CHECK(r.width == 1920);
    CHECK(r.height == 1080);
    CHECK(AspectRatioOf(0, 0.f) == doctest::Approx(2.2f));
    CHECK(AspectRatioOf(5, 3.f) == doctest::Approx(3.f));

    const Guid prefabGuid = Guid::Parse("aeaeaeaea1b24c3d8e9f0a1b2c3d4e5f").value();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "d1b2c3d4";
    ComponentData bloom{ "Bloom#6666" };
    bloom.fields["halation"] = 0.5;
    ComponentData aspect{ "AspectRatio#7777" };
    aspect.fields["shape"] = "2.39 : 1 (wide cinema)";
    root.components = { bloom, aspect, ComponentData{ "HeatHaze#8888" } };
    prefab.entities.push_back(root);
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(prefabGuid, "Settings.prefab", prefab);
    document.AddInstance(prefabGuid, float3(0.f));
    const PostSettings settings = ScenePost(world);
    CHECK(settings.halation == doctest::Approx(0.5f));
    CHECK(settings.halationColour.x > settings.halationColour.z);   // (reddish by default)
    CHECK(settings.aspectRatio == doctest::Approx(2.39f));
    CHECK(settings.hazeIntensity == doctest::Approx(0.3f));
    CHECK(settings.hazeFull > settings.hazeStart);
}

TEST_CASE("Grading: film log (Cineon) for print film emulation tables")
{
    CHECK(GradeCineon1(0.f) * 1023.f == doctest::Approx(95.f).epsilon(1e-3));     // (black's code value)
    CHECK(GradeCineon1(1.f) * 1023.f == doctest::Approx(685.f).epsilon(1e-3));    // (white's)
    const float grey = GradeCineon1(0.18f) * 1023.f;
    CHECK(grey > 440.f);
    CHECK(grey < 480.f);
    CHECK(GradeCineon1(20.f) == 1.f);   // (past the brightest the code covers, about 13 times white)
    // The two halves make the whole.
    const GradingConstants g = Neutral();
    CheckClose(GradeColour(float3(0.4f, 0.2f, 0.1f), g), GradeScreen(ToneMapWith(g.toneMapper, GradeScene(float3(0.4f, 0.2f, 0.1f), g)), g));
}

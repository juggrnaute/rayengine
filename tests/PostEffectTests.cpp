// RayEngine - post effects as components (2026-10-15): Exposure, Tone Mapping and Bloom, and
// what the renderer takes from a scene (render/ScenePost.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include "render/ScenePost.h"
#include "post/ToneCurves.h"
#include "scene/ComponentReflection.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kPostPrefab = Guid::Parse("7c7c7c7ca1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData PostPrefab()
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "a1b2c3d4";
        root.name = "Settings";
        ComponentData exposure{ "Exposure#7c7c" };
        exposure.fields["exposure"] = 1.0;
        ComponentData toneMapping{ "ToneMapping#7c7d" };
        toneMapping.fields["mode"] = "ACES";
        ComponentData bloom{ "Bloom#7c7e" };
        bloom.fields["intensity"] = 0.3;
        root.components = { exposure, toneMapping, bloom };
        prefab.entities.push_back(root);
        return prefab;
    }
}

TEST_CASE("Post effects: three value components, with HDRP-like defaults")
{
    const ValueType* exposure = FindValueType("Exposure");
    const ValueType* toneMapping = FindValueType("ToneMapping");
    const ValueType* bloom = FindValueType("Bloom");
    REQUIRE(exposure);
    REQUIRE(toneMapping);
    REQUIRE(bloom);
    CHECK(ComponentLabel("ToneMapping") == "Tone Mapping");
    const Json::Value e = WithDefaults(*exposure, Json::Value(Json::objectValue));
    CHECK(e["exposure"].asFloat() == 0.f);
    const Json::Value t = WithDefaults(*toneMapping, Json::Value(Json::objectValue));
    CHECK(t["mode"].asString() == "AgX");
    const Json::Value b = WithDefaults(*bloom, Json::Value(Json::objectValue));
    CHECK(b["intensity"].asFloat() == doctest::Approx(0.1f));
    CHECK(b["threshold"].asFloat() == 0.f);   // (physically based: everything glows a little)
}

TEST_CASE("Post effects: none in the scene means exposure 0, AgX and no bloom")
{
    SceneWorld world;
    size_t counts[kPostKinds] = { 9, 9, 9 };
    const PostSettings settings = ScenePost(world, counts);
    CHECK(settings.exposure == 1.f);
    CHECK(settings.toneMapper == TONE_MAPPER_AGX);
    CHECK(settings.bloomIntensity == 0.f);
    CHECK(counts[0] == 0);
    CHECK(counts[2] == 0);
}

TEST_CASE("Post effects: the scene's first ones on; off, they count for nothing")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kPostPrefab, "Settings.prefab", PostPrefab());
    const flecs::entity a = document.AddInstance(kPostPrefab, float3(0.f));
    size_t counts[kPostKinds] = {};
    PostSettings settings = ScenePost(world, counts);
    CHECK(settings.exposure == doctest::Approx(2.f));   // (+1 stop: twice as bright)
    CHECK(settings.toneMapper == TONE_MAPPER_ACES);
    CHECK(settings.bloomIntensity == doctest::Approx(0.3f));
    CHECK(counts[1] == 1);

    std::string error;
    REQUIRE(document.SetOverride(a, "Bloom#7c7e", "enabled", false, error));
    REQUIRE(document.SetOverride(a, "ToneMapping#7c7d", "enabled", false, error));
    settings = ScenePost(world);
    CHECK(settings.bloomIntensity == 0.f);
    CHECK(settings.toneMapper == TONE_MAPPER_AGX);   // (the default again)
    CHECK(settings.exposure == doctest::Approx(2.f));
}

TEST_CASE("Components added, removed and restored change the document's values version (the Inspector reads them again)")
{
    // (2026-10-16: a removed component stayed in the Inspector until the selection changed.)
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kPostPrefab, "Settings.prefab", PostPrefab());
    const flecs::entity a = document.AddInstance(kPostPrefab, float3(0.f));
    std::string error;
    uint64_t version = document.ValuesVersion();
    const std::string wind = document.AddComponent(a, "Wind", error);   // an added component
    REQUIRE_FALSE(wind.empty());
    CHECK(document.ValuesVersion() != version);
    CHECK(a.has<Wind>());
    version = document.ValuesVersion();
    document.RemoveComponent(a, wind);
    CHECK(document.ValuesVersion() != version);
    CHECK_FALSE(a.has<Wind>());
    version = document.ValuesVersion();
    document.RemoveComponent(a, "Bloom#7c7e");   // the prefab's own
    CHECK(document.ValuesVersion() != version);
    version = document.ValuesVersion();
    CHECK(document.RestoreComponent(a, "Bloom#7c7e"));
    CHECK(document.ValuesVersion() != version);
}

#include "render/SunFlare.h"

TEST_CASE("Lens Flare (the sun's, 2026-11-17): a post effect, off unless in the scene, its settings brought within range")
{
    CHECK(ComponentLabel("LensFlare") == "Lens Flare");
    CHECK(AddComponentGroupOf("LensFlare") == "Post Processing");
    CHECK(std::string(kPostNames[17]) == "Lens Flare");
    SceneWorld world;
    CHECK(ScenePost(world).flareIntensity == 0.f);
    LensFlare flare;
    flare.ghosts = 20;
    flare.blades = 2;    // (no iris has 2 blades: 3)
    flare.intensity = 1.5f;
    world.World().entity().set(flare);
    size_t counts[kPostKinds] = {};
    const PostSettings settings = ScenePost(world, counts);
    CHECK(counts[17] == 1);
    CHECK(settings.flareIntensity == doctest::Approx(1.5f));
    CHECK(settings.flareGhosts == 8u);
    CHECK(settings.flareBlades == 3u);
    flare.enabled = false;
    SceneWorld off;
    off.World().entity().set(flare);
    CHECK(ScenePost(off).flareIntensity == 0.f);
}

TEST_CASE("Lens Flare: where the sun lands on the screen, as the camera's rays go; faded just past the edges")
{
    const float3 forward(0.f, 0.f, 1.f), up(0.f, 1.f, 0.f);
    float2 uv;
    // Straight ahead: the middle.
    REQUIRE(SunScreenPosition(forward, forward, up, 60.f, 16.f / 9.f, uv));
    CHECK(uv.x == doctest::Approx(0.5f));
    CHECK(uv.y == doctest::Approx(0.5f));
    // Up by half the field of view: the top edge (0, as the picture's rows go down).
    const float half = 30.f * 3.14159265f / 180.f;
    REQUIRE(SunScreenPosition(normalize(float3(0.f, std::sin(half), std::cos(half))), forward, up, 60.f, 16.f / 9.f, uv));
    CHECK(uv.y == doctest::Approx(0.f).epsilon(0.001));
    // To the right (the world's right is -X with +Z ahead): right of the middle.
    REQUIRE(SunScreenPosition(normalize(float3(-0.2f, 0.f, 1.f)), forward, up, 60.f, 16.f / 9.f, uv));
    CHECK(uv.x > 0.5f);
    // Behind: none.
    CHECK_FALSE(SunScreenPosition(float3(0.f, 0.f, -1.f), forward, up, 60.f, 16.f / 9.f, uv));
    CHECK(SunFlareEdgeFade(float2(0.5f, 0.5f)) == 1.f);
    CHECK(SunFlareEdgeFade(float2(1.05f, 0.5f)) == doctest::Approx(0.5f));
    CHECK(SunFlareEdgeFade(float2(0.5f, -0.2f)) == 0.f);
}

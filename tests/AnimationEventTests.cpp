// RayEngine - animation A6b (docs/plans/animation.md): events on clips, named moments kept in the
// file's sidecar, fired as the Animator passes them, read by game code (ray::Animator::Fired).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "assets/Skeleton.h"
#include "play/GameRuntime.h"
#include "project/AssetMeta.h"
#include "scene/Animation.h"
#include "scene/SceneWorld.h"

#include <algorithm>

using namespace ray;
using namespace ray::test;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    size_t Count(const std::vector<std::string>& fired, const std::string& name)
    {
        return size_t(std::count(fired.begin(), fired.end(), name));
    }

    // A one-bone clip `seconds` long.
    AnimationClip Clip(const char* name, float seconds)
    {
        AnimationClip clip;
        clip.name = name;
        clip.frameRate = 10.f;
        clip.frameCount = uint32_t(seconds * 10.f + 0.5f) + 1;
        clip.frames.assign(clip.frameCount, BoneTransform());
        return clip;
    }
}

TEST_CASE("Animation events: the moments a step passes, once each, round a loop and backwards")
{
    const std::vector<MetaEvent> events = { { "Left", 0.25f }, { "Right", 0.75f }, { "Start", 0.f } };
    std::vector<std::string> fired;
    FiredBetween(events, 1.f, 0.1f, 0.3f, true, false, fired);
    CHECK(fired == std::vector<std::string>{ "Left" });
    fired.clear();
    FiredBetween(events, 1.f, 0.25f, 0.5f, true, false, fired);   // (just past: not again)
    CHECK(fired.empty());
    // Round the end of a loop: the end's and the start's.
    FiredBetween(events, 1.f, 0.7f, 1.2f, true, false, fired);
    CHECK(Count(fired, "Right") == 1);
    CHECK(Count(fired, "Start") == 1);
    CHECK(Count(fired, "Left") == 0);
    fired.clear();
    // A step longer than the clip: each once.
    FiredBetween(events, 1.f, 0.1f, 2.5f, true, false, fired);
    CHECK(fired.size() == 3);
    fired.clear();
    // Not looping: held at the end, nothing after it.
    FiredBetween(events, 1.f, 0.5f, 1.4f, false, false, fired);
    CHECK(fired == std::vector<std::string>{ "Right" });
    fired.clear();
    // The clip just started: the moment at its start too.
    FiredBetween(events, 1.f, 0.f, 0.1f, true, true, fired);
    CHECK(fired == std::vector<std::string>{ "Start" });
    fired.clear();
    // Backwards.
    FiredBetween(events, 1.f, 0.8f, 0.6f, true, false, fired);
    CHECK(fired == std::vector<std::string>{ "Right" });
}

TEST_CASE("Animation events: the Animator fires its clip's events while playing; a blend those of the clip that weighs most")
{
    std::vector<Bone> bones(1);
    bones[0].name = "Root";
    AnimationClip walk = Clip("Walk", 1.f);
    AnimationClip run = Clip("Run", 0.5f);
    const std::vector<MetaEvent> walkEvents = { { "Step", 0.25f }, { "Step", 0.75f } };
    const std::vector<MetaEvent> runEvents = { { "RunStep", 0.1f } };
    const std::string walkGuid = Guid::Generate().ToString(), runGuid = Guid::Generate().ToString();
    const Guid meshGuid = Guid::Generate();
    AnimationSources sources;
    sources.clip = [&](const std::string& guid) -> ClipSource {
        if (guid == walkGuid)
            return { &walk, &bones, "Walk.fbx", nullptr, &walkEvents };
        if (guid == runGuid)
            return { &run, &bones, "Run.fbx", nullptr, &runEvents };
        return {};
    };
    sources.skeleton = [&](const Guid& mesh) -> const std::vector<Bone>* { return mesh == meshGuid ? &bones : nullptr; };
    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ meshGuid });
    Animator animator;
    animator.clip = walkGuid;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    AnimationSystem system;

    system.Update(world, 0.2f, AnimationSystem::Mode::Playing, sources);
    CHECK(body.get<AnimatorPlayback>().fired.empty());
    system.Update(world, 0.1f, AnimationSystem::Mode::Playing, sources);   // (0.2 to 0.3: the first step)
    CHECK(Count(body.get<AnimatorPlayback>().fired, "Step") == 1);
    system.Update(world, 0.1f, AnimationSystem::Mode::Playing, sources);   // (gone the frame after)
    CHECK(body.get<AnimatorPlayback>().fired.empty());
    system.Update(world, 0.7f, AnimationSystem::Mode::Playing, sources);   // (0.4 round to 0.1: the second step)
    CHECK(Count(body.get<AnimatorPlayback>().fired, "Step") == 1);
    // Editing fires nothing (no game code to hear it).
    system.Reset(world);
    system.Update(world, 2.f, AnimationSystem::Mode::Editing, sources);
    CHECK_FALSE(body.has<AnimatorPlayback>());

    // A blend of the two by a value near the run: the run's events only.
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    {
        AnimatorPlayback& playback = body.get_mut<AnimatorPlayback>();
        playback.clips = { { walkGuid, 0.f }, { runGuid, 1.f } };
        playback.value = 0.9f;
        playback.time = 0.f;
        ++playback.change;
    }
    system.Update(world, 0.f, AnimationSystem::Mode::Playing, sources);
    // (Its cycle: 1 s and 0.5 s blended 9 tenths of the way, 0.55 s; the run's 0.1 s is 0.2 of it.)
    system.Update(world, 0.55f * 0.3f, AnimationSystem::Mode::Playing, sources);
    CHECK(Count(body.get<AnimatorPlayback>().fired, "RunStep") == 1);
    CHECK(Count(body.get<AnimatorPlayback>().fired, "Step") == 0);
}

TEST_CASE("Animation events: a sidecar keeps them by clip; game code reads them through the runtime")
{
    TempFolder folder;
    const fs::path meta = folder / "Walk.fbx.meta";
    WriteFile(meta, R"({ "guid": "0123456789abcdef0123456789abcdef" })");
    MetaEvents events;
    events.clips["Walk"] = { { "Footstep", 0.4f }, { "Footstep", 0.9f } };
    bool changed = false;
    std::string error;
    REQUIRE(WriteMetaEvents(meta, events, changed, error));
    CHECK(changed);
    MetaEvents back;
    REQUIRE(ReadMetaEvents(meta, back, error));
    CHECK(back == events);
    REQUIRE(WriteMetaEvents(meta, MetaEvents(), changed, error));
    std::string text;
    REQUIRE(ReadTextFile(meta, text));
    CHECK(text.find("events") == std::string::npos);   // (none left: the field goes)

    // The runtime: Fired counts on the layer asked.
    SceneWorld world;
    flecs::entity body = world.CreateEntity("Body", Transform{});
    AnimatorPlayback playback;
    playback.fired = { "Footstep", "Footstep" };
    playback.layers.resize(1);
    playback.layers[0].fired = { "Hit" };
    Animator animator;
    body.set<Animator>(animator);
    body.set<AnimatorPlayback>(playback);
    SceneDocument document(world);
    GameRuntime runtime;
    runtime.Begin(document, world, nullptr);
    body.set<AnimatorPlayback>(playback);   // (Begin makes fresh playbacks: this one's events back)
    const detail::EngineApi* api = runtime.Api();
    CHECK(api->animatorFired(api->engine, body.id(), 0, "Footstep") == 2);
    CHECK(api->animatorFired(api->engine, body.id(), 0, "Hit") == 0);
    CHECK(api->animatorFired(api->engine, body.id(), 1, "Hit") == 1);
    CHECK(api->animatorFired(api->engine, body.id(), 2, "Hit") == 0);
    runtime.End();
}

TEST_CASE("Animation events: from the Animator's step to game code, end to end")
{
    std::vector<Bone> bones(1);
    bones[0].name = "Root";
    AnimationClip walk = Clip("Walk", 1.f);
    const std::vector<MetaEvent> walkEvents = { { "Footstep", 0.5f } };
    const std::string walkGuid = Guid::Generate().ToString();
    const Guid meshGuid = Guid::Generate();
    AnimationSources sources;
    sources.clip = [&](const std::string& guid) -> ClipSource {
        return guid == walkGuid ? ClipSource{ &walk, &bones, "Walk.fbx", nullptr, &walkEvents } : ClipSource{};
    };
    sources.skeleton = [&](const Guid& mesh) -> const std::vector<Bone>* { return mesh == meshGuid ? &bones : nullptr; };
    SceneWorld world;
    SceneDocument document(world);
    flecs::entity body = world.CreateEntity("Body", Transform{});
    body.set<MeshAsset>({ meshGuid });
    Animator animator;
    animator.clip = walkGuid;
    body.set<Animator>(animator);
    world.UpdateTransforms();
    GameRuntime runtime;
    runtime.Begin(document, world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    AnimationSystem system;
    system.Reset(world, false);
    int heard = 0;
    for (int frame = 0; frame < 120; ++frame)   // (two seconds at 60 a second: two footsteps)
    {
        heard += api->animatorFired(api->engine, body.id(), 0, "Footstep");
        system.Update(world, 1.f / 60.f, AnimationSystem::Mode::Playing, sources);
    }
    CHECK(heard == 2);
    runtime.End();
}

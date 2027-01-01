// RayEngine - a project's code (gameplay G2): the test library (tests/code/SampleCode.cpp) loaded,
// its components registered as value components (files, overrides, the Inspector), its systems run
// over a scene while playing, and everything put back on Stop; building a project's code.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <chrono>

#include "audio/SoundSystem.h"
#include "scene/SoundComponents.h"
#include "scene/UiComponents.h"
#include "ui/UiScroll.h"
#include "ui/UiScene.h"
#include "play/PlacedDecals.h"
#include "render/SceneDecals.h"
#include "editor/Commands.h"
#include "play/CodeBuild.h"
#include "play/EngineComponentsHeader.h"
#include "play/CodeCheck.h"
#include "play/GameCamera.h"
#include "play/GameCode.h"
#include "play/GameRuntime.h"
#include "play/ProjectComponents.h"
#include "project/AssetMeta.h"
#include "scene/ComponentReflection.h"
#include "scene/Components.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

#include <rayengine/detail/Api.h>

#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

using namespace ray;
using namespace donut::math;

namespace
{
    // One runtime and one loaded library for the whole test run (a library stays loaded while its
    // components may be in a scene; the runtime's table must outlive it).
    struct Loaded
    {
        GameRuntime runtime;
        GameCode code;
        std::string error;
        std::vector<std::string> warnings;
        bool ok = false;
        Loaded()
        {
            ok = code.Load(RAY_TEST_CODE_PATH, std::filesystem::temp_directory_path() / "RayEngineTests" / "LoadedCode", runtime.Api(),
                error, warnings);
        }
    };
    Loaded& TestCode()
    {
        static Loaded loaded;
        return loaded;
    }

    const Guid kSpinner = Guid::Parse("5e1a0000a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kCounter = Guid::Parse("5e1a0001a1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData PrefabWith(const std::string& name, const std::vector<ComponentData>& components)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "a0b0c0d0";
        root.name = name;
        root.components = components;
        prefab.entities.push_back(root);
        return prefab;
    }

    struct Scene
    {
        SceneWorld world;
        SceneDocument document{ world };
        Scene()
        {
            REQUIRE(TestCode().ok);
            document.SetPrefab(kSpinner, "Spinner.prefab", PrefabWith("Spinner", { ComponentData{ "Spin#5p1n" } }));
            ComponentData counter{ "Counter#c0un" };
            document.SetPrefab(kCounter, "Counted.prefab",
                PrefabWith("Counted", { counter, ComponentData{ "Marked#3a4b" }, ComponentData{ "Lift#11f7" } }));
        }
        // Play for `frames` frames of 1/60 s after the first (which has no time), with `input` held.
        void Play(int frames, const PlayInput& input = {})
        {
            GameRuntime& runtime = TestCode().runtime;
            runtime.Begin(document, world, &TestCode().code);
            for (int i = 0; i <= frames; ++i)
                runtime.Tick(1.f / 60.f, input);
        }
    };

    float YawDegrees(const Transform& t)
    {
        return 2.f * std::atan2(t.rotation.y, t.rotation.w) * 180.f / 3.14159265f;
    }

    const void* ComponentBytes(flecs::entity entity, const char* type)
    {
        return ecs_get_id(entity.world().c_ptr(), entity.id(), ProjectComponentId(entity.world().c_ptr(), type));
    }
}

TEST_CASE("Project code: the library loads; its components become value components, its systems are kept in order")
{
    Loaded& loaded = TestCode();
    REQUIRE_MESSAGE(loaded.ok, loaded.error);
    CHECK(loaded.warnings.empty());
    // In the order written within a file (SampleCode.cpp's, then or before the guide's recipes).
    auto inOrder = [](const std::vector<std::string>& all, const std::vector<std::string>& wanted) {
        size_t at = 0;
        for (const std::string& name : all)
            if (at < wanted.size() && name == wanted[at])
                ++at;
        return at == wanted.size();
    };
    CHECK(inOrder(loaded.code.Components(), { "Spin", "Everything", "Marked", "Counter", "Lift", "Broken" }));
    CHECK(inOrder(loaded.code.Components(), { "Bob", "WalkWithKeys", "FollowPlayer", "Greeter" }));
    std::vector<std::string> systems;
    for (const GameCode::System& s : loaded.code.Systems())
        systems.push_back(s.name);
    CHECK(inOrder(systems, { "SpinThings", "CountFrames", "LiftWithW", "ThrowOnce" }));
    for (const GameCode::System& s : loaded.code.Systems())
        if (s.name == "SpinThings")
            CHECK(s.where.find("SampleCode.cpp:") == 0);

    // Every field type, with its default; a field not listed isn't there.
    const ValueType* everything = FindValueType("Everything");
    REQUIRE(everything);
    CHECK(everything->fromProjectCode);
    CHECK(AddComponentGroupOf("Everything") == "Project");   // (Add Component's group for the project's own)
    REQUIRE(everything->fields.size() == 4);
    CHECK(std::string(everything->fields[0].label) == "Speed");
    CHECK(everything->fields[0].kind == ValueKind::Number);
    CHECK(everything->fields[0].defaults[0] == 2.5f);
    CHECK(everything->fields[1].kind == ValueKind::Whole);
    CHECK(everything->fields[1].defaults[0] == 3.f);
    CHECK(everything->fields[2].kind == ValueKind::Toggle);
    CHECK(everything->fields[2].defaults[0] == 1.f);
    CHECK(everything->fields[3].kind == ValueKind::Colour);
    CHECK(everything->fields[3].defaults[1] == 0.25f);
    CHECK(FindValueType("Marked")->fields.empty());
    CHECK(std::string(FindValueType("Spin")->fields[0].label) == "Degrees Per Second");

    // Add Component lists them after the engine's.
    bool listed = false;
    for (const auto& [type, label] : AddableComponents())
        listed = listed || (type == "Spin" && label == "Spin");
    CHECK(listed);
}

TEST_CASE("Project code: names a new component can have")
{
    std::string error;
    CHECK(CodeBuild::CheckComponentName("DoorOpener", error));
    CHECK(CodeBuild::CheckComponentName("health_2", error));
    CHECK_FALSE(CodeBuild::CheckComponentName("", error));
    CHECK_FALSE(CodeBuild::CheckComponentName("2Fast", error));
    CHECK_FALSE(CodeBuild::CheckComponentName("Door Opener", error));
    CHECK(error.find("no spaces") != std::string::npos);
    CHECK_FALSE(CodeBuild::CheckComponentName("float", error));
    CHECK_FALSE(CodeBuild::CheckComponentName("Water", error));   // the engine's
}

TEST_CASE("Project code: labels from names")
{
    CHECK(LabelFromName("degreesPerSecond") == "Degrees Per Second");
    CHECK(LabelFromName("WaterBob") == "Water Bob");
    CHECK(LabelFromName("max_speed") == "Max Speed");
    CHECK(LabelFromName("HTTPServer") == "HTTP Server");
    CHECK(LabelFromName("level2Boss") == "Level 2 Boss");
    CHECK(LabelFromName("x") == "X");
}

TEST_CASE("Project code: components in prefabs and scenes, overridden, saved, as the engine's own")
{
    Scene s;
    const flecs::entity a = s.document.AddInstance(kSpinner, float3(0.f));
    const flecs::entity b = s.document.AddInstance(kSpinner, float3(2.f, 0.f, 0.f));
    std::string error;
    REQUIRE(s.document.SetOverride(b, "Spin#5p1n", "degreesPerSecond", 180.0, error));
    // Instance a reads the prefab's (45, the struct's default), b its own.
    float v = 0.f;
    std::memcpy(&v, ComponentBytes(a, "Spin"), sizeof v);
    CHECK(v == 45.f);
    std::memcpy(&v, ComponentBytes(b, "Spin"), sizeof v);
    CHECK(v == 180.f);
    CHECK_FALSE(FindValueType("Spin")->owns(a));
    CHECK(FindValueType("Spin")->owns(b));

    // Saved and read back.
    const SceneFileData saved = s.document.SaveScene();
    Scene again;
    again.document.LoadScene(saved);
    const flecs::entity b2 = again.document.FindInstance(s.document.AddressOf(b));
    REQUIRE(b2);
    std::memcpy(&v, ComponentBytes(b2, "Spin"), sizeof v);
    CHECK(v == 180.f);

    // Added to an instance that hasn't one (Add Component).
    const std::string added = s.document.AddComponent(a, "Everything", error);
    REQUIRE_MESSAGE(!added.empty(), error);
    int count = 0;
    std::memcpy(&count, static_cast<const uint8_t*>(ComponentBytes(a, "Everything")) + 4, sizeof count);
    CHECK(count == 3);
}

TEST_CASE("Project code: systems run while playing, and Stop puts everything back")
{
    Scene s;
    const flecs::entity a = s.document.AddInstance(kSpinner, float3(0.f));
    const flecs::entity b = s.document.AddInstance(kSpinner, float3(2.f, 0.f, 0.f));
    std::string error;
    REQUIRE(s.document.SetOverride(b, "Spin#5p1n", "degreesPerSecond", 180.0, error));
    const SceneFileData before = s.document.SaveScene();
    const Transform aBefore = a.get<Transform>();

    s.Play(60);   // one second
    CHECK(YawDegrees(a.get<Transform>()) == doctest::Approx(45.f).epsilon(0.001));
    CHECK(YawDegrees(b.get<Transform>()) == doctest::Approx(180.f).epsilon(0.001));
    // Each got its own Spin while playing; the prefab's is untouched.
    CHECK(FindValueType("Spin")->owns(a));
    float prefabValue = 0.f;
    std::memcpy(&prefabValue, ComponentBytes(s.document.Prefab(kSpinner), "Spin"), sizeof prefabValue);
    CHECK(prefabValue == 45.f);
    CHECK(TestCode().runtime.LastCounts()[0] == 2);

    TestCode().runtime.End();
    CHECK(std::memcmp(&a.get<Transform>(), &aBefore, sizeof(Transform)) == 0);
    CHECK(YawDegrees(b.get<Transform>()) == doctest::Approx(0.f));
    CHECK_FALSE(FindValueType("Spin")->owns(a));   // back to its prefab's
    CHECK(FindValueType("Spin")->owns(b));         // its override's copy
    const SceneFileData after = s.document.SaveScene();
    CHECK(FormatSceneFile(after) == FormatSceneFile(before));
}

TEST_CASE("Project code: objects switched off, and removed components, are skipped")
{
    Scene s;
    const flecs::entity off = s.document.AddInstance(kSpinner, float3(0.f));
    const flecs::entity removed = s.document.AddInstance(kSpinner, float3(1.f, 0.f, 0.f));
    const flecs::entity on = s.document.AddInstance(kSpinner, float3(2.f, 0.f, 0.f));
    s.document.SetActive(off, false);
    s.document.RemoveComponent(removed, "Spin#5p1n");
    s.Play(30);
    CHECK(YawDegrees(off.get<Transform>()) == doctest::Approx(0.f));
    CHECK(YawDegrees(removed.get<Transform>()) == doctest::Approx(0.f));
    CHECK(YawDegrees(on.get<Transform>()) == doctest::Approx(22.5f).epsilon(0.001));
    TestCode().runtime.End();
}

TEST_CASE("Project code: the object itself, input, finding by name, and Time")
{
    Scene s;
    const flecs::entity counted = s.document.AddInstance(kCounter, float3(0.f));
    PlayInput input;
    input.captured = true;
    input.keysHeld[23] = 1;   // ray::Key::W (A is 1)
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    for (int i = 0; i <= 60; ++i)
    {
        input.keysPressed[37] = i == 10 ? 1 : 0;   // ray::Key::Space, pressed once
        runtime.Tick(1.f / 60.f, input);
    }
    int frames = 0;
    std::memcpy(&frames, ComponentBytes(counted, "Counter"), sizeof frames);
    CHECK(frames == 61 + 100);   // counted every frame, plus the Space press found it by name
    // Lifted 1 m a second while W was held: SetTransform shows from the next frame, so a second's
    // frames moved it a second's worth.
    CHECK(counted.get<Transform>().position.y == doctest::Approx(1.f).epsilon(0.01));
    runtime.End();
    CHECK(counted.get<Transform>().position.y == 0.f);
    std::memcpy(&frames, ComponentBytes(counted, "Counter"), sizeof frames);
    CHECK(frames == 0);
}

TEST_CASE("Project code: a system that throws stops; the others go on")
{
    Scene s;
    const Guid broken = Guid::Parse("5e1a0002a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(broken, "Broken.prefab", PrefabWith("Broken", { ComponentData{ "Broken#b40c" } }));
    s.document.AddInstance(broken, float3(0.f));
    const flecs::entity spinner = s.document.AddInstance(kSpinner, float3(0.f));
    s.Play(60);
    CHECK(TestCode().runtime.StoppedSystems() == std::vector<std::string>{ "ThrowOnce" });
    CHECK(YawDegrees(spinner.get<Transform>()) == doctest::Approx(45.f).epsilon(0.001));
    TestCode().runtime.End();
}

TEST_CASE("Project code: text and scene fields, shown and saved like the others (game builds GB1)")
{
    // (2026-10-26: "how do I put a string in the struct?")
    REQUIRE(TestCode().ok);
    const ValueType* sign = FindValueType("Signpost");
    REQUIRE(sign);
    REQUIRE(sign->fields.size() == 2);
    CHECK(sign->fields[0].kind == ValueKind::Text);
    CHECK(DefaultValue(sign->fields[0]) == Json::Value("To the cave"));
    CHECK(sign->fields[0].max == 63.f);
    CHECK(sign->fields[1].kind == ValueKind::Scene);
    CHECK(DefaultValue(sign->fields[1]) == Json::Value(""));

    // Through a scene's file: set, overridden, read back as the struct holds them.
    Scene s;
    const Guid post = Guid::Parse("5e1a0003a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(post, "Post.prefab", PrefabWith("Post", { ComponentData{ "Signpost#5191" } }));
    const flecs::entity a = s.document.AddInstance(post, float3(0.f));
    const Guid cave = Guid::Generate();
    std::string error;
    REQUIRE(s.document.SetOverride(a, "Signpost#5191", "label", std::string("Down to the old mine, mind your head on the way in please!!"), error));
    REQUIRE(s.document.SetOverride(a, "Signpost#5191", "scene", cave.ToString(), error));
    const auto* bytes = static_cast<const uint8_t*>(ComponentBytes(a, "Signpost"));
    REQUIRE(bytes);
    CHECK(std::string(reinterpret_cast<const char*>(bytes)) == "Down to the old mine, mind your head on the way in please!!");
    uint64_t guid[2];
    std::memcpy(guid, bytes + 64, sizeof guid);
    CHECK(guid[0] == cave.high);
    CHECK(guid[1] == cave.low);
    // Longer than it holds: cut at 63 bytes, never inside a character.
    REQUIRE(s.document.SetOverride(a, "Signpost#5191", "label", std::string(62, 'a') + "\xc3\xa9" + "tail", error));
    bytes = static_cast<const uint8_t*>(ComponentBytes(a, "Signpost"));
    CHECK(std::string(reinterpret_cast<const char*>(bytes)) == std::string(62, 'a'));
    // A wrong kind of value for a scene field is refused.
    CHECK_FALSE(s.document.SetOverride(a, "Signpost#5191", "scene", std::string("Cave"), error));

    // ray::Scene::Load(sign.scene): by the scene's GUID.
    GameRuntime& runtime = TestCode().runtime;
    std::string asked;
    runtime.SetSceneIdFinder([&](const Guid& scene, std::string&) { return scene == cave ? std::string("Scenes/Cave.scene") : std::string(); });
    runtime.Begin(s.document, s.world, &TestCode().code);
    PlayInput input;
    input.captured = true;
    input.keysPressed[12] = 1;   // ray::Key::L
    runtime.Tick(1.f / 60.f, input);
    CHECK(runtime.TakeSceneRequest() == "Scenes/Cave.scene");
    runtime.End();
    runtime.SetSceneIdFinder({});
}

TEST_CASE("Project code: always-loaded prefabs and the game's data live through scene loads, until Stop (game builds GB1)")
{
    // (2026-10-26: "the list in build settings is pretty clean ... an empty scene will just work".)
    Scene forest, cave;
    const Guid manager = Guid::Parse("5e1a0004a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid pointer = Guid::Parse("5e1a0005a1b24c3d8e9f0a1b2c3d4e5f").value();
    for (Scene* scene : { &forest, &cave })
    {
        scene->document.SetPrefab(manager, "GameManager.prefab", PrefabWith("GameManager", { ComponentData{ "Manager#3a9e" } }));
        scene->document.SetPrefab(pointer, "Pointer.prefab", PrefabWith("Pointer", { ComponentData{ "Pointer#9c11" } }));
    }
    forest.document.AddInstance(pointer, float3(0.f));
    forest.document.AddInstance(pointer, float3(1.f, 0.f, 0.f));
    const SceneFileData forestBefore = forest.document.SaveScene();

    GameRuntime& runtime = TestCode().runtime;
    const detail::EngineApi* api = runtime.Api();
    runtime.SetAlwaysLoaded({ manager });
    // Not playing: no game data.
    CHECK(api->gameData(api->engine, "Score") == nullptr);
    runtime.Begin(forest.document, forest.world, &TestCode().code);
    // The manager is there with the first scene, though the scene doesn't place it.
    REQUIRE(runtime.KeptObjects().size() == 1);
    CHECK(SceneDocument::NameOf(runtime.KeptObjects()[0]) == "GameManager");
    for (int i = 0; i < 10; ++i)
        runtime.Tick(1.f / 60.f, {});
    int frames = 0, points = 0;
    std::memcpy(&frames, ComponentBytes(runtime.KeptObjects()[0], "Manager"), sizeof frames);
    CHECK(frames == 10);
    std::memcpy(&points, api->gameData(api->engine, "Score"), sizeof points);
    CHECK(points == 20);   // (two pointers, ten frames)
    CHECK(api->gameData(api->engine, "NoSuchThing") == nullptr);

    // Into the cave: the forest put back as it was (no manager in it), the manager carried over as
    // the game left it, the score kept.
    runtime.LeaveScene();
    CHECK(FormatSceneFile(forest.document.SaveScene()) == FormatSceneFile(forestBefore));
    runtime.EnterScene(cave.document, cave.world);
    REQUIRE(runtime.KeptObjects().size() == 1);
    for (int i = 0; i < 5; ++i)
        runtime.Tick(1.f / 60.f, {});
    std::memcpy(&frames, ComponentBytes(runtime.KeptObjects()[0], "Manager"), sizeof frames);
    CHECK(frames == 15);
    std::memcpy(&points, api->gameData(api->engine, "Score"), sizeof points);
    CHECK(points == 20);   // (no pointers in the cave)

    // Stop: everything gone; the next Play starts afresh.
    runtime.End();
    CHECK(cave.document.InstanceCount() == 0);
    CHECK(api->gameData(api->engine, "Score") == nullptr);
    runtime.Begin(cave.document, cave.world, &TestCode().code);
    REQUIRE(runtime.KeptObjects().size() == 1);
    runtime.Tick(1.f / 60.f, {});
    std::memcpy(&frames, ComponentBytes(runtime.KeptObjects()[0], "Manager"), sizeof frames);
    CHECK(frames == 1);
    std::memcpy(&points, api->gameData(api->engine, "Score"), sizeof points);
    CHECK(points == 0);
    runtime.End();
    runtime.SetAlwaysLoaded({});
}

// (Before the tests that build and swap in other code: the sample library's components must be the
// registered ones.)
TEST_CASE("Project code: ray::Scene::Load leaves one scene, put back as it was, and the game goes on in the next (game builds GB1)")
{
    // (2026-10-26: "scene management would be a required step" for game builds.)
    Scene forest, cave;
    const flecs::entity tree = forest.document.AddInstance(kSpinner, float3(0.f));
    const Guid broken = Guid::Parse("5e1a0002a1b24c3d8e9f0a1b2c3d4e5f").value();
    forest.document.SetPrefab(broken, "Broken.prefab", PrefabWith("Broken", { ComponentData{ "Broken#b40c" } }));
    forest.document.AddInstance(broken, float3(0.f));
    const flecs::entity rock = cave.document.AddInstance(kSpinner, float3(0.f));
    cave.document.SetPrefab(broken, "Broken.prefab", PrefabWith("Broken", { ComponentData{ "Broken#b40c" } }));
    cave.document.AddInstance(broken, float3(0.f));
    const SceneFileData forestBefore = forest.document.SaveScene();

    GameRuntime& runtime = TestCode().runtime;
    const detail::EngineApi* api = runtime.Api();
    // Which scene a name means: as the editor's (the game's scenes in Build Settings).
    runtime.SetSceneFinder([](const std::string& name, std::string& error) -> std::string {
        if (name == "Cave")
            return "Scenes/Cave.scene";
        error = "there's no scene called \"" + name + "\" in the project";
        return {};
    });
    runtime.Begin(forest.document, forest.world, &TestCode().code);
    for (int i = 0; i <= 30; ++i)
        runtime.Tick(1.f / 60.f, {});
    CHECK(YawDegrees(tree.get<Transform>()) == doctest::Approx(22.5f).epsilon(0.001));
    CHECK(runtime.StoppedSystems() == std::vector<std::string>{ "ThrowOnce" });

    // A name that isn't a scene: refused, nothing asked for.
    CHECK(api->loadScene(api->engine, "Nowhere") == 0);
    CHECK(runtime.TakeSceneRequest().empty());
    // The cave: asked for during the frame, taken after it.
    CHECK(api->loadScene(api->engine, "Cave") == 1);
    CHECK(runtime.TakeSceneRequest() == "Scenes/Cave.scene");
    CHECK(runtime.TakeSceneRequest().empty());   // (taken once)

    // The forest goes, put back as it was (as Stop would); the game is still on, between scenes.
    runtime.LeaveScene();
    CHECK(runtime.Playing());
    CHECK(runtime.BetweenScenes());
    CHECK(YawDegrees(tree.get<Transform>()) == doctest::Approx(0.f));
    CHECK(FormatSceneFile(forest.document.SaveScene()) == FormatSceneFile(forestBefore));
    runtime.Tick(1.f / 60.f, {});   // (nothing to run between scenes)

    // The game goes on in the cave: its time goes on, a system stopped by an error stays stopped.
    runtime.EnterScene(cave.document, cave.world);
    CHECK_FALSE(runtime.BetweenScenes());
    const double elapsed = api->frame->elapsed;
    CHECK(elapsed == doctest::Approx(0.5).epsilon(0.001));
    for (int i = 0; i < 30; ++i)
        runtime.Tick(1.f / 60.f, {});
    CHECK(YawDegrees(rock.get<Transform>()) == doctest::Approx(22.5f).epsilon(0.001));
    CHECK(api->frame->elapsed == doctest::Approx(1.0).epsilon(0.001));
    CHECK(runtime.StoppedSystems() == std::vector<std::string>{ "ThrowOnce" });
    CHECK(YawDegrees(tree.get<Transform>()) == doctest::Approx(0.f));   // (the forest isn't run)

    // Stop: the cave put back too.
    runtime.End();
    CHECK_FALSE(runtime.Playing());
    CHECK(YawDegrees(rock.get<Transform>()) == doctest::Approx(0.f));
    runtime.SetSceneFinder({});
}


namespace
{
    // Saving's test prefabs: a guard (Vitals, and Saved: its place kept), a crate (Vitals only).
    const Guid kGuard = Guid::Parse("5e1a0010a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kCrate = Guid::Parse("5e1a0011a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kGhost = Guid::Parse("5e1a0012a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kForest = Guid::Parse("5e1a0020a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kCave = Guid::Parse("5e1a0021a1b24c3d8e9f0a1b2c3d4e5f").value();

    void SavingPrefabs(SceneDocument& document)
    {
        document.SetPrefab(kGuard, "Guard.prefab", PrefabWith("Guard", { ComponentData{ "Vitals#v1t4" }, ComponentData{ "Saved#5a7e" } }));
        document.SetPrefab(kCrate, "Crate.prefab", PrefabWith("Crate", { ComponentData{ "Vitals#c4a7" } }));
        ComponentData forget{ "Saved#90e5" };   // (respawns: not remembered when left)
        forget.fields["rememberWhenLeft"] = false;
        document.SetPrefab(kGhost, "Ghost.prefab", PrefabWith("Ghost", { ComponentData{ "Vitals#9h05" }, forget }));
    }

    struct VitalsNow
    {
        float current = 0.f;
        int hits = 0;
        uint64_t lastHitBy = 0;
    };

    const ProjectComponent::Field* VitalsField(const char* name)
    {
        const ProjectComponent* vitals = FindProjectComponent("Vitals");
        if (vitals)
            for (const ProjectComponent::Field& f : vitals->saved)
                if (f.name == name)
                    return &f;
        return nullptr;
    }

    VitalsNow GetVitals(flecs::entity e)
    {
        VitalsNow out;
        const auto* bytes = static_cast<const uint8_t*>(ComponentBytes(e, "Vitals"));
        REQUIRE(bytes);
        std::memcpy(&out.current, bytes + VitalsField("current")->offset, 4);
        std::memcpy(&out.hits, bytes + VitalsField("hits")->offset, 4);
        std::memcpy(&out.lastHitBy, bytes + VitalsField("lastHitBy")->offset, 8);
        return out;
    }

    void SetVitals(flecs::entity e, float current, int hits, uint64_t lastHitBy)
    {
        // (Through the engine's call, as a system's Get does: a spawned object's own copy made then.)
        const detail::EngineApi* api = TestCode().runtime.Api();
        auto* bytes = static_cast<uint8_t*>(api->component(api->engine, e.id(), "Vitals", 1));
        REQUIRE(bytes);
        std::memcpy(bytes + VitalsField("current")->offset, &current, 4);
        std::memcpy(bytes + VitalsField("hits")->offset, &hits, 4);
        std::memcpy(bytes + VitalsField("lastHitBy")->offset, &lastHitBy, 8);
    }

    flecs::entity SpawnedAt(SceneDocument& document, const Guid& prefab, const float3& at)
    {
        for (const flecs::entity& line : document.InstancesInOrder())
            if (line.get<InstanceInfo>().prefab == prefab && length(line.get<Transform>().position - at) < 1e-3f)
                return line;
        return {};
    }
}

TEST_CASE("Saving: a scene left and come back to is as it was left: saved fields, places, destroyed and spawned objects")
{
    // (2026-11-22: "chosen saves. only the stuff in RAY_SAVED"; "loading a game and loading a scene are different".)
    Scene forest, cave;
    SavingPrefabs(forest.document);
    SavingPrefabs(cave.document);
    const flecs::entity guard = forest.document.AddInstance(kGuard, float3(0.f));
    const flecs::entity crate = forest.document.AddInstance(kCrate, float3(5.f, 0.f, 0.f));
    const flecs::entity barrel = forest.document.AddInstance(kSpinner, float3(9.f, 0.f, 0.f));
    const flecs::entity ghost = forest.document.AddInstance(kGhost, float3(-5.f, 0.f, 0.f));
    const std::string barrelId = forest.document.AddressOf(barrel), ghostId = forest.document.AddressOf(ghost);
    forest.world.UpdateTransforms();
    const SceneFileData forestBefore = forest.document.SaveScene();

    GameRuntime& runtime = TestCode().runtime;
    const detail::EngineApi* api = runtime.Api();
    Guid now = kForest;
    runtime.SetSceneIdNow([&] { return now; });
    runtime.Begin(forest.document, forest.world, &TestCode().code);
    CHECK(api->firstVisit(api->engine) == 1);
    runtime.Tick(1.f / 60.f, {});

    // The guard hurt (by the crate) and moved; the crate hurt and moved (no Saved: its place isn't kept); the
    // barrel destroyed; a guard spawned and hurt; the ghost hurt and destroyed (it isn't remembered).
    SetVitals(guard, 40.f, 3, crate.id());
    Transform moved = guard.get<Transform>();
    moved.position = float3(2.f, 0.f, 1.f);
    api->setTransform(api->engine, guard.id(), &moved);
    SetVitals(crate, 75.f, 1, 0);
    Transform crateMoved = crate.get<Transform>();
    crateMoved.position = float3(5.f, 3.f, 0.f);
    api->setTransform(api->engine, crate.id(), &crateMoved);
    SetVitals(ghost, 1.f, 1, 0);
    api->destroy(api->engine, barrel.id());
    Transform at;
    at.position = float3(7.f, 0.f, 7.f);
    const uint64_t guardPrefab[2] = { kGuard.high, kGuard.low };
    api->spawn(api->engine, guardPrefab, &at);
    runtime.Tick(1.f / 60.f, {});
    const flecs::entity spawned = SpawnedAt(forest.document, kGuard, at.position);
    REQUIRE(spawned);
    SetVitals(spawned, 10.f, 9, 0);
    api->destroy(api->engine, ghost.id());
    runtime.Tick(1.f / 60.f, {});

    // To the cave (new: as built) and back.
    runtime.LeaveScene();
    CHECK(FormatSceneFile(forest.document.SaveScene()) == FormatSceneFile(forestBefore));   // (the scene as it was at Play)
    now = kCave;
    runtime.EnterScene(cave.document, cave.world);
    CHECK(api->firstVisit(api->engine) == 1);
    runtime.Tick(1.f / 60.f, {});
    runtime.LeaveScene();
    now = kForest;
    runtime.EnterScene(forest.document, forest.world);
    CHECK(api->firstVisit(api->engine) == 0);

    const VitalsNow g = GetVitals(guard);
    CHECK(g.current == doctest::Approx(40.f));
    CHECK(g.hits == 3);
    CHECK(g.lastHitBy == crate.id());   // (an object field: found again by where it is in the scene)
    CHECK(length(guard.get<Transform>().position - float3(2.f, 0.f, 1.f)) < 1e-4f);
    CHECK(GetVitals(crate).current == doctest::Approx(75.f));
    CHECK(length(crate.get<Transform>().position - float3(5.f, 0.f, 0.f)) < 1e-4f);   // (no Saved: as the scene has it)
    CHECK_FALSE(forest.document.Find(barrelId));                                          // destroyed stays destroyed
    const flecs::entity again = SpawnedAt(forest.document, kGuard, at.position);
    REQUIRE(again);                                                                       // spawned is made again
    CHECK(GetVitals(again).current == doctest::Approx(10.f));
    REQUIRE(forest.document.Find(ghostId));                                               // not remembered: back
    CHECK(GetVitals(forest.document.Find(ghostId)).current == doctest::Approx(100.f));

    // ForgetThisScene: as built on the next visit.
    api->forgetScene(api->engine, nullptr);
    runtime.LeaveScene();
    runtime.EnterScene(forest.document, forest.world);
    CHECK(api->firstVisit(api->engine) == 1);
    CHECK(GetVitals(guard).current == doctest::Approx(100.f));
    CHECK(forest.document.Find(barrelId));

    // Stop: the scene as it was at Play; a new Play remembers nothing.
    runtime.End();
    CHECK(FormatSceneFile(forest.document.SaveScene()) == FormatSceneFile(forestBefore));
    runtime.SetSceneIdNow({});
}

TEST_CASE("Game code: an object's scene ID is its ID in the scene file, the same every Play; spawned ones have none")
{
    // (2026-11-22: "wait the stable scene IDs are only accessible to the engine?")
    Scene forest;
    SavingPrefabs(forest.document);
    const flecs::entity guard = forest.document.AddInstance(kGuard, float3(0.f));
    forest.world.UpdateTransforms();
    GameRuntime& runtime = TestCode().runtime;
    const detail::EngineApi* api = runtime.Api();
    auto sceneId = [&](uint64_t object) {
        char out[256] = {};
        const uint32_t n = api->sceneId(api->engine, object, out, sizeof out);
        return std::string(out, n);
    };
    runtime.Begin(forest.document, forest.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, {});
    const std::string id = sceneId(guard.id());
    CHECK(id == forest.document.AddressOf(guard));
    CHECK(id.size() == 8);
    CHECK(api->findBySceneId(api->engine, id.c_str()) == guard.id());
    CHECK(api->findBySceneId(api->engine, "00000000") == 0);
    char tiny[4] = {};
    CHECK(api->sceneId(api->engine, guard.id(), tiny, sizeof tiny) == 0);   // (doesn't fit: none rather than cut)
    // Spawned while playing: not in the file, no scene ID, not found by one.
    Transform at;
    at.position = float3(3.f, 0.f, 0.f);
    const uint64_t prefab[2] = { kGuard.high, kGuard.low };
    api->spawn(api->engine, prefab, &at);
    runtime.Tick(1.f / 60.f, {});
    const flecs::entity spawned = SpawnedAt(forest.document, kGuard, at.position);
    REQUIRE(spawned);
    CHECK(sceneId(spawned.id()).empty());
    CHECK(api->findBySceneId(api->engine, forest.document.AddressOf(spawned).c_str()) == 0);
    runtime.End();
    // The next Play: a new runtime ID perhaps, the same scene ID.
    runtime.Begin(forest.document, forest.world, &TestCode().code);
    const uint64_t found = api->findBySceneId(api->engine, id.c_str());
    REQUIRE(found != 0);
    CHECK(sceneId(found) == id);
    runtime.End();
}

TEST_CASE("Saving: Save::Write writes a slot, Save::Load opens its scene and puts it back; fields by name; slots listed and deleted")
{
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / ("rayengine-saves-" + Guid::Generate().ToString());
    Scene forest;
    SavingPrefabs(forest.document);
    const flecs::entity guard = forest.document.AddInstance(kGuard, float3(0.f));
    const std::string guardId = forest.document.AddressOf(guard);
    forest.world.UpdateTransforms();

    GameRuntime& runtime = TestCode().runtime;
    const detail::EngineApi* api = runtime.Api();
    runtime.SetSaveFolder(folder);
    runtime.SetSceneIdNow([] { return kForest; });
    runtime.SetSceneIdFinder([](const Guid& scene, std::string&) { return scene == kForest ? std::string("Scenes/Forest.scene") : std::string(); });
    runtime.Begin(forest.document, forest.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, {});
    SetVitals(guard, 40.f, 2, 0);
    int seven = 7;
    std::memcpy(api->gameData(api->engine, "Score"), &seven, sizeof seven);

    CHECK(api->saveWrite(api->engine, "../outside") == 0);   // (a slot is a plain name)
    REQUIRE(api->saveWrite(api->engine, "slot 1") == 1);
    REQUIRE(fs::is_regular_file(folder / "slot 1.save"));
    CHECK_FALSE(fs::exists(folder / "slot 1.save.writing"));
    CHECK(api->saveExists(api->engine, "slot 1") == 1);
    CHECK(api->saveExists(api->engine, "slot 2") == 0);
    detail::SaveSlotData slots[4];
    REQUIRE(api->saveList(api->engine, slots, 4) == 1);
    CHECK(std::string(slots[0].name) == "slot 1");
    CHECK(slots[0].written > 0);

    // Readable: the guard's state by name, the game's data.
    std::string text;
    REQUIRE(ReadTextFile(folder / "slot 1.save", text));
    Json::Value save;
    Json::Reader().parse(text, save);
    CHECK(save["scenes"][kForest.ToString()]["objects"][guardId]["Vitals"]["current"].asFloat() == doctest::Approx(40.f));
    CHECK(save["gameData"]["Score"]["points"].asInt() == 7);

    // Changed since, then loaded: its scene asked for, opened again, the save's values back.
    SetVitals(guard, 5.f, 9, 0);
    int ninetyNine = 99;
    std::memcpy(api->gameData(api->engine, "Score"), &ninetyNine, sizeof ninetyNine);
    CHECK(api->saveLoad(api->engine, "slot 2") == 0);
    REQUIRE(api->saveLoad(api->engine, "slot 1") == 1);
    CHECK(runtime.TakeSceneRequest() == "Scenes/Forest.scene");
    runtime.LeaveScene();
    runtime.EnterScene(forest.document, forest.world);
    CHECK(GetVitals(guard).current == doctest::Approx(40.f));
    CHECK(GetVitals(guard).hits == 2);
    int points = 0;
    std::memcpy(&points, api->gameData(api->engine, "Score"), sizeof points);
    CHECK(points == 7);

    // By name: a field the code doesn't have is skipped; one the save lacks keeps its value.
    Json::Value& vitals = save["scenes"][kForest.ToString()]["objects"][guardId]["Vitals"];
    vitals["current"] = 12.f;
    vitals["gone"] = 5;
    vitals.removeMember("hits");
    REQUIRE(WriteTextFile(folder / "edited.save", Json::StyledWriter().write(save)));
    SetVitals(guard, 50.f, 4, 0);
    REQUIRE(api->saveLoad(api->engine, "edited") == 1);
    (void)runtime.TakeSceneRequest();   // (the request itself isn't what's tested here)
    runtime.LeaveScene();
    runtime.EnterScene(forest.document, forest.world);
    CHECK(GetVitals(guard).current == doctest::Approx(12.f));
    CHECK(GetVitals(guard).hits == 0);   // (the scene's: the save says nothing)

    CHECK(api->saveDelete(api->engine, "slot 1") == 1);
    CHECK(api->saveExists(api->engine, "slot 1") == 0);
    runtime.End();

    // What a save costs: 5,000 guards, each with saved fields and its place (measured, in the guide).
    for (int i = 0; i < 5000; ++i)
        forest.document.AddInstance(kGuard, float3(float(i % 100), 0.f, float(i / 100)));
    forest.world.UpdateTransforms();
    runtime.Begin(forest.document, forest.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, {});
    using Clock = std::chrono::steady_clock;
    const auto w0 = Clock::now();
    REQUIRE(api->saveWrite(api->engine, "big") == 1);
    const double writeMs = std::chrono::duration<double, std::milli>(Clock::now() - w0).count();
    REQUIRE(api->saveLoad(api->engine, "big") == 1);
    (void)runtime.TakeSceneRequest();   // (the request itself isn't what's tested here)
    const auto l0 = Clock::now();
    runtime.LeaveScene();
    runtime.EnterScene(forest.document, forest.world);
    const double loadMs = std::chrono::duration<double, std::milli>(Clock::now() - l0).count();
    MESSAGE("Saving 5,000 objects with saved fields and places: written in " << writeMs << " ms (" << fs::file_size(folder / "big.save") / 1024
                                                                             << " KB), leaving and entering the scene with it loaded " << loadMs << " ms");
    runtime.End();
    runtime.SetSaveFolder({});
    runtime.SetSceneIdNow({});
    runtime.SetSceneIdFinder({});
    std::error_code ec;
    fs::remove_all(folder, ec);
}

TEST_CASE("Project code: the engine's Euler angles turn the way the public Quat::Euler does")
{
    // (PublicHeaderTests checks Quat::Euler({90, 90, 0}) turns forward (+Z) straight down: X, then Y.)
    const quat q = RotationFromEulerDegrees(float3(90.f, 90.f, 0.f));
    const float3 forward = applyQuat(q, float3(0.f, 0.f, 1.f));
    CHECK(forward.x == doctest::Approx(0.f).epsilon(1e-5));
    CHECK(forward.y == doctest::Approx(-1.f));
    CHECK(forward.z == doctest::Approx(0.f).epsilon(1e-5));
}

TEST_CASE("Project code: the code files in a project's Assets are built" * doctest::timeout(300))
{
    const std::filesystem::path project = std::filesystem::temp_directory_path() / "RayEngineTests" / "CodeProject";
    std::error_code ec;
    std::filesystem::remove_all(project, ec);
    std::filesystem::create_directories(project, ec);
    CHECK_FALSE(CodeBuild::HasCode(project));
    std::string error;
    // A new component from the Explorer (Create > Component), in a folder of its own: built below.
    const std::filesystem::path made = CodeBuild::CreateComponentFile(project / "Assets" / "Gameplay", "Health", error);
    REQUIRE_MESSAGE(!made.empty(), error);
    CHECK(made.filename() == "Health.cpp");
    CHECK(CodeBuild::CreateComponentFile(project / "Assets" / "Gameplay", "Health", error).empty());   // (exists already)
    CHECK(CodeBuild::HasCode(project));
    // In the folders the engine ignores, it isn't built: these wouldn't compile. Nor is a Code folder beside Assets.
    for (const char* ignored : { "Assets/Old~", "Assets/.hidden", "Code" })
    {
        std::filesystem::create_directories(project / ignored, ec);
        std::ofstream(project / ignored / "Not.cpp") << "not C++";
    }
    CHECK(CodeBuild::CodeFiles(project) == std::vector<std::filesystem::path>{ made });

    CodeBuild build;
    build.Start(CodeBuild::ForProject(project));
    build.Wait();
    std::string output;
    for (const std::string& line : build.TakeOutput())
        output += line + "\n";
    const std::optional<CodeBuild::Result> result = build.Take();
    REQUIRE(result);
    CHECK_MESSAGE(result->ok, output);
    CHECK(std::filesystem::exists(result->library));

    // A mistake: the build fails and says where.
    {
        std::ofstream bad(project / "Assets" / "Broken.cpp");
        bad << "int Broken() { return undeclaredThing; }\n";
    }
    build.Start(CodeBuild::ForProject(project));
    build.Wait();
    output.clear();
    for (const std::string& line : build.TakeOutput())
        output += line + "\n";
    const std::optional<CodeBuild::Result> failed = build.Take();
    REQUIRE(failed);
    CHECK_FALSE(failed->ok);
    CHECK(output.find("Broken.cpp") != std::string::npos);
    std::filesystem::remove_all(project, ec);
}

TEST_CASE("Project code: rebuilt code swapped in while the editor runs keeps what the scene holds" * doctest::timeout(600))
{
    // The test library, then a project's own (two builds of it), then the test library again:
    // components set again from the scene's data each time, in each build's layout.
    Loaded& loaded = TestCode();
    REQUIRE(loaded.ok);
    const std::filesystem::path project = std::filesystem::temp_directory_path() / "RayEngineTests" / "ReloadProject";
    std::error_code ec;
    std::filesystem::remove_all(project, ec);
    std::string error;
    std::filesystem::create_directories(project / "Assets" / "Code", ec);
    auto write = [&](const char* text) {
        std::ofstream file(project / "Assets" / "Code" / "Reloaded.cpp", std::ios::binary);
        file << text;
    };
    auto build = [&]() -> std::filesystem::path {
        CodeBuild b;
        b.Start(CodeBuild::ForProject(project));
        b.Wait();
        std::string output;
        for (const std::string& line : b.TakeOutput())
            output += line + "\n";
        const std::optional<CodeBuild::Result> result = b.Take();
        REQUIRE(result);
        REQUIRE_MESSAGE(result->ok, output);
        return result->library;
    };
    Scene s;
    auto swap = [&](const std::filesystem::path& library) {
        ForgetProjectComponents(s.world.World().c_ptr());
        loaded.code.Unload();
        std::vector<std::string> warnings;
        REQUIRE_MESSAGE(loaded.code.Load(library, std::filesystem::temp_directory_path() / "RayEngineTests" / "LoadedCode", loaded.runtime.Api(),
                            error, warnings),
            error);
        s.document.RebuildAll();
    };

    const flecs::entity spinner = s.document.AddInstance(kSpinner, float3(0.f));
    REQUIRE(s.document.SetOverride(spinner, "Spin#5p1n", "degreesPerSecond", 180.0, error));
    const Guid reloaded = Guid::Parse("5e1a0003a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData r{ "Reloaded#4e10" };
    r.fields["a"] = 5.0;
    ComponentData gone{ "Gone#90e0" };
    gone.fields["x"] = 3;
    s.document.SetPrefab(reloaded, "Reloaded.prefab", PrefabWith("Reloaded", { r, gone }));
    const flecs::entity thing = s.document.AddInstance(reloaded, float3(0.f));
    CHECK_FALSE(FindValueType("Reloaded"));   // (not this library's: unknown, kept)

    // The project's first build: Reloaded and Gone known; Spin, which it doesn't have, unknown.
    write("#include <rayengine/RayEngine.h>\n"
          "struct Reloaded { float a = 1.f; };\nRAY_COMPONENT(Reloaded, a);\n"
          "struct Gone { int x = 0; };\nRAY_COMPONENT(Gone, x);\n");
    swap(build());
    float a = 0.f;
    REQUIRE(ComponentBytes(thing, "Reloaded"));
    std::memcpy(&a, ComponentBytes(thing, "Reloaded"), sizeof a);
    CHECK(a == 5.f);
    CHECK(FindValueType("Gone"));
    CHECK_FALSE(FindValueType("Spin"));
    CHECK(FormatSceneFile(s.document.SaveScene()).find("180") != std::string::npos);   // the override kept

    // The second build: a field added before `a` (its offset moves), Gone dropped.
    write("#include <rayengine/RayEngine.h>\n"
          "struct Reloaded { float b = 7.f; float a = 1.f; };\nRAY_COMPONENT(Reloaded, b, a);\n");
    swap(build());
    float values[2] = {};
    REQUIRE(ComponentBytes(thing, "Reloaded"));
    std::memcpy(values, ComponentBytes(thing, "Reloaded"), sizeof values);
    CHECK(values[0] == 7.f);   // b: its default
    CHECK(values[1] == 5.f);   // a: the prefab's, at its new place
    CHECK_FALSE(FindValueType("Gone"));
    CHECK(FormatPrefabFile(PrefabWith("Reloaded", { r, gone })).find("Gone#90e0") != std::string::npos);

    // The test library again: Spin back, with the instance's override.
    swap(RAY_TEST_CODE_PATH);
    REQUIRE(FindValueType("Spin"));
    float spin = 0.f;
    std::memcpy(&spin, ComponentBytes(spinner, "Spin"), sizeof spin);
    CHECK(spin == 180.f);
    CHECK_FALSE(FindValueType("Reloaded"));
    CHECK(FindValueType("Everything"));
    std::filesystem::remove_all(project, ec);
}

TEST_CASE("Project code: position and prefab fields; spawning, destroying and finding while playing, all undone by Stop")
{
    Scene s;
    const ValueType* spawnerType = FindValueType("Spawner");
    REQUIRE(spawnerType);
    REQUIRE(spawnerType->fields.size() == 2);
    CHECK(spawnerType->fields[0].kind == ValueKind::Prefab);
    CHECK(spawnerType->fields[1].kind == ValueKind::Vector);
    CHECK(spawnerType->fields[1].defaults[1] == 2.f);

    const Guid spawnerGuid = Guid::Parse("5e1a0004a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData spawner{ "Spawner#5b4a" };
    spawner.fields["prefab"] = kSpinner.ToString();
    s.document.SetPrefab(spawnerGuid, "SpawnerPrefab.prefab", PrefabWith("SpawnerPrefab", { spawner }));
    const Guid doomedGuid = Guid::Parse("5e1a0005a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(doomedGuid, "Doomed.prefab", PrefabWith("Doomed", { ComponentData{ "Doomed#d00e" } }));

    s.document.AddInstance(spawnerGuid, float3(1.f, 0.f, 0.f));
    const flecs::entity doomed = s.document.AddInstance(doomedGuid, float3(5.f, 0.f, 0.f));
    const std::string doomedId = s.document.AddressOf(doomed);
    const flecs::entity child = s.document.AddInstance(kCounter, float3(0.f, 1.f, 0.f), float3(0.f), float3(1.f), doomedId);
    const std::string childId = s.document.AddressOf(child);
    s.world.UpdateTransforms();
    const std::string before = FormatSceneFile(s.document.SaveScene());
    const size_t lines = s.document.InstanceCount();

    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    PlayInput input;
    input.captured = true;
    runtime.Tick(1.f / 60.f, input);
    // Spawned (after its system): a Spinner, 2 m above the spawner.
    REQUIRE(s.document.InstanceCount() == lines + 1);
    const flecs::entity spawned = s.document.InstancesInOrder().back();
    CHECK(spawned.get<InstanceInfo>().prefab == kSpinner);
    CHECK(spawned.get<Transform>().position.y == doctest::Approx(2.f));
    CHECK(spawned.get<Transform>().position.x == doctest::Approx(1.f));
    // Found by its component; the doomed object's child found under it.
    const detail::EngineApi* api = runtime.Api();
    CHECK(api->findAll(api->engine, "Spin", nullptr, 0) == 1);
    uint64_t children[4] = {};
    REQUIRE(api->children(api->engine, doomed.id(), children, 4) == 1);
    CHECK(children[0] == child.id());
    // Spinning the next frame, as the scene's own would.
    runtime.Tick(1.f / 60.f, input);
    CHECK(YawDegrees(spawned.get<Transform>()) > 0.f);

    // X: the doomed object goes, with what's under it.
    input.keysPressed[24] = 1;   // ray::Key::X
    runtime.Tick(1.f / 60.f, input);
    input.keysPressed[24] = 0;
    CHECK_FALSE(s.document.FindInstance(doomedId));
    CHECK_FALSE(s.document.Find(childId));

    // Stop: the spawned one gone, the destroyed ones back (same IDs, the child under its parent).
    runtime.End();
    CHECK(s.document.InstanceCount() == lines);
    const flecs::entity back = s.document.FindInstance(doomedId);
    REQUIRE(back);
    CHECK(s.document.ParentAddress(s.document.Find(childId)) == doomedId);
    CHECK(FormatSceneFile(s.document.SaveScene()) == before);
}

TEST_CASE("Sound from code (ray::Sound::Play): played through the engine's hook, stopped when asked and when the game ends")
{
    Scene s;
    GameRuntime& runtime = TestCode().runtime;
    // A stand-in for the viewer's sound: plays what it is asked to, numbered.
    std::vector<uint32_t> playing;
    uint32_t next = 1;
    Guid asked;
    const Guid known = Guid::Parse("50a2d000aaaabbbbccccddddeeeeffff").value();
    GameRuntime::SoundHooks hooks;
    hooks.play = [&](const Guid& sound, int bus, float volume, const float* point, float, float, std::string& error) -> uint32_t {
        asked = sound;
        CHECK(bus == kBusEffects);   // (Play's own)
        CHECK(point == nullptr);
        if (sound != known)
        {
            error = "no such sound";
            return 0;
        }
        CHECK(volume == doctest::Approx(0.5f));
        playing.push_back(next);
        return next++;
    };
    hooks.stop = [&](uint32_t sound) { playing.erase(std::remove(playing.begin(), playing.end(), sound), playing.end()); };
    hooks.playing = [&](uint32_t sound) { return std::find(playing.begin(), playing.end(), sound) != playing.end(); };
    runtime.SetSoundHooks(hooks);
    runtime.Begin(s.document, s.world, &TestCode().code);
    PlayInput input;
    runtime.Tick(0.1f, input);
    const detail::EngineApi* api = runtime.Api();
    const uint64_t guid[2] = { known.high, known.low };
    const uint32_t a = api->playSound(api->engine, guid, 0.5f);
    const uint32_t b = api->playSound(api->engine, guid, 0.5f);
    REQUIRE(a != 0);
    REQUIRE(b != 0);
    CHECK(asked == known);
    CHECK(api->soundPlaying(api->engine, a) == 1);
    api->stopSound(api->engine, a);
    CHECK(api->soundPlaying(api->engine, a) == 0);
    CHECK(api->soundPlaying(api->engine, b) == 1);
    const uint64_t none[2] = { 1, 2 };
    CHECK(api->playSound(api->engine, none, 0.5f) == 0);   // (no such sound: 0, and a Console line once)
    // A sound the game didn't start (the editor's preview) isn't the game's to stop.
    playing.push_back(999);
    api->stopSound(api->engine, 999);
    CHECK(hooks.playing(999));
    // Ending the game stops what it started, not the rest.
    runtime.End();
    CHECK(playing == std::vector<uint32_t>{ 999 });
    runtime.SetSoundHooks({});
}

TEST_CASE("Sound from code (S2): Sound::PlayAt and a Sound Source's Play, Stop and FadeTo reach the engine; the game's own stop at the end")
{
    Scene s;
    GameRuntime& runtime = TestCode().runtime;
    std::vector<uint32_t> playing;
    std::vector<std::string> calls;
    GameRuntime::SoundHooks hooks;
    hooks.play = [&](const Guid&, int, float volume, const float* point, float nearDistance, float farDistance, std::string&) -> uint32_t {
        REQUIRE(point);
        CHECK(point[0] == doctest::Approx(1.f));
        CHECK(point[2] == doctest::Approx(3.f));
        CHECK(volume == doctest::Approx(0.5f));
        CHECK(nearDistance == doctest::Approx(2.f));
        CHECK(farDistance == doctest::Approx(30.f));
        playing.push_back(7);
        return 7;
    };
    hooks.stop = [&](uint32_t sound) { playing.erase(std::remove(playing.begin(), playing.end(), sound), playing.end()); };
    hooks.playing = [&](uint32_t sound) { return std::find(playing.begin(), playing.end(), sound) != playing.end(); };
    hooks.source = [&](flecs::entity, int what, float a, float b) { calls.push_back(std::to_string(what) + ":" + std::to_string(int(a * 10)) + ":" + std::to_string(int(b * 10))); };
    hooks.sourcePlaying = [&](flecs::entity) { return !calls.empty(); };
    runtime.SetSoundHooks(hooks);
    Transform t;
    const flecs::entity speaker = s.world.CreateEntity("Speaker", t);
    speaker.set(SoundSource{});
    const flecs::entity bare = s.world.CreateEntity("Bare", t);
    runtime.Begin(s.document, s.world, &TestCode().code);
    PlayInput input;
    runtime.Tick(0.1f, input);
    const detail::EngineApi* api = runtime.Api();
    const uint64_t guid[2] = { 1, 2 };
    const float point[3] = { 1.f, 0.f, 3.f };
    CHECK(api->playSoundAt(api->engine, guid, point, 0.5f, 2.f, 30.f) == 7);
    CHECK(api->soundSourcePlaying(api->engine, speaker.id()) == 0);
    api->soundSourceCall(api->engine, speaker.id(), 0, 1.5f, 0.f);    // Play(1.5)
    api->soundSourceCall(api->engine, speaker.id(), 2, 0.3f, 2.f);    // FadeTo(0.3, 2)
    api->soundSourceCall(api->engine, speaker.id(), 1, -1.f, 0.f);    // Stop()
    api->soundSourceCall(api->engine, speaker.id(), 5, 0.f, 0.f);     // (no such call: nothing)
    api->soundSourceCall(api->engine, bare.id(), 0, 0.f, 0.f);        // (no Sound Source: nothing)
    CHECK(calls == std::vector<std::string>{ "0:15:0", "2:3:20", "1:-10:0" });
    CHECK(api->soundSourcePlaying(api->engine, speaker.id()) == 1);
    // The placed sound is the game's: stopped when it ends.
    runtime.End();
    CHECK(playing.empty());
    runtime.SetSoundHooks({});
}

TEST_CASE("Sound from code: a ray::SoundRef field is a sound picker in the Inspector")
{
    const ValueType* jukebox = FindValueType("Jukebox");
    REQUIRE(jukebox);
    REQUIRE(jukebox->fields.size() == 2);
    CHECK(jukebox->fields[0].kind == ValueKind::Sound);
    CHECK(jukebox->fields[1].kind == ValueKind::Number);
}

TEST_CASE("Decals placed while playing (ray::Decals::Place): on the surface, lasting, fading, removed; the oldest go over the most")
{
    Scene s;
    const Guid markGuid = Guid::Parse("5e1a00d5a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData decal{ "Decal#d5d5" };
    decal.fields["material"] = "11112222333344445555666677778888";
    s.document.SetPrefab(markGuid, "Mark.prefab", PrefabWith("Mark", { decal }));
    const size_t lines = s.document.InstanceCount();

    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    PlayInput input;
    runtime.Tick(0.1f, input);   // (the first frame: no time)
    const detail::EngineApi* api = runtime.Api();
    const uint64_t guid[2] = { markGuid.high, markGuid.low };
    const float point[3] = { 1.f, 2.f, 3.f };
    const float wall[3] = { 1.f, 0.f, 0.f };   // a wall facing +X
    // Lasts a second, the last half fading; twice the size; upright.
    const uint64_t placed = api->placeDecal(api->engine, guid, point, wall, 0.f, 2.f, 1.f, 0.5f);
    REQUIRE(placed != 0);
    const uint64_t none[2] = { 1, 2 };
    CHECK(api->placeDecal(api->engine, none, point, wall, 0.f, 1.f, 1.f, 0.5f) == 0);   // (no such prefab)
    runtime.Tick(0.1f, input);   // made after the next system; 0.1 s old
    REQUIRE(s.document.InstanceCount() == lines + 1);
    const flecs::entity mark = s.document.InstancesInOrder().back();
    CHECK(mark.get<InstanceInfo>().prefab == markGuid);
    const Transform at = mark.get<Transform>();
    CHECK(at.position.x == doctest::Approx(1.f));
    CHECK(at.position.z == doctest::Approx(3.f));
    CHECK(at.scale.x == doctest::Approx(2.f));
    // It projects (+Z) into the wall, its top (+Y) to the sky.
    const affine3 placedAt = ToAffine(at);
    CHECK(placedAt.m_linear.row2.x == doctest::Approx(-2.f));
    CHECK(placedAt.m_linear.row1.y == doctest::Approx(2.f));
    // Whole until its last half second, then fading, then gone.
    s.world.UpdateTransforms();
    REQUIRE(SceneDecals(s.world).size() == 1);
    CHECK(SceneDecals(s.world)[0].opacity == doctest::Approx(1.f));
    for (int i = 0; i < 6; ++i)
        runtime.Tick(0.1f, input);   // 0.7 s old: 0.3 s left of 0.5
    REQUIRE(SceneDecals(s.world).size() == 1);
    CHECK(SceneDecals(s.world)[0].opacity == doctest::Approx(0.6f).epsilon(0.02));
    CHECK(mark.get<Decal>().opacity == 1.f);   // (the component's own Opacity is left as set)
    for (int i = 0; i < 4; ++i)
        runtime.Tick(0.1f, input);
    CHECK(s.document.InstanceCount() == lines);
    CHECK(SceneDecals(s.world).empty());

    // At most two: a third removes the first. With no lifetime they stay.
    api->setMostDecals(api->engine, 2);
    const float floor[3] = { 0.f, 1.f, 0.f };
    const float a[3] = { 10.f, 0.f, 0.f }, b[3] = { 20.f, 0.f, 0.f }, c[3] = { 30.f, 0.f, 0.f };
    api->placeDecal(api->engine, guid, a, floor, -1.f, 1.f, 0.f, 0.f);
    api->placeDecal(api->engine, guid, b, floor, -1.f, 1.f, 0.f, 0.f);
    runtime.Tick(0.1f, input);
    CHECK(s.document.InstanceCount() == lines + 2);
    api->placeDecal(api->engine, guid, c, floor, -1.f, 1.f, 0.f, 0.f);
    for (int i = 0; i < 30; ++i)
        runtime.Tick(0.1f, input);
    REQUIRE(s.document.InstanceCount() == lines + 2);
    std::vector<float> xs;
    for (const flecs::entity& line : s.document.InstancesInOrder())
        if (line.get<InstanceInfo>().prefab == markGuid)
            xs.push_back(line.get<Transform>().position.x);
    CHECK(xs == std::vector<float>{ 20.f, 30.f });
    // On a floor it projects down.
    CHECK(ToAffine(s.document.InstancesInOrder().back().get<Transform>()).m_linear.row2.y == doctest::Approx(-1.f));
    api->setMostDecals(api->engine, 256);

    runtime.End();   // Stop takes them away.
    CHECK(s.document.InstanceCount() == lines);
}

namespace
{
    // A Screen with a Scroll View 300 x 200 at (100, 100) (a column), a List on it if `list`; and a
    // row prefab: a Rect with a Panel and a Button.
    struct ListScene
    {
        Scene s;
        Guid rowGuid = Guid::Parse("70a0b0c0d0e0f0a1b2c3d4e5f6a7b8c9").value();
        flecs::entity view;
        UiDrawList drawn;
        explicit ListScene(bool list, int count = 0)
        {
            ComponentData rect{ "UiRect#r1" };
            rect.fields["width"] = 250.0, rect.fields["height"] = 40.0;
            s.document.SetPrefab(rowGuid, "Row.prefab", PrefabWith("Row", { rect, ComponentData{ "Panel#p1" }, ComponentData{ "Button#b1" } }));
            PrefabFileData ui;
            PrefabEntityData screen;
            screen.id = "s0000000", screen.name = "Screen", screen.components = { ComponentData{ "Screen#s1" } };
            PrefabEntityData scroll;
            scroll.id = "v0000000", scroll.name = "View", scroll.parent = "s0000000";
            ComponentData viewRect{ "UiRect#r2" };
            viewRect.fields["x"] = 100.0, viewRect.fields["y"] = 100.0, viewRect.fields["width"] = 300.0, viewRect.fields["height"] = 200.0;
            viewRect.fields["stack"] = "Column";
            ComponentData scrollView{ "ScrollView#v1" };
            scrollView.fields["movement"] = "Jump", scrollView.fields["ends"] = "Stop";
            scroll.components = { viewRect, ComponentData{ "Panel#p2" }, scrollView };
            if (list)
            {
                ComponentData uiList{ "UiList#l1" };
                uiList.fields["rowPrefab"] = rowGuid.ToString(), uiList.fields["count"] = count, uiList.fields["rowHeight"] = 40.0,
                uiList.fields["gap"] = 10.0;
                scroll.components.push_back(uiList);
            }
            ui.entities = { screen, scroll };
            const Guid guid = Guid::Generate();
            s.document.SetPrefab(guid, "Ui.prefab", ui);
            const flecs::entity line = s.document.AddInstance(guid, float3(0.f));
            view = s.document.Find(s.document.AddressOf(line) + "/v0000000");
            REQUIRE(view);
            Draw();
        }
        void Draw() { CollectUi(s.document, s.world, 1920.f, 1080.f, nullptr, drawn); }
        // The rows under the view: (index, y of its box), by index.
        std::vector<std::pair<int, float>> Rows()
        {
            std::vector<std::pair<int, float>> rows;
            for (const flecs::entity& row : s.document.ChildInstances(view))
            {
                float y = -1.f;
                for (const auto& [id, box] : drawn.boxes)
                    if (id == row.id())
                        y = box.y;
                rows.push_back({ row.has<ListRow>() ? row.get<ListRow>().index : -1, y });
            }
            std::sort(rows.begin(), rows.end());
            return rows;
        }
    };
}

TEST_CASE("Spawn under an object: a row added to a Scroll View stacks after the rows there; destroying the parent takes them")
{
    ListScene l(false);
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(l.s.document, l.s.world, &TestCode().code);
    PlayInput input;
    runtime.Tick(0.f, input);
    const detail::EngineApi* api = runtime.Api();
    const uint64_t guid[2] = { l.rowGuid.high, l.rowGuid.low };
    const size_t lines = l.s.document.InstanceCount();
    const uint64_t first = api->spawnUnder(api->engine, guid, nullptr, l.view.id());
    const uint64_t second = api->spawnUnder(api->engine, guid, nullptr, l.view.id());
    REQUIRE(first != 0);
    REQUIRE(second != 0);
    CHECK(api->spawnUnder(api->engine, guid, nullptr, 0) == 0);          // (no parent given)
    api->spawnUnder(api->engine, guid, nullptr, 0x7fffffffffull);        // (a parent that isn't there: not made)
    // One under a row spawned in the same breath.
    const uint64_t inner = api->spawnUnder(api->engine, guid, nullptr, first);
    REQUIRE(inner != 0);
    runtime.Tick(1.f / 60.f, input);
    CHECK(l.s.document.InstanceCount() == lines + 3);
    const std::vector<flecs::entity> rows = l.s.document.ChildInstances(l.view);
    REQUIRE(rows.size() == 2);
    CHECK(l.s.document.ChildInstances(rows[0]).size() == 1);
    // Laid out as the view's column: one after the other.
    l.Draw();
    const std::vector<std::pair<int, float>> placed = l.Rows();
    CHECK(placed[0].second + placed[1].second == doctest::Approx(100.f + 140.f));
    // The first destroyed: the second closes up; the one under it went with it.
    api->destroy(api->engine, first);
    runtime.Tick(1.f / 60.f, input);
    CHECK(l.s.document.InstanceCount() == lines + 1);
    l.Draw();
    CHECK(l.Rows()[0].second == 100.f);
    runtime.End();
    CHECK(l.s.document.InstanceCount() == lines);
}

TEST_CASE("A List: only the rows in view exist, each at its item's place; scrolling reuses them; its Count changes them; Stop takes them")
{
    // 1000 items of 40 with a gap of 10 (a pitch of 50) in a view 200 tall: items 0 to 3 in view at
    // the top, and one more either side.
    ListScene l(true, 1000);
    CHECK(l.drawn.scrolls[0].contentHeight == doctest::Approx(1000.f * 50.f - 10.f));   // room for them all, with none made
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(l.s.document, l.s.world, &TestCode().code);
    PlayInput input;
    runtime.Tick(0.f, input);
    CHECK(l.Rows().empty());
    auto frame = [&]() {
        runtime.UpdateLists(l.drawn);
        runtime.Tick(1.f / 60.f, input);
        l.Draw();
    };
    frame();
    std::vector<std::pair<int, float>> rows = l.Rows();
    REQUIRE(rows.size() == 5);   // items 0 to 4 (4 is the extra one below)
    for (int i = 0; i < 5; ++i)
    {
        CHECK(rows[size_t(i)].first == i);
        CHECK(rows[size_t(i)].second == doctest::Approx(100.f + float(i) * 50.f));
    }
    const std::vector<flecs::entity> made = l.s.document.ChildInstances(l.view);
    CHECK(made[0].get<ListRow>().fresh);
    // Across the list, its own height.
    for (const auto& [id, box] : l.drawn.boxes)
        if (id == made[0].id())
        {
            CHECK(box.width == 300.f);
            CHECK(box.height == 40.f);
        }
    // The next frame, nothing moved: the same rows, no longer fresh.
    frame();
    CHECK(l.s.document.ChildInstances(l.view) == made);
    CHECK_FALSE(made[0].get<ListRow>().fresh);

    // Scrolled to item 500: the same number of objects (reused, one more for the extra above),
    // showing 499 to 504, each at its place on screen.
    Json::Value fields = *CurrentValues(l.view, ScrollViewType());
    fields["positionY"] = 500.0 * 50.0;
    ScrollViewType().set(l.view, fields, true);
    l.Draw();
    frame();
    rows = l.Rows();
    REQUIRE(rows.size() == 6);
    CHECK(rows.front().first == 499);
    CHECK(rows.back().first == 504);
    CHECK(rows[1].second == doctest::Approx(100.f));   // item 500 at the view's top
    size_t reused = 0, fresh = 0;
    for (const flecs::entity& row : l.s.document.ChildInstances(l.view))
    {
        reused += std::find(made.begin(), made.end(), row) != made.end() ? 1 : 0;
        fresh += row.get<ListRow>().fresh ? 1 : 0;
    }
    CHECK(reused == 5);
    CHECK(fresh == 6);
    // A little further (one row out, one in): one row reused, the others untouched.
    fields["positionY"] = 501.0 * 50.0;
    ScrollViewType().set(l.view, fields, true);
    l.Draw();
    frame();
    fresh = 0;
    for (const flecs::entity& row : l.s.document.ChildInstances(l.view))
        fresh += row.get<ListRow>().fresh ? 1 : 0;
    CHECK(fresh == 1);
    CHECK(l.Rows().front().first == 500);

    // The Count cut to 2 (the game's code sets it): two rows, the view back at the top.
    Json::Value list = *CurrentValues(l.view, UiListType());
    list["count"] = 2;
    UiListType().set(l.view, list, true);
    l.Draw();
    frame();
    frame();
    rows = l.Rows();
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].first == 0);
    CHECK(rows[1].first == 1);
    list["count"] = 0;
    UiListType().set(l.view, list, true);
    l.Draw();
    frame();
    CHECK(l.Rows().empty());

    list["count"] = 50;
    UiListType().set(l.view, list, true);
    l.Draw();
    frame();
    // (Its Position is still far down: drawn at the new end, items 44 to 49.)
    rows = l.Rows();
    REQUIRE(rows.size() == 6);
    CHECK(rows.back().first == 49);
    const size_t before = l.s.document.InstanceCount();
    runtime.End();
    CHECK(l.s.document.InstanceCount() == before - 6);
}

TEST_CASE("A long list's rows in view: the window of items, an extra either side, kept inside the list")
{
    // 1000 rows 50 apart in a view of 200.
    CHECK(UiListRowsInView(1000, 50.f, 200.f, 0.f).first == 0);
    CHECK(UiListRowsInView(1000, 50.f, 200.f, 0.f).end == 5);        // 0 to 3 show, and one more
    CHECK(UiListRowsInView(1000, 50.f, 200.f, 25.f).end == 6);
    CHECK(UiListRowsInView(1000, 50.f, 200.f, 25000.f).first == 499);
    CHECK(UiListRowsInView(1000, 50.f, 200.f, 25000.f).end == 505);
    CHECK(UiListRowsInView(1000, 50.f, 200.f, 1.0e9f).first == 1000);  // past the end: none
    CHECK(UiListRowsInView(1000, 50.f, 200.f, 1.0e9f).end == 1000);
    CHECK(UiListRowsInView(1000, 50.f, 200.f, -500.f).first == 0);     // (sprung past the top)
    CHECK(UiListRowsInView(3, 50.f, 200.f, 0.f).end == 3);
    CHECK(UiListRowsInView(0, 50.f, 200.f, 0.f).end == 0);
    CHECK(UiListRowsInView(10, 0.f, 200.f, 0.f).end == 0);
    CHECK(UiListLength(1000, 40.f, 10.f) == doctest::Approx(49990.f));
    CHECK(UiListLength(1, 40.f, 10.f) == 40.f);
    CHECK(UiListLength(0, 40.f, 10.f) == 0.f);
}

TEST_CASE("Placed decals: lifetimes, the fade's share, the most at once, forgetting ones that are gone")
{
    PlacedDecals placed;
    CHECK(placed.Add(1, 4.f, 1.f).empty());
    CHECK(placed.Add(2, 0.f, 1.f).empty());     // (no lifetime: stays)
    CHECK(placed.Add(3, 1.f, 9.f).empty());     // (a fade longer than its life: its whole life)
    std::vector<PlacedDecals::Fade> fades;
    std::vector<uint64_t> ended;
    const auto alive = [](uint64_t) { return true; };
    placed.Tick(0.5f, alive, fades, ended);
    REQUIRE(fades.size() == 1);
    CHECK(fades[0].object == 3);
    CHECK(fades[0].share == doctest::Approx(0.5f));
    CHECK(ended.empty());
    fades.clear();
    placed.Tick(3.f, alive, fades, ended);      // 1: 3.5 of 4 s; 3: over
    REQUIRE(fades.size() == 1);
    CHECK(fades[0].object == 1);
    CHECK(fades[0].share == doctest::Approx(0.5f));
    CHECK(ended == std::vector<uint64_t>{ 3 });
    CHECK(placed.Count() == 2);
    // Gone some other way: forgotten.
    fades.clear();
    ended.clear();
    placed.Tick(0.f, [](uint64_t object) { return object != 1; }, fades, ended);
    CHECK(placed.Count() == 1);
    CHECK(ended.empty());
    // The most: the oldest are handed back to remove.
    CHECK(placed.SetMost(2).empty());
    CHECK(placed.Add(4, 0.f, 0.f).empty());
    CHECK(placed.Add(5, 0.f, 0.f) == std::vector<uint64_t>{ 2 });
    CHECK(placed.SetMost(1) == std::vector<uint64_t>{ 4 });
    CHECK(placed.SetMost(0).empty());           // (at least 1)
    CHECK(placed.Most() == 1);
}

TEST_CASE("Project code: the guide's physics recipes (a kick, hovering over the ground, a coin's trigger)")
{
    Scene s;
    auto vec = [](float x, float y, float z) {
        Json::Value v(Json::arrayValue);
        v.append(x);
        v.append(y);
        v.append(z);
        return v;
    };
    // A 40 m slab, its top at y = 0.
    ComponentData slab{ "Collider#f100" };
    slab.fields["size"] = vec(40.f, 1.f, 40.f);
    slab.fields["offset"] = vec(0.f, -0.5f, 0.f);
    const Guid groundGuid = Guid::Parse("5e1a0010a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(groundGuid, "Ground.prefab", PrefabWith("Ground", { slab }));
    s.document.AddInstance(groundGuid, float3(0.f));
    // A ball to kick, a crate that hovers, and a player ball dropped through a coin.
    ComponentData ball{ "Collider#f101" };
    ball.fields["shape"] = "Sphere";
    const Guid kickGuid = Guid::Parse("5e1a0011a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(kickGuid, "Ball.prefab", PrefabWith("Ball", { ball, ComponentData{ "Rigidbody#f102" }, ComponentData{ "Kickable#f103" } }));
    const Guid hoverGuid = Guid::Parse("5e1a0012a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(hoverGuid, "Hover.prefab",
        PrefabWith("Hover", { ComponentData{ "Collider#f104" }, ComponentData{ "Rigidbody#f105" }, ComponentData{ "Hover#f106" } }));
    const Guid playerGuid = Guid::Parse("5e1a0013a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(playerGuid, "PlayerBall.prefab", PrefabWith("PlayerBall", { ball, ComponentData{ "Rigidbody#f107" }, ComponentData{ "Player#f108" } }));
    ComponentData coinShape{ "Collider#f109" };
    coinShape.fields["trigger"] = true;
    const Guid coinGuid = Guid::Parse("5e1a0014a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(coinGuid, "Coin.prefab", PrefabWith("Coin", { coinShape, ComponentData{ "Coin#f10a" } }));

    const flecs::entity kicked = s.document.AddInstance(kickGuid, float3(-10.f, 0.5f, 0.f));
    const flecs::entity hover = s.document.AddInstance(hoverGuid, float3(0.f, 0.5f, 0.f));
    s.document.AddInstance(playerGuid, float3(10.f, 4.f, 0.f));
    const flecs::entity coin = s.document.AddInstance(coinGuid, float3(10.f, 1.5f, 0.f));
    const std::string coinId = s.document.AddressOf(coin);
    s.world.UpdateTransforms();

    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    PlayInput input;
    input.captured = true;
    float hoverLow = 100.f, hoverHigh = -100.f;
    for (int i = 0; i <= 240; ++i)
    {
        input.keysPressed[37] = i == 30 ? 1 : 0;   // (ray::Key::Space, once)
        runtime.Tick(1.f / 60.f, input);
        s.world.UpdateTransforms();
        if (i > 180)
        {
            hoverLow = std::min(hoverLow, hover.get<Transform>().position.y);
            hoverHigh = std::max(hoverHigh, hover.get<Transform>().position.y);
        }
    }
    // Kicked up and along +Z (its forward: decision 0017); the crate settles near where lift meets its weight (about 1.17 m:
    // 1.5 - 9.81 / 30); the coin was collected.
    CHECK(kicked.get<Transform>().position.z > 1.f);
    CHECK(hoverLow > 0.9f);
    CHECK(hoverHigh < 1.45f);
    CHECK_FALSE(s.document.FindInstance(coinId));
    runtime.End();
    CHECK(s.document.FindInstance(coinId));
}

TEST_CASE("Project code: the guide's first-person player walks, turns, looks up and jumps; the game looks through its head")
{
    Scene s;
    auto vec = [](float x, float y, float z) {
        Json::Value v(Json::arrayValue);
        v.append(x);
        v.append(y);
        v.append(z);
        return v;
    };
    ComponentData slab{ "Collider#f200" };
    slab.fields["size"] = vec(100.f, 1.f, 100.f);
    slab.fields["offset"] = vec(0.f, -0.5f, 0.f);
    const Guid groundGuid = Guid::Parse("5e1a0020a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(groundGuid, "Ground.prefab", PrefabWith("Ground", { slab }));
    s.document.AddInstance(groundGuid, float3(0.f));
    // The player: a Character and First Person; its Head 1.6 m up with a Camera.
    PrefabFileData player = PrefabWith("Player", { ComponentData{ "Character#f201" }, ComponentData{ "FirstPerson#f202" } });
    PrefabEntityData head;
    head.id = "a0b0c0d1";
    head.name = "Head";
    head.parent = "a0b0c0d0";
    head.position = float3(0.f, 1.6f, 0.f);
    head.components = { ComponentData{ "Camera#f203" } };
    player.entities.push_back(head);
    const Guid playerGuid = Guid::Parse("5e1a0021a1b24c3d8e9f0a1b2c3d4e5f").value();
    s.document.SetPrefab(playerGuid, "Player.prefab", player);
    const flecs::entity body = s.document.AddInstance(playerGuid, float3(0.f));
    s.world.UpdateTransforms();

    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    PlayInput input;
    input.captured = true;
    auto frames = [&](int count) {
        for (int i = 0; i < count; ++i)
        {
            runtime.Tick(1.f / 60.f, input);
            s.world.UpdateTransforms();
            input.mouseX = input.mouseY = 0.f;
            std::memset(input.keysPressed, 0, sizeof input.keysPressed);
        }
    };
    frames(10);
    // The game looks through the head: 1.6 m up, along +Z (decision 0017).
    GameView view;
    REQUIRE(FindGameView(s.world, view));
    CHECK(view.eye.y == doctest::Approx(1.6f).epsilon(0.02));
    CHECK(view.forward.z == doctest::Approx(1.f).epsilon(0.01));
    CHECK(view.fieldOfView == doctest::Approx(60.f));
    // W for a second: about 4 m along +Z.
    input.keysHeld[23] = 1;   // ray::Key::W
    frames(60);
    input.keysHeld[23] = 0;
    frames(5);
    CHECK(body.get<Transform>().position.z == doctest::Approx(4.f).epsilon(0.1));
    // The mouse 600 px right: a quarter turn right; W now walks along -X (its right, facing +Z).
    input.mouseX = 600.f;
    frames(1);
    const float x0 = body.get<Transform>().position.x;
    input.keysHeld[23] = 1;
    frames(30);
    input.keysHeld[23] = 0;
    CHECK(body.get<Transform>().position.x < x0 - 1.5f);
    // The mouse 100 px up: the head tilts 15 degrees up (the body doesn't).
    input.mouseY = -100.f;
    frames(1);
    REQUIRE(FindGameView(s.world, view));
    CHECK(view.forward.y == doctest::Approx(std::sin(15.f * 3.14159265f / 180.f)).epsilon(0.02));
    // Space: a jump, about 1.27 m up, and back down.
    float highest = 0.f;
    input.keysPressed[37] = 1;   // ray::Key::Space
    for (int i = 0; i < 90; ++i)
    {
        frames(1);
        highest = std::max(highest, body.get<Transform>().position.y);
    }
    CHECK(highest == doctest::Approx(1.27f).epsilon(0.12));
    CHECK(body.get<Transform>().position.y == doctest::Approx(0.f).epsilon(0.05));
    runtime.End();
    CHECK(body.get<Transform>().position.z == doctest::Approx(0.f));
}

TEST_CASE("Project code: --build-code builds as the editor does and says what the code holds (agents A1)" * doctest::timeout(300))
{
    const std::filesystem::path project = std::filesystem::temp_directory_path() / "RayEngineTests" / "AgentProject";
    std::error_code ec;
    std::filesystem::remove_all(project, ec);
    std::filesystem::create_directories(project, ec);
    std::ostringstream none;
    CHECK(BuildCodeForAgent(project, none) == 2);   // (no code)
    std::string error;
    REQUIRE(!CodeBuild::CreateComponentFile(project / "Assets" / "Code", "AgentCheckThing", error).empty());

    std::ostringstream built;
    CHECK_MESSAGE(BuildCodeForAgent(project, built) == 0, built.str());
    CHECK(built.str().find("Components (1): AgentCheckThing") != std::string::npos);
    CHECK(built.str().find("UpdateAgentCheckThing (Gameplay)") != std::string::npos);
    CHECK(std::filesystem::exists(project / "Cache" / "Code" / "Check" / "build"));
    CHECK_FALSE(std::filesystem::exists(project / "Cache" / "Code" / "build"));   // (the editor's own build left alone)

    {
        std::ofstream bad(project / "Assets" / "Broken.cpp");
        bad << "int Broken() { return undeclaredThing; }\n";
    }
    std::ostringstream failed;
    CHECK(BuildCodeForAgent(project, failed) == 1);
    CHECK(failed.str().find("Broken.cpp") != std::string::npos);
    CHECK(failed.str().find("BUILD FAILED") != std::string::npos);
    std::filesystem::remove_all(project, ec);

    // (The check loaded another project's code in this process, which its own program never shares:
    // the test library's components back for the tests after this one.)
    Loaded& loaded = TestCode();
    loaded.code.Unload();
    std::vector<std::string> warnings;
    loaded.ok = loaded.code.Load(RAY_TEST_CODE_PATH, std::filesystem::temp_directory_path() / "RayEngineTests" / "LoadedCode",
        loaded.runtime.Api(), loaded.error, warnings);
    CHECK(loaded.ok);
}


TEST_CASE("Game code: ray::Graphics and ray::Game::Quit reach the program through the runtime (game builds GB5)")
{
    GameRuntime runtime;
    const detail::EngineApi* api = runtime.Api();
    REQUIRE(api->version == detail::kApiVersion);
    // No program to ask: the defaults.
    detail::GraphicsData data{};
    api->getGraphics(api->engine, &data);
    CHECK(data.bounces == 3);
    CHECK(data.vsync == 1);
    CHECK(data.fogQuality == 2);
    CHECK(data.lightPicking == 8);   // (the default)
    // With one: what it says, and what the game sets.
    detail::GraphicsData stored{ 1, 0, 3, 2, 1, 100, 1, 32 };
    runtime.SetGraphicsHooks([&] { return stored; }, [&](const detail::GraphicsData& set) { stored = set; });
    api->getGraphics(api->engine, &data);
    CHECK(data.resolution == 3);
    CHECK(data.textureQuality == 1);
    CHECK(data.lightPicking == 32);
    const detail::GraphicsData changed{ 0, 1, 1, 4, 3, 100, 2, 16 };
    api->setGraphics(api->engine, &changed);
    CHECK(stored.resolution == 1);
    CHECK(stored.fogQuality == 3);
    CHECK(stored.lightPicking == 16);    // (Light Picking, API version 48)
    CHECK(stored.textureQuality == 2);   // (Texture Quality, API version 30)
    CHECK(stored.bounces == 4);
    // The game's defaults, and whether the player chose: none without a program to ask.
    api->graphicsDefaults(api->engine, &data);
    CHECK(data.resolution == 2);
    CHECK(api->playerChoseGraphics(api->engine) == 0);
    bool chose = false;
    runtime.SetGraphicsHooks([&] { return stored; }, [&](const detail::GraphicsData& set) { stored = set; chose = true; },
        [] { return detail::GraphicsData{ 0, 1, 3, 2, 3, 100, 0, 4 }; }, [&] { return chose; });
    api->graphicsDefaults(api->engine, &data);
    CHECK(data.resolution == 3);
    CHECK(data.bounces == 2);
    api->setGraphics(api->engine, &changed);
    CHECK(api->playerChoseGraphics(api->engine) == 1);
    // Quitting is asked for only while playing.
    api->quit(api->engine);
    CHECK_FALSE(runtime.TakeQuitRequest());
}

TEST_CASE("Game code: WorldPosition is where an object is now, moves made this frame included")
{
    Scene s;
    const flecs::entity thing = s.document.AddInstance(kSpinner, float3(10.f, 0.f, 0.f));
    s.world.UpdateTransforms();
    GameRuntime runtime;
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    // (Moved, as the physics step or a system moves it, with no new world transforms worked out yet.)
    Transform moved = thing.get<Transform>();
    moved.position = float3(20.f, 0.f, 0.f);
    s.world.SetTransform(thing, moved);
    float xyz[3] = {};
    REQUIRE(api->worldPosition(api->engine, thing.id(), xyz));
    CHECK(xyz[0] == doctest::Approx(20.f));
    runtime.End();
}

TEST_CASE("Game code: ray::Animator plays, cross-fades and blends clips by name, through the runtime (animation A3)")
{
    Scene s;
    const Guid hero = Guid::Generate();
    const std::string idle = Guid::Generate().ToString(), run = Guid::Generate().ToString();
    ComponentData animator{ "Animator#an1m" };
    animator.fields["clip"] = idle;
    s.document.SetPrefab(hero, "Hero.prefab", PrefabWith("Hero", { animator }));
    const flecs::entity a = s.document.AddInstance(hero, float3(0.f));
    const flecs::entity holder = s.document.AddInstance(kSpinner, float3(0.f));   // (no Animator)
    GameRuntime runtime;   // (its own: the API is the engine's side, no project code needed)
    GameRuntime::ClipHooks hooks;
    hooks.find = [&](const std::string& name, const std::string&, std::string& error) -> std::string {
        if (name == "Idle")
            return idle;
        if (name == "Run")
            return run;
        error = "no clip is named so";
        return {};
    };
    hooks.info = [&](const std::string& guid, std::string& name, float& seconds) {
        name = guid == idle ? "Idle" : guid == run ? "Run" : "";
        seconds = guid == idle ? 2.f : 1.f;
        return !name.empty();
    };
    runtime.SetClipHooks(hooks);
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();

    // Made at Play from the component: its clip from the start.
    REQUIRE(a.has<AnimatorPlayback>());
    CHECK(a.get<AnimatorPlayback>().clips.size() == 1);
    CHECK(a.get<AnimatorPlayback>().clips[0].clip == idle);
    CHECK(api->findAnimator(api->engine, a.id()) == a.id());
    CHECK(api->findAnimator(api->engine, holder.id()) == 0);
    detail::AnimatorData state{};
    REQUIRE(api->animatorState(api->engine, a.id(), 0, &state));
    CHECK(std::string(state.clip) == "Idle");
    CHECK(state.length == doctest::Approx(2.f));
    CHECK(state.playing == 1);

    // Play by name: once; again, nothing changes (it can be called every frame).
    CHECK(api->animatorPlay(api->engine, a.id(), 0, "Run", nullptr, 0.f) == 1);
    const uint64_t change = a.get<AnimatorPlayback>().change;
    CHECK(a.get<AnimatorPlayback>().clips[0].clip == run);
    CHECK(api->animatorPlay(api->engine, a.id(), 0, "Run", nullptr, 0.f) == 1);
    CHECK(a.get<AnimatorPlayback>().change == change);
    // CrossFade back by GUID (a ClipRef), faded.
    const Guid idleGuid = Guid::Parse(idle).value();
    const uint64_t halves[2] = { idleGuid.high, idleGuid.low };
    CHECK(api->animatorPlay(api->engine, a.id(), 0, nullptr, halves, 0.25f) == 1);
    CHECK(a.get<AnimatorPlayback>().fade == doctest::Approx(0.25f));
    CHECK(a.get<AnimatorPlayback>().change == change + 1);
    // A name that isn't a clip: refused, what plays stays.
    CHECK(api->animatorPlay(api->engine, a.id(), 0, "Dance", nullptr, 0.f) == 0);
    CHECK(a.get<AnimatorPlayback>().clips[0].clip == idle);

    // Blend by speed: the same clips again change only the value.
    const char* names[2] = { "Idle", "Run" };
    const float at[2] = { 0.f, 5.f };
    CHECK(api->animatorBlend(api->engine, a.id(), 0, names, nullptr, at, 2, 0, 1.f, 0.f, 0.25f, 0.f) == 1);
    const uint64_t blended = a.get<AnimatorPlayback>().change;
    CHECK(a.get<AnimatorPlayback>().clips.size() == 2);
    CHECK(api->animatorBlend(api->engine, a.id(), 0, names, nullptr, at, 2, 0, 4.f, 0.f, 0.25f, 0.f) == 1);
    CHECK(a.get<AnimatorPlayback>().change == blended);
    CHECK(a.get<AnimatorPlayback>().value == doctest::Approx(4.f));
    REQUIRE(api->animatorState(api->engine, a.id(), 0, &state));
    CHECK(std::string(state.clip) == "Run");                  // (weighs most at 4 of 5)
    CHECK(state.length == doctest::Approx(1.2f));             // (2 s and 1 s blended: 4/5 of the way)
    api->animatorSet(api->engine, a.id(), 0, 1, 0.6f);           // half way through the cycle
    CHECK(a.get<AnimatorPlayback>().time == doctest::Approx(0.5f));
    api->animatorSet(api->engine, a.id(), 0, 0, 2.f);
    REQUIRE(api->animatorState(api->engine, a.id(), 0, &state));
    CHECK(state.speed == doctest::Approx(2.f));
    CHECK(state.weight == doctest::Approx(1.f));   // (the base always counts fully)

    // Value smoothing (A6d): the same clips with a smoothing time set the target; the value stays
    // for the Animator to ease.
    CHECK(api->animatorBlend(api->engine, a.id(), 0, names, nullptr, at, 2, 0, 0.f, 0.f, 0.25f, 0.3f) == 1);
    CHECK(a.get<AnimatorPlayback>().value == doctest::Approx(4.f));
    CHECK(a.get<AnimatorPlayback>().targetValue == doctest::Approx(0.f));
    CHECK(a.get<AnimatorPlayback>().valueSeconds == doctest::Approx(0.3f));
    CHECK(a.get<AnimatorPlayback>().change == blended);
    // A 2D blend: other clips (placed by two values), starting where asked, no easing from the 1D's.
    const char* names2[3] = { "Idle", "Run", "Idle" };
    const float at2[6] = { 0.f, 0.f, 0.f, 5.f, 3.f, 0.f };
    CHECK(api->animatorBlend(api->engine, a.id(), 0, names2, nullptr, at2, 3, 1, 1.f, 2.f, 0.25f, 0.3f) == 1);
    REQUIRE(a.get<AnimatorPlayback>().clips.size() == 3);
    CHECK(a.get<AnimatorPlayback>().twoD);
    CHECK(a.get<AnimatorPlayback>().clips[1].atY == doctest::Approx(5.f));
    CHECK(a.get<AnimatorPlayback>().clips[2].at == doctest::Approx(3.f));
    CHECK(a.get<AnimatorPlayback>().value == doctest::Approx(1.f));
    CHECK(a.get<AnimatorPlayback>().valueY == doctest::Approx(2.f));
    CHECK(a.get<AnimatorPlayback>().change == blended + 1);

    // Layers (A6): one made when first asked for, at full weight once it plays; a mask; a fade out.
    CHECK(api->animatorPlay(api->engine, a.id(), 2, "Run", nullptr, 0.f) == 1);
    REQUIRE(a.get<AnimatorPlayback>().layers.size() == 2);
    const AnimatorLayer& layer = a.get<AnimatorPlayback>().layers[1];
    CHECK(layer.clips[0].clip == run);
    CHECK(layer.weight == doctest::Approx(1.f));
    CHECK(a.get<AnimatorPlayback>().layers[0].clips.empty());   // (layer 1, never asked: nothing)
    CHECK(api->animatorMask(api->engine, a.id(), 2, 1u | 16u, "Spine") == 1);
    CHECK(a.get<AnimatorPlayback>().layers[1].maskParts == 17u);
    CHECK(a.get<AnimatorPlayback>().layers[1].maskBone == "Spine");
    CHECK(api->animatorMask(api->engine, a.id(), 0, 1u, nullptr) == 0);   // (the base has no mask)
    api->animatorWeight(api->engine, a.id(), 2, 0.f, 0.5f);
    CHECK(a.get<AnimatorPlayback>().layers[1].targetWeight == doctest::Approx(0.f));
    CHECK(a.get<AnimatorPlayback>().layers[1].weight == doctest::Approx(1.f));   // (fading: the Animator moves it)
    REQUIRE(api->animatorState(api->engine, a.id(), 2, &state));
    CHECK(std::string(state.clip) == "Run");
    CHECK(state.weight == doctest::Approx(1.f));
    // Played again after letting go: it comes back over the CrossFade's time.
    CHECK(api->animatorPlay(api->engine, a.id(), 2, "Idle", nullptr, 0.4f) == 1);
    CHECK(a.get<AnimatorPlayback>().layers[1].targetWeight == doctest::Approx(1.f));
    CHECK(a.get<AnimatorPlayback>().layers[1].weightRate == doctest::Approx(2.5f));
    // No such layer: refused.
    CHECK(api->animatorPlay(api->engine, a.id(), 9, "Run", nullptr, 0.f) == 0);

    runtime.End();
}

TEST_CASE("Game code: ray::ParticleEmitter plays, stops, bursts and sets its Rate, through the runtime (particles P5)")
{
    Scene s;
    const Guid torch = Guid::Generate();
    ComponentData emitter{ "ParticleEmitter#p4rt" };
    emitter.fields["rate"] = 12.0;
    emitter.fields["burst"] = 7;
    s.document.SetPrefab(torch, "Torch.prefab", PrefabWith("Torch", { emitter }));
    const flecs::entity a = s.document.AddInstance(torch, float3(0.f));
    const flecs::entity holder = s.document.AddInstance(kSpinner, float3(0.f));   // (no emitter)
    GameRuntime runtime;
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    REQUIRE(a.has<ParticleEmitter>());
    CHECK(api->findParticleEmitter(api->engine, a.id()) == a.id());
    CHECK(api->findParticleEmitter(api->engine, holder.id()) == 0);
    // As the scene has it: on, giving off, at its Rate.
    CHECK(api->particleGet(api->engine, a.id(), 0) == 1.f);
    CHECK(api->particleGet(api->engine, a.id(), 1) == doctest::Approx(12.f));
    CHECK(api->particleGet(api->engine, a.id(), 2) == 1.f);
    // Stop: no more given off, still switched on (the living ones live on).
    api->particleSet(api->engine, a.id(), 0, 0.f);
    CHECK_FALSE(a.get<ParticleEmitter>().emitting);
    CHECK(a.get<ParticleEmitter>().enabled);
    // Bursts asked for add up; no count: its Burst.
    api->particleSet(api->engine, a.id(), 2, 5.f);
    api->particleSet(api->engine, a.id(), 2, -1.f);
    CHECK(a.get<ParticleEmitter>().pendingBurst == 12);
    // Rate, kept sane; switched off and on.
    api->particleSet(api->engine, a.id(), 1, 30.f);
    CHECK(api->particleGet(api->engine, a.id(), 1) == doctest::Approx(30.f));
    api->particleSet(api->engine, a.id(), 1, -4.f);
    CHECK(a.get<ParticleEmitter>().rate == 0.f);
    api->particleSet(api->engine, a.id(), 3, 0.f);
    CHECK(api->particleGet(api->engine, a.id(), 2) == 0.f);
    api->particleSet(api->engine, a.id(), 3, 1.f);
    api->particleSet(api->engine, a.id(), 0, 1.f);
    CHECK(a.get<ParticleEmitter>().emitting);
    // No emitter: nothing happens, and it reads as stopped.
    api->particleSet(api->engine, holder.id(), 2, 5.f);
    CHECK(api->particleGet(api->engine, holder.id(), 0) == 0.f);
    runtime.End();
}

namespace
{
    // An engine component's field in the copy a project's code is handed (docs/plans/engine-components-in-code.md).
    template <typename T> T& FieldIn(void* copy, const char* type, const char* field)
    {
        const EngineComponentType* t = FindEngineComponentType(type);
        REQUIRE(t);
        for (const EngineField& f : t->fields)
            if (std::string(f.field->name) == field)
                return *reinterpret_cast<T*>(static_cast<uint8_t*>(copy) + f.offset);
        FAIL("no field " << field);
        static T none{};
        return none;
    }
}

TEST_CASE("Game code: a shader's colour setting by name (SetShaderColor): set, read back, its default, refused where it isn't one")
{
    // (2026-11-26: the day and night recipe darkens the clouds at night; numbers only until then.)
    Scene s;
    const Guid skyPrefab = Guid::Generate();
    ComponentData clouds{ "Clouds#c10d" };
    ComponentData light{ "PointLight#l1gh" };
    s.document.SetPrefab(skyPrefab, "Sky.prefab", PrefabWith("Sky", { clouds, light }));
    const flecs::entity sky = s.document.AddInstance(skyPrefab, float3(0.f));
    const SceneFileData before = s.document.SaveScene();
    GameRuntime runtime;
    runtime.SetShaderFields([](const std::string&, const Guid&) {
        ShaderFieldSpec colour;
        colour.property = "Color";
        colour.kind = FieldKind::Colour;
        colour.defaultValue = Json::Value(Json::arrayValue);
        for (float c : { 1.f, 0.9f, 0.8f })
            colour.defaultValue.append(c);
        ShaderFieldSpec number;
        number.property = "Coverage";
        number.defaultValue = 0.5;
        return std::vector<ShaderFieldSpec>{ colour, number };
    });
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    REQUIRE(api->shaderColour);

    // Unset: the shader's default.
    float rgb[3] = { 0.f, 0.f, 0.f };
    REQUIRE(api->shaderColour(api->engine, sky.id(), "Clouds", "Color", rgb, 0) == 1);
    CHECK(rgb[1] == doctest::Approx(0.9f));
    // Set, read back; below zero is none of that colour.
    float night[3] = { 0.12f, 0.16f, -1.f };
    REQUIRE(api->shaderColour(api->engine, sky.id(), "Clouds", "Color", night, 1) == 1);
    REQUIRE(api->shaderColour(api->engine, sky.id(), "Clouds", "Color", rgb, 0) == 1);
    CHECK(rgb[0] == doctest::Approx(0.12f));
    CHECK(rgb[1] == doctest::Approx(0.16f));
    CHECK(rgb[2] == 0.f);
    // Refused: a number setting, a name the shader hasn't, a component without a shader, not a number.
    CHECK(api->shaderColour(api->engine, sky.id(), "Clouds", "Coverage", night, 1) == 0);
    CHECK(api->shaderColour(api->engine, sky.id(), "Clouds", "Colour", night, 1) == 0);
    CHECK(api->shaderColour(api->engine, sky.id(), "PointLight", "Color", night, 1) == 0);
    float number = 0.f;
    CHECK(api->shaderValue(api->engine, sky.id(), "Clouds", "Color", &number, 1) == 0);
    night[0] = std::nanf("");
    CHECK(api->shaderColour(api->engine, sky.id(), "Clouds", "Color", night, 1) == 0);
    REQUIRE(api->shaderColour(api->engine, sky.id(), "Clouds", "Color", rgb, 0) == 1);
    CHECK(rgb[0] == doctest::Approx(0.12f));

    // Stop: the scene as it was.
    runtime.End();
    CHECK(FormatSceneFile(s.document.SaveScene()) == FormatSceneFile(before));
}

TEST_CASE("Game code: the engine's components read and changed as structs, checked, put back on Stop (engine components E1)")
{
    Scene s;
    const Guid lamp = Guid::Generate();
    ComponentData light{ "PointLight#l1gh" };
    light.fields["intensity"] = 5.0;
    ComponentData collider{ "Collider#c011" };
    ComponentData fog{ "HeightFog#f0g0" };
    s.document.SetPrefab(lamp, "Lamp.prefab", PrefabWith("Lamp", { light, collider, fog }));
    const flecs::entity a = s.document.AddInstance(lamp, float3(0.f));
    const flecs::entity plain = s.document.AddInstance(kSpinner, float3(0.f));
    const SceneFileData before = s.document.SaveScene();
    GameRuntime runtime;
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    PlayInput input;

    // Read: the scene's values, the object it belongs to last; none on an object without one.
    void* copy = api->component(api->engine, a.id(), "engine:PointLight", 1);
    REQUIRE(copy);
    CHECK(FieldIn<float>(copy, "PointLight", "intensity") == doctest::Approx(5.f));
    CHECK(FieldIn<bool>(copy, "PointLight", "enabled"));
    uint64_t object = 0;
    std::memcpy(&object, static_cast<uint8_t*>(copy) + FindEngineComponentType("PointLight")->objectOffset, 8);
    CHECK(object == a.id());
    CHECK(api->component(api->engine, plain.id(), "engine:PointLight", 1) == nullptr);
    CHECK(api->component(api->engine, a.id(), "engine:NoSuchThing", 1) == nullptr);

    // Changed: written back (here at the next frame; in a system, after it), its own copy made.
    FieldIn<float>(copy, "PointLight", "intensity") = 8.f;
    FieldIn<float>(copy, "PointLight", "colour") = 0.25f;   // (red)
    runtime.Tick(1.f / 60.f, input);
    CHECK(a.get<PointLight>().intensity == doctest::Approx(8.f));
    CHECK(a.get<PointLight>().colour.x == doctest::Approx(0.25f));
    CHECK(s.document.Prefab(lamp).get<PointLight>().intensity == doctest::Approx(5.f));   // (the prefab's untouched)
    // Read again next frame: what was written.
    copy = api->component(api->engine, a.id(), "engine:PointLight", 1);
    CHECK(FieldIn<float>(copy, "PointLight", "intensity") == doctest::Approx(8.f));

    // Out of range: clamped as the Inspector does; not a number: ignored.
    FieldIn<float>(copy, "PointLight", "intensity") = -3.f;
    runtime.Tick(1.f / 60.f, input);
    CHECK(a.get<PointLight>().intensity == doctest::Approx(0.f));
    copy = api->component(api->engine, a.id(), "engine:PointLight", 1);
    FieldIn<float>(copy, "PointLight", "intensity") = std::nanf("");
    runtime.Tick(1.f / 60.f, input);
    CHECK(a.get<PointLight>().intensity == doctest::Approx(0.f));

    // A choice as its index (an enum in the struct).
    copy = api->component(api->engine, a.id(), "engine:HeightFog", 1);
    REQUIRE(copy);
    CHECK(FieldIn<int32_t>(copy, "HeightFog", "quality") == 0);   // Global
    FieldIn<int32_t>(copy, "HeightFog", "quality") = 3;           // High
    runtime.Tick(1.f / 60.f, input);
    CHECK(a.get<HeightFog>().quality == HeightFog::Quality::High);

    // Read only while playing: a Collider's shape stays as Play made it.
    copy = api->component(api->engine, a.id(), "engine:Collider", 1);
    REQUIRE(copy);
    const float radius = a.get<Collider>().radius;
    FieldIn<float>(copy, "Collider", "radius") = radius + 1.f;
    runtime.Tick(1.f / 60.f, input);
    CHECK(a.get<Collider>().radius == radius);

    // Finding: the first object with one; its own or the first below it.
    CHECK(api->findWith(api->engine, "engine:PointLight") == a.id());
    CHECK(api->findWith(api->engine, "engine:Water") == 0);
    CHECK(api->inChildren(api->engine, a.id(), "engine:PointLight") == a.id());
    CHECK(api->inChildren(api->engine, plain.id(), "engine:PointLight") == 0);
    CHECK(api->inChildren(api->engine, plain.id(), "Spin") == plain.id());

    // A shader's settings by name: only on components that hold them.
    float value = 1.f;
    CHECK(api->shaderValue(api->engine, a.id(), "PointLight", "Haze", &value, 1) == 0);

    // Stop: the scene as it was.
    runtime.End();
    CHECK(a.get<PointLight>().intensity == doctest::Approx(5.f));
    CHECK(a.get<HeightFog>().quality == HeightFog::Quality::Global);
    CHECK(FormatSceneFile(s.document.SaveScene()) == FormatSceneFile(before));
}

TEST_CASE("Game code: a Particle Emitter's settings changed keep what it's doing (engine components E1)")
{
    Scene s;
    const Guid torch = Guid::Generate();
    ComponentData emitter{ "ParticleEmitter#p4rt" };
    emitter.fields["rate"] = 12.0;
    s.document.SetPrefab(torch, "Torch.prefab", PrefabWith("Torch", { emitter }));
    const flecs::entity a = s.document.AddInstance(torch, float3(0.f));
    GameRuntime runtime;
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    api->particleSet(api->engine, a.id(), 0, 0.f);   // Stop
    api->particleSet(api->engine, a.id(), 2, 5.f);   // a burst waiting
    void* copy = api->component(api->engine, a.id(), "engine:ParticleEmitter", 1);
    REQUIRE(copy);
    FieldIn<float>(copy, "ParticleEmitter", "lifetime") = 3.f;
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(a.get<ParticleEmitter>().lifetime == doctest::Approx(3.f));
    CHECK_FALSE(a.get<ParticleEmitter>().emitting);
    CHECK(a.get<ParticleEmitter>().pendingBurst == 5);
    runtime.End();
}

TEST_CASE("Game code: a system's parameter can be an engine component (the guide's flickering torch)")
{
    Scene s;
    const Guid torch = Guid::Generate();
    ComponentData light{ "PointLight#l1gh" };
    light.fields["intensity"] = 10.0;
    s.document.SetPrefab(torch, "FlickeringTorch.prefab", PrefabWith("Torch", { light, ComponentData{ "Flicker#f11c" } }));
    const flecs::entity a = s.document.AddInstance(torch, float3(0.f));
    const flecs::entity b = s.document.AddInstance(torch, float3(1.f, 0.f, 0.f));
    s.Play(30);
    // FlickerLights changed both lights' Intensity (about 10, give or take 25%).
    for (const flecs::entity e : { a, b })
    {
        const float intensity = e.get<PointLight>().intensity;
        CHECK(intensity != doctest::Approx(10.f));
        CHECK(intensity > 7.4f);
        CHECK(intensity < 12.6f);
    }
    TestCode().runtime.End();
    CHECK(a.get<PointLight>().intensity == doctest::Approx(10.f));
}

TEST_CASE("Game code: an engine component's copy kept between frames follows every change (engine components' cost, 2026-11-08)")
{
    Scene s;
    const Guid lamp = Guid::Generate();
    ComponentData light{ "PointLight#l1gh" };
    light.fields["intensity"] = 5.0;
    s.document.SetPrefab(lamp, "Lamp.prefab", PrefabWith("Lamp", { light }));
    const flecs::entity a = s.document.AddInstance(lamp, float3(0.f));
    const flecs::entity b = s.document.AddInstance(lamp, float3(1.f, 0.f, 0.f));
    GameRuntime runtime;
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    auto intensityOf = [&](flecs::entity e) {
        return FieldIn<float>(api->component(api->engine, e.id(), "engine:PointLight", 0), "PointLight", "intensity");
    };
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(intensityOf(a) == doctest::Approx(5.f));   // (filled, then kept)
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(intensityOf(a) == doctest::Approx(5.f));   // (read from what was kept)

    // Changed by code, clamped: the next frame reads what the light has.
    FieldIn<float>(api->component(api->engine, a.id(), "engine:PointLight", 1), "PointLight", "intensity") = -3.f;
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(a.get<PointLight>().intensity == doctest::Approx(0.f));
    CHECK(intensityOf(a) == doctest::Approx(0.f));
    CHECK(intensityOf(b) == doctest::Approx(5.f));   // (the other instance not changed)

    // Changed outside the code (the Inspector, the prefab): read as changed.
    Json::Value fields(Json::objectValue);
    fields["intensity"] = 7.0;
    FindValueType("PointLight")->set(a, fields, true);
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(intensityOf(a) == doctest::Approx(7.f));

    // Changed again by code, twice in a row.
    for (float v : { 2.f, 4.f })
    {
        FieldIn<float>(api->component(api->engine, a.id(), "engine:PointLight", 1), "PointLight", "intensity") = v;
        runtime.Tick(1.f / 60.f, PlayInput{});
        CHECK(a.get<PointLight>().intensity == doctest::Approx(v));
        CHECK(intensityOf(a) == doctest::Approx(v));
    }
    runtime.End();
    CHECK(a.get<PointLight>().intensity == doctest::Approx(5.f));
}

TEST_CASE("Game code: a system given Transform& moves (for the renderer) only the objects whose Transform it changed")
{
    // the author's terrain scene, 2026-11-09: a system over every object with a Transform marked all of them
    // moved every frame, changed or not (39 ms).
    Scene s;
    const flecs::entity still = s.document.AddInstance(kSpinner, float3(0.f));
    const flecs::entity turning = s.document.AddInstance(kSpinner, float3(2.f, 0.f, 0.f));
    std::string error;
    REQUIRE(s.document.SetOverride(still, "Spin#5p1n", "degreesPerSecond", 0.0, error));
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});   // (Play's first frame: no time passes)
    s.world.UpdateTransforms();
    s.world.TakeMoved();
    runtime.Tick(1.f / 60.f, PlayInput{});
    s.world.UpdateTransforms();
    const std::vector<flecs::entity_t> moved = s.world.TakeMoved();
    CHECK(std::find(moved.begin(), moved.end(), turning.id()) != moved.end());
    CHECK(std::find(moved.begin(), moved.end(), still.id()) == moved.end());
    // And each system's time is there for the Stats panel.
    REQUIRE(runtime.LastTimes().size() == runtime.LastCounts().size());
    bool named = false;
    for (size_t i = 0; i < runtime.LastTimes().size(); ++i)
        named = named || runtime.SystemName(i) == "SpinThings";
    CHECK(named);
    runtime.End();
}

TEST_CASE("Game code: what the engine makes to draw things (grass, terrain and ocean tiles) is invisible to a project's code")
{
    Scene s;
    const flecs::entity mine = s.document.AddInstance(kSpinner, float3(0.f));
    const flecs::entity made = s.document.AddInstance(kSpinner, float3(1.f, 0.f, 0.f));
    made.add<EngineMade>();   // (as a grass clump is)
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    uint32_t spun = 0;
    for (size_t i = 0; i < runtime.LastCounts().size(); ++i)
        if (runtime.SystemName(i) == "SpinThings")
            spun = runtime.LastCounts()[i];
    CHECK(spun == 1);   // (only the scene's)
    const detail::EngineApi* api = runtime.Api();
    CHECK(api->alive(api->engine, mine.id()) == 1);
    CHECK(api->alive(api->engine, made.id()) == 0);
    runtime.End();
}

TEST_CASE("Object fields: a prefab's part pointing at another part of it finds its own copy's; a scene object's at another object")
{
    REQUIRE(TestCode().ok);
    const ValueType* linked = FindValueType("Linked");
    REQUIRE(linked);
    REQUIRE(linked->fields.size() == 3);
    CHECK(linked->fields[0].kind == ValueKind::Object);
    CHECK(std::string(linked->fields[0].choices) == "");          // (any object)
    CHECK(linked->fields[1].kind == ValueKind::Object);
    CHECK(std::string(linked->fields[1].choices) == "Toggle");    // (a ray::Ref<ray::Toggle>: only objects with one)

    SceneWorld world;
    SceneDocument document{ world };
    // A prefab: a root that links to its own part b1b1b1b1, which has a Toggle that's on.
    const Guid pair = Guid::Parse("5e1a0009a1b24c3d8e9f0a1b2c3d4e5f").value();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "a0b0c0d0";
    root.name = "Pair";
    ComponentData link{ "Linked#l1nk" };
    link.fields["target"] = "~/b1b1b1b1";
    link.fields["toggle"] = "~/b1b1b1b1";
    root.components = { link };
    PrefabEntityData part;
    part.id = "b1b1b1b1";
    part.parent = "a0b0c0d0";
    part.name = "Box";
    ComponentData toggle{ "Toggle#t0gg" };
    toggle.fields["on"] = true;
    part.components = { toggle };
    prefab.entities = { root, part };
    document.SetPrefab(pair, "Pair.prefab", prefab);
    const flecs::entity a = document.AddInstance(pair, float3(0.f));
    const flecs::entity b = document.AddInstance(pair, float3(5.f, 0.f, 0.f));
    REQUIRE(a);
    REQUIRE(b);
    const flecs::entity aBox = document.ChildParts(a).at(0);
    const flecs::entity bBox = document.ChildParts(b).at(0);
    CHECK(document.ReferenceTo(a, aBox) == "~/" + SceneDocument::PartKey(aBox));   // (inside its own instance)
    CHECK(document.ReferenceTo(a, bBox) == document.AddressOf(bBox));               // (another instance's: its address)
    CHECK(document.Referenced(a, "~/b1b1b1b1") == aBox);
    CHECK(document.Referenced(b, "~/b1b1b1b1") == bBox);

    // A third, pointing at the first's box by its address (an override in the scene).
    const flecs::entity c = document.AddInstance(pair, float3(10.f, 0.f, 0.f));
    std::string error;
    REQUIRE(document.SetOverride(c, "Linked#l1nk", "target", Json::Value(document.AddressOf(aBox)), error));

    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(document, world, &TestCode().code);
    runtime.Tick(1.f / 60.f, {});
    runtime.Tick(1.f / 60.f, {});
    auto found = [&](flecs::entity e) {
        uint64_t target = 0;
        std::memcpy(&target, ComponentBytes(e, "Linked"), sizeof target);
        return target;
    };
    CHECK(found(a) == aBox.id());
    CHECK(found(b) == bBox.id());
    CHECK(found(c) == aBox.id());
    const uint8_t* bytes = static_cast<const uint8_t*>(ComponentBytes(a, "Linked"));
    CHECK(bytes[17] != 0);   // (targetValid: the system saw it)
    CHECK(bytes[18] != 0);   // (toggleOn: read through the Ref<Toggle>)
    runtime.End();

    // Switched off from code: Object::SetActive.
    REQUIRE(document.SetOverride(b, "Linked#l1nk", "hide", Json::Value(true), error));
    runtime.Begin(document, world, &TestCode().code);
    runtime.Tick(1.f / 60.f, {});
    runtime.Tick(1.f / 60.f, {});
    CHECK_FALSE(SceneDocument::IsActive(bBox));
    CHECK(SceneDocument::IsActive(aBox));
    runtime.End();
    CHECK(SceneDocument::IsActive(bBox));   // (Stop puts it back)
}

TEST_CASE("Time scale: SetScale(0) pauses the game's time from the next frame; its code still runs; Stop puts it back")
{
    REQUIRE(TestCode().ok);
    SceneWorld world;
    SceneDocument document{ world };
    const Guid guid = Guid::Parse("5e1a0009a1b24c3d8e9f0a1b2c3d4e60").value();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "a0b0c0d1";
    root.name = "Pauser";
    ComponentData pauser{ "Pauser#p0us" };
    pauser.fields["pause"] = true;
    root.components = { pauser };
    prefab.entities = { root };
    document.SetPrefab(guid, "Pauser.prefab", prefab);
    const flecs::entity e = document.AddInstance(guid, float3(0.f));
    REQUIRE(e);

    struct Seen
    {
        bool pause;
        float delta, real, scale;
    };
    auto seen = [&] {
        Seen s{};
        std::memcpy(&s, ComponentBytes(e, "Pauser"), sizeof s);
        return s;
    };
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(document, world, &TestCode().code);
    runtime.Tick(0.1f, {});   // (Play's first frame: no time yet; asks for the pause)
    CHECK(seen().scale == doctest::Approx(1.f));
    CHECK(runtime.TimeScale() == doctest::Approx(0.f));
    runtime.Tick(0.1f, {});   // (paused: the game's time stands still, the real time goes on)
    CHECK(seen().delta == doctest::Approx(0.f));
    CHECK(seen().real == doctest::Approx(0.1f));
    CHECK(seen().scale == doctest::Approx(0.f));
    runtime.End();
    CHECK(runtime.TimeScale() == doctest::Approx(1.f));   // (Stop: as made again)
}

TEST_CASE("Create > Recipes' objects: plain Empties in the scene, one undo step, their object fields pointing at each other")
{
    REQUIRE(TestCode().ok);
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    // A root linking to its child Box (switched off, with a Toggle that's on), as a recipe describes them.
    PrefabFileData objects;
    PrefabEntityData root;
    root.id = "a0b0c0d0";
    root.name = "Pair";
    ComponentData link{ "Linked#0001" };
    link.fields["target"] = "~/b1b1b1b1";
    link.fields["toggle"] = "~/b1b1b1b1";
    root.components = { link };
    PrefabEntityData box;
    box.id = "b1b1b1b1";
    box.parent = "a0b0c0d0";
    box.name = "Box";
    box.active = false;
    box.position = float3(0.f, 2.f, 0.f);
    ComponentData toggle{ "Toggle#0002" };
    toggle.fields["on"] = true;
    box.components = { toggle };
    PrefabEntityData beside;   // (at the top, beside the root: the third-person player's camera)
    beside.id = "c2c2c2c2";
    beside.name = "Player Camera";
    beside.components = { ComponentData{ "Camera#0003" } };
    objects.entities = { root, box, beside };

    SceneDocument::Placement at;
    at.position = float3(5.f, 0.f, 0.f);
    auto command = std::make_unique<CreateObjectsCommand>(BuiltinPrefabGuid(kGroupPrefab), objects, "Pair", "", at);
    const CreateObjectsCommand* created = command.get();
    REQUIRE(history.Execute(std::move(command), scene));
    CHECK(history.UndoCount() == 1);
    const std::string id = created->PlacedId();
    const flecs::entity made = document.Find(id);
    REQUIRE(made);
    CHECK(SceneDocument::NameOf(made) == "Pair");
    CHECK(made.get<InstanceInfo>().prefab == BuiltinPrefabGuid(kGroupPrefab));   // (an Empty, no prefab file)
    CHECK(document.GetPlacement(made).position.x == 5.f);
    CHECK(scene.Selection() == std::vector<std::string>{ id });
    flecs::entity child, camera;
    world.World().each([&](flecs::entity e, const Name& name) {
        if (name.value == "Box")
            child = e;
        if (name.value == "Player Camera")
            camera = e;
    });
    REQUIRE(child);
    REQUIRE(camera);
    CHECK(SceneWorld::ParentOf(child) == made);
    CHECK_FALSE(SceneWorld::ParentOf(camera));
    CHECK_FALSE(SceneDocument::IsActive(child));
    CHECK(document.GetPlacement(child).position.y == 2.f);

    // Playing, the root's fields find the Box.
    auto target = [&](flecs::entity e) {
        uint64_t found = 0;
        std::memcpy(&found, ComponentBytes(e, "Linked"), sizeof found);
        return found;
    };
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(document, world, &TestCode().code);
    runtime.Tick(1.f / 60.f, {});
    runtime.Tick(1.f / 60.f, {});
    CHECK(target(document.Find(id)) == child.id());
    runtime.End();

    // One undo takes all three away; redo brings them back, the same IDs, linked again.
    const std::string childId = document.AddressOf(child);
    REQUIRE(history.Undo(scene));
    CHECK_FALSE(document.Find(id));
    CHECK_FALSE(document.Find(childId));
    REQUIRE(history.Redo(scene));
    REQUIRE(document.Find(id));
    REQUIRE(document.Find(childId));
    CHECK_FALSE(SceneDocument::IsActive(document.Find(childId)));
    runtime.Begin(document, world, &TestCode().code);
    runtime.Tick(1.f / 60.f, {});
    runtime.Tick(1.f / 60.f, {});
    CHECK(target(document.Find(id)) == document.Find(childId).id());
    runtime.End();
}

TEST_CASE("Game code's cost: a system over many objects, Get, transforms and finding, measured (gameplay profiling, 2026-11-21)")
{
    // Not a pass or fail on time (machines differ): the numbers are printed, for the guide's "What things cost".
    using Clock = std::chrono::steady_clock;
    auto ns = [](Clock::duration d, size_t n) { return std::chrono::duration<double, std::nano>(d).count() / double(n); };
    Scene s;
    constexpr int kObjects = 20000;
    std::vector<flecs::entity> objects;
    objects.reserve(kObjects);
    for (int i = 0; i < kObjects; ++i)
        objects.push_back(s.document.AddInstance(kSpinner, float3(float(i % 200), 0.f, float(i / 200))));
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    // A system over every one (Transform& and a component: SpinThings turns each).
    const auto t0 = Clock::now();
    constexpr int kFrames = 20;
    for (int f = 0; f < kFrames; ++f)
        runtime.Tick(1.f / 60.f, PlayInput{});
    const double tick = ns(Clock::now() - t0, size_t(kFrames) * kObjects);
    double systemNs = 0.0;
    for (size_t i = 0; i < runtime.LastTimes().size(); ++i)
        if (runtime.SystemName(i) == "SpinThings")
            systemNs = runtime.LastTimes()[i] * 1e6 / kObjects;   // (ms)
    const detail::EngineApi* api = runtime.Api();

    // Get<T> (a project component), read and to change; an engine component (a copy); Valid; transforms.
    double sum = 0.0;
    auto each = [&](auto&& call) {
        const auto start = Clock::now();
        for (const flecs::entity& e : objects)
            call(e.id());
        return ns(Clock::now() - start, objects.size());
    };
    const double valid = each([&](uint64_t id) { sum += api->alive(api->engine, id); });
    const double getRead = each([&](uint64_t id) { sum += api->component(api->engine, id, "Spin", 0) != nullptr; });
    const double getWrite = each([&](uint64_t id) { sum += api->component(api->engine, id, "Spin", 1) != nullptr; });
    const double getTransform = each([&](uint64_t id) {
        Transform t;
        api->getTransform(api->engine, id, &t);
        sum += t.position.x;
    });
    const double setTransform = each([&](uint64_t id) {
        Transform t;
        api->getTransform(api->engine, id, &t);
        t.position.y += 0.001f;
        api->setTransform(api->engine, id, &t);
    });
    const double world = each([&](uint64_t id) {
        float xyz[3];
        api->worldPosition(api->engine, id, xyz);
        sum += xyz[0];
    });
    // Find by name: every object looked through.
    const auto f0 = Clock::now();
    for (int i = 0; i < 10; ++i)
        sum += double(api->find(api->engine, "No Such Object") != 0);
    const double find = std::chrono::duration<double, std::micro>(Clock::now() - f0).count() / 10.0;
    // The picture (ray::Picture) and debug drawing (ray::Debug): the camera found once a frame, then each call.
    objects[0].set<GameCamera>(GameCamera{});
    runtime.SetPictureSize(1920.f, 1080.f);
    runtime.SetDebugDrawing(true);
    runtime.Tick(1.f / 60.f, PlayInput{});
    const float pixel[2] = { 700.f, 400.f };
    float rayFrom[3], rayWay[3];
    const auto c0 = Clock::now();
    sum += api->screenRay(api->engine, pixel, rayFrom, rayWay);   // (the frame's first: finds the camera)
    const double firstRay = std::chrono::duration<double, std::micro>(Clock::now() - c0).count();
    const double rayNs = each([&](uint64_t) { sum += api->screenRay(api->engine, pixel, rayFrom, rayWay); });
    const float ahead[3] = { 3.f, 1.f, 20.f };
    float back[2];
    const double toPixelNs = each([&](uint64_t) { sum += api->worldToScreen(api->engine, ahead, back); });
    const float lineA[3] = { 0.f, 0.f, 0.f }, lineB[3] = { 1.f, 1.f, 1.f }, white[3] = { 1.f, 1.f, 1.f };
    const double lineNs = each([&](uint64_t) { api->debugLine(api->engine, lineA, lineB, white, 0.f); });
    runtime.SetDebugDrawing(false);
    const double lineOffNs = each([&](uint64_t) { api->debugLine(api->engine, lineA, lineB, white, 0.f); });
    // Saving (ray::Save): the whole scene read as a save holds it.
    runtime.SetSceneIdNow([] { return kForest; });
    const auto s0 = Clock::now();
    const Json::Value saved = runtime.SaveState();
    runtime.SetSceneIdNow({});
    MESSAGE("SaveState: " << std::chrono::duration<double, std::milli>(Clock::now() - s0).count() << " ms for " << objects.size()
                          << " objects (" << saved["scenes"].size() << " scene)");
    MESSAGE("Picture::RayAt: " << firstRay << " us the frame's first (finding the camera), then " << rayNs << " ns; FromWorld: " << toPixelNs
                               << " ns; Debug::Line: " << lineNs << " ns kept (the editor), " << lineOffNs << " ns off (a game build)");
    const auto e0 = Clock::now();
    runtime.End();   // (Stop: every changed object put back)
    const double stop = std::chrono::duration<double, std::milli>(Clock::now() - e0).count();
    MESSAGE(kObjects << " objects. A frame of play per object (moved ones' transforms included): " << tick << " ns, of it the system (Transform& and a component) " << systemNs << " ns; Get (read): " << getRead
                     << " ns, Get (to change): " << getWrite << " ns; Valid: " << valid << " ns; GetTransform: " << getTransform
                     << " ns; GetTransform+SetTransform: " << setTransform << " ns; WorldPosition: " << world
                     << " ns; Find (not there, every object): " << find << " us; Stop, all of them moved: " << stop << " ms. (" << sum << ")");
    CHECK(tick > 0.0);
}

TEST_CASE("Game code: components added and taken off while playing (Object::Add, Remove), and Stop putting them back")
{
    Scene s;
    const flecs::entity spinner = s.document.AddInstance(kSpinner, float3(0.f));
    const flecs::entity counted = s.document.AddInstance(kCounter, float3(2.f, 0.f, 0.f));
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    const detail::EngineApi* api = runtime.Api();
    const ProjectComponent* counter = FindProjectComponent("Counter");
    const ProjectComponent* marked = FindProjectComponent("Marked");
    REQUIRE(counter);
    REQUIRE(marked);

    // Given a Counter and a Marked, the spinner is counted too (CountFrames asks for both).
    std::vector<uint8_t> counterBytes = counter->defaults;
    std::vector<uint8_t> markedBytes = marked->defaults;
    CHECK(api->addComponent(api->engine, spinner.id(), "Counter", counterBytes.data(), uint32_t(counterBytes.size())) == 1);
    CHECK(api->addComponent(api->engine, spinner.id(), "Marked", markedBytes.data(), uint32_t(markedBytes.size())) == 1);
    CHECK(api->addComponent(api->engine, spinner.id(), "Marked", markedBytes.data(), 99) == 0);   // (not its size)
    CHECK(api->addComponent(api->engine, spinner.id(), "engine:PointLight", markedBytes.data(), 1) == 0);   // (the engine's)
    runtime.Tick(1.f / 60.f, PlayInput{});
    runtime.Tick(1.f / 60.f, PlayInput{});
    const void* spun = api->component(api->engine, spinner.id(), "Counter", 0);
    REQUIRE(spun);
    CHECK(*static_cast<const int*>(spun) >= 1);

    // The counted object's Marked comes from its prefab: taken off, it stops being counted.
    const int before = *static_cast<const int*>(api->component(api->engine, counted.id(), "Counter", 0));
    CHECK(api->removeComponent(api->engine, counted.id(), "Marked") == 1);
    CHECK(api->removeComponent(api->engine, counted.id(), "Marked") == 0);   // (it has none now)
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(api->component(api->engine, counted.id(), "Marked", 0) == nullptr);
    const int after = *static_cast<const int*>(api->component(api->engine, counted.id(), "Counter", 0));
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(*static_cast<const int*>(api->component(api->engine, counted.id(), "Counter", 0)) == after);
    CHECK(after <= before + 1);

    // Stop: each as the scene has it.
    runtime.End();
    flecs::world_t* w = s.world.World().c_ptr();
    CHECK_FALSE(ecs_has_id(w, spinner.id(), ProjectComponentId(w, "Counter")));
    CHECK_FALSE(ecs_has_id(w, spinner.id(), ProjectComponentId(w, "Marked")));
    CHECK(ecs_has_id(w, counted.id(), ProjectComponentId(w, "Marked")));
    CHECK_FALSE(ecs_has_pair(w, counted.id(), ProjectRemovedTag(w), ProjectComponentId(w, "Marked")));
}

TEST_CASE("Game code: world transforms (Object::GetWorldTransform, SetWorldTransform) under a turned, scaled parent")
{
    Scene s;
    const flecs::entity parent = s.document.AddInstance(kSpinner, float3(10.f, 0.f, 0.f));
    const flecs::entity child = s.document.AddInstance(kCounter, float3(0.f));
    REQUIRE(s.document.SetParent(child, s.document.AddressOf(parent), false));
    Transform parentPlace = parent.get<Transform>();
    parentPlace.rotation = RotationFromEulerDegrees(float3(0.f, 90.f, 0.f));
    parentPlace.scale = float3(2.f);
    s.world.SetTransform(parent, parentPlace);
    std::string unused;
    REQUIRE(s.document.SetOverride(parent, "Spin#5p1n", "degreesPerSecond", 0.0, unused));
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    const detail::EngineApi* api = runtime.Api();

    // Put somewhere in the world: read back the same, whatever the parent does to it.
    Transform wanted;
    wanted.position = float3(3.f, 4.f, -5.f);
    wanted.rotation = RotationFromEulerDegrees(float3(0.f, 30.f, 0.f));
    wanted.scale = float3(1.f);
    api->setWorldTransform(api->engine, child.id(), &wanted);
    Transform got;
    REQUIRE(api->getWorldTransform(api->engine, child.id(), &got) == 1);
    CHECK(length(got.position - wanted.position) < 1e-3f);
    CHECK(std::fabs(std::fabs(dot(float4(got.rotation.w, got.rotation.x, got.rotation.y, got.rotation.z),
        float4(wanted.rotation.w, wanted.rotation.x, wanted.rotation.y, wanted.rotation.z))) - 1.f) < 1e-4f);
    CHECK(length(got.scale - float3(1.f)) < 1e-3f);
    // Its own Transform is under the parent's: half the size, turned back.
    CHECK(child.get<Transform>().scale.x == doctest::Approx(0.5f));
    float xyz[3];
    REQUIRE(api->worldPosition(api->engine, child.id(), xyz) == 1);
    CHECK(xyz[0] == doctest::Approx(3.f));
    runtime.End();
}

TEST_CASE("Game code: physics queries' filters (OnlyWith, SkipWith, Ignore) by the project's components (gameplay G7)")
{
    Scene s;
    const Guid boxGuid = Guid::Generate(), markedGuid = Guid::Generate();
    s.document.SetPrefab(boxGuid, "Box.prefab", PrefabWith("Box", { ComponentData{ "Collider#c011" } }));
    s.document.SetPrefab(markedGuid, "MarkedBox.prefab", PrefabWith("MarkedBox", { ComponentData{ "Collider#c012" }, ComponentData{ "Marked#3a4c" } }));
    const flecs::entity plain = s.document.AddInstance(boxGuid, float3(1.f, 0.f, 0.f));
    const flecs::entity marked = s.document.AddInstance(markedGuid, float3(-1.f, 0.f, 0.f));
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    const detail::EngineApi* api = runtime.Api();
    const float center[3] = { 0.f, 0.f, 0.f };
    const float radius[1] = { 3.f };
    auto overlap = [&](const detail::QueryFilterData& filter) {
        uint64_t ids[8];
        const uint32_t n = api->overlap(api->engine, 0, center, radius, nullptr, &filter, ids, 8);
        return std::vector<uint64_t>(ids, ids + std::min<uint32_t>(n, 8));
    };
    auto has = [](const std::vector<uint64_t>& list, flecs::entity e) { return std::find(list.begin(), list.end(), e.id()) != list.end(); };
    std::vector<uint64_t> found = overlap(detail::QueryFilterData{ 0, nullptr, nullptr, 0 });
    CHECK(has(found, plain));
    CHECK(has(found, marked));
    found = overlap(detail::QueryFilterData{ 0, "Marked", nullptr, 0 });
    CHECK_FALSE(has(found, plain));
    CHECK(has(found, marked));
    found = overlap(detail::QueryFilterData{ 0, nullptr, "Marked", 0 });
    CHECK(has(found, plain));
    CHECK_FALSE(has(found, marked));
    found = overlap(detail::QueryFilterData{ plain.id(), nullptr, nullptr, 0 });
    CHECK_FALSE(has(found, plain));
    CHECK(has(found, marked));
    // A ray through both from the side, the plain one passed over: the marked one.
    const float from[3] = { 5.f, 0.f, 0.f }, way[3] = { -1.f, 0.f, 0.f };
    detail::RayHitData hit{};
    const detail::QueryFilterData skipPlain{ plain.id(), nullptr, nullptr, 0 };
    REQUIRE(api->raycastFiltered(api->engine, from, way, 20.f, &skipPlain, &hit) == 1);
    CHECK(hit.object == marked.id());
    runtime.End();
}

TEST_CASE("Game code: the picture (ray::Picture): a ray through a pixel, a point to a pixel, as the camera is now")
{
    // The view's maths alone: the centre pixel looks along the camera's forward, and what a pixel's ray passes
    // through lands back on that pixel.
    GameView view = ViewFrom(affine3::identity(), 60.f);
    const float2 picture(1600.f, 900.f);
    float3 from, way;
    REQUIRE(ScreenRayOf(view, picture, float2(800.f, 450.f), from, way));
    CHECK(length(way - float3(0.f, 0.f, 1.f)) < 1e-4f);
    REQUIRE(ScreenRayOf(view, picture, float2(1200.f, 100.f), from, way));
    float2 back;
    REQUIRE(PixelOf(view, picture, from + way * 7.f, back));
    CHECK(back.x == doctest::Approx(1200.f).epsilon(1e-3));
    CHECK(back.y == doctest::Approx(100.f).epsilon(1e-3));
    CHECK(way.y > 0.f);   // (the top of the picture: up)
    CHECK_FALSE(PixelOf(view, picture, float3(0.f, 0.f, -5.f), back));   // behind
    CHECK_FALSE(ScreenRayOf(view, float2(0.f), float2(0.f), from, way));   // no picture yet

    // Through the runtime: the switched-on Camera, moved this frame by code, is where the ray starts.
    Scene s;
    const flecs::entity camera = s.document.AddInstance(kCounter, float3(0.f, 2.f, 0.f));
    camera.set<GameCamera>(GameCamera{});
    s.world.UpdateTransforms();
    GameRuntime& runtime = TestCode().runtime;
    runtime.SetPictureSize(1600.f, 900.f);
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    const detail::EngineApi* api = runtime.Api();
    CHECK(api->frame->pictureWidth == doctest::Approx(1600.f));
    const float centre[2] = { 800.f, 450.f };
    float f[3], d[3];
    REQUIRE(api->screenRay(api->engine, centre, f, d) == 1);
    CHECK(f[1] == doctest::Approx(2.f));
    CHECK(d[2] == doctest::Approx(1.f));
    Transform moved = camera.get<Transform>();
    moved.position = float3(5.f, 2.f, 0.f);
    api->setWorldTransform(api->engine, camera.id(), &moved);
    REQUIRE(api->screenRay(api->engine, centre, f, d) == 1);
    CHECK(f[0] == doctest::Approx(5.f));   // (not where it was when the frame began)
    const float ahead[3] = { 5.f, 2.f, 10.f };
    float pixel[2];
    REQUIRE(api->worldToScreen(api->engine, ahead, pixel) == 1);
    CHECK(pixel[0] == doctest::Approx(800.f));
    CHECK(pixel[1] == doctest::Approx(450.f));
    const float behind[3] = { 5.f, 2.f, -10.f };
    CHECK(api->worldToScreen(api->engine, behind, pixel) == 0);
    // Bars above and below (an Aspect Ratio) crop the view: the picture's top is less far up.
    runtime.SetPictureSize(1600.f, 450.f, 0.5f);
    const float top[2] = { 800.f, 0.f };
    REQUIRE(api->screenRay(api->engine, top, f, d) == 1);
    CHECK(d[1] / d[2] == doctest::Approx(0.5f * std::tan(30.f * 3.14159265f / 180.f)).epsilon(1e-3));
    runtime.End();

    // No camera: no ray.
    camera.remove<GameCamera>();
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(runtime.Api()->screenRay(runtime.Api()->engine, centre, f, d) == 0);
    runtime.End();
}

TEST_CASE("Game code: debug drawing (ray::Debug) is kept for its seconds, only where it's switched on")
{
    Scene s;
    s.document.AddInstance(kCounter, float3(0.f));
    GameRuntime& runtime = TestCode().runtime;
    runtime.Begin(s.document, s.world, &TestCode().code);
    const detail::EngineApi* api = runtime.Api();
    const float a[3] = { 0.f, 0.f, 0.f }, b[3] = { 1.f, 0.f, 0.f }, red[3] = { 1.f, 0.f, 0.f };

    // Off (a game build): nothing kept.
    runtime.Tick(1.f / 60.f, PlayInput{});
    api->debugLine(api->engine, a, b, red, 5.f);
    CHECK(runtime.DebugLines().empty());

    runtime.SetDebugDrawing(true);
    api->debugLine(api->engine, a, b, red, 0.f);   // this frame only
    api->debugLine(api->engine, a, b, red, 0.5f);  // half a second
    api->debugText(api->engine, a, "Chasing", red, 0.f);
    REQUIRE(runtime.DebugLines().size() == 2);
    CHECK(runtime.DebugLines()[0].colour.x == doctest::Approx(1.f));
    REQUIRE(runtime.DebugTexts().size() == 1);
    CHECK(runtime.DebugTexts()[0].text == "Chasing");
    runtime.Tick(1.f / 60.f, PlayInput{});   // (the next frame: this frame's are gone, before its systems draw again)
    CHECK(runtime.DebugLines().size() == 1);
    CHECK(runtime.DebugTexts().empty());
    for (int i = 0; i < 40; ++i)
        runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(runtime.DebugLines().empty());
    // Stop clears them.
    api->debugLine(api->engine, a, b, red, 100.f);
    runtime.End();
    CHECK(runtime.DebugLines().empty());
    runtime.SetDebugDrawing(false);
}

TEST_CASE("The Inspector while playing: fields and placements change the running game only, and Stop puts them back")
{
    // (2026-11-25: "Editing Inspector values, and moving objects in the scene while playing"; "play-time
    // edits should revert on stop".)
    Scene s;
    const flecs::entity a = s.document.AddInstance(kSpinner, float3(0.f));
    const flecs::entity b = s.document.AddInstance(kSpinner, float3(2.f, 0.f, 0.f));
    const SceneFileData before = s.document.SaveScene();
    GameRuntime& runtime = TestCode().runtime;

    // Not playing: nothing to change.
    CHECK_FALSE(runtime.EditField(a, "Spin", "degreesPerSecond", 90.0));

    s.Play(60);   // one second at the prefab's 45 degrees a second
    CHECK(GameRuntime::CanEditField("Spin", "degreesPerSecond"));
    CHECK_FALSE(GameRuntime::CanEditField("Spin", "noSuchField"));
    CHECK_FALSE(GameRuntime::CanEditField("StaticMesh", "mesh"));   // (the scene's: not while playing)
    Json::Value shown;
    REQUIRE(runtime.LiveField(a, "Spin", "degreesPerSecond", shown));
    CHECK(shown.asFloat() == 45.f);

    // A faster spin on one: the other and the prefab keep theirs.
    REQUIRE(runtime.EditField(a, "Spin", "degreesPerSecond", 90.0));
    REQUIRE(runtime.LiveField(a, "Spin", "degreesPerSecond", shown));
    CHECK(shown.asFloat() == 90.f);
    REQUIRE(runtime.LiveField(b, "Spin", "degreesPerSecond", shown));
    CHECK(shown.asFloat() == 45.f);
    PlayInput input;
    for (int i = 0; i < 60; ++i)
        runtime.Tick(1.f / 60.f, input);
    CHECK(YawDegrees(a.get<Transform>()) == doctest::Approx(135.f).epsilon(0.001));
    CHECK(YawDegrees(b.get<Transform>()) == doctest::Approx(90.f).epsilon(0.001));

    // Moved while it spins: where it's put, turning on from the rotation it had.
    SceneDocument::Placement placement = runtime.LivePlacement(b);
    CHECK(placement.position.x == 2.f);
    CHECK(placement.rotationDegrees.y == doctest::Approx(90.f).epsilon(0.001));
    placement.position = float3(5.f, 1.f, 0.f);
    runtime.EditPlacement(b, placement);
    CHECK(b.get<Transform>().position.x == 5.f);
    CHECK(YawDegrees(b.get<Transform>()) == doctest::Approx(90.f).epsilon(0.001));
    // Turned: the angles typed are the angles shown, until the game turns it again.
    placement.rotationDegrees = float3(0.f, 370.f, 0.f);
    runtime.EditPlacement(b, placement);
    CHECK(runtime.LivePlacement(b).rotationDegrees.y == 370.f);
    runtime.Tick(1.f / 60.f, input);
    CHECK(runtime.LivePlacement(b).rotationDegrees.y == doctest::Approx(370.75f).epsilon(0.0001));
    CHECK(runtime.LivePlacement(b).position.x == 5.f);

    runtime.End();
    CHECK(b.get<Transform>().position.x == 2.f);
    CHECK(YawDegrees(b.get<Transform>()) == doctest::Approx(0.f));
    CHECK_FALSE(FindValueType("Spin")->owns(a));
    CHECK(FormatSceneFile(s.document.SaveScene()) == FormatSceneFile(before));
}

TEST_CASE("The Inspector while playing: an engine component's fields, where the game's code could change them")
{
    Scene s;
    const Guid lamp = Guid::Generate();
    ComponentData light{ "PointLight#l1gh" };
    light.fields["intensity"] = 5.0;
    ComponentData collider{ "Collider#c011" };
    s.document.SetPrefab(lamp, "Lamp.prefab", PrefabWith("Lamp", { light, collider }));
    const flecs::entity a = s.document.AddInstance(lamp, float3(0.f));
    const flecs::entity b = s.document.AddInstance(lamp, float3(3.f, 0.f, 0.f));
    const SceneFileData before = s.document.SaveScene();
    GameRuntime runtime;
    runtime.Begin(s.document, s.world, nullptr);
    PlayInput input;
    runtime.Tick(1.f / 60.f, input);

    CHECK(GameRuntime::CanEditField("PointLight", "intensity"));
    CHECK_FALSE(GameRuntime::CanEditField("Collider", "radius"));   // (the shape physics made when Play started)
    Json::Value shown;
    REQUIRE(runtime.LiveField(a, "PointLight", "intensity", shown));
    CHECK(shown.asFloat() == 5.f);
    REQUIRE(runtime.EditField(a, "PointLight", "intensity", 8.0));
    CHECK(a.get<PointLight>().intensity == doctest::Approx(8.f));
    REQUIRE(runtime.LiveField(a, "PointLight", "intensity", shown));
    CHECK(shown.asFloat() == 8.f);
    CHECK(b.get<PointLight>().intensity == doctest::Approx(5.f));                       // (the other instance's)
    CHECK(s.document.Prefab(lamp).get<PointLight>().intensity == doctest::Approx(5.f));   // (and the prefab's untouched)
    CHECK_FALSE(runtime.EditField(a, "Collider", "radius", 4.0));
    CHECK_FALSE(runtime.EditField(a, "HeightFog", "density", 1.0));   // (it has none)
    runtime.Tick(1.f / 60.f, input);
    CHECK(a.get<PointLight>().intensity == doctest::Approx(8.f));

    runtime.End();
    CHECK(a.get<PointLight>().intensity == doctest::Approx(5.f));
    CHECK(FormatSceneFile(s.document.SaveScene()) == FormatSceneFile(before));
}

TEST_CASE("Code build: Visual Studio's generator from its version and year; a packaged editor's engine folder")
{
    CHECK(CodeBuild::VisualStudioGenerator("17.14.36310.24", "2022") == "Visual Studio 17 2022");
    CHECK(CodeBuild::VisualStudioGenerator("18.0.11012.119", "2026") == "Visual Studio 18 2026");
    CHECK(CodeBuild::VisualStudioGenerator("", "2022").empty());
    CHECK(CodeBuild::VisualStudioGenerator("17.14", "").empty());
    CHECK(CodeBuild::VisualStudioGenerator("x.1", "2022").empty());

    const std::filesystem::path exeDir = std::filesystem::temp_directory_path() / ("ray-code-package-" + Guid::Generate().ToString());
    CHECK(CodeBuild::PackagedEngineFolder(exeDir).empty());
    auto touch = [](const std::filesystem::path& path) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << "x";
    };
    touch(exeDir / "source" / "cmake" / "ProjectCode.cmake");
    CHECK(CodeBuild::PackagedEngineFolder(exeDir).empty());   // (no headers yet)
    touch(exeDir / "source" / "include" / "rayengine" / "RayEngine.h");
    CHECK(CodeBuild::PackagedEngineFolder(exeDir) == exeDir / "source");
    std::error_code ec;
    std::filesystem::remove_all(exeDir, ec);
}

TEST_CASE("Project code: a build set up for another engine folder is set up again")
{
    // (The engine's folder renamed, rayengine to rayengine-dev: the project's code build kept including the old folder's
    // ProjectCode.cmake; 2026-12-13.)
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "RayEngineCodeBuildCache";
    std::filesystem::remove_all(root);
    const std::filesystem::path build = root / "build", engine = root / "engine", moved = root / "engine-moved";
    std::filesystem::create_directories(build);
    std::filesystem::create_directories(engine);
    std::filesystem::create_directories(moved);
    CHECK_FALSE(CodeBuild::CacheMatchesEngine(build, engine));   // (no cache yet)
    {
        std::ofstream cache(build / "CMakeCache.txt");
        cache << "# This is the CMakeCache file.\nCMAKE_BUILD_TYPE:STRING=Release\nRAY_ENGINE_DIR:UNINITIALIZED="
              << engine.generic_string() << "\n";
    }
    CHECK(CodeBuild::CacheMatchesEngine(build, engine));
    CHECK_FALSE(CodeBuild::CacheMatchesEngine(build, moved));
    std::filesystem::remove_all(root);
}

TEST_CASE("Game code: ray::BlendShapes sets and reads a face's shapes, by the names its mesh has")
{
    Scene s;
    const Guid head = Guid::Generate(), mesh = Guid::Generate();
    ComponentData face{ "BlendShapes#face" };
    face.fields["shape.Smile"] = 0.25f;
    ComponentData model{ "StaticMesh#mesh" };
    model.fields["mesh"] = mesh.ToString();
    s.document.SetPrefab(head, "Head.prefab", PrefabWith("Head", { face, model }));
    const flecs::entity a = s.document.AddInstance(head, float3(0.f));
    const flecs::entity plain = s.document.AddInstance(kSpinner, float3(0.f));
    GameRuntime runtime;
    runtime.SetShaderFields([&](const std::string& type, const Guid& asked) {
        std::vector<ShaderFieldSpec> specs;
        if (type == "BlendShapes" && asked == mesh)
            for (const char* name : { "Jaw_Open", "Smile", "Eye_Blink_L" })
            {
                specs.emplace_back();
                specs.back().property = name;
            }
        return specs;
    });
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    const char* names[3] = { "jawOpen", "Smile", "Eye_Blink_L" };   // (one written another way)
    float weights[3] = { 0.5f, 9.f, 0.f };
    CHECK(api->blendShapes(api->engine, a.id(), names, weights, 3, 1) == 1);
    REQUIRE(a.try_get<BlendShapes>());
    CHECK(a.get<BlendShapes>().weights.at("Jaw_Open") == 0.5f);
    CHECK(a.get<BlendShapes>().weights.at("Smile") == 2.f);   // (kept within -1 and 2)
    float read[3] = { -1.f, -1.f, -1.f };
    CHECK(api->blendShapes(api->engine, a.id(), names, read, 3, 0) == 1);
    CHECK(read[0] == 0.5f);
    CHECK(read[1] == 2.f);
    CHECK(read[2] == 0.f);
    const char* wrong[2] = { "Frown", "Smile" };
    float two[2] = { 1.f, 0.75f };
    CHECK(api->blendShapes(api->engine, a.id(), wrong, two, 2, 1) == 0);   // (the other is still set)
    CHECK(a.get<BlendShapes>().weights.at("Smile") == 0.75f);
    CHECK(a.get<BlendShapes>().weights.count("Frown") == 0);
    CHECK(api->blendShapes(api->engine, plain.id(), names, weights, 1, 1) == 0);
    runtime.End();
    CHECK(a.get<BlendShapes>().weights.size() == 1);   // (Stop puts the Inspector's back)
    CHECK(a.get<BlendShapes>().weights.at("Smile") == 0.25f);
}

TEST_CASE("Game code: ray::ComputePass asks the program for a pass's resources, restarts it, and sets its settings (decision 0024, Phase 3)")
{
    Scene s;
    const Guid pool = Guid::Generate();
    ComponentData compute{ "ComputePass#c0mp" };
    s.document.SetPrefab(pool, "Pool.prefab", PrefabWith("Pool", { compute }));
    const flecs::entity a = s.document.AddInstance(pool, float3(0.f));
    const flecs::entity plain = s.document.AddInstance(kSpinner, float3(0.f));
    GameRuntime runtime;
    int restarts = 0;
    const uint16_t halves[4] = { 0x3C00, 0xC000, 0x3800, 0x0000 };   // 1, -2, 0.5, 0
    runtime.SetComputeHooks({ [&](flecs::entity entity, const char* resource, detail::ComputeReadData& out, std::string& error) {
                                 CHECK(entity == a);
                                 if (std::string(resource) == "Late")
                                     return false;
                                 if (std::string(resource) != "Height")
                                 {
                                     error = "no such thing";
                                     return false;
                                 }
                                 out = { halves, 2, 1, 2, detail::kComputeHalf };
                                 return true;
                             },
        [&](flecs::entity entity) { restarts += entity == a ? 1 : 100; },
        [&](flecs::entity entity, const char* buffer, const void* data, uint32_t count, uint32_t elementBytes, std::string& error) {
            CHECK(entity == a);
            if (std::string(buffer) != "Rays")
            {
                error = "no such buffer";
                return false;
            }
            CHECK(data == halves);
            return count == 1 && elementBytes == 8;
        } });
    runtime.Begin(s.document, s.world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    detail::ComputeReadData data;
    CHECK(api->computeRead(api->engine, a.id(), "Height", &data) == 1);
    CHECK(data.width == 2);
    CHECK(data.channels == 2);
    CHECK(data.data == halves);
    CHECK(api->computeRead(api->engine, a.id(), "Late", &data) == 0);
    CHECK(data.data == nullptr);
    CHECK(api->computeRead(api->engine, a.id(), "Nothing", &data) == 0);
    CHECK(api->computeRead(api->engine, plain.id(), "Height", &data) == 0);   // (no Compute Pass)
    api->computeRestart(api->engine, a.id());
    CHECK(restarts == 1);
    CHECK(api->computeWrite(api->engine, a.id(), "Rays", halves, 1, 8) == 1);
    CHECK(api->computeWrite(api->engine, a.id(), "Nothing", halves, 1, 8) == 0);
    CHECK(api->computeWrite(api->engine, plain.id(), "Rays", halves, 1, 8) == 0);
    // An object as a shader names it, and back; none for one that's gone.
    const uint32_t named = api->shaderId(api->engine, a.id());
    CHECK(named != 0);
    CHECK(named != api->shaderId(api->engine, plain.id()));
    CHECK(api->objectOfShaderId(api->engine, named) == a.id());
    CHECK(api->shaderId(api->engine, 0) == 0);
    CHECK(api->objectOfShaderId(api->engine, 0) == 0);
    CHECK(api->objectOfShaderId(api->engine, 0x7FFFFFF0u) == 0);
    float poke = 0.25f;
    CHECK(api->shaderValue(api->engine, a.id(), "ComputePass", "Poke", &poke, 1) == 1);
    poke = 0.f;
    CHECK(api->shaderValue(api->engine, a.id(), "ComputePass", "Poke", &poke, 0) == 1);
    CHECK(poke == doctest::Approx(0.25f));
    runtime.End();
}

TEST_CASE("Project code: the guide's ripples recipe: a walker pokes the water where it moves, and something floats on what comes back")
{
    Scene s;
    const Guid pool = Guid::Generate(), walker = Guid::Generate(), boat = Guid::Generate();
    s.document.SetPrefab(walker, "Walker.prefab", PrefabWith("Walker", {}));
    const flecs::entity w = s.document.AddInstance(walker, float3(4.f, 0.f, 1.f));
    s.document.SetPrefab(pool, "Pool.prefab", PrefabWith("Pool", { ComponentData{ "ComputePass#c0mp" }, ComponentData{ "RippleWalker#w41k" } }));
    const flecs::entity p = s.document.AddInstance(pool, float3(5.f, 0.f, 0.f));
    s.document.SetPrefab(boat, "Boat.prefab", PrefabWith("Boat", { ComponentData{ "FloatOnRipples#b0a7" } }));
    const flecs::entity b = s.document.AddInstance(boat, float3(5.f, 0.f, 0.f));
    std::string error;
    const std::string wid = s.document.AddressOf(w), pid = s.document.AddressOf(p);
    INFO(error);
    REQUIRE(s.document.SetOverride(p, "RippleWalker#w41k", "walker", Json::Value(wid), error));
    REQUIRE(s.document.SetOverride(b, "FloatOnRipples#b0a7", "pool", Json::Value(pid), error));
    s.world.UpdateTransforms();
    const float height = 0.4f;
    GameRuntime& runtime = TestCode().runtime;
    runtime.SetComputeHooks({ [&](flecs::entity entity, const char* resource, detail::ComputeReadData& out, std::string&) {
                                 CHECK(entity == p);
                                 CHECK(std::string(resource) == "RippleHeight");
                                 out = { &height, 1, 1, 1, detail::kComputeFloat };
                                 return true;
                             },
        [](flecs::entity) {} });
    runtime.Begin(s.document, s.world, &TestCode().code);
    for (int i = 0; i < 60; ++i)
    {
        Transform t = w.get<Transform>();
        t.position.x += 0.05f;
        w.set<Transform>(t);
        s.world.UpdateTransforms();
        runtime.Tick(1.f / 60.f, PlayInput{});
        s.world.UpdateTransforms();
    }
    const Json::Value settings = p.get<ComputePass>().settings;
    INFO(settings.toStyledString());
    CHECK(settings["Poke"].asFloat() > 0.f);
    CHECK(settings["PokeX"].asFloat() == doctest::Approx(2.f).epsilon(0.05));
    CHECK(settings["PokeZ"].asFloat() == doctest::Approx(1.f));
    CHECK(b.get<WorldTransform>().value.m_translation.y == doctest::Approx(0.2f).epsilon(0.02));
    // Standing still: no more pokes.
    runtime.Tick(1.f / 60.f, PlayInput{});
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(p.get<ComputePass>().settings["Poke"].asFloat() == 0.f);
    runtime.End();
    runtime.SetComputeHooks({});
}

TEST_CASE("Project code: the guide's guards: each look is sent, the answers come back to who asked, and none out of range")
{
    struct Point { float at[3]; uint32_t object; };
    Scene s;
    const Guid eyes = Guid::Generate(), guard = Guid::Generate(), player = Guid::Generate();
    s.document.SetPrefab(player, "Player.prefab", PrefabWith("Player", {}));
    const flecs::entity p = s.document.AddInstance(player, float3(0.f, 0.f, 5.f));
    s.document.SetPrefab(eyes, "Eyes.prefab", PrefabWith("Eyes", { ComponentData{ "ComputePass#c0mp" }, ComponentData{ "Sight#5163" } }));
    const flecs::entity e = s.document.AddInstance(eyes, float3(0.f));
    s.document.SetPrefab(guard, "Guard.prefab", PrefabWith("Guard", { ComponentData{ "Guard#64a2" } }));
    const flecs::entity near = s.document.AddInstance(guard, float3(0.f)), far = s.document.AddInstance(guard, float3(0.f, 0.f, -100.f)),
                        behind = s.document.AddInstance(guard, float3(0.f, 0.f, 9.f));
    std::string error;
    for (const flecs::entity g : { near, far, behind })
    {
        REQUIRE(s.document.SetOverride(g, "Guard#64a2", "sight", Json::Value(s.document.AddressOf(e)), error));
        REQUIRE(s.document.SetOverride(g, "Guard#64a2", "target", Json::Value(s.document.AddressOf(p)), error));
    }
    s.world.UpdateTransforms();
    std::vector<Point> from, to;
    std::vector<uint32_t> seen;   // the pretend graphics card's answers
    GameRuntime& runtime = TestCode().runtime;
    runtime.SetComputeHooks({ [&](flecs::entity, const char* resource, detail::ComputeReadData& out, std::string&) {
                                 CHECK(std::string(resource) == "Seen");
                                 if (seen.empty())
                                     return false;
                                 out = { seen.data(), uint32_t(seen.size() / 2), 1, 2, detail::kComputeUint };
                                 return true;
                             },
        [](flecs::entity) {},
        [&](flecs::entity entity, const char* buffer, const void* data, uint32_t count, uint32_t elementBytes, std::string&) {
            CHECK(entity == e);
            REQUIRE(elementBytes == sizeof(Point));
            const Point* points = static_cast<const Point*>(data);
            (std::string(buffer) == "LookFrom" ? from : to).assign(points, points + count);
            return true;
        } });
    runtime.Begin(s.document, s.world, &TestCode().code);
    runtime.Tick(1.f / 60.f, PlayInput{});
    REQUIRE(from.size() == 64);
    REQUIRE(to.size() == 64);
    // Only the one near enough and facing the player asks.
    CHECK(from[0].object == uint32_t(near.id()));
    CHECK(from[0].at[1] == doctest::Approx(1.6f));
    CHECK(to[0].object == uint32_t(p.id()));
    CHECK(to[0].at[2] == doctest::Approx(5.f));
    CHECK(from[1].object == 0);
    auto sees = [&](flecs::entity g) {
        // (Guard as compiled: two objects, three floats, then `sees`.)
        const uint8_t* guardBytes = static_cast<const uint8_t*>(ComponentBytes(g, "Guard"));
        return guardBytes && guardBytes[28] != 0;
    };
    // Its answer arrives; an answer to one that has moved out of range since doesn't count.
    seen = { uint32_t(near.id()), 1u, uint32_t(far.id()), 1u, 0u, 0u, 0x7FFFFFF0u, 1u };
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK(sees(near));
    CHECK_FALSE(sees(far));
    CHECK_FALSE(sees(behind));
    seen[1] = 0;
    runtime.Tick(1.f / 60.f, PlayInput{});
    CHECK_FALSE(sees(near));
    runtime.End();
    runtime.SetComputeHooks({});
}

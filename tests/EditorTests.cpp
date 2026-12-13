// RayEngine - editor tests: the scene camera's Unity controls, commands with undo and redo,
// unsaved-change tracking, gestures merging into one undo step, the console's messages, placing
// and deleting instances, the grouped Hierarchy and the multi-selection Inspector.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <set>
#include "editor/Commands.h"
#include "editor/DraftEdits.h"
#include "editor/ConsoleLog.h"
#include "editor/EditorCamera.h"
#include "editor/HierarchyRows.h"
#include "editor/PlacementEdits.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneFiles.h"

#include <donut/core/log.h>

using namespace ray;
using namespace donut::math;

namespace
{
    bool Near(const float3& a, const float3& b, float tolerance = 1e-3f)
    {
        return length(a - b) < tolerance;
    }

    const Guid kRockMesh = Guid::Parse("9a3c0b7e2f514c8d8e1f6a2b3c4d5e6f").value();
    const Guid kRockPrefab = Guid::Parse("77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b").value();
    const Guid kStone = Guid::Parse("5e0f1a2b3c4d4e5f8a9b0c1d2e3f4a5b").value();
    const Guid kMoss = Guid::Parse("6f1a2b3c4d5e4f6a9b0c1d2e3f4a5b6c").value();

    // A scene with three rocks: a91f03c7, 4c0e88d2, f02b6d11.
    struct SceneFixture
    {
        SceneWorld world;
        SceneDocument document{ world };
        EditorScene scene{ world, document };
        CommandHistory history;

        SceneFixture()
        {
            PrefabFileData prefab;
            PrefabEntityData root;
            root.id = "e1f04c2a";
            root.name = "Rock";
            ComponentData mesh{ "StaticMesh#5b1d" };
            mesh.fields["mesh"] = kRockMesh.ToString();
            root.components.push_back(mesh);
            ComponentData slots{ "MaterialSlots#c77e" };
            slots.fields["Rock"] = kStone.ToString();
            root.components.push_back(slots);
            prefab.entities.push_back(root);
            document.SetPrefab(kRockPrefab, "Rocks/Rock.prefab", prefab);

            SceneFileData data;
            for (const char* id : { "a91f03c7", "4c0e88d2", "f02b6d11" })
            {
                InstanceData instance;
                instance.id = id;
                instance.prefab = kRockPrefab;
                instance.position = float3(float(data.instances.size()) * 3.f, 0.f, 0.f);
                data.instances.push_back(instance);
            }
            document.LoadScene(data);
            world.UpdateTransforms();
        }

        SceneDocument::Placement PlacementOf(const char* id) { return document.GetPlacement(document.FindInstance(id)); }

        std::unique_ptr<Command> Move(const char* id, const float3& to, uint64_t gesture = 0)
        {
            SceneDocument::Placement after = PlacementOf(id);
            after.position = to;
            return std::make_unique<SetPlacementCommand>(std::vector<SetPlacementCommand::Change>{ { id, PlacementOf(id), after } }, gesture);
        }
    };
}

// ---- Camera ------------------------------------------------------------------------------------

TEST_CASE("Editor camera: look at, and the view directions")
{
    EditorCamera camera;
    camera.LookAt(float3(0.f, 2.f, 10.f), float3(0.f, 2.f, 0.f));
    CHECK(Near(camera.Forward(), float3(0.f, 0.f, -1.f)));
    CHECK(Near(camera.Right(), float3(1.f, 0.f, 0.f)));
    CHECK(Near(camera.Up(), float3(0.f, 1.f, 0.f)));
    CHECK(Near(camera.Position(), float3(0.f, 2.f, 10.f)));
    CHECK(Near(camera.Pivot(), float3(0.f, 2.f, 0.f)));
    CHECK(camera.Distance() == doctest::Approx(10.f));
}

TEST_CASE("Editor camera: looking through a Camera puts it exactly there, and any control moves it off (Look Through, 2026-11-03)")
{
    // The Viewer leaves a Camera's view when the Scene view's camera is no longer where it put it:
    // placing it must land exactly, and every control must move it.
    const float3 eye(3.f, 1.7f, -4.f);
    for (const float3& forward : { float3(0.f, 0.f, 1.f), normalize(float3(0.3f, -0.4f, 0.8f)), normalize(float3(-1.f, 0.9f, 0.1f)) })
    {
        EditorCamera camera;
        camera.LookAt(eye, eye + forward * 5.f);
        CHECK(length(camera.Position() - eye) < 1e-4f);
        CHECK(length(camera.Forward() - forward) < 1e-4f);
        const float3 placed = camera.Position();
        const float3 facing = camera.Forward();
        auto moved = [&](const EditorCamera& c) { return length(c.Position() - placed) > 1e-4f || length(c.Forward() - facing) > 1e-4f; };
        EditorCamera look = camera, orbit = camera, pan = camera, zoom = camera;
        look.Look(float2(10.f, 0.f));
        orbit.Orbit(float2(0.f, 10.f));
        pan.Pan(float2(10.f, 0.f), 720.f);
        zoom.Zoom(1.f);
        CHECK(moved(look));
        CHECK(moved(orbit));
        CHECK(moved(pan));
        CHECK(moved(zoom));
    }
}

TEST_CASE("Editor camera: right mouse looks around in place; Alt + left orbits around the pivot")
{
    EditorCamera camera;
    camera.LookAt(float3(0.f, 0.f, 10.f), float3(0.f, 0.f, 0.f));

    camera.Look(float2(100.f, 0.f));   // drag right: turn right
    CHECK(Near(camera.Position(), float3(0.f, 0.f, 10.f)));
    CHECK(camera.Forward().x > 0.1f);

    camera.LookAt(float3(0.f, 0.f, 10.f), float3(0.f, 0.f, 0.f));
    camera.Look(float2(0.f, -100.f));  // drag up: look up
    CHECK(camera.Forward().y > 0.1f);

    camera.LookAt(float3(0.f, 0.f, 10.f), float3(0.f, 0.f, 0.f));
    camera.Orbit(float2(450.f, 0.f));  // 90 degrees around the pivot
    CHECK(Near(camera.Pivot(), float3(0.f, 0.f, 0.f)));
    CHECK(length(camera.Position()) == doctest::Approx(10.f));
    CHECK(std::abs(camera.Position().x) == doctest::Approx(10.f).epsilon(0.01));

    // Never flips over the top.
    camera.Orbit(float2(0.f, -10000.f));
    CHECK(camera.Up().y > 0.f);
}

TEST_CASE("Editor camera: panning moves with the cursor; zoom approaches the pivot; F frames")
{
    EditorCamera camera;
    camera.LookAt(float3(0.f, 0.f, 10.f), float3(0.f, 0.f, 0.f));
    camera.Pan(float2(100.f, 0.f), 1000.f);   // drag right: the scene follows, the camera goes left
    CHECK(camera.Position().x < 0.f);
    CHECK(camera.Distance() == doctest::Approx(10.f));

    // The world point under the cursor stays under it: the pivot moved by exactly what 100 pixels
    // cover at the pivot's distance.
    const float metresPerPixel = 2.f * 10.f * std::tan(radians(camera.verticalFovDegrees) * 0.5f) / 1000.f;
    CHECK(camera.Pivot().x == doctest::Approx(-100.f * metresPerPixel));

    camera.Zoom(1.f);
    CHECK(camera.Distance() < 10.f);
    for (int i = 0; i < 200; ++i)
        camera.Zoom(1.f);   // past the pivot: keeps moving forward instead of stopping
    CHECK(camera.Position().z < 0.f);

    camera.Frame(box3(float3(99.f, -1.f, -1.f), float3(101.f, 1.f, 1.f)));
    CHECK(Near(camera.Pivot(), float3(100.f, 0.f, 0.f)));
    CHECK(camera.Distance() > 1.73f);   // backed off far enough for the box
}

TEST_CASE("Editor camera: picking rays and projection agree")
{
    const float3 position(1.f, 2.f, 3.f), forward = normalize(float3(0.3f, -0.2f, -1.f)), up(0.f, 1.f, 0.f);
    float3 origin, direction;
    CameraRay(position, forward, up, 50.f, 16.f / 9.f, float2(0.5f, 0.5f), origin, direction);
    CHECK(Near(direction, forward));   // the image centre looks straight ahead

    // A point seen through a pixel projects back to that pixel.
    CameraRay(position, forward, up, 50.f, 1600.f / 900.f, float2(0.25f, 0.8f), origin, direction);
    float2 pixel;
    REQUIRE(ProjectToViewport(position, forward, up, 50.f, float2(1600.f, 900.f), origin + direction * 7.f, pixel));
    CHECK(pixel.x == doctest::Approx(400.f).epsilon(0.001));
    CHECK(pixel.y == doctest::Approx(720.f).epsilon(0.001));
    CHECK_FALSE(ProjectToViewport(position, forward, up, 50.f, float2(1600.f, 900.f), position - forward, pixel));
}

TEST_CASE("Camera: box selection finds boxes that overlap the dragged rectangle")
{
    const float3 position(0, 0, 10), forward(0, 0, -1), up(0, 1, 0);
    const float2 size(1600.f, 900.f);
    const box3 centre(float3(-0.5f), float3(0.5f));                       // middle of the image
    const box3 left(float3(-6.f, -0.5f, -0.5f), float3(-5.f, 0.5f, 0.5f)); // well to the left
    const box3 behind(float3(-0.5f, -0.5f, 11.f), float3(0.5f, 0.5f, 12.f));
    auto hits = [&](const box3& box, float2 a, float2 b) { return BoxOverlapsRect(position, forward, up, 50.f, size, box, a, b); };

    CHECK(hits(centre, float2(700, 350), float2(900, 550)));
    CHECK(hits(centre, float2(790, 440), float2(810, 460)));    // a small box inside it still counts
    CHECK_FALSE(hits(centre, float2(0, 0), float2(300, 300)));
    CHECK(hits(left, float2(0, 300), float2(500, 600)));
    CHECK_FALSE(hits(left, float2(700, 350), float2(900, 550)));
    CHECK_FALSE(hits(behind, float2(0, 0), float2(1600, 900)));   // behind the camera
}

// ---- Commands ----------------------------------------------------------------------------------

TEST_CASE("Commands: selecting, undo and redo; selection doesn't count as an unsaved change")
{
    SceneFixture f;
    REQUIRE(f.history.Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ "4c0e88d2" }), f.scene));
    CHECK(f.scene.Selection() == std::vector<std::string>{ "4c0e88d2" });
    CHECK(f.scene.ActiveInstance() == f.document.FindInstance("4c0e88d2"));
    CHECK_FALSE(f.history.HasUnsavedChanges());

    // Selecting what's already selected changes nothing and isn't recorded.
    CHECK_FALSE(f.history.Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ "4c0e88d2" }), f.scene));
    CHECK(f.history.UndoCount() == 1);

    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.scene.Selection().empty());
    REQUIRE(f.history.Redo(f.scene));
    CHECK(f.scene.Selection() == std::vector<std::string>{ "4c0e88d2" });
}

TEST_CASE("Commands: moving an instance, undo, redo, and unsaved changes")
{
    SceneFixture f;
    REQUIRE(f.history.Execute(f.Move("a91f03c7", float3(5.f, 1.f, 2.f)), f.scene));
    CHECK(f.PlacementOf("a91f03c7").position.x == 5.f);
    f.world.UpdateTransforms();
    CHECK(f.document.FindInstance("a91f03c7").get<WorldTransform>().value.m_translation.y == doctest::Approx(1.f));
    CHECK(f.history.HasUnsavedChanges());
    CHECK(f.history.NextUndo()->Name() == "Move");

    f.history.MarkSaved();
    CHECK_FALSE(f.history.HasUnsavedChanges());
    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.PlacementOf("a91f03c7").position.x == 0.f);
    CHECK(f.history.HasUnsavedChanges());           // differs from what was saved
    REQUIRE(f.history.Redo(f.scene));
    CHECK_FALSE(f.history.HasUnsavedChanges());     // back to the saved state

    // A new edit after an undo throws the redo steps away.
    f.history.Undo(f.scene);
    f.history.Execute(f.Move("4c0e88d2", float3(9.f, 0.f, 0.f)), f.scene);
    CHECK(f.history.NextRedo() == nullptr);
    CHECK(f.history.HasUnsavedChanges());

    // The scene file gets the new placement.
    CHECK(f.document.SaveScene().instances[1].position.x == 9.f);
}

TEST_CASE("Commands: a scene reloaded with its unsaved changes stays unsaved, even after undoing everything")
{
    SceneFixture f;
    f.history.Clear();
    f.history.MarkUnsaved();
    CHECK(f.history.HasUnsavedChanges());
    REQUIRE(f.history.Execute(f.Move("a91f03c7", float3(1.f, 0.f, 0.f)), f.scene));
    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.history.HasUnsavedChanges());
    f.history.MarkSaved();
    CHECK_FALSE(f.history.HasUnsavedChanges());
}

TEST_CASE("Commands: a drag is one undo step")
{
    SceneFixture f;
    const uint64_t gesture = 7;
    for (int i = 1; i <= 30; ++i)
        f.history.Execute(f.Move("a91f03c7", float3(float(i) * 0.1f, 0.f, 0.f), gesture), f.scene);
    f.history.EndGesture();
    CHECK(f.history.UndoCount() == 1);
    CHECK(f.PlacementOf("a91f03c7").position.x == doctest::Approx(3.f));

    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.PlacementOf("a91f03c7").position.x == 0.f);   // back to before the drag, not one step

    // The next drag, even with the same number, is a step of its own once the first has ended.
    f.history.Redo(f.scene);
    f.history.Execute(f.Move("a91f03c7", float3(4.f, 0.f, 0.f), gesture), f.scene);
    CHECK(f.history.UndoCount() == 2);
}

TEST_CASE("Import preview, one copy: a draft's instance edited is its prefab edited, one undo step, and undo puts both back")
{
    // As Editor::BakeShowroomEdits does: the edit's own steps replaced by one that writes the prefab and leaves the
    // instance with no changes of its own (2026-11-22: "it really needs to be foolproof").
    SceneFixture f;
    // The Rock's file, as the fixture made it.
    PrefabFileData file;
    PrefabEntityData root;
    root.id = "e1f04c2a";
    root.name = "Rock";
    ComponentData mesh{ "StaticMesh#5b1d" };
    mesh.fields["mesh"] = kRockMesh.ToString();
    ComponentData slots{ "MaterialSlots#c77e" };
    slots.fields["Rock"] = kStone.ToString();
    root.components = { mesh, slots };
    file.entities.push_back(root);
    int writes = 0;
    auto write = [&](const Guid& guid, const PrefabFileData& data) {
        file = data;
        ++writes;
        f.document.SetPrefab(guid, "Rocks/Rock.prefab", data);
        return true;
    };
    auto slot = [&](const char* id) {
        const MaterialSlots* slots = f.document.FindInstance(id).try_get<MaterialSlots>();
        return slots && slots->slots.count("Rock") ? slots->slots.at("Rock") : Guid();
    };
    const flecs::entity line = f.document.FindInstance("a91f03c7");
    const CleanInstance was = CleanInstanceOf(f.document, line);
    const size_t mark = f.history.UndoCount();

    // A material dropped on it, then the same field again (merged or not, all since the mark).
    OverrideCommand::Change change{ "a91f03c7", "MaterialSlots#c77e", "Rock", kMoss.ToString() };
    REQUIRE(f.history.Execute(std::make_unique<OverrideCommand>(std::vector<OverrideCommand::Change>{ change }, "Rock"), f.scene));
    REQUIRE(f.history.Execute(f.Move("a91f03c7", float3(1.f, 0.f, 0.f)), f.scene));
    CHECK_FALSE(f.document.GetEdits(line).Empty());

    std::string error;
    std::unique_ptr<Command> step = DraftEditStep(f.document, line, "Rocks/Rock.prefab", file, was, write, error);
    REQUIRE(step);
    REQUIRE(step->Do(f.scene));
    f.history.ReplaceSince(mark, std::move(step));
    CHECK(f.history.UndoCount() == mark + 1);
    CHECK(writes == 1);
    // One copy: the prefab has it, the instance has nothing of its own, and every instance shows it.
    CHECK(f.document.GetEdits(f.document.FindInstance("a91f03c7")).Empty());
    CHECK(slot("a91f03c7") == kMoss);
    CHECK(slot("4c0e88d2") == kMoss);
    CHECK(f.PlacementOf("a91f03c7").position.x == doctest::Approx(1.f));   // (where it stands stays its own)

    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.document.GetEdits(f.document.FindInstance("a91f03c7")).Empty());   // not the change back as an override
    CHECK(slot("a91f03c7") == kStone);
    CHECK(slot("4c0e88d2") == kStone);
    REQUIRE(f.history.Redo(f.scene));
    CHECK(slot("a91f03c7") == kMoss);
    CHECK(f.document.GetEdits(f.document.FindInstance("a91f03c7")).Empty());
}

TEST_CASE("Commands: a group is one undo step, undone in reverse")
{
    SceneFixture f;
    std::vector<std::unique_ptr<Command>> steps;
    steps.push_back(f.Move("a91f03c7", float3(1.f, 0.f, 0.f)));
    steps.push_back(f.Move("4c0e88d2", float3(2.f, 0.f, 0.f)));
    REQUIRE(f.history.Execute(std::make_unique<CommandGroup>("Move two", std::move(steps)), f.scene));
    CHECK(f.history.UndoCount() == 1);
    CHECK(f.PlacementOf("4c0e88d2").position.x == doctest::Approx(2.f));
    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.PlacementOf("a91f03c7").position.x == doctest::Approx(0.f));
    CHECK(f.PlacementOf("4c0e88d2").position.x == doctest::Approx(3.f));
}

TEST_CASE("Commands: a gizmo drag of several instances is one step, named by the tool")
{
    SceneFixture f;
    const char* ids[] = { "a91f03c7", "4c0e88d2", "f02b6d11" };
    std::vector<SetPlacementCommand::Change> start;
    for (const char* id : ids)
        start.push_back({ id, f.PlacementOf(id), f.PlacementOf(id) });
    for (int frame = 1; frame <= 5; ++frame)
    {
        std::vector<SetPlacementCommand::Change> changes = start;
        for (SetPlacementCommand::Change& change : changes)
            change.after.rotationDegrees.y = float(frame) * 10.f;
        if (frame == 3)
            std::swap(changes[0], changes[2]);   // a different order still merges by ID
        f.history.Execute(std::make_unique<SetPlacementCommand>(changes, 9, "Rotate"), f.scene);
    }
    f.history.EndGesture();
    CHECK(f.history.UndoCount() == 1);
    CHECK(f.history.NextUndo()->Name() == "Rotate 3 instances");
    for (const char* id : ids)
        CHECK(f.PlacementOf(id).rotationDegrees.y == doctest::Approx(50.f));
    REQUIRE(f.history.Undo(f.scene));
    for (const char* id : ids)
        CHECK(f.PlacementOf(id).rotationDegrees.y == 0.f);
}

TEST_CASE("Commands: they name instances by ID, so they survive a reload")
{
    SceneFixture f;
    f.history.Execute(f.Move("f02b6d11", float3(1.f, 2.f, 3.f)), f.scene);
    const std::string saved = FormatSceneFile(f.document.SaveScene());

    // Reload the scene from its file: new entities, same IDs.
    SceneFileData data;
    std::string error;
    REQUIRE(ParseSceneFile(saved, data, error));
    f.document.LoadScene(data);
    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.PlacementOf("f02b6d11").position.x == 6.f);

    // A selected instance that disappeared is dropped from the selection.
    f.scene.SetSelection({ "f02b6d11", "deadbeef" });
    f.scene.DropMissingFromSelection();
    CHECK(f.scene.Selection() == std::vector<std::string>{ "f02b6d11" });
}

TEST_CASE("Commands: they describe themselves as data")
{
    SceneFixture f;
    auto command = f.Move("a91f03c7", float3(5.f, 0.f, 0.f));
    const Json::Value description = command->Describe();
    CHECK(description["command"].asString() == "setPlacement");
    CHECK(description["instances"][0]["id"].asString() == "a91f03c7");
    CHECK(description["instances"][0]["position"][0].asFloat() == 5.f);
}

TEST_CASE("Selection: Shift+click ranges grow from a fixed anchor")
{
    const std::vector<std::string> rows = { "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k" };
    // Click a, Shift+click f: a..f. Shift+click k: still from a, so a..k (the author's case), not f..k.
    CHECK(SelectRange(rows, "a", "f") == std::vector<std::string>{ "a", "b", "c", "d", "e", "f" });
    CHECK(SelectRange(rows, "a", "k").size() == 11);
    // Back up: the range shrinks; upwards it runs the other way and still ends on the click.
    CHECK(SelectRange(rows, "f", "c") == std::vector<std::string>{ "f", "e", "d", "c" });
    // No anchor (or it's gone): just the clicked row.
    CHECK(SelectRange(rows, "", "d") == std::vector<std::string>{ "d" });
    CHECK(SelectRange(rows, "zz", "d") == std::vector<std::string>{ "d" });
    CHECK(SelectRange(rows, "a", "zz").empty());
}

// ---- Console -----------------------------------------------------------------------------------

TEST_CASE("Console: messages, collapsed repeats, levels, and Donut's log routed in")
{
    ConsoleLog log(8);
    log.Add(ConsoleLog::Level::Info, "Assets: added Rock.fbx\n");
    log.Add(ConsoleLog::Level::Warning, "Shader warm-up");
    log.Add(ConsoleLog::Level::Warning, "Shader warm-up");
    auto messages = log.Snapshot();
    REQUIRE(messages.size() == 2);
    CHECK(messages[0].text == "Assets: added Rock.fbx");   // trailing newline dropped
    CHECK(messages[1].count == 2);
    CHECK(log.Count(ConsoleLog::Level::Warning) == 2);

    for (int i = 0; i < 20; ++i)
        log.Add(ConsoleLog::Level::Info, "line " + std::to_string(i));
    CHECK(log.Snapshot().size() <= 8);                      // bounded
    CHECK(log.Snapshot().back().text == "line 19");

    {
        ConsoleLog::Capture capture(log);
        donut::log::error("Couldn't read %s", "Broken.prefab");
    }
    CHECK(log.Snapshot().back().text == "Couldn't read Broken.prefab");
    CHECK(log.Snapshot().back().level == ConsoleLog::Level::Error);
    donut::log::info("not captured");
    CHECK(log.Snapshot().back().text == "Couldn't read Broken.prefab");
}

// ---- Inspector: reflection and overrides --------------------------------------------------------

TEST_CASE("Inspector: an instance's prefab components, field by field, with the prefab's values")
{
    SceneFixture f;
    // The mesh's sidecar lists two slots; the prefab sets only one.
    const MeshSlotNames slots = [](const Guid& mesh) {
        return mesh == kRockMesh ? std::vector<std::string>{ "Moss", "Rock" } : std::vector<std::string>{};
    };
    const std::vector<ComponentView> components = InspectInstance(f.document.FindInstance("a91f03c7"), slots);
    REQUIRE(components.size() == 2);
    CHECK(components[0].label == "Static Mesh");
    CHECK(components[0].componentId == "StaticMesh#5b1d");
    REQUIRE(components[0].fields.size() == 2);
    CHECK(components[0].fields[0].value.asString() == kRockMesh.ToString());
    CHECK_FALSE(components[0].overridden);
    // Animated (animation A3): on, and hidden until MarkMeshFields finds the mesh skinned.
    CHECK(components[0].fields[1].name == "animated");
    CHECK(components[0].fields[1].value.asBool());
    CHECK(components[0].fields[1].hidden);
    std::vector<ComponentView> marked = components;
    MarkMeshFields(marked, [](const Guid& mesh) { return mesh == kRockMesh; });
    CHECK_FALSE(marked[0].fields[1].hidden);
    MarkMeshFields(marked, [](const Guid&) { return false; });
    CHECK(marked[0].fields[1].hidden);

    CHECK(components[1].label == "Materials");
    REQUIRE(components[1].fields.size() == 2);
    CHECK(components[1].fields[0].name == "Moss");
    CHECK(components[1].fields[0].value.asString().empty());          // not set: the mesh's own
    CHECK(components[1].fields[1].name == "Rock");
    CHECK(components[1].fields[1].value.asString() == kStone.ToString());
}

TEST_CASE("Inspector: overriding a field, undo, redo, revert; the scene file gets it")
{
    SceneFixture f;
    const uint64_t look = f.document.LookVersion();
    auto set = [&](const Json::Value& value) {
        return std::make_unique<OverrideCommand>(
            std::vector<OverrideCommand::Change>{ { "4c0e88d2", "MaterialSlots#c77e", "Rock", value } }, "Rock");
    };
    auto rockField = [&]() {
        return InspectInstance(f.document.FindInstance("4c0e88d2"), nullptr)[1].fields[0];
    };

    REQUIRE(f.history.Execute(set(kMoss.ToString()), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Override Rock");
    CHECK(rockField().overridden);
    CHECK(rockField().value.asString() == kMoss.ToString());
    CHECK(rockField().prefabValue.asString() == kStone.ToString());
    CHECK(f.document.LookVersion() != look);   // the viewer redraws it with the new material
    CHECK(f.history.HasUnsavedChanges());
    CHECK(f.document.SaveScene().instances[1].overrides.at("MaterialSlots#c77e")["Rock"].asString() == kMoss.ToString());
    // Only that instance changed.
    CHECK_FALSE(InspectInstance(f.document.FindInstance("a91f03c7"), nullptr)[1].overridden);

    REQUIRE(f.history.Undo(f.scene));
    CHECK_FALSE(rockField().overridden);
    CHECK(f.document.SaveScene().instances[1].overrides.empty());
    REQUIRE(f.history.Redo(f.scene));
    CHECK(rockField().overridden);

    // Revert (a null value): back to the prefab's, and undoing the revert brings the override back.
    REQUIRE(f.history.Execute(set(Json::Value()), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Revert Rock");
    CHECK_FALSE(rockField().overridden);
    CHECK(rockField().value.asString() == kStone.ToString());
    REQUIRE(f.history.Undo(f.scene));
    CHECK(rockField().value.asString() == kMoss.ToString());

    // Setting what's already there changes nothing and isn't recorded.
    const size_t steps = f.history.UndoCount();
    CHECK_FALSE(f.history.Execute(set(kMoss.ToString()), f.scene));
    CHECK(f.history.UndoCount() == steps);
}

TEST_CASE("Inspector: a value the component can't take is refused, not stored")
{
    SceneFixture f;
    CHECK_FALSE(f.history.Execute(std::make_unique<OverrideCommand>(
        std::vector<OverrideCommand::Change>{ { "4c0e88d2", "StaticMesh#5b1d", "mesh", "not a guid" } }, "Mesh"), f.scene));
    CHECK_FALSE(InspectInstance(f.document.FindInstance("4c0e88d2"), nullptr)[0].overridden);
}

TEST_CASE("Inspector: one edit on several selected instances is one step; each finds its own field")
{
    SceneFixture f;
    std::vector<OverrideCommand::Change> changes;
    for (const char* id : { "a91f03c7", "f02b6d11" })
    {
        std::string componentId;
        Json::Value prefabValue;
        REQUIRE(FindField(f.document.FindInstance(id), "MaterialSlots", "Rock", componentId, prefabValue));
        CHECK(componentId == "MaterialSlots#c77e");
        CHECK(prefabValue.asString() == kStone.ToString());
        changes.push_back({ id, componentId, "Rock", kMoss.ToString() });
    }
    REQUIRE(f.history.Execute(std::make_unique<OverrideCommand>(changes, "Rock"), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Override Rock on 2 instances");
    CHECK(OverrideOf(f.document.FindInstance("a91f03c7"), "MaterialSlots#c77e", "Rock").asString() == kMoss.ToString());
    CHECK(OverrideOf(f.document.FindInstance("f02b6d11"), "MaterialSlots#c77e", "Rock").asString() == kMoss.ToString());
    CHECK(OverrideOf(f.document.FindInstance("4c0e88d2"), "MaterialSlots#c77e", "Rock").isNull());   // not selected
    REQUIRE(f.history.Undo(f.scene));
    CHECK(OverrideOf(f.document.FindInstance("a91f03c7"), "MaterialSlots#c77e", "Rock").isNull());
    CHECK(OverrideOf(f.document.FindInstance("f02b6d11"), "MaterialSlots#c77e", "Rock").isNull());

    std::string componentId;
    Json::Value prefabValue;
    CHECK_FALSE(FindField(f.document.FindInstance("a91f03c7"), "Light", "colour", componentId, prefabValue));
}

// ---- 6c: placing, deleting, the grouped Hierarchy, the multi-selection Inspector -------------

namespace
{
    const Guid kLampMesh = Guid::Parse("1b2c3d4e5f604a1b8c2d3e4f5a6b7c8d").value();
    const Guid kLampPrefab = Guid::Parse("2c3d4e5f6a714b2c9d3e4f5a6b7c8d9e").value();

    // Adds a second prefab, Lamp: a mesh and no material slots.
    void AddLampPrefab(SceneDocument& document)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "b7a0c3d1";
        root.name = "Lamp";
        ComponentData mesh{ "StaticMesh#91aa" };
        mesh.fields["mesh"] = kLampMesh.ToString();
        root.components.push_back(mesh);
        prefab.entities.push_back(root);
        document.SetPrefab(kLampPrefab, "Props/Lamp.prefab", prefab);
    }

    std::vector<std::string> IdsInOrder(const SceneDocument& document)
    {
        std::vector<std::string> ids;
        for (flecs::entity instance : document.InstancesInOrder())
            ids.push_back(instance.get<InstanceInfo>().id);
        return ids;
    }

    SceneDocument::Placement At(const float3& position)
    {
        SceneDocument::Placement placement;
        placement.position = position;
        return placement;
    }
}

TEST_CASE("Place: a dropped prefab becomes a selected instance; undo removes it, redo brings back the same one")
{
    SceneFixture f;
    f.history.Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ "4c0e88d2" }), f.scene);
    auto command = std::make_unique<PlaceInstanceCommand>(kRockPrefab, At(float3(1.f, 2.f, 3.f)), "Place Rock");
    PlaceInstanceCommand* place = command.get();
    REQUIRE(f.history.Execute(std::move(command), f.scene));
    const std::string id = place->PlacedId();
    REQUIRE(f.document.FindInstance(id));
    CHECK(f.document.InstanceCount() == 4);
    CHECK(f.scene.Selection() == std::vector<std::string>{ id });   // selected, as in Unity
    CHECK(Near(f.PlacementOf(id.c_str()).position, float3(1.f, 2.f, 3.f)));
    CHECK(f.document.FindInstance(id).target(flecs::IsA) == f.document.Prefab(kRockPrefab));
    CHECK(f.history.HasUnsavedChanges());
    CHECK(f.history.NextUndo()->Name() == "Place Rock");
    CHECK(IdsInOrder(f.document).back() == id);                        // at the end of the file

    REQUIRE(f.history.Undo(f.scene));
    CHECK_FALSE(f.document.FindInstance(id));
    CHECK(f.document.InstanceCount() == 3);
    CHECK(f.scene.Selection() == std::vector<std::string>{ "4c0e88d2" });
    CHECK_FALSE(f.history.HasUnsavedChanges());

    REQUIRE(f.history.Redo(f.scene));
    CHECK(f.document.FindInstance(id));                                 // the same ID again
    CHECK(f.scene.Selection() == std::vector<std::string>{ id });

    // Saved like any instance.
    const SceneFileData saved = f.document.SaveScene();
    REQUIRE(saved.instances.size() == 4);
    CHECK(saved.instances.back().id == id);
    CHECK(saved.instances.back().prefab == kRockPrefab);
    CHECK(saved.instances.back().prefabPath == "Rocks/Rock.prefab");

    // A prefab the scene doesn't know places nothing.
    CHECK_FALSE(f.history.Execute(std::make_unique<PlaceInstanceCommand>(kLampPrefab, At(float3(0.f)), "Place Lamp"), f.scene));
    CHECK(f.document.InstanceCount() == 4);
}

TEST_CASE("Delete: instances go, and undo brings them back exactly, overrides and file order included")
{
    SceneFixture f;
    // The middle rock overrides its material and has its own name.
    std::string error;
    REQUIRE(f.document.SetOverride(f.document.FindInstance("4c0e88d2"), "MaterialSlots#c77e", "Rock", kMoss.ToString(), error));
    f.document.FindInstance("4c0e88d2").set<Name>({ "Mossy Rock" });
    const SceneFileData before = f.document.SaveScene();
    const uint64_t structure = f.document.StructureVersion();

    f.history.Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ "a91f03c7", "4c0e88d2" }), f.scene);
    REQUIRE(f.history.Execute(std::make_unique<DeleteInstancesCommand>(f.scene.Selection()), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Delete 2 instances");
    CHECK(f.document.InstanceCount() == 1);
    CHECK_FALSE(f.document.FindInstance("a91f03c7"));
    CHECK_FALSE(f.document.FindInstance("4c0e88d2"));
    CHECK(f.scene.Selection().empty());                       // deleted instances aren't selected
    CHECK(f.document.StructureVersion() != structure);        // the Hierarchy rebuilds
    CHECK(f.history.HasUnsavedChanges());
    CHECK(f.document.SaveScene().instances.size() == 1);

    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.document.InstanceCount() == 3);
    CHECK(IdsInOrder(f.document) == std::vector<std::string>{ "a91f03c7", "4c0e88d2", "f02b6d11" });
    CHECK(f.scene.Selection() == std::vector<std::string>{ "a91f03c7", "4c0e88d2" });
    const flecs::entity mossy = f.document.FindInstance("4c0e88d2");
    CHECK(OverrideOf(mossy, "MaterialSlots#c77e", "Rock").asString() == kMoss.ToString());
    CHECK(mossy.get<MaterialSlots>().slots.at("Rock") == kMoss);      // its own copy, rebuilt
    CHECK(mossy.get<Name>().value == "Mossy Rock");
    CHECK(FormatSceneFile(f.document.SaveScene()) == FormatSceneFile(before));
    CHECK_FALSE(f.history.HasUnsavedChanges());

    // Commands made before the delete still find the restored instances (they name IDs).
    REQUIRE(f.history.Execute(f.Move("a91f03c7", float3(5.f, 0.f, 0.f)), f.scene));
    CHECK(Near(f.PlacementOf("a91f03c7").position, float3(5.f, 0.f, 0.f)));

    // One instance: named after it.
    REQUIRE(f.history.Execute(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "4c0e88d2" }), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Delete Mossy Rock");
    // Nothing to delete: not an undo step.
    CHECK_FALSE(f.history.Execute(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "4c0e88d2" }), f.scene));
}

TEST_CASE("Delete: a placed instance can be deleted, and the place undone after the delete is undone")
{
    SceneFixture f;
    auto command = std::make_unique<PlaceInstanceCommand>(kRockPrefab, At(float3(0.f, 0.f, 9.f)), "Place Rock");
    PlaceInstanceCommand* place = command.get();
    REQUIRE(f.history.Execute(std::move(command), f.scene));
    const std::string id = place->PlacedId();
    REQUIRE(f.history.Execute(std::make_unique<DeleteInstancesCommand>(f.scene.Selection()), f.scene));
    CHECK_FALSE(f.document.FindInstance(id));
    REQUIRE(f.history.Undo(f.scene));   // the delete
    CHECK(f.document.FindInstance(id));
    REQUIRE(f.history.Undo(f.scene));   // the place
    CHECK_FALSE(f.document.FindInstance(id));
    CHECK(f.document.InstanceCount() == 3);
    REQUIRE(f.history.Redo(f.scene));
    REQUIRE(f.history.Redo(f.scene));
    CHECK_FALSE(f.document.FindInstance(id));
    CHECK(f.document.InstanceCount() == 3);
}

TEST_CASE("Delete: the world forgets deleted entities, so moving and drawing carry on")
{
    SceneFixture f;
    const flecs::entity rock = f.document.FindInstance("f02b6d11");
    // Moved but not yet resolved when deleted: the next transform update must skip it.
    f.history.Execute(f.Move("f02b6d11", float3(0.f, 4.f, 0.f)), f.scene);
    REQUIRE(f.history.Execute(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "f02b6d11" }), f.scene));
    CHECK_FALSE(rock.is_alive());
    f.world.UpdateTransforms();
    CHECK(f.world.EntityCount() == 2);
}

TEST_CASE("Hierarchy: instances grouped by prefab, sorted by name, missing prefabs last")
{
    const std::vector<HierarchyEntry> entries = {
        { "r1", "Rock", "rock", "Rock" },
        { "l1", "Lamp", "lamp", "Lamp" },
        { "m1", "Old", "gone", "Missing prefab Old.prefab", true },
        { "r2", "Big Rock", "rock", "Rock" },
        { "a1", "arch", "arch", "arch" },
    };
    const HierarchyRows rows = BuildHierarchyRows(entries, "", {});
    REQUIRE(rows.groups.size() == 4);
    CHECK(rows.groups[0].label == "arch");   // case doesn't matter in the order
    CHECK(rows.groups[1].label == "Lamp");
    CHECK(rows.groups[2].label == "Rock");
    CHECK(rows.groups[3].missing);
    CHECK(rows.groups[2].total == 2);
    // Headers and instances, file order inside a group.
    std::vector<std::string> shown;
    for (const HierarchyRow& row : rows.rows)
        shown.push_back(row.entry < 0 ? "[" + rows.groups[size_t(row.group)].label + "]" : entries[size_t(row.entry)].id);
    CHECK(shown == std::vector<std::string>{ "[arch]", "a1", "[Lamp]", "l1", "[Rock]", "r1", "r2", "[Missing prefab Old.prefab]", "m1" });
    CHECK(VisibleInstanceIds(rows, entries) == std::vector<std::string>{ "a1", "l1", "r1", "r2", "m1" });

    // A closed group shows only its header, and a Shift+click range skips its instances.
    const HierarchyRows closed = BuildHierarchyRows(entries, "", { "rock" });
    CHECK(closed.rows.size() == 7);
    CHECK_FALSE(closed.groups[2].open);
    CHECK(VisibleInstanceIds(closed, entries) == std::vector<std::string>{ "a1", "l1", "m1" });
}

TEST_CASE("Hierarchy: search matches instance names, prefab names and IDs, ignoring case")
{
    const std::vector<HierarchyEntry> entries = {
        { "r1", "Rock", "rock", "Rock" },
        { "r2", "Big Rock", "rock", "Rock" },
        { "l1", "Lamp", "lamp", "Lamp" },
        { "l2", "Desk light", "lamp", "Lamp" },
    };
    // "big": one rock; the other groups are hidden; the group's count says how many match.
    HierarchyRows rows = BuildHierarchyRows(entries, "BIG", { "rock" });
    REQUIRE(rows.rows.size() == 2);
    CHECK(rows.groups[size_t(rows.rows[0].group)].label == "Rock");
    CHECK(rows.groups[size_t(rows.rows[0].group)].open);             // open while searching, even if closed
    CHECK(rows.groups[size_t(rows.rows[0].group)].shown == 1);
    CHECK(entries[size_t(rows.rows[1].entry)].id == "r2");
    // A prefab's name finds all its instances.
    rows = BuildHierarchyRows(entries, "lamp", {});
    CHECK(VisibleInstanceIds(rows, entries) == std::vector<std::string>{ "l1", "l2" });
    // An ID, as the Console's messages name them.
    rows = BuildHierarchyRows(entries, "l2", {});
    CHECK(VisibleInstanceIds(rows, entries) == std::vector<std::string>{ "l2" });
    // Nothing.
    CHECK(BuildHierarchyRows(entries, "tree", {}).rows.empty());
}

TEST_CASE("Inspector, several selected: only the components they all have, and a note when some are hidden")
{
    SceneFixture f;
    AddLampPrefab(f.document);
    const flecs::entity lamp = f.document.AddInstance(kLampPrefab, float3(0.f, 0.f, 5.f));
    const flecs::entity rock = f.document.FindInstance("a91f03c7");

    // A rock and a lamp: both draw a mesh; only the rock has material slots.
    SelectionView view = InspectInstances({ rock, lamp }, nullptr);
    REQUIRE(view.components.size() == 1);
    CHECK(view.components[0].type == "StaticMesh");
    CHECK(view.components[0].componentId.empty());   // differs per prefab: edits find it by type
    CHECK(view.components[0].fields[0].mixed);       // different meshes
    CHECK(view.components[0].fields[0].value.isNull());
    CHECK(view.components[0].fields[0].prefabMixed);
    CHECK(view.someHidden);

    // Two plain rocks: everything, nothing mixed, nothing hidden.
    view = InspectInstances({ rock, f.document.FindInstance("4c0e88d2") }, nullptr);
    REQUIRE(view.components.size() == 2);
    CHECK_FALSE(view.someHidden);
    CHECK(view.components[0].componentId == "StaticMesh#5b1d");
    CHECK_FALSE(view.components[1].fields[0].mixed);
    CHECK(view.components[1].fields[0].value.asString() == kStone.ToString());

    // One of them overrides its material: that field is mixed and marked as overridden.
    std::string error;
    REQUIRE(f.document.SetOverride(rock, "MaterialSlots#c77e", "Rock", kMoss.ToString(), error));
    view = InspectInstances({ rock, f.document.FindInstance("4c0e88d2"), f.document.FindInstance("f02b6d11") }, nullptr);
    REQUIRE(view.components.size() == 2);
    const FieldView& slot = view.components[1].fields[0];
    CHECK(slot.mixed);
    CHECK(slot.overridden);
    CHECK_FALSE(slot.prefabMixed);
    CHECK(slot.prefabValue.asString() == kStone.ToString());
    CHECK(view.components[1].overridden);
    CHECK_FALSE(view.components[0].overridden);

    // A single instance: what InspectInstance shows.
    view = InspectInstances({ lamp }, nullptr);
    REQUIRE(view.components.size() == 1);
    CHECK_FALSE(view.someHidden);
}

TEST_CASE("Inspector, several selected: a missing prefab's instance shares no components")
{
    SceneFixture f;
    SceneFileData data = f.document.SaveScene();
    InstanceData lost;
    lost.id = "0badf00d";
    lost.prefab = kLampPrefab;   // not in this project
    data.instances.push_back(lost);
    f.document.LoadScene(data);
    (void)f.document.TakeWarnings();
    const SelectionView view = InspectInstances({ f.document.FindInstance("a91f03c7"), f.document.FindInstance("0badf00d") }, nullptr);
    CHECK(view.components.empty());
    CHECK(view.someHidden);
}

TEST_CASE("Inspector, several selected: Transform numbers they don't share are mixed; setting one sets it on all")
{
    SceneFixture f;   // rocks at x = 0, 3, 6; y = 0
    const std::vector<std::string> ids = { "a91f03c7", "4c0e88d2", "f02b6d11" };
    PlacementSummary summary = SummarizePlacements(f.document, ids, "f02b6d11");
    CHECK(summary.shown.position.x == doctest::Approx(6.f));   // the active one's values
    CHECK(summary.mixed[0][0]);                                 // position X differs
    CHECK_FALSE(summary.mixed[0][1]);
    CHECK_FALSE(summary.mixed[1][2]);
    CHECK_FALSE(summary.mixed[2][0]);

    // Set Y on all: each keeps its own X. One undo step.
    REQUIRE(f.history.Execute(std::make_unique<SetPlacementCommand>(PlacementAxisEdit(f.document, ids, 0, 1, 2.f), 7, "Move"), f.scene));
    CHECK(Near(f.PlacementOf("a91f03c7").position, float3(0.f, 2.f, 0.f)));
    CHECK(Near(f.PlacementOf("f02b6d11").position, float3(6.f, 2.f, 0.f)));
    CHECK(f.history.NextUndo()->Name() == "Move 3 instances");
    // Set X on all: no longer mixed.
    REQUIRE(f.history.Execute(std::make_unique<SetPlacementCommand>(PlacementAxisEdit(f.document, ids, 0, 0, 1.f), 8, "Move"), f.scene));
    summary = SummarizePlacements(f.document, ids, "a91f03c7");
    CHECK_FALSE(summary.mixed[0][0]);
    CHECK(summary.shown.position.x == doctest::Approx(1.f));
    // Instances that already have the value are left out; none left: nothing to do.
    CHECK(PlacementAxisEdit(f.document, ids, 0, 0, 1.f).empty());
    // Rotation and scale too.
    REQUIRE(f.history.Execute(std::make_unique<SetPlacementCommand>(PlacementAxisEdit(f.document, { "4c0e88d2" }, 2, 2, 3.f), 9, "Scale"), f.scene));
    CHECK(SummarizePlacements(f.document, ids, "4c0e88d2").mixed[2][2]);
    f.history.Undo(f.scene);
    f.history.Undo(f.scene);
    f.history.Undo(f.scene);
    CHECK(Near(f.PlacementOf("f02b6d11").position, float3(6.f, 0.f, 0.f)));
}

TEST_CASE("Place: a prefab dropped in the Scene lands on the surface under the cursor, else on the ground")
{
    const float3 eye(0.f, 2.f, 10.f);
    // Something hit 5 m along the ray.
    CHECK(Near(DropPoint(eye, float3(0.f, 0.f, -1.f), true, 5.f), float3(0.f, 2.f, 5.f)));
    // Nothing hit, looking down: the ground plane.
    const float3 down = normalize(float3(0.f, -1.f, -1.f));
    CHECK(Near(DropPoint(eye, down, false, 0.f), float3(0.f, 0.f, 8.f)));
    // Nothing hit, looking level or up: 10 m in front.
    CHECK(Near(DropPoint(eye, float3(0.f, 0.f, -1.f), false, 0.f), float3(0.f, 2.f, 0.f)));
    CHECK(DropPoint(eye, normalize(float3(0.f, 1.f, -1.f)), false, 0.f).y > 2.f);
}

// ---- 6c, the author's first round: list keys, duplicate, set active ---------------------------------

TEST_CASE("Lists: plain, Ctrl and Shift clicks, as in Unity (Hierarchy and Explorer)")
{
    const std::vector<std::string> rows = { "a", "b", "c", "d", "e" };
    std::string anchor;
    std::vector<std::string> selection = ClickSelection({}, rows, anchor, "b", false, false);
    CHECK(selection == std::vector<std::string>{ "b" });
    CHECK(anchor == "b");
    selection = ClickSelection(selection, rows, anchor, "d", false, true);      // Shift: b to d
    CHECK(selection == std::vector<std::string>{ "b", "c", "d" });
    CHECK(anchor == "b");                                                       // stays put
    selection = ClickSelection(selection, rows, anchor, "a", false, true);      // Shift again: b back to a
    CHECK(selection == std::vector<std::string>{ "b", "a" });
    selection = ClickSelection(selection, rows, anchor, "e", true, false);      // Ctrl adds
    CHECK(selection == std::vector<std::string>{ "b", "a", "e" });
    CHECK(anchor == "e");
    selection = ClickSelection(selection, rows, anchor, "a", true, false);      // Ctrl removes
    CHECK(selection == std::vector<std::string>{ "b", "e" });
    std::string none;
    CHECK(ClickSelection({}, rows, none, "c", false, true) == std::vector<std::string>{ "c" });   // Shift, no anchor yet
    CHECK(none == "c");

    // The selection changed by other means (Ctrl+D selected copies, a pick in the Scene): the
    // range starts at the active row, not at an anchor that is no longer selected (the author's bug:
    // after a duplicate, Shift+click selected only the row clicked).
    std::string stale = "a";
    CHECK(ClickSelection({ "e" }, rows, stale, "c", false, true) == std::vector<std::string>{ "e", "d", "c" });
    CHECK(stale == "e");
}

TEST_CASE("Lists: Up and Down step through the rows shown and stop at the ends")
{
    const std::vector<std::string> rows = { "a", "b", "c" };
    CHECK(StepThrough(rows, "b", +1) == "c");
    CHECK(StepThrough(rows, "b", -1) == "a");
    CHECK(StepThrough(rows, "c", +1) == "c");
    CHECK(StepThrough(rows, "a", -1) == "a");
    CHECK(StepThrough(rows, "", +1) == "a");          // nothing selected: Down starts at the top
    CHECK(StepThrough(rows, "hidden", -1) == "c");    // not shown (closed group): Up from the bottom
    CHECK(StepThrough({}, "a", +1).empty());
}

TEST_CASE("Duplicate: copies keep placement, name and overrides, get new IDs, and are selected")
{
    SceneFixture f;
    std::string error;
    REQUIRE(f.document.SetOverride(f.document.FindInstance("4c0e88d2"), "MaterialSlots#c77e", "Rock", kMoss.ToString(), error));
    f.document.FindInstance("4c0e88d2").set<Name>({ "Mossy Rock" });
    f.history.Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ "a91f03c7", "4c0e88d2" }), f.scene);
    REQUIRE(f.history.Execute(std::make_unique<DuplicateInstancesCommand>(f.scene.Selection()), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Duplicate 2 instances");
    CHECK(f.document.InstanceCount() == 5);
    const std::vector<std::string> copies = f.scene.Selection();
    REQUIRE(copies.size() == 2);
    CHECK(copies[0] != "a91f03c7");
    CHECK(copies[1] != "4c0e88d2");
    const flecs::entity mossyCopy = f.document.FindInstance(copies[1]);    // the active one's copy is active
    CHECK(mossyCopy.get<Name>().value == "Mossy Rock");
    CHECK(OverrideOf(mossyCopy, "MaterialSlots#c77e", "Rock").asString() == kMoss.ToString());
    CHECK(Near(f.PlacementOf(copies[1].c_str()).position, f.PlacementOf("4c0e88d2").position));
    CHECK(IdsInOrder(f.document).back() == copies[1]);   // at the end of the file

    REQUIRE(f.history.Undo(f.scene));
    CHECK(f.document.InstanceCount() == 3);
    CHECK(f.scene.Selection() == std::vector<std::string>{ "a91f03c7", "4c0e88d2" });
    REQUIRE(f.history.Redo(f.scene));
    CHECK(f.scene.Selection() == copies);                 // the same copies again
    CHECK(f.document.FindInstance(copies[0]));
    CHECK(f.history.Execute(std::make_unique<DeleteInstancesCommand>(copies), f.scene));
    CHECK_FALSE(f.history.Execute(std::make_unique<DuplicateInstancesCommand>(copies), f.scene));   // gone: nothing to copy
}

TEST_CASE("Set active: switched-off instances stay in the scene and the file, undo switches them back")
{
    SceneFixture f;
    REQUIRE(f.history.Execute(std::make_unique<SetActiveCommand>(std::vector<std::string>{ "a91f03c7", "4c0e88d2" }, false), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Deactivate 2 instances");
    CHECK_FALSE(SceneDocument::IsActive(f.document.FindInstance("a91f03c7")));
    CHECK(SceneDocument::IsActive(f.document.FindInstance("f02b6d11")));
    CHECK(f.history.HasUnsavedChanges());

    // Saved as "active": false (only when off), and read back.
    const std::string text = FormatSceneFile(f.document.SaveScene());
    CHECK(text.find("\"active\" : false") != std::string::npos);
    SceneFileData read;
    std::string error;
    REQUIRE(ParseSceneFile(text, read, error));
    CHECK_FALSE(read.instances[0].active);
    CHECK(read.instances[2].active);
    f.document.LoadScene(read);
    CHECK_FALSE(SceneDocument::IsActive(f.document.FindInstance("4c0e88d2")));

    // Only the ones not already off count; nothing to change is no undo step.
    CHECK_FALSE(f.history.Execute(std::make_unique<SetActiveCommand>(std::vector<std::string>{ "a91f03c7" }, false), f.scene));
    REQUIRE(f.history.Execute(std::make_unique<SetActiveCommand>(std::vector<std::string>{ "a91f03c7", "f02b6d11" }, true), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Activate");
    REQUIRE(f.history.Undo(f.scene));
    CHECK_FALSE(SceneDocument::IsActive(f.document.FindInstance("a91f03c7")));
    CHECK(SceneDocument::IsActive(f.document.FindInstance("f02b6d11")));

    // Deleting and restoring keeps it switched off.
    REQUIRE(f.history.Execute(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "a91f03c7" }), f.scene));
    REQUIRE(f.history.Undo(f.scene));
    CHECK_FALSE(SceneDocument::IsActive(f.document.FindInstance("a91f03c7")));

    // A value that isn't true or false is refused with a reason.
    CHECK_FALSE(ParseSceneFile(R"({ "type" : "scene", "version" : 1, "instances" : [ { "id" : "a91f03c7", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "active" : "no" } ] })", read, error));
    CHECK(error.find("\"active\"") != std::string::npos);
}

TEST_CASE("Replace prefab: an instance takes another prefab, keeping its ID, placement and the overrides that fit")
{
    SceneFixture f;
    AddLampPrefab(f.document);
    // Boulder: like Rock, but its components have IDs of their own.
    const Guid boulderPrefab = Guid::Generate();
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "c0ffee00";
        root.name = "Boulder";
        ComponentData mesh{ "StaticMesh#77aa" };
        mesh.fields["mesh"] = kRockMesh.ToString();
        ComponentData slots{ "MaterialSlots#88bb" };
        slots.fields["Rock"] = kStone.ToString();
        root.components = { mesh, slots };
        prefab.entities.push_back(root);
        f.document.SetPrefab(boulderPrefab, "Rocks/Boulder.prefab", prefab);
    }
    std::string error;
    REQUIRE(f.document.SetOverride(f.document.FindInstance("4c0e88d2"), "MaterialSlots#c77e", "Rock", kMoss.ToString(), error));
    f.history.Execute(f.Move("4c0e88d2", float3(1.f, 2.f, 3.f)), f.scene);
    const SceneFileData before = f.document.SaveScene();
    f.history.Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ "4c0e88d2" }), f.scene);

    // Rock -> Boulder: the material override moves to Boulder's Material Slots component.
    auto command = std::make_unique<ReplacePrefabCommand>(f.scene.Selection(), boulderPrefab, "Boulder");
    ReplacePrefabCommand* replace = command.get();
    REQUIRE(f.history.Execute(std::move(command), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Replace Prefab with Boulder");
    CHECK(replace->DroppedOverrides() == 0);
    flecs::entity instance = f.document.FindInstance("4c0e88d2");
    REQUIRE(instance);
    CHECK(instance.target(flecs::IsA) == f.document.Prefab(boulderPrefab));
    CHECK(instance.get<InstanceInfo>().prefab == boulderPrefab);
    CHECK(Near(f.PlacementOf("4c0e88d2").position, float3(1.f, 2.f, 3.f)));
    CHECK(OverrideOf(instance, "MaterialSlots#88bb", "Rock").asString() == kMoss.ToString());
    CHECK(instance.get<Name>().value == "Boulder");                         // the new prefab's name
    CHECK(IdsInOrder(f.document) == std::vector<std::string>{ "a91f03c7", "4c0e88d2", "f02b6d11" });   // same place
    CHECK(f.scene.Selection() == std::vector<std::string>{ "4c0e88d2" });

    // Boulder -> Lamp, which has no material slots: that override is left out, and counted.
    auto toLamp = std::make_unique<ReplacePrefabCommand>(f.scene.Selection(), kLampPrefab, "Lamp");
    ReplacePrefabCommand* lamp = toLamp.get();
    REQUIRE(f.history.Execute(std::move(toLamp), f.scene));
    CHECK(lamp->DroppedOverrides() == 1);
    CHECK_FALSE(f.document.FindInstance("4c0e88d2").has<InstanceDetails>());

    // Undo twice: exactly as before. Redo works again; the same prefab again is no step.
    REQUIRE(f.history.Undo(f.scene));
    REQUIRE(f.history.Undo(f.scene));
    CHECK(FormatSceneFile(f.document.SaveScene()) == FormatSceneFile(before));
    REQUIRE(f.history.Redo(f.scene));
    CHECK(f.document.FindInstance("4c0e88d2").get<InstanceInfo>().prefab == boulderPrefab);
    CHECK_FALSE(f.history.Execute(std::make_unique<ReplacePrefabCommand>(f.scene.Selection(), boulderPrefab, "Boulder"), f.scene));
}

TEST_CASE("Hierarchy: with grouping off, the instances in file order, no headers, search still filters")
{
    const std::vector<HierarchyEntry> entries = {
        { "r1", "Rock", "rock", "Rock" },
        { "l1", "Lamp", "lamp", "Lamp" },
        { "r2", "Big Rock", "rock", "Rock" },
    };
    HierarchyRows rows = BuildHierarchyRows(entries, "", { "rock" }, false);   // closed groups don't matter
    REQUIRE(rows.rows.size() == 3);
    for (const HierarchyRow& row : rows.rows)
        CHECK(row.entry >= 0);
    CHECK(VisibleInstanceIds(rows, entries) == std::vector<std::string>{ "r1", "l1", "r2" });
    CHECK(rows.groups[size_t(rows.rows[1].group)].label == "Lamp");
    rows = BuildHierarchyRows(entries, "rock", {}, false);
    CHECK(VisibleInstanceIds(rows, entries) == std::vector<std::string>{ "r1", "r2" });
}

TEST_CASE("Paste: copies of what was copied, even after the originals changed or were deleted")
{
    SceneFixture f;
    std::string error;
    REQUIRE(f.document.SetOverride(f.document.FindInstance("4c0e88d2"), "MaterialSlots#c77e", "Rock", kMoss.ToString(), error));
    // Ctrl+C: as they are now.
    std::vector<SceneDocument::Snapshot> clipboard = { f.document.TakeSnapshot(f.document.FindInstance("4c0e88d2")) };
    f.history.Execute(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "4c0e88d2" }), f.scene);
    // Ctrl+V, twice: two copies, each with its own ID, the override kept.
    REQUIRE(f.history.Execute(std::make_unique<DuplicateInstancesCommand>(clipboard), f.scene));
    CHECK(f.history.NextUndo()->Name() == "Paste");
    const std::string first = f.scene.Selection().at(0);
    REQUIRE(f.history.Execute(std::make_unique<DuplicateInstancesCommand>(clipboard), f.scene));
    const std::string second = f.scene.Selection().at(0);
    CHECK(first != second);
    CHECK(first != "4c0e88d2");
    CHECK(OverrideOf(f.document.FindInstance(second), "MaterialSlots#c77e", "Rock").asString() == kMoss.ToString());
    CHECK(f.document.InstanceCount() == 4);
    REQUIRE(f.history.Undo(f.scene));
    CHECK_FALSE(f.document.FindInstance(second));
    REQUIRE(f.history.Redo(f.scene));
    CHECK(f.document.FindInstance(second));
}

TEST_CASE("Reorder: dragged rows move before or after the row they're dropped on; one undo step; saved in that order")
{
    SceneFixture f;   // a91f03c7, 4c0e88d2, f02b6d11
    REQUIRE(f.history.Execute(std::make_unique<ReorderInstancesCommand>(std::vector<std::string>{ "f02b6d11" }, "a91f03c7", false), f.scene));
    CHECK(IdsInOrder(f.document) == std::vector<std::string>{ "f02b6d11", "a91f03c7", "4c0e88d2" });
    CHECK(f.history.NextUndo()->Name() == "Reorder");
    std::vector<std::string> saved;
    for (const InstanceData& instance : f.document.SaveScene().instances)
        saved.push_back(instance.id);
    CHECK(saved == std::vector<std::string>{ "f02b6d11", "a91f03c7", "4c0e88d2" });
    CHECK(f.history.HasUnsavedChanges());

    // Several, after a row: they keep their own order.
    REQUIRE(f.history.Execute(std::make_unique<ReorderInstancesCommand>(std::vector<std::string>{ "a91f03c7", "f02b6d11" }, "4c0e88d2", true), f.scene));
    CHECK(IdsInOrder(f.document) == std::vector<std::string>{ "4c0e88d2", "f02b6d11", "a91f03c7" });
    CHECK(f.history.NextUndo()->Name() == "Reorder 2 instances");

    REQUIRE(f.history.Undo(f.scene));
    CHECK(IdsInOrder(f.document) == std::vector<std::string>{ "f02b6d11", "a91f03c7", "4c0e88d2" });
    REQUIRE(f.history.Undo(f.scene));
    CHECK(IdsInOrder(f.document) == std::vector<std::string>{ "a91f03c7", "4c0e88d2", "f02b6d11" });
    CHECK_FALSE(f.history.HasUnsavedChanges());
    REQUIRE(f.history.Redo(f.scene));
    CHECK(IdsInOrder(f.document) == std::vector<std::string>{ "f02b6d11", "a91f03c7", "4c0e88d2" });

    // Nothing to do: dropped on itself, or where it already is.
    CHECK_FALSE(f.history.Execute(std::make_unique<ReorderInstancesCommand>(std::vector<std::string>{ "a91f03c7" }, "a91f03c7", true), f.scene));
    CHECK_FALSE(f.history.Execute(std::make_unique<ReorderInstancesCommand>(std::vector<std::string>{ "f02b6d11" }, "a91f03c7", false), f.scene));
    // A new instance still goes to the end.
    REQUIRE(f.history.Execute(std::make_unique<PlaceInstanceCommand>(kRockPrefab, At(float3(0.f)), "Place Rock"), f.scene));
    CHECK(IdsInOrder(f.document).back() == f.scene.Selection().back());
}

TEST_CASE("Removing an instance with a material of its own doesn't ask the viewer to work out render meshes again")
{
    // (Each coin the game destroyed cost about a second in the forest: 2026-10-21.)
    SceneFixture f;
    REQUIRE(f.history.Execute(std::make_unique<OverrideCommand>(
        std::vector<OverrideCommand::Change>{ { "4c0e88d2", "MaterialSlots#c77e", "Rock", Json::Value(kMoss.ToString()) } }, "Rock"), f.scene));
    const uint64_t look = f.document.LookVersion();
    const uint64_t structure = f.document.StructureVersion();
    f.document.RemoveInstance(f.document.FindInstance("4c0e88d2"));
    CHECK_FALSE(f.document.FindInstance("4c0e88d2"));
    CHECK(f.document.StructureVersion() != structure);
    CHECK(f.document.LookVersion() == look);
}

TEST_CASE("Editor camera: the set views look at the pivot from above, behind and the right; the isometric lens keeps the framing")
{
    EditorCamera camera;
    camera.LookAt(float3(3.f, 4.f, 10.f), float3(1.f, 0.f, 2.f));
    const float distance = camera.Distance();
    camera.SetDirection(0.f, -90.f);   // Top (1)
    CHECK(camera.Forward().y < -0.999f);
    CHECK(Near(camera.Pivot(), float3(1.f, 0.f, 2.f)));
    CHECK(camera.Distance() == doctest::Approx(distance));
    CHECK(std::isfinite(camera.Right().x));   // (short of straight down: "up" on screen stays defined)
    camera.SetDirection(0.f, 0.f);     // Back (2): from +Z, along -Z
    CHECK(Near(camera.Forward(), float3(0.f, 0.f, -1.f)));
    CHECK(camera.Position().z > camera.Pivot().z);
    camera.SetDirection(90.f, 0.f);    // Right (3): from +X, along -X
    CHECK(Near(camera.Forward(), float3(-1.f, 0.f, 0.f)));
    camera.SetDirection(45.f, -35.2644f);   // the isometric angle (4): the three axes equally foreshortened
    const float3 f = camera.Forward();
    CHECK(std::fabs(f.x) == doctest::Approx(std::fabs(f.y)).epsilon(1e-3));
    CHECK(std::fabs(f.y) == doctest::Approx(std::fabs(f.z)).epsilon(1e-3));

    // A narrow lens from further back: the pivot's plane as wide as before.
    camera.verticalFovDegrees = 50.f;
    const float before = camera.Distance() * std::tan(25.f * 3.14159265f / 180.f);
    camera.SetFieldOfViewKeepingFraming(1.5f);
    CHECK(camera.verticalFovDegrees == doctest::Approx(1.5f));
    CHECK(camera.Distance() * std::tan(0.75f * 3.14159265f / 180.f) == doctest::Approx(before));
    CHECK(Near(camera.Pivot(), float3(1.f, 0.f, 2.f)));
    camera.SetFieldOfViewKeepingFraming(50.f);
    CHECK(camera.Distance() * std::tan(25.f * 3.14159265f / 180.f) == doctest::Approx(before));
}

TEST_CASE("Create > Camera: its rotation makes it look the way the Scene view does, level")
{
    for (const float3 forward : { float3(0.f, 0.f, -1.f), float3(1.f, -0.3f, 0.2f), float3(-0.5f, 0.4f, 0.8f), float3(0.f, -1.f, 0.f) })
    {
        const float3 f = normalize(forward);
        const quat q = RotationFromEulerDegrees(CameraRotationDegrees(f));
        const float3 looks = applyQuat(q, float3(0.f, 0.f, 1.f));   // (a Camera looks along its +Z: decision 0017)
        INFO(f.x << " " << f.y << " " << f.z);
        CHECK(Near(looks, f));
        if (std::fabs(f.y) < 0.99f)
            CHECK(std::fabs(applyQuat(q, float3(1.f, 0.f, 0.f)).y) < 1e-3f);   // (no roll)
    }
}

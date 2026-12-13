// RayEngine - step 7 editor tests: the Hierarchy as a tree, reparenting by dragging rows, Groups,
// renaming, deleting and copying what hangs under an instance, editing a prefab instance's parts,
// and Add, Remove and Restore Component on instances. No window or GPU.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/Commands.h"
#include "editor/HierarchyRows.h"
#include "editor/PrefabUnpack.h"
#include "scene/ComponentReflection.h"

#include <algorithm>

using namespace ray;
using namespace donut::math;

namespace
{
    Guid G(const char* text) { return Guid::Parse(text).value(); }

    const Guid kTorchMesh = G("11111111111111111111111111111111");
    const Guid kFlameMesh = G("22222222222222222222222222222222");
    const Guid kWallMesh = G("33333333333333333333333333333333");
    const Guid kRockMesh = G("77777777777777777777777777777777");
    const Guid kWood = G("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1");
    const Guid kCharred = G("01db339bb1594679829e72cfe4a024af");
    const Guid kOak = G("c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3");

    const Guid kTorch = G("40b742116dfd439aa9befe89edd972ad");
    const Guid kWall = G("1aa5e680d5c74ec29d9726913c4beaab");
    const Guid kRock = G("77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b");
    const Guid kLantern = G("95ac49332f7f42fdaab5527684558acc");
    const Guid kLanternMesh = G("55555555555555555555555555555555");
    const Guid kGroup = BuiltinPrefabGuid(kGroupPrefab);

    ComponentData Component(const char* id, const char* field, const Guid& value)
    {
        ComponentData c{ id };
        c.fields[field] = value.ToString();
        return c;
    }

    PrefabEntityData Entity(const char* id, const char* name, const char* parent, std::vector<ComponentData> components,
        const float3& position = float3(0.f))
    {
        PrefabEntityData e;
        e.id = id;
        e.name = name;
        e.parent = parent;
        e.components = std::move(components);
        e.position = position;
        return e;
    }

    // Torch with a Flame; a Wall with a Torch (charred); a Rock with only a mesh.
    struct Fixture
    {
        SceneWorld world;
        SceneDocument document{ world };
        EditorScene scene{ world, document };
        CommandHistory history;

        Fixture()
        {
            PrefabFileData torch;
            torch.entities.push_back(Entity("7b20c4e1", "Torch", "",
                { Component("StaticMesh#1f3a", "mesh", kTorchMesh), Component("MaterialSlots#88c0", "Wood", kWood) }));
            torch.entities.push_back(Entity("c93d0a5f", "Flame", "7b20c4e1", { Component("StaticMesh#a7d2", "mesh", kFlameMesh), ComponentData{ "MaterialSlots#a7d3" } },
                float3(0.f, 0.45f, 0.f)));
            PrefabFileData wall;
            wall.entities.push_back(Entity("a3c51e09", "Wall", "", { Component("StaticMesh#5b1d", "mesh", kWallMesh), ComponentData{ "MaterialSlots#5b1e" } }));
            PrefabEntityData nested;
            nested.id = "5e7a91c0";
            nested.parent = "a3c51e09";
            nested.prefab = kTorch;
            nested.position = float3(0.8f, 1.6f, 0.15f);
            nested.edits.overrides["MaterialSlots#88c0"]["Wood"] = kCharred.ToString();
            wall.entities.push_back(nested);
            PrefabFileData rock;
            // The Rock: a Static Mesh without Materials (an invisible mesh), so Add Component > Materials has
            // something to add.
            rock.entities.push_back(Entity("e1f04c2a", "Rock", "", { Component("StaticMesh#5b1d", "mesh", kRockMesh) }));
            PrefabFileData lantern;
            lantern.entities.push_back(Entity("9d1e00aa", "Lantern", "",
                { Component("StaticMesh#77aa", "mesh", kLanternMesh), Component("MaterialSlots#3b3b", "Glass", kOak) }));
            document.SetPrefabs({ { kTorch, "Props/Torch.prefab", torch }, { kWall, "Walls/Wall.prefab", wall },
                { kRock, "Rocks/Rock.prefab", rock }, { kLantern, "Props/Lantern.prefab", lantern } });
            const auto prefabWarnings = document.TakeWarnings();   // the Rock isn't drawn (no Materials)
            REQUIRE(prefabWarnings.size() == 1);
            CHECK(prefabWarnings[0].find("isn't drawn") != std::string::npos);

            // Two walls, two rocks, and a Group.
            SceneFileData data;
            auto line = [&](const char* id, const Guid& prefab, const float3& position) {
                InstanceData l;
                l.id = id;
                l.prefab = prefab;
                l.position = position;
                data.instances.push_back(l);
            };
            line("a0000001", kWall, float3(0.f));
            line("a0000002", kWall, float3(5.f, 0.f, 0.f));
            line("a0000003", kRock, float3(1.f, 0.f, 1.f));
            line("a0000004", kRock, float3(2.f, 0.f, 2.f));
            line("a0000005", kGroup, float3(10.f, 0.f, 0.f));
            data.instances.back().name = "Group";
            document.LoadScene(data);
            world.UpdateTransforms();
            REQUIRE(document.TakeWarnings().empty());
        }

        flecs::entity At(const std::string& address) { return document.Find(address); }
        bool Run(std::unique_ptr<Command> command) { return history.Execute(std::move(command), scene); }
        float3 World(const std::string& address) { return document.WorldOf(At(address)).m_translation; }

        // The Hierarchy's entries, as the editor builds them.
        std::vector<HierarchyEntry> Entries()
        {
            std::vector<HierarchyEntry> entries;
            for (flecs::entity line : document.InstancesInOrder())
            {
                HierarchyEntry entry;
                entry.id = line.get<InstanceInfo>().id;
                entry.name = SceneDocument::NameOf(line);
                entry.parent = document.ParentAddress(line);
                entry.hasChildren = !document.ChildParts(line).empty() || !document.ChildInstances(line).empty();
                entries.push_back(entry);
            }
            return entries;
        }
        HierarchyParts Parts()
        {
            return [this](const std::string& address) {
                std::vector<HierarchyEntry> parts;
                for (flecs::entity part : document.ChildParts(At(address)))
                {
                    HierarchyEntry entry;
                    entry.id = document.AddressOf(part);
                    entry.name = SceneDocument::NameOf(part);
                    entry.hasChildren = !document.ChildParts(part).empty() || !document.ChildInstances(part).empty();
                    parts.push_back(entry);
                }
                return parts;
            };
        }
        std::vector<std::string> Rows(const std::unordered_set<std::string>& expanded, const std::string& filter = "")
        {
            const std::vector<HierarchyEntry> entries = Entries();
            const HierarchyRows rows = BuildHierarchyTree(entries, filter, expanded, Parts());
            std::vector<std::string> shown;
            for (const HierarchyRow& row : rows.rows)
                shown.push_back(std::string(size_t(row.depth) * 2, ' ') + RowEntry(rows, entries, row)->name);
            return shown;
        }
    };
}

TEST_CASE("Hierarchy tree: top-level instances in file order, closed; opened, a prefab's parts and then what hangs under it")
{
    Fixture f;
    REQUIRE(f.document.SetParent(f.At("a0000003"), "a0000005", true));
    REQUIRE(f.document.SetParent(f.At("a0000004"), "a0000001/5e7a91c0", true));
    CHECK(f.Rows({}) == std::vector<std::string>{ "Wall", "Wall", "Group" });
    CHECK(f.Rows({ "a0000005" }) == std::vector<std::string>{ "Wall", "Wall", "Group", "  Rock" });
    CHECK(f.Rows({ "a0000001" }) == std::vector<std::string>{ "Wall", "  Torch", "Wall", "Group" });
    CHECK(f.Rows({ "a0000001", "a0000001/5e7a91c0" })
        == std::vector<std::string>{ "Wall", "  Torch", "    Flame", "    Rock", "Wall", "Group" });
    // Searching: a flat list of matching instances (not parts), as Unity.
    CHECK(f.Rows({}, "rock") == std::vector<std::string>{ "Rock", "Rock" });
    // Ranges and arrow keys run over the rows shown, parts included.
    const std::vector<HierarchyEntry> entries = f.Entries();
    const HierarchyRows rows = BuildHierarchyTree(entries, "", { "a0000001" }, f.Parts());
    CHECK(VisibleInstanceIds(rows, entries) == std::vector<std::string>{ "a0000001", "a0000001/5e7a91c0", "a0000002", "a0000005" });
}

TEST_CASE("Parent: dragging instances onto a row hangs them under it, keeping their place in the world; one undo step")
{
    Fixture f;
    const float3 before = f.World("a0000003");
    REQUIRE(f.Run(std::make_unique<ParentInstancesCommand>(std::vector<std::string>{ "a0000003", "a0000004" }, "a0000005")));
    CHECK(f.history.NextUndo()->Name() == "Move 2 instances into Group");
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000005");
    CHECK(length(f.World("a0000003") - before) < 1e-4f);
    CHECK(f.document.GetPlacement(f.At("a0000003")).position.x == doctest::Approx(-9.f));
    CHECK(f.history.HasUnsavedChanges());
    // Saved as a parent field; they become the Group's last children, so they move to the end of
    // the file (siblings show in file order).
    const SceneFileData saved = f.document.SaveScene();
    CHECK(saved.instances[3].id == "a0000003");
    CHECK(saved.instances[3].parent == "a0000005");

    f.history.Undo(f.scene);
    CHECK(f.document.ParentAddress(f.At("a0000003")).empty());
    CHECK(f.document.GetPlacement(f.At("a0000003")).position.x == doctest::Approx(1.f));
    f.history.Redo(f.scene);
    CHECK(f.document.ParentAddress(f.At("a0000004")) == "a0000005");

    // Onto a part of an instance (a wall's torch), and back to the top level.
    REQUIRE(f.Run(std::make_unique<ParentInstancesCommand>(std::vector<std::string>{ "a0000003" }, "a0000002/5e7a91c0")));
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000002/5e7a91c0");
    REQUIRE(f.Run(std::make_unique<ParentInstancesCommand>(std::vector<std::string>{ "a0000003" }, "")));
    CHECK(f.history.NextUndo()->Name() == "Move 1 instance to the top level");
    CHECK(length(f.World("a0000003") - before) < 1e-4f);
}

TEST_CASE("Parent: dropped between rows they become siblings at that spot; parts and loops are refused")
{
    Fixture f;
    REQUIRE(f.Run(std::make_unique<ParentInstancesCommand>(std::vector<std::string>{ "a0000003" }, "a0000005")));
    // a0000004 dropped just before a0000003, inside the Group.
    REQUIRE(f.Run(std::make_unique<ParentInstancesCommand>(std::vector<std::string>{ "a0000004" }, "a0000005", "a0000003", false)));
    CHECK(f.Rows({ "a0000005" }) == std::vector<std::string>{ "Wall", "Wall", "Group", "  Rock", "  Rock" });
    const auto children = f.document.ChildInstances(f.At("a0000005"));
    REQUIRE(children.size() == 2);
    CHECK(children[0].get<InstanceInfo>().id == "a0000004");
    f.history.Undo(f.scene);
    CHECK(f.document.ParentAddress(f.At("a0000004")).empty());
    CHECK(f.document.InstancesInOrder()[2].get<InstanceInfo>().id == "a0000004");   // its old place in the file

    // A part can't be moved out of its prefab; a Group can't go inside what it holds.
    // (Run directly: the history doesn't keep a command that did nothing.)
    ParentInstancesCommand part(std::vector<std::string>{ "a0000001/5e7a91c0" }, "a0000005");
    CHECK_FALSE(part.Do(f.scene));
    CHECK(part.Refused().find("parts of a prefab") != std::string::npos);
    ParentInstancesCommand loop(std::vector<std::string>{ "a0000005" }, "a0000003");
    CHECK_FALSE(loop.Do(f.scene));
    CHECK(loop.Refused().find("itself") != std::string::npos);
}

TEST_CASE("Delete: what hangs under an instance goes with it, counted in the name; undo brings it all back")
{
    Fixture f;
    REQUIRE(f.document.SetParent(f.At("a0000003"), "a0000005", true));
    REQUIRE(f.document.SetParent(f.At("a0000004"), "a0000001/5e7a91c0", true));
    REQUIRE(f.Run(std::make_unique<SelectCommand>(std::vector<std::string>{ "a0000005" })));
    REQUIRE(f.Run(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "a0000005", "a0000001" })));
    CHECK(f.history.NextUndo()->Name() == "Delete 2 instances and 2 children");
    CHECK(f.document.InstanceCount() == 1);
    CHECK(f.scene.Selection().empty());
    f.history.Undo(f.scene);
    CHECK(f.document.InstanceCount() == 5);
    CHECK(f.document.ParentAddress(f.At("a0000004")) == "a0000001/5e7a91c0");
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000005");
    CHECK(f.scene.Selection() == std::vector<std::string>{ "a0000005" });

    // A part of a prefab can't be deleted on an instance (switch it off instead): left alone.
    DeleteInstancesCommand part(std::vector<std::string>{ "a0000001/5e7a91c0" });
    CHECK_FALSE(part.Do(f.scene));
    CHECK(part.SkippedParts() == 1);
}

TEST_CASE("Duplicate and paste: copies bring copies of what hangs under them, hung under the copies")
{
    Fixture f;
    REQUIRE(f.document.SetParent(f.At("a0000003"), "a0000005", true));
    REQUIRE(f.document.SetParent(f.At("a0000004"), "a0000005", true));
    REQUIRE(f.Run(std::make_unique<DuplicateInstancesCommand>(std::vector<std::string>{ "a0000005" })));
    CHECK(f.history.NextUndo()->Name() == "Duplicate");
    CHECK(f.document.InstanceCount() == 8);
    REQUIRE(f.scene.Selection().size() == 1);
    const flecs::entity copy = f.At(f.scene.Selection()[0]);
    CHECK(f.document.ChildInstances(copy).size() == 2);
    CHECK(f.document.ChildInstances(f.At("a0000005")).size() == 2);   // the originals stay put
    f.history.Undo(f.scene);
    CHECK(f.document.InstanceCount() == 5);

    // Copied, then the original Group deleted: pasted copies still hang under the pasted Group.
    std::vector<SceneDocument::Snapshot> clipboard = { f.document.TakeSnapshot(f.At("a0000005")) };
    for (flecs::entity line : f.document.Descendants(f.At("a0000005")))
        clipboard.push_back(f.document.TakeSnapshot(line));
    REQUIRE(f.Run(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "a0000005" })));
    REQUIRE(f.Run(std::make_unique<DuplicateInstancesCommand>(clipboard)));
    const flecs::entity pasted = f.At(f.scene.Selection().at(0));
    CHECK(f.document.ChildInstances(pasted).size() == 2);
    CHECK(f.document.TakeWarnings().empty());

    // A rock that hung under a wall's torch, pasted after the wall was deleted: at the top level.
    REQUIRE(f.Run(std::make_unique<PlaceInstanceCommand>(kRock, SceneDocument::Placement{}, "Place Rock", "a0000001/5e7a91c0")));
    const std::vector<SceneDocument::Snapshot> rock = { f.document.TakeSnapshot(f.At(f.scene.Selection().at(0))) };
    REQUIRE(f.Run(std::make_unique<DeleteInstancesCommand>(std::vector<std::string>{ "a0000001" })));
    REQUIRE(f.Run(std::make_unique<DuplicateInstancesCommand>(rock)));
    CHECK(f.document.ParentAddress(f.At(f.scene.Selection().at(0))).empty());
}

TEST_CASE("Create Empty Group: \"Group\", numbered when taken, at the origin, selected; renaming it and parts; undo")
{
    Fixture f;
    CHECK(UniqueInstanceName(f.document, "Group") == "Group 1");   // the fixture has a Group
    auto place = std::make_unique<PlaceInstanceCommand>(kGroup, SceneDocument::Placement{}, "Create Empty Group", "",
        UniqueInstanceName(f.document, "Group"));
    const PlaceInstanceCommand* placed = place.get();
    REQUIRE(f.Run(std::move(place)));
    const std::string id = placed->PlacedId();
    CHECK(SceneDocument::NameOf(f.At(id)) == "Group 1");
    CHECK(f.scene.Selection() == std::vector<std::string>{ id });
    CHECK(UniqueInstanceName(f.document, "Group") == "Group 2");
    CHECK(f.document.SaveScene().instances.back().prefabPath.empty());   // built-ins have no file

    REQUIRE(f.Run(std::make_unique<RenameCommand>(id, "Cliffs")));
    CHECK(SceneDocument::NameOf(f.At(id)) == "Cliffs");
    f.history.Undo(f.scene);
    CHECK(SceneDocument::NameOf(f.At(id)) == "Group 1");

    // A part renamed: an override on its scene line; "" goes back to the prefab's name.
    REQUIRE(f.Run(std::make_unique<RenameCommand>("a0000001/5e7a91c0", "Left Torch")));
    CHECK(SceneDocument::NameOf(f.At("a0000001/5e7a91c0")) == "Left Torch");
    REQUIRE(f.Run(std::make_unique<RenameCommand>("a0000001/5e7a91c0", "")));
    CHECK(SceneDocument::NameOf(f.At("a0000001/5e7a91c0")) == "Torch");
    CHECK(f.document.GetEdits(f.At("a0000001")).overrides.empty());

    // A prefab dropped on a row: hung under it, at its pivot.
    REQUIRE(f.Run(std::make_unique<PlaceInstanceCommand>(kRock, SceneDocument::Placement{}, "Place Rock", "a0000002/5e7a91c0")));
    const std::string rock = f.scene.Selection().at(0);
    CHECK(f.document.ParentAddress(f.At(rock)) == "a0000002/5e7a91c0");
    CHECK(length(f.World(rock) - float3(5.8f, 1.6f, 0.15f)) < 1e-4f);
}

TEST_CASE("Parts: moving, overriding and switching off a wall's torch are overrides on the wall; undo takes them back")
{
    Fixture f;
    const std::string torch = "a0000001/5e7a91c0";
    SceneDocument::Placement placement = f.document.GetPlacement(f.At(torch));
    SceneDocument::Placement moved = placement;
    moved.position.y = 2.f;
    REQUIRE(f.Run(std::make_unique<SetPlacementCommand>(std::vector<SetPlacementCommand::Change>{ { torch, placement, moved } })));
    CHECK(f.document.GetEdits(f.At("a0000001")).overrides.count("5e7a91c0"));
    f.history.Undo(f.scene);
    CHECK(f.document.GetEdits(f.At("a0000001")).overrides.empty());

    REQUIRE(f.Run(std::make_unique<OverrideCommand>(
        std::vector<OverrideCommand::Change>{ { torch, "MaterialSlots#88c0", "Wood", kOak.ToString() } }, "Wood")));
    CHECK(f.At(torch).get<MaterialSlots>().slots.at("Wood") == kOak);
    CHECK(f.document.GetEdits(f.At("a0000001")).overrides.count("5e7a91c0/MaterialSlots#88c0"));
    f.history.Undo(f.scene);
    CHECK(f.At(torch).get<MaterialSlots>().slots.at("Wood") == kCharred);

    REQUIRE(f.Run(std::make_unique<SetActiveCommand>(std::vector<std::string>{ torch + "/c93d0a5f" }, false)));
    CHECK_FALSE(SceneDocument::IsActive(f.At(torch + "/c93d0a5f")));
    f.history.Undo(f.scene);
    CHECK(SceneDocument::IsActive(f.At(torch + "/c93d0a5f")));
}

TEST_CASE("Add, Remove and Restore Component: one step each over the selection, overrides erased and counted, undo exact")
{
    Fixture f;
    // Add Materials to two rocks (their prefab has none).
    REQUIRE(f.Run(std::make_unique<ComponentCommand>(ComponentCommand::Action::Add, std::vector<std::string>{ "a0000003", "a0000004" },
        "MaterialSlots", "Materials")));
    CHECK(f.history.NextUndo()->Name() == "Add Materials on 2 instances");
    const auto view = InspectInstance(f.At("a0000003"), nullptr);
    REQUIRE(view.size() == 2);
    CHECK(view[1].added);
    // Its field set through the Inspector's edit (an OverrideCommand on the added component).
    REQUIRE(f.Run(std::make_unique<OverrideCommand>(
        std::vector<OverrideCommand::Change>{ { "a0000003", view[1].componentId, "Rock", kOak.ToString() } }, "Rock")));
    CHECK(f.At("a0000003").get<MaterialSlots>().slots.at("Rock") == kOak);
    f.history.Undo(f.scene);
    CHECK(f.At("a0000003").get<MaterialSlots>().slots.count("Rock") == 0);
    f.history.Redo(f.scene);
    const std::string id = view[1].componentId;
    f.history.Undo(f.scene);
    f.history.Undo(f.scene);   // the Add
    CHECK(InspectInstance(f.At("a0000003"), nullptr).size() == 1);
    f.history.Redo(f.scene);
    CHECK(InspectInstance(f.At("a0000003"), nullptr)[1].componentId == id);   // redo: the same ID

    // Remove the wall's torch's Materials, which an override changes: erased, counted, restorable.
    const std::string torch = "a0000001/5e7a91c0";
    std::string error;
    REQUIRE(f.document.SetOverride(f.At(torch), "MaterialSlots#88c0", "Wood", kOak.ToString(), error));
    auto remove = std::make_unique<ComponentCommand>(ComponentCommand::Action::Remove, std::vector<std::string>{ torch }, "MaterialSlots",
        "Materials");
    const ComponentCommand* removed = remove.get();
    REQUIRE(f.Run(std::move(remove)));
    CHECK(removed->ErasedOverrides() == 1);
    CHECK(SceneDocument::IsRemoved(f.At(torch), "MaterialSlots#88c0"));
    REQUIRE(f.Run(std::make_unique<ComponentCommand>(ComponentCommand::Action::Restore, std::vector<std::string>{ torch }, "MaterialSlots",
        "Materials")));
    CHECK(f.At(torch).get<MaterialSlots>().slots.at("Wood") == kCharred);   // the Wall's value; the override went
    f.history.Undo(f.scene);
    f.history.Undo(f.scene);
    CHECK(f.At(torch).get<MaterialSlots>().slots.at("Wood") == kOak);       // the override is back

    // Nothing to remove: refused with a reason.
    ComponentCommand nothing(ComponentCommand::Action::Remove, std::vector<std::string>{ "a0000005" }, "StaticMesh", "Static Mesh");
    CHECK_FALSE(nothing.Do(f.scene));
    CHECK_FALSE(nothing.Refused().empty());
}

TEST_CASE("Replace prefab: what hangs under the instance stays; added and removed components are left out and counted")
{
    Fixture f;
    REQUIRE(f.document.SetParent(f.At("a0000003"), "a0000001", true));
    std::string error;
    f.document.RemoveComponent(f.At("a0000001"), "MaterialSlots#5b1e");
    auto replace = std::make_unique<ReplacePrefabCommand>(std::vector<std::string>{ "a0000001" }, kRock, "Rock");
    const ReplacePrefabCommand* command = replace.get();
    REQUIRE(f.Run(std::move(replace)));
    CHECK(command->DroppedOverrides() == 1);
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000001");
    f.history.Undo(f.scene);
    CHECK(f.At("a0000001/5e7a91c0"));
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000001");
    CHECK(f.document.GetEdits(f.At("a0000001")).removed.size() == 1);
}

TEST_CASE("Swap a nested prefab: the Wall's Torch becomes a Lantern on one wall; overrides carried by type or counted; what's inside moves out; undo exact")
{
    Fixture f;
    std::string error;
    // This wall's torch: its wood overridden (carried to the Lantern's Materials), its flame
    // switched off (dropped: the Lantern has no flame), and a rock hung on the flame (moved out).
    REQUIRE(f.document.SetOverride(f.At("a0000001/5e7a91c0"), "MaterialSlots#88c0", "Wood", kOak.ToString(), error));
    f.document.SetActive(f.At("a0000001/5e7a91c0/c93d0a5f"), false);
    REQUIRE(f.document.SetParent(f.At("a0000003"), "a0000001/5e7a91c0/c93d0a5f", true));
    f.world.UpdateTransforms();
    const float3 rockWorld = f.World("a0000003");
    const InstanceEdits before = f.document.GetEdits(f.At("a0000001"));

    auto swap = std::make_unique<SwapNestedPrefabCommand>(std::vector<std::string>{ "a0000001/5e7a91c0" }, kLantern, "Lantern");
    const SwapNestedPrefabCommand* command = swap.get();
    REQUIRE(f.Run(std::move(swap)));
    CHECK(f.history.NextUndo()->Name() == "Swap to Lantern");
    CHECK(command->DroppedOverrides() == 1);
    CHECK(command->MovedOut() == 1);
    const InstanceEdits after = f.document.GetEdits(f.At("a0000001"));
    CHECK(after.overrides.at("5e7a91c0")["prefab"].asString() == kLantern.ToString());
    CHECK(after.overrides.at("5e7a91c0/MaterialSlots#3b3b")["Wood"].asString() == kOak.ToString());
    CHECK_FALSE(after.overrides.count("5e7a91c0/c93d0a5f"));
    CHECK_FALSE(f.At("a0000001/5e7a91c0/c93d0a5f"));
    CHECK(f.document.ParentAddress(f.At("a0000003")).empty());
    f.world.UpdateTransforms();
    CHECK(length(f.World("a0000003") - rockWorld) < 1e-4f);
    CHECK(f.At("a0000002/5e7a91c0/c93d0a5f"));   // the other wall keeps its torch

    // Undo: the torch, its overrides, and the rock on its flame, exactly.
    f.history.Undo(f.scene);
    CHECK(f.document.GetEdits(f.At("a0000001")).overrides == before.overrides);
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000001/5e7a91c0/c93d0a5f");
    f.world.UpdateTransforms();
    CHECK(length(f.World("a0000003") - rockWorld) < 1e-4f);
    f.history.Redo(f.scene);
    CHECK(f.document.GetEdits(f.At("a0000001")).overrides.at("5e7a91c0")["prefab"].asString() == kLantern.ToString());

    // Swapping back to the Wall's own Torch takes the swap out (placement and name overrides stay).
    REQUIRE(f.Run(std::make_unique<SwapNestedPrefabCommand>(std::vector<std::string>{ "a0000001/5e7a91c0" }, kTorch, "Torch")));
    CHECK_FALSE(f.document.GetEdits(f.At("a0000001")).overrides.count("5e7a91c0"));
    CHECK(f.At("a0000001/5e7a91c0/c93d0a5f"));

    // Refused: the flame is part of the Torch, not a nested prefab; a Wall can't go inside a Wall.
    std::string why;
    auto flame = std::make_unique<SwapNestedPrefabCommand>(std::vector<std::string>{ "a0000001/5e7a91c0/c93d0a5f" }, kLantern, "Lantern");
    flame->ReportTo(&why);
    CHECK_FALSE(f.Run(std::move(flame)));
    CHECK(why.find("not a nested prefab") != std::string::npos);
    auto loop = std::make_unique<SwapNestedPrefabCommand>(std::vector<std::string>{ "a0000001/5e7a91c0" }, kWall, "Wall");
    loop->ReportTo(&why);
    CHECK_FALSE(f.Run(std::move(loop)));
    CHECK(why.find("can't go inside") != std::string::npos);
    CHECK(f.document.TakeWarnings().empty());
}

TEST_CASE("Create Prefab from a Group (a Hierarchy row dropped on the Explorer): one instance of it replaces the Group and what's in it; undo brings them back")
{
    Fixture f;
    const Guid kShelf = G("cc33cc33cc33cc33cc33cc33cc33cc33");
    REQUIRE(f.document.SetParent(f.At("a0000003"), "a0000005", true));
    REQUIRE(f.document.SetParent(f.At("a0000001"), "a0000005", true));
    f.world.UpdateTransforms();
    const float3 torch = f.World("a0000001/5e7a91c0");
    const flecs::entity group = f.At("a0000005");
    PrefabFileData data;
    std::string error;
    REQUIRE(f.document.MakePrefabFrom(group, "Shelf", data, error));
    f.document.SetPrefab(kShelf, "Props/Shelf.prefab", data);
    f.document.TakeWarnings();

    const SceneDocument::Snapshot before = f.document.TakeSnapshot(group);
    std::vector<SceneDocument::Snapshot> below;
    for (flecs::entity e : f.document.Descendants(group))
        below.push_back(f.document.TakeSnapshot(e));
    SceneDocument::Snapshot after;
    after.order = before.order;
    after.data.id = before.data.id;
    after.data.prefab = kShelf;
    after.data.position = before.data.position;
    REQUIRE(f.Run(std::make_unique<ReplaceInstanceCommand>("Create Prefab Shelf", before, below, after)));
    f.world.UpdateTransforms();
    CHECK(f.document.InstanceCount() == 3);   // a0000002, a0000004, the shelf
    CHECK(f.scene.Selection() == std::vector<std::string>{ "a0000005" });
    CHECK_FALSE(f.At("a0000005").has<InstanceDetails>());
    CHECK(length(f.World("a0000005/a0000001/5e7a91c0") - torch) < 1e-4f);

    f.history.Undo(f.scene);
    f.world.UpdateTransforms();
    CHECK(f.document.InstanceCount() == 5);
    CHECK(f.document.ParentAddress(f.At("a0000001")) == "a0000005");
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000005");
    CHECK(length(f.World("a0000001/5e7a91c0") - torch) < 1e-4f);
    f.history.Redo(f.scene);
    CHECK(f.document.InstanceCount() == 3);
    CHECK(f.document.TakeWarnings().empty());
}

TEST_CASE("The built-in Group is shown as Empty; files keep its name")
{
    CHECK(std::string(BuiltinDisplayName(kGroupPrefab)) == "Empty");
    CHECK(BuiltinDisplayName("Cube") == "Cube");
    CHECK(PrefabReference(BuiltinPrefabGuid(kGroupPrefab)) == "builtin:Group");   // (scenes made before read the same)
}

namespace
{
    // A field's value as an object has it (its override, or its prefab's), through the Inspector's view.
    Json::Value Value(flecs::entity entity, const char* type, const char* field)
    {
        for (const ComponentView& component : InspectInstance(entity, nullptr))
            if (component.type == type)
                for (const FieldView& f : component.fields)
                    if (f.name == field)
                        return f.value;
        return Json::Value();
    }
}

TEST_CASE("Apply Overrides to Prefab: the instance's change becomes the prefab's (every wall has it), the instance changes nothing; undo puts both back")
{
    Fixture f;
    std::string error;
    REQUIRE(f.document.SetOverride(f.At("a0000001/5e7a91c0"), "MaterialSlots#88c0", "Wood", kOak.ToString(), error));
    CHECK(Value(f.At("a0000002/5e7a91c0"), "MaterialSlots", "Wood") == kCharred.ToString());

    // What the editor does: the Wall's file with the change folded in, written; the instance made clean.
    // (The fixture's Wall file, as the editor would read it.)
    PrefabFileData wallBefore;
    wallBefore.entities.push_back(Entity("a3c51e09", "Wall", "", { Component("StaticMesh#5b1d", "mesh", kWallMesh), ComponentData{ "MaterialSlots#5b1e" } }));
    PrefabEntityData nested;
    nested.id = "5e7a91c0";
    nested.parent = "a3c51e09";
    nested.prefab = kTorch;
    nested.position = float3(0.8f, 1.6f, 0.15f);
    nested.edits.overrides["MaterialSlots#88c0"]["Wood"] = kCharred.ToString();
    wallBefore.entities.push_back(nested);
    PrefabFileData wallAfter;
    REQUIRE(f.document.FoldIntoPrefab(f.At("a0000001"), wallBefore, wallAfter, error));

    const SceneDocument::Snapshot was = f.document.TakeSnapshot(f.At("a0000001"));
    SceneDocument::Snapshot clean;
    clean.order = was.order;
    clean.data.id = was.data.id;
    clean.data.prefab = kWall;
    clean.data.position = was.data.position;
    int writes = 0;
    auto write = [&](const Guid& guid, const PrefabFileData& data) {
        ++writes;
        f.document.SetPrefab(guid, "Walls/Wall.prefab", data);
        return true;
    };
    REQUIRE(f.Run(std::make_unique<ApplyToPrefabCommand>("Apply", kWall, wallBefore, wallAfter, write,
        std::make_unique<ReplaceInstanceCommand>("Apply", was, std::vector<SceneDocument::Snapshot>{}, clean))));
    CHECK(writes == 1);
    CHECK(f.document.GetEdits(f.At("a0000001")).Empty());
    CHECK(Value(f.At("a0000001/5e7a91c0"), "MaterialSlots", "Wood") == kOak.ToString());
    CHECK(Value(f.At("a0000002/5e7a91c0"), "MaterialSlots", "Wood") == kOak.ToString());   // (the other wall too)

    f.history.Undo(f.scene);
    CHECK(writes == 2);
    CHECK(Value(f.At("a0000002/5e7a91c0"), "MaterialSlots", "Wood") == kCharred.ToString());
    CHECK(Value(f.At("a0000001/5e7a91c0"), "MaterialSlots", "Wood") == kOak.ToString());   // (its own override again)
    CHECK_FALSE(f.document.GetEdits(f.At("a0000001")).Empty());
}

TEST_CASE("Unpack Prefab: a wall becomes an Empty with its components and its Torch an instance of its own (charred kept); what hung inside stays; undo exact")
{
    Fixture f;
    // A rock hung from the wall's torch, which unpacking turns into a line of its own.
    REQUIRE(f.document.SetParent(f.At("a0000003"), "a0000001/5e7a91c0", true));
    f.world.UpdateTransforms();
    const float3 torch = f.World("a0000001/5e7a91c0");
    const float3 rock = f.World("a0000003");

    PrefabFileData wall;
    wall.entities.push_back(Entity("a3c51e09", "Wall", "", { Component("StaticMesh#5b1d", "mesh", kWallMesh), ComponentData{ "MaterialSlots#5b1e" } }));
    PrefabEntityData nested;
    nested.id = "5e7a91c0";
    nested.parent = "a3c51e09";
    nested.prefab = kTorch;
    nested.position = float3(0.8f, 1.6f, 0.15f);
    nested.edits.overrides["MaterialSlots#88c0"]["Wood"] = kCharred.ToString();
    wall.entities.push_back(nested);
    PrefabFileData folded;
    std::string error;
    REQUIRE(f.document.FoldIntoPrefab(f.At("a0000001"), wall, folded, error));

    const flecs::entity line = f.At("a0000001");
    const SceneDocument::Snapshot was = f.document.TakeSnapshot(line);
    std::vector<SceneDocument::Snapshot> inside;
    for (flecs::entity e : f.document.Descendants(line))
        inside.push_back(f.document.TakeSnapshot(e));
    UnpackedLines lines;
    REQUIRE(UnpackLines(was, inside, folded, "Wall", f.document.NextOrder(), [] { return std::string("b0000001"); }, lines, error));
    CHECK(lines.top.data.prefab == kGroup);
    CHECK(lines.top.data.name == "Wall");
    REQUIRE(lines.top.data.added.count("00000000"));
    CHECK(lines.top.data.added["00000000"].isMember("StaticMesh#5b1d"));
    REQUIRE(lines.below.size() == 2);   // the Torch, then the rock that hung from it
    CHECK(lines.below[0].data.id == "b0000001");
    CHECK(lines.below[0].data.prefab == kTorch);
    CHECK(lines.below[0].data.parent == "a0000001");
    CHECK(lines.below[1].data.id == "a0000003");
    CHECK(lines.below[1].data.parent == "b0000001");

    REQUIRE(f.Run(std::make_unique<ReplaceInstanceCommand>("Unpack Wall", was, inside, lines.top, lines.below)));
    f.world.UpdateTransforms();
    CHECK(f.At("a0000001").get<InstanceInfo>().prefab == kGroup);
    CHECK(SceneDocument::NameOf(f.At("a0000001")) == "Wall");
    CHECK(length(f.World("b0000001") - torch) < 1e-4f);
    CHECK(length(f.World("a0000003") - rock) < 1e-4f);
    CHECK(Value(f.At("b0000001"), "MaterialSlots", "Wood") == kCharred.ToString());   // (the Wall's change on its Torch kept)
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "b0000001");
    CHECK(f.document.TakeWarnings().empty());

    f.history.Undo(f.scene);
    f.world.UpdateTransforms();
    CHECK(f.At("a0000001").get<InstanceInfo>().prefab == kWall);
    CHECK_FALSE(f.At("b0000001"));
    CHECK(f.document.ParentAddress(f.At("a0000003")) == "a0000001/5e7a91c0");
    CHECK(length(f.World("a0000003") - rock) < 1e-4f);
}

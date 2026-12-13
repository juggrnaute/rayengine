// RayEngine - checks on flecs's prefab behaviour that the engine's prefab model relies on.
// If a flecs update changes any of this, these tests say so before anything else breaks.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "scene/Flecs.h"

namespace
{
    struct Brightness { float value; };   // a value instances should inherit live from the prefab
    struct Health { float value; };       // a value each instance should own its own copy of
}

TEST_CASE("flecs: an instance created from a prefab gets the prefab's values")
{
    flecs::world world;
    flecs::entity rock = world.prefab("Rock").set<Health>({ 10.0f });
    flecs::entity instance = world.entity().is_a(rock);

    CHECK(instance.get<Health>().value == doctest::Approx(10.0f));
}

TEST_CASE("flecs: by default an instance copies the value, so prefab edits do not reach it")
{
    // flecs's default (OnInstantiate = Override) copies the component into each instance.
    flecs::world world;
    flecs::entity rock = world.prefab("Rock").set<Health>({ 10.0f });
    flecs::entity instance = world.entity().is_a(rock);

    rock.set<Health>({ 50.0f });
    CHECK(instance.get<Health>().value == doctest::Approx(10.0f));
}

TEST_CASE("flecs: with the Inherit trait, instances share the prefab's value until they override it")
{
    // This is the behaviour RayEngine prefabs need: edit the prefab, every instance updates,
    // except instances that set their own value.
    flecs::world world;
    world.component<Brightness>().add(flecs::OnInstantiate, flecs::Inherit);

    flecs::entity lamp = world.prefab("Lamp").set<Brightness>({ 1.0f });
    flecs::entity a = world.entity().is_a(lamp);
    flecs::entity b = world.entity().is_a(lamp);

    lamp.set<Brightness>({ 2.0f });
    CHECK(a.get<Brightness>().value == doctest::Approx(2.0f));
    CHECK(b.get<Brightness>().value == doctest::Approx(2.0f));

    // Overriding on one instance does not touch the prefab or the other instance.
    b.set<Brightness>({ 5.0f });
    lamp.set<Brightness>({ 3.0f });
    CHECK(a.get<Brightness>().value == doctest::Approx(3.0f));
    CHECK(b.get<Brightness>().value == doctest::Approx(5.0f));

    // Removing the override reverts the instance to the prefab's value.
    b.remove<Brightness>();
    CHECK(b.get<Brightness>().value == doctest::Approx(3.0f));
    CHECK(b.owns<Brightness>() == false);
}

TEST_CASE("flecs: instances of one prefab share a single storage table")
{
    // The spec's fragmentation warning: "instance of this prefab" must not create a table per
    // prefab target times per instance. Instances of the same prefab with the same components
    // land in the same table.
    flecs::world world;
    world.component<Brightness>().add(flecs::OnInstantiate, flecs::Inherit);
    flecs::entity lamp = world.prefab("Lamp").set<Brightness>({ 1.0f });

    flecs::entity a = world.entity().is_a(lamp);
    flecs::entity b = world.entity().is_a(lamp);
    CHECK(a.table() == b.table());
}

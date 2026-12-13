// RayEngine - ray::Ref (a component kept between frames) and ray::Scene::First's order, against a
// stand-in engine (the public headers alone: the engine's own scene headers share their names).
// Copyright (c) 2026 RayEngine contributors.

#include "rayengine/RayEngine.h"

#include <doctest/doctest.h>

#include <cstring>
#include <string>

using namespace ray;

namespace
{
    // Two lamps (ids 1 and 2); the second can be destroyed or lose its light.
    struct Stand
    {
        ray::PointLight lights[3];
        bool alive[3] = { false, true, true };
        bool hasLight[3] = { false, true, true };
        int lookups = 0;
    } g_stand;

    int Alive(void*, uint64_t id) { return id < 3 && g_stand.alive[id] ? 1 : 0; }
    void* Component(void*, uint64_t id, const char* type, int)
    {
        ++g_stand.lookups;
        if (id >= 3 || !g_stand.alive[id] || !g_stand.hasLight[id] || std::string(type) != "engine:PointLight")
            return nullptr;
        return &g_stand.lights[id];
    }
    uint64_t FindWith(void*, const char* type) { return std::string(type) == "engine:PointLight" ? 1 : 0; }
}

TEST_CASE("Ref: the component on a kept object, looked up each use; empty once the object or its component is gone")
{
    detail::EngineApi api;
    std::memset(&api, 0, sizeof api);
    api.alive = &Alive;
    api.component = &Component;
    api.findWith = &FindWith;
    const detail::EngineApi* before = detail::g_api;
    detail::g_api = &api;
    g_stand.lights[1].intensity = 5.f;
    g_stand.lights[2].intensity = 9.f;

    Ref<ray::PointLight> empty;
    CHECK_FALSE(empty);
    CHECK(empty.Get() == nullptr);

    // First: what the engine finds first (the Hierarchy's order), as Find.
    const Object found = Scene::First<ray::PointLight>();
    CHECK(found == Object(1));
    CHECK(ray::Find<ray::PointLight>() == &g_stand.lights[1]);

    Ref<ray::PointLight> kept = found;
    REQUIRE(kept);
    CHECK(kept->intensity == doctest::Approx(5.f));
    CHECK(kept.GetObject() == found);
    // Every use asks again (nothing kept but the object).
    const int lookups = g_stand.lookups;
    kept->intensity = 6.f;
    CHECK(g_stand.lookups == lookups + 1);
    CHECK(g_stand.lights[1].intensity == doctest::Approx(6.f));

    kept = Object(2);
    CHECK(kept->intensity == doctest::Approx(9.f));
    g_stand.hasLight[2] = false;   // its light removed
    CHECK_FALSE(kept);
    g_stand.hasLight[2] = true;
    g_stand.alive[2] = false;      // destroyed
    CHECK_FALSE(kept);
    CHECK(kept.Get() == nullptr);

    detail::g_api = before;
}

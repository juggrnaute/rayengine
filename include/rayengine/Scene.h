// RayEngine - the scene while playing: making objects from prefabs, finding every object with a
// component, and loading another scene.
#pragma once

#include "rayengine/Component.h"
#include "rayengine/Object.h"
#include "rayengine/PrefabRef.h"
#include "rayengine/SceneRef.h"
#include "rayengine/Transform.h"
#include "rayengine/detail/Api.h"

#include <cstdint>
#include <vector>

namespace ray::Scene
{
    // Loads another of the game's scenes (File > Build Settings lists them) in place of this one, at
    // the end of this frame: this scene's objects go, the new scene's start. `name` is the scene
    // file's name ("Cave" for Scenes/Cave.scene), or its path in Assets ("Levels/Cave"). Returns
    // false (and says why in the Console) if there's no such scene among the game's. In the editor,
    // Stop goes back to the scene you pressed Play in.
    inline bool Load(const char* name)
    {
        return detail::g_api && name && detail::g_api->loadScene(detail::g_api->engine, name) != 0;
    }
    // The same, for a scene chosen in the Inspector (a ray::SceneRef field). False if none is chosen.
    inline bool Load(const SceneRef& scene)
    {
        return detail::g_api && scene.Valid() && detail::g_api->loadSceneById(detail::g_api->engine, scene.guid) != 0;
    }

    // Makes an instance of `prefab` at `transform` (in the world, at the top level), as if placed in
    // the scene, while playing; Stop takes it away. It appears after the running system finishes:
    // the handle can be kept and compared at once, and is Valid (its components and transform
    // readable and changeable) from the next system on: a later phase, or next frame. The handle
    // is never Valid if the prefab isn't chosen or isn't in the project.
    inline Object Spawn(const PrefabRef& prefab, const Transform& transform = {})
    {
        if (!detail::g_api || !prefab.Valid())
            return Object();
        return Object(detail::g_api->spawn(detail::g_api->engine, prefab.guid, &transform));
    }
    // The same, at a position (not turned, at its prefab's scale).
    inline Object Spawn(const PrefabRef& prefab, const Vec3& position)
    {
        Transform t;
        t.position = position;
        return Spawn(prefab, t);
    }

    // The same, under `parent`: its child, placed from it (a row added to a list in the game's UI:
    // the parent a Scroll View, or any element that stacks its children; it goes after the children
    // already there). The parent can be an object just spawned. Destroying the parent takes it too.
    // Never Valid if the parent isn't.
    inline Object Spawn(const PrefabRef& prefab, Object parent, const Transform& transform = {})
    {
        if (!detail::g_api || !prefab.Valid() || parent.Id() == 0)
            return Object();
        return Object(detail::g_api->spawnUnder(detail::g_api->engine, prefab.guid, &transform, parent.Id()));
    }

    // Every object that has a component of type T (switched off ones too), in no set order. Looks at
    // only the objects with T, so it's cheap when few have it; still, rather than every frame, keep
    // what you need (in a component) when you can.
    template <typename T> std::vector<Object> All()
    {
        std::vector<Object> out;
        if (!detail::g_api)
            return out;
        const char* type = detail::ComponentName<T>();
        const uint32_t count = detail::g_api->findAll(detail::g_api->engine, type, nullptr, 0);
        std::vector<uint64_t> ids(count);
        const uint32_t got = count ? detail::g_api->findAll(detail::g_api->engine, type, ids.data(), count) : 0;
        for (uint32_t i = 0; i < got && i < count; ++i)
            out.push_back(Object(ids[i]));
        return out;
    }
    // The first object (in the Hierarchy's order, as ray::Find's) that has a component of type T, or
    // not Valid if none: for something there is one of, such as the player. Keep the object (or a
    // ray::Ref) rather than finding it every frame.
    template <typename T> Object First()
    {
        if (!detail::g_api)
            return Object();
        return Object(detail::g_api->findWith(detail::g_api->engine, detail::ComponentName<T>()));
    }
}

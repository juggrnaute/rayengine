// RayEngine - decals made while playing: a bullet hole, a scorch mark, a footprint, a splash of
// blood. Part of the project code API (docs/code.md).

#pragma once

#include "rayengine/Math.h"
#include "rayengine/Object.h"
#include "rayengine/PrefabRef.h"
#include "rayengine/detail/Api.h"

namespace ray::Decals
{
    // For Place's `turnDegrees`: a different turn each time, so copies of one mark don't look alike.
    inline constexpr float RandomTurn = -1.f;

    // Puts a decal on a surface while playing. `prefab` is a prefab with a Decal component (its
    // material, Size, Angle Fade: made in the editor, chosen in a ray::PrefabRef field so it is
    // ready). It goes at `point`, facing into the surface: `normal` is the surface's, pointing away
    // from it, as a Physics::Raycast's hit gives both. It lasts `seconds` (0: until destroyed, or
    // until it is the oldest over Decals::SetMost), fading out over the last `fadeSeconds`, and is
    // then removed. `scale` multiplies its size; `turnDegrees` turns it about the way it faces
    // (RandomTurn: a different turn each time). Returns the object, as Scene::Spawn does (Valid
    // from the next system on; Stop takes it away). Costs what a decal placed in the editor costs
    // to draw; each frame one is placed, fades or goes, the scene's decals are listed again (about
    // 0.3 ms of CPU time for 500 decals in the scene).
    inline Object Place(const PrefabRef& prefab, const Vec3& point, const Vec3& normal, float seconds = 0.f, float fadeSeconds = 1.f, float scale = 1.f, float turnDegrees = RandomTurn)
    {
        if (!detail::g_api || !prefab.Valid())
            return Object();
        const float at[3] = { point.x, point.y, point.z };
        const float away[3] = { normal.x, normal.y, normal.z };
        return Object(detail::g_api->placeDecal(detail::g_api->engine, prefab.guid, at, away, turnDegrees, scale, seconds, fadeSeconds));
    }

    // The most decals placed with Place there can be at once (256 at first; 1 to 4096): placing one
    // more removes the oldest. Decals placed in the editor don't count.
    inline void SetMost(int count)
    {
        if (detail::g_api)
            detail::g_api->setMostDecals(detail::g_api->engine, count);
    }
}

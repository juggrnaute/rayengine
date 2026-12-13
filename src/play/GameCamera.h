// RayEngine - which Camera the game looks through while playing (physics PH5), and from where. No
// GPU, so it is tested; the Viewer points its view along it each frame.
#pragma once

#include "scene/Flecs.h"

#include <donut/core/math/math.h>

namespace ray
{
    class SceneWorld;

    struct GameView
    {
        flecs::entity_t camera = 0;
        donut::math::float3 eye = { 0.f, 0.f, 0.f };
        donut::math::float3 forward = { 0.f, 0.f, 1.f };    // the object's +Z in the world
        donut::math::float3 up = { 0.f, 1.f, 0.f };
        float fieldOfView = 60.f;                            // degrees, vertical
        bool several = false;                                // more than one is switched on
    };

    // The switched-on Camera (in the scene, not prefab mode's stage); with several, the one made
    // first. False if none. World transforms must be up to date (SceneWorld::UpdateTransforms).
    bool FindGameView(SceneWorld& world, GameView& view);

    // A view from a camera's place in the world (its +Z forward), its field of view clamped as the game's is.
    GameView ViewFrom(const donut::math::affine3& cameraWorld, float fieldOfView);

    // The game's picture as drawn through `view` (level: the picture doesn't follow a roll, Viewer::FollowGameCamera),
    // `picture` pixels across and down (gameplay G8, ray::Picture). ScreenRayOf: the ray through `pixel` (from the
    // top-left), false for an empty picture. PixelOf: where `point` lands, false if it's behind the camera.
    bool ScreenRayOf(const GameView& view, const donut::math::float2& picture, const donut::math::float2& pixel,
        donut::math::float3& from, donut::math::float3& direction);
    bool PixelOf(const GameView& view, const donut::math::float2& picture, const donut::math::float3& point, donut::math::float2& pixel);
}

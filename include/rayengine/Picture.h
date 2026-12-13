// RayEngine - the game's picture: its size, the ray from the camera through a pixel (mouse picking:
// what is under the pointer), and where a point of the world shows in the picture (a name or a health
// bar over a character). Pixels count from the picture's top-left, x right and y down, as
// ray::Input::Pointer gives them. It looks through the game's camera (the switched-on Camera), where
// it is now: moves made this frame count.
#pragma once

#include "rayengine/Math.h"
#include "rayengine/Physics.h"
#include "rayengine/detail/Api.h"

namespace ray
{
    // A ray from the camera through a pixel of the picture (Picture::RayAt). `direction` has a length of 1.
    // Use it as a true or false: false when there's no camera, or no picture yet.
    struct PictureRay
    {
        // Whether there is a ray (a switched-on Camera, and a picture drawn).
        bool valid = false;
        // Where it starts: the camera's position.
        Vec3 from;
        // Which way it goes, a length of 1.
        Vec3 direction;

        // The point `distance` metres along it.
        Vec3 At(float distance) const { return from + direction * distance; }
        // The same as `valid`.
        explicit operator bool() const { return valid; }
    };

    namespace Picture
    {
        // The game's picture, in pixels: x across, y down. In the editor, the Scene panel's picture while
        // playing; in a game build, the window's. { 0, 0 } before the first frame is drawn.
        inline Vec2 Size()
        {
            return detail::g_api ? Vec2{ detail::g_api->frame->pictureWidth, detail::g_api->frame->pictureHeight } : Vec2{};
        }

        // The ray from the camera through `pixel` (pixels from the picture's top-left): what the player points at.
        // `Picture::RayAt(Input::Pointer())` is the ray under the mouse.
        inline PictureRay RayAt(const Vec2& pixel)
        {
            PictureRay out;
            if (!detail::g_api)
                return out;
            const float at[2] = { pixel.x, pixel.y };
            float from[3], way[3];
            if (!detail::g_api->screenRay(detail::g_api->engine, at, from, way))
                return out;
            out.valid = true;
            out.from = { from[0], from[1], from[2] };
            out.direction = { way[0], way[1], way[2] };
            return out;
        }

        // What is under `pixel`: the first Collider on the ray through it, within `maxDistance` metres (an object
        // without a Collider isn't found). `Picture::Pick(Input::Pointer())` is what the mouse is over. Costs as much
        // as one Physics::Raycast.
        inline RayHit Pick(const Vec2& pixel, float maxDistance = 1000.f, const QueryFilter& filter = QueryFilter())
        {
            const PictureRay ray = RayAt(pixel);
            return ray ? Physics::Raycast(ray.from, ray.direction, maxDistance, filter) : RayHit();
        }

        // Where the world `point` shows in the picture, in pixels from its top-left, put in `pixel`. False if it's
        // behind the camera (or there is no camera); a point off to the side gives a pixel outside the picture
        // (below 0, or past Size).
        inline bool FromWorld(const Vec3& point, Vec2& pixel)
        {
            if (!detail::g_api)
                return false;
            const float at[3] = { point.x, point.y, point.z };
            float out[2];
            if (!detail::g_api->worldToScreen(detail::g_api->engine, at, out))
                return false;
            pixel = { out[0], out[1] };
            return true;
        }
    }
}

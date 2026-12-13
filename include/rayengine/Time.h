// RayEngine - time while playing.
#pragma once

#include "rayengine/detail/Api.h"

namespace ray::Time
{
    // Seconds since the last frame (about 0.016 at 60 frames a second; 0 on Play's first frame).
    // Multiply speeds by it so things move as fast whatever the frame rate: `degreesPerSecond *
    // ray::Time::Delta()` is how far to turn this frame. Long hitches count as at most 0.25 s.
    inline float Delta() { return detail::g_api ? detail::g_api->frame->delta : 0.f; }
    // Seconds since Play was pressed.
    inline double Elapsed() { return detail::g_api ? detail::g_api->frame->elapsed : 0.0; }
    // Frames since Play was pressed (0 on the first).
    inline unsigned long long Frame() { return detail::g_api ? detail::g_api->frame->frame : 0; }
    // How fast the game's time runs, from the next frame: 0 stops it (a pause menu), 1 as made, 0.5 slow
    // motion. Delta and Elapsed follow it, and so do physics, animation and particles; the game's code
    // keeps running (so its menus work), and the water, clouds and wind keep moving. 1 again at Stop.
    inline void SetScale(float scale)
    {
        if (detail::g_api)
            detail::g_api->setTimeScale(detail::g_api->engine, scale);
    }
    // How fast the game's time runs now (SetScale; 1 as Play starts).
    inline float Scale() { return detail::g_api ? detail::g_api->frame->timeScale : 1.f; }
    // Seconds since the last frame as they really passed, whatever the scale: for what moves while the
    // game is paused (a menu's own animation).
    inline float RealDelta() { return detail::g_api ? detail::g_api->frame->realDelta : 0.f; }
}

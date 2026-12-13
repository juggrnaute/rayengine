// RayEngine - writing to the editor's Console from gameplay code.
#pragma once

#include "rayengine/detail/Api.h"

#include <string>

namespace ray::Log
{
    // A message in the Console (white). Cheap, but a message every frame from many objects floods
    // it: print when something happens, not every frame.
    inline void Info(const std::string& text)
    {
        if (detail::g_api)
            detail::g_api->log(detail::g_api->engine, 0, text.c_str());
    }
    // A warning in the Console (yellow): something looks wrong but the game goes on.
    inline void Warning(const std::string& text)
    {
        if (detail::g_api)
            detail::g_api->log(detail::g_api->engine, 1, text.c_str());
    }
    // An error in the Console (red).
    inline void Error(const std::string& text)
    {
        if (detail::g_api)
            detail::g_api->log(detail::g_api->engine, 2, text.c_str());
    }
}

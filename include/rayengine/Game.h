// RayEngine - the game's own data: one value of a component type for the whole game, kept through
// every scene load (a score, the doors unlocked, the player's health between levels); and quitting.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "rayengine/Component.h"
#include "rayengine/detail/Api.h"

namespace ray::Game
{
    // The game's one T (a component type, declared with RAY_COMPONENT), made with its defaults the
    // first time it's asked for, kept through every ray::Scene::Load, gone when the game ends (in the
    // editor: Stop, so each Play starts afresh). It's on no object: for data with no place in the
    // world. Change it through the reference: `ray::Game::Get<Score>().coins += 1;`. For a manager
    // with fields set in the Inspector, use an always-loaded prefab instead (File > Build Settings).
    template <typename T> T& Get()
    {
        void* data = detail::g_api ? detail::g_api->gameData(detail::g_api->engine, detail::ComponentName<T>()) : nullptr;
        if (data)
            return *static_cast<T*>(data);
        static T none{};   // (not playing: a stand-in, never kept)
        return none;
    }

    // Ends the game at the end of this frame: a built game closes; in the editor, the same as Stop.
    // The engine has no menu of its own to quit from: call this from the game's (a Quit button, a key).
    inline void Quit()
    {
        if (detail::g_api)
            detail::g_api->quit(detail::g_api->engine);
    }
}

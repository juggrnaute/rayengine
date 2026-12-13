// RayEngine - a player's own settings for a game, remembered between runs (Settings.json in the
// player's folder for the game): its graphics (ray::Graphics, game builds GB5) and the buses' volumes
// (ray::Sound::SetBusVolume, sound S3c). The graphics' keys at the top, as before; "volumes" by bus
// name. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/GameGraphics.h"

#include <map>
#include <string>

namespace ray
{
    struct PlayerSettings
    {
        GameGraphics graphics;
        // Whether the player set the graphics themselves (else the game's defaults, which a later version
        // of the game may change: not written into the file when only a volume was).
        bool graphicsChosen = false;
        std::map<std::string, float> volumes;   // by bus name, 0 to 1 and a little over; only those the player set
    };

    std::string FormatPlayerSettings(const PlayerSettings& settings);
    // Reads `text` over `settings` (what's missing kept; graphicsChosen set if it held graphics). False if
    // it isn't JSON (nothing changed then).
    bool ParsePlayerSettings(const std::string& text, PlayerSettings& settings);
}

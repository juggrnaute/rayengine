// RayEngine - a reference to a sound, for a component field: the Inspector shows a sound picker
// (and takes a sound dragged from the Explorer), and a system can play it (Sound.h).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>

namespace ray
{
    // A sound chosen in the Inspector (a .wav, .ogg, .flac or .mp3 file in the project). As a
    // component field it shows a sound picker; pass it to ray::Sound::Play while playing. Renaming
    // or moving the file doesn't break it. Empty (None) until one is chosen.
    struct SoundRef
    {
        // The sound's ID (its GUID, the one in its .meta file), in two halves; both 0 for none.
        uint64_t guid[2] = { 0, 0 };

        // Whether a sound is chosen.
        bool Valid() const { return guid[0] != 0 || guid[1] != 0; }
    };
}

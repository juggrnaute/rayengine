// RayEngine - a reference to an animation clip, for a component field: the Inspector shows a clip
// picker (and takes a mesh file dragged from the Explorer: its first clip), and an Animator can play
// it (Animator.h).
#pragma once

#include <cstdint>

namespace ray
{
    // An animation clip chosen in the Inspector: one of a mesh file's clips (a character's own, or a
    // file of animations only). As a component field it shows a clip picker; pass it to an Animator's
    // Play, CrossFade or Blend. Renaming or moving the file doesn't break it. Empty (None) until one is
    // chosen.
    struct ClipRef
    {
        // The clip's ID (its GUID, the one its file's .meta lists), in two halves; both 0 for none.
        uint64_t guid[2] = { 0, 0 };

        // Whether a clip is chosen.
        bool Valid() const { return guid[0] != 0 || guid[1] != 0; }
    };
}

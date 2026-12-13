// RayEngine - who has the keyboard while the game plays in the editor (Editor::UpdateFlying). No GPU,
// no ImGui: tested.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

namespace ray
{
    // Whether the playing game gets the keys this frame. `captured`: the editor holds the mouse for it
    // now (the game locked the cursor). `freedByEscape`: it held it as the frame began and Esc let it
    // go this frame. `gameLocks`: the game wants the cursor locked. `sceneFocused`: the Scene panel has
    // the keyboard.
    //
    // The frame Esc frees the mouse, the game still gets that Esc. Without it a game whose player locks
    // the cursor could never open a menu on Esc in the editor: the press freed the mouse and was kept
    // from the game, and from then on the game had no keys at all until a click gave the mouse back
    // (2026-11-26: "the pause menu esc button does not work while 3rd person player is active").
    // With it, the pause menu opens on that press and frees the cursor itself; a game with no menu
    // gets an Esc it ignores, and the mouse is free either way.
    inline bool GameHasKeys(bool captured, bool freedByEscape, bool gameLocks, bool sceneFocused)
    {
        return captured || freedByEscape || (!gameLocks && sceneFocused);
    }
}

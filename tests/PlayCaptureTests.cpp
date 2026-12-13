// Who has the keyboard while the game plays in the editor (src/editor/PlayCapture.h). No GPU.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/PlayCapture.h"

using namespace ray;

TEST_CASE("Playing in the editor: the Esc that frees a locked cursor still reaches the game")
{
    // (2026-11-26: "the pause menu esc button does not work while 3rd person player is active".
    // The player's recipe locks the cursor; Esc freed the mouse and the game never saw it.)
    // Locked and held: the game has the keys.
    CHECK(GameHasKeys(true, false, true, true));
    // Esc this frame: the mouse is let go, and the game gets the press (its pause menu opens on it).
    CHECK(GameHasKeys(false, true, true, true));
    // The frames after, the game still wanting the cursor locked and nothing holding it (a game with
    // no menu): no keys until a click in the Scene gives the mouse back.
    CHECK_FALSE(GameHasKeys(false, false, true, true));
    // The menu open, the cursor freed by the game: the keys while the Scene has focus (Esc closes it).
    CHECK(GameHasKeys(false, false, false, true));
    CHECK_FALSE(GameHasKeys(false, false, false, false));   // (typing in the Inspector isn't the game's)
}

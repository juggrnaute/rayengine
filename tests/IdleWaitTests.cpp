// RayEngine - the editor waiting for input in the background (editor/IdleWait.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/IdleWait.h"

TEST_CASE("In the background the editor's loop waits for input (no busy loop after Alt+Tab)")
{
    CHECK(ray::IdleWaitSeconds(true, false) == 0.0);                        // in front: as fast as it draws
    CHECK(ray::IdleWaitSeconds(false, false) == ray::kBackgroundWaitSeconds);   // another window has focus
    CHECK(ray::IdleWaitSeconds(true, true) == ray::kBackgroundWaitSeconds);     // minimized
    CHECK(ray::kBackgroundWaitSeconds > 0.0);
    CHECK(ray::kBackgroundWaitSeconds <= 0.1);   // (imports and file watching still move along)
}

TEST_CASE("While it draws in the background all the same (an agent using it), the loop doesn't wait; minimized it does")
{
    // (2026-11-26: "the editor doesnt update while its not in focus": an agent's pictures were old.)
    CHECK(ray::IdleWaitSeconds(false, false, true) == 0.0);
    CHECK(ray::IdleWaitSeconds(false, true, true) == ray::kBackgroundWaitSeconds);   // (nothing is drawn minimized)
    CHECK(ray::IdleWaitSeconds(false, false, false) == ray::kBackgroundWaitSeconds);
}

// RayEngine - editor: how long the editor's loop waits for input while it's in the background.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

namespace ray
{
    // Donut's loop runs as fast as it can even when the window isn't drawn (another window has
    // focus, or it's minimized): one core flat out building the UI thousands of times a second,
    // which made the whole PC lag after an Alt+Tab (2026-10-18). In the background the loop
    // waits for input instead, at most this long (so file watching, imports and shader builds
    // still move along, 20 times a second); any input wakes it at once. In front: no wait.
    inline constexpr double kBackgroundWaitSeconds = 0.05;
    // `drawing`: the editor is drawing in the background all the same (loading, or an agent is using
    // it and takes pictures of the Scene view: Viewer::DrawsUnfocused): no wait, unless minimized
    // (nothing is drawn then).
    inline double IdleWaitSeconds(bool focused, bool minimized, bool drawing = false)
    {
        return (focused || drawing) && !minimized ? 0.0 : kBackgroundWaitSeconds;
    }
}

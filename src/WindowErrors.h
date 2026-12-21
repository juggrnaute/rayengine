// RayEngine - an error from the window library (GLFW) is logged, not the end of the program.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

namespace ray
{
    // Call once the window is made. Donut's own handler, set as it makes the window, ends the program at any
    // error, with a line to the terminal only: a mouse pointer theme without one of the shapes the editor asks
    // for closed it as it started (Linux, found 2026-12-20).
    void LogWindowErrors();
}

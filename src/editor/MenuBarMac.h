// RayEngine - the editor's menus in a Mac's own menu bar, at the top of the screen (Menus.h's TopBar).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "editor/Menus.h"

namespace ray
{
    // The one there is. Nothing of the system's is touched before its first Show, when GLFW has made the program's menus.
    menu::TopBar& MacMenuBar();
}

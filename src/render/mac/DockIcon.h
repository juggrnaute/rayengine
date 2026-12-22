// RayEngine - the program's icon in the Mac's Dock and app switcher. A Mac shows a window no icon of its own, and a
// program that isn't an .app yet has none, so it's built into the program (src/CMakeLists.txt) and set as it starts.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstddef>

namespace ray::mac
{
// Shows the icon built into this program. Nothing for an .app, which has its own, or a program with none built in.
void ShowProgramIcon();
// The width in pixels of the largest picture macOS reads from an icon file's bytes; 0 if it can't read them.
int LargestIconPicture(const void* bytes, size_t size);
}

// RayEngine - what this system calls its keys and its bin, for text people read: "Press " RAY_CTRL "+S".
// Dear ImGui already swaps Cmd and Ctrl on a Mac, so ImGuiMod_Ctrl there is the Cmd key.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#ifdef __APPLE__
#define RAY_CTRL "Cmd"
#define RAY_ALT "Option"
#define RAY_REDO_KEYS "Cmd+Shift+Z"
#define RAY_DELETE_KEY "Delete"
#else
#define RAY_CTRL "Ctrl"
#define RAY_ALT "Alt"
#define RAY_REDO_KEYS "Ctrl+Y"
#define RAY_DELETE_KEY "Del"
#endif

#ifdef _WIN32
#define RAY_BIN "Recycle Bin"
#else
#define RAY_BIN "Trash"
#endif

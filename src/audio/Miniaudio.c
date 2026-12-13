// RayEngine - miniaudio's implementation (external/miniaudio, unmodified), with Ogg Vorbis through the
// copy of stb_vorbis it ships: compiled here once. Nothing outside src/audio/ includes miniaudio.
// Copyright (c) 2026 RayEngine contributors.

#define STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"

// (No recording, no generation of tones: playback only.)
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#undef STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"

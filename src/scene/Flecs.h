// RayEngine - includes flecs safely alongside Donut.
// Donut's math headers define a function-like macro named `dim`, and flecs's world has a method
// with the same name; whichever is included second breaks. Include flecs through this header.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#pragma push_macro("dim")
#undef dim
#include <flecs.h>
#pragma pop_macro("dim")

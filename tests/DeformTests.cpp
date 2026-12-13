// RayEngine - the deform pass's bookkeeping (shaders/deform/DeformParameters.h): last frame's place
// for motion vectors is taken from the vertex buffer only when it holds last frame's result.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cstddef>
#include "deform/DeformParameters.h"

using namespace ray::shader;

TEST_CASE("Deform: last frame's place comes from the vertex buffer only when the mesh moved the frame before")
{
    CHECK_FALSE(DeformPreviousValid(0, 1));    // (first frame: the buffer holds the rest pose)
    CHECK(DeformPreviousValid(1, 2));          // (moved last frame)
    CHECK(DeformPreviousValid(41, 42));
    // Bend Copies in Turn: a shared copy bent last frame holds on its turn; neighbours take turns.
    CHECK_FALSE(DeformHoldsThisFrame(false, false, 1, 41, 42));   // (off)
    CHECK_FALSE(DeformHoldsThisFrame(true, true, 1, 41, 42));     // (Per Instance: water, every frame)
    CHECK(DeformHoldsThisFrame(true, false, 1, 41, 42));
    CHECK_FALSE(DeformHoldsThisFrame(true, false, 0, 41, 42));    // (the other half bends this frame)
    CHECK(DeformHoldsThisFrame(true, false, 0, 42, 43));          // (and holds the next)
    CHECK_FALSE(DeformHoldsThisFrame(true, false, 1, 0, 1));      // (never bent: bends first)
    CHECK_FALSE(DeformHoldsThisFrame(true, false, 1, 40, 42));    // (held last frame: bends now)
    CHECK_FALSE(DeformPreviousValid(40, 42));  // (skipped a frame: its buffer is older than last frame)
    CHECK_FALSE(DeformPreviousValid(42, 42));  // (this frame's own: not last frame's)
    CHECK(offsetof(DeformConstants, previousValid) == 88);    // (the HLSL reads it as this word)
}

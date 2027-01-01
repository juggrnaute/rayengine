// RayEngine - the limit on lamps mirrored in glass behind glass (shaders/lighting/GlassLimits.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "lighting/GlassLimits.h"

TEST_CASE("Glass: a lamp in glass behind glass shows no more than the limit; dimmer light, and no limit, as it is")
{
    CHECK(LampInGlassScale(0.5f, 1.f) == 1.f);
    CHECK(LampInGlassScale(1.f, 1.f) == 1.f);
    CHECK(300.f * LampInGlassScale(300.f, 1.f) == doctest::Approx(1.f));
    CHECK(LampInGlassScale(300.f, 0.f) == 1.f);   // (the Reference, a capture)
    CHECK(LampInGlassScale(0.f, 1.f) == 1.f);
}

// RayEngine - tests: the reference path tracer's pacing (render/ReferencePacing.h, pathtrace/ReferenceSteps.h).
// Copyright (c) 2026 RayEngine contributors.
#include <doctest/doctest.h>
#include <set>
#include "render/ReferencePacing.h"
#include "pathtrace/ReferenceSteps.h"

using namespace ray;

TEST_CASE("Reference pacing: every cell of a block gets its turn once, spread out")
{
    for (uint32_t step : { 1u, 2u, 4u, 8u, 16u })
    {
        std::set<uint32_t> turns;
        for (uint32_t y = 0; y < step; ++y)
            for (uint32_t x = 0; x < step; ++x)
            {
                const uint32_t order = shader::ReferenceStepOrder(x, y, step);
                CHECK(order < step * step);
                turns.insert(order);
                const auto cell = shader::ReferenceStepCell(order, step);
                CHECK(cell.x == x);
                CHECK(cell.y == y);
            }
        CHECK(turns.size() == size_t(step * step));
    }
    // The first quarter of the turns of a 4 x 4 block covers each of its 2 x 2 quarters once.
    std::set<uint32_t> quarters;
    for (uint32_t order = 0; order < 4; ++order)
    {
        const auto cell = shader::ReferenceStepCell(order, 4);
        quarters.insert((cell.x / 2) + 2 * (cell.y / 2));
    }
    CHECK(quarters.size() == 4);
}

TEST_CASE("Reference pacing: traces less when slow, all again when fast, waiting for timings between")
{
    ReferencePacing pacing;
    CHECK_FALSE(pacing.Update(30.0));   // (fast enough: every pixel)
    CHECK(pacing.step == 1);
    // 1.6 seconds a frame: 1/64 of it is 25 ms, 1/16 would be 100: one pixel in 8 x 8, in one go.
    CHECK(pacing.Update(1600.0));
    CHECK(pacing.step == 8);
    // The next few timings may be the old frames': ignored.
    for (uint32_t i = 0; i < ReferencePacing::kSettle; ++i)
        CHECK_FALSE(pacing.Update(1600.0));
    CHECK(pacing.step == 8);
    // 25 ms at 8: stays (four times that is over the slow line... and under the fast line it'd go back).
    CHECK_FALSE(pacing.Update(25.0));
    // The clouds gone: 2 ms a frame, so four times the pixels.
    CHECK(pacing.Update(2.0));
    CHECK(pacing.step == 4);
    for (uint32_t i = 0; i < ReferencePacing::kSettle; ++i)
        pacing.Update(2.0);
    CHECK(pacing.Update(2.0));
    CHECK(pacing.step == 2);
    // Never past one pixel in 16 x 16, however slow.
    ReferencePacing slow;
    CHECK(slow.Update(100000.0));
    CHECK(slow.step == ReferencePacing::kMostStep);
    CHECK(ReferencePacing::kMostStep == REFERENCE_STEP_MOST);
    // Switching to the reference starts at one pixel in 4 x 4 or more (its first frame isn't timed).
    ReferencePacing fresh;
    fresh.Start();
    CHECK(fresh.step == ReferencePacing::kStartStep);
    slow.Start();
    CHECK(slow.step == ReferencePacing::kMostStep);
}

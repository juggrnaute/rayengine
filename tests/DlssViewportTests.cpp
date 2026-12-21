// RayEngine - tests: the DLSS plugin's Streamline viewports (plugins/dlss/ViewportSlots.h): a viewport never changes
// size or mode, and a left one is freed only when the graphics card has finished with it (the fault on quitting, 2026-12-19).

#include <doctest/doctest.h>
#include "ViewportSlots.h"

#include <algorithm>
#include <map>
#include <tuple>
#include <vector>

TEST_CASE("DLSS viewports: the same mode and size keep one viewport, and nothing is freed")
{
    ViewportSlots slots;
    std::vector<uint32_t> freed;
    auto free = [&](uint32_t v) { freed.push_back(v); };
    const uint32_t first = slots.For(1, 1920, 1080, 0, free);
    for (uint32_t frame = 1; frame < 100; ++frame)
        CHECK(slots.For(1, 1920, 1080, frame, free) == first);
    CHECK(freed.empty());
    slots.FreeAll(free);
    CHECK(freed == std::vector<uint32_t>{ first });
}

TEST_CASE("DLSS viewports: never denoised, nothing to free")
{
    ViewportSlots slots;
    int freed = 0;
    slots.FreeAll([&](uint32_t) { ++freed; });
    CHECK(freed == 0);
}

TEST_CASE("DLSS viewports: one left is freed at the next change, once the graphics card is done with it")
{
    ViewportSlots slots;
    std::vector<uint32_t> freed;
    auto free = [&](uint32_t v) { freed.push_back(v); };
    const uint32_t a = slots.For(1, 800, 600, 0, free);
    const uint32_t b = slots.For(2, 800, 600, 1, free);   // (another mode)
    CHECK(b != a);
    // Not between changes, however long: freeing turns off a setting only making an instance turns on.
    for (uint32_t frame = 2; frame < 20; ++frame)
        CHECK(slots.For(2, 800, 600, frame, free) == b);
    CHECK(freed.empty());
    const uint32_t c = slots.For(2, 1024, 600, 20, free);
    CHECK(c != b);
    CHECK(freed == std::vector<uint32_t>{ a });
    slots.FreeAll(free);
    CHECK(freed.size() == 3);   // (b and c, each once)
    slots.FreeAll(free);
    CHECK(freed.size() == 3);
}

TEST_CASE("DLSS viewports: a window dragged larger: no viewport reused or freed while in flight, four at most")
{
    ViewportSlots slots;
    std::map<uint32_t, std::tuple<uint32_t, uint32_t, uint32_t>> live;   // viewport: what it was made for
    std::map<uint32_t, uint32_t> lastUse;
    size_t most = 0;
    uint32_t now = 0;
    auto free = [&](uint32_t v) {
        REQUIRE(live.count(v) == 1);
        CHECK(now - lastUse[v] > ViewportSlots::kWait);   // (three frames in flight at most)
        live.erase(v);
    };
    for (; now < 300; ++now)
    {
        // (The engine's frame number starts again partway, as after a reset.)
        const uint32_t index = now < 150 ? now : now - 150;
        const uint32_t width = now < 200 ? 800 + now : 1000 + (now / 7) * 10;
        const uint32_t v = slots.For(1, width, 600, index, free);
        const auto made = std::make_tuple(1u, width, 600u);
        if (live.count(v))
            CHECK(live[v] == made);   // (never another size on a live viewport: what queued the release)
        live[v] = made;
        lastUse[v] = now;
        most = std::max(most, live.size());
    }
    CHECK(most <= 4);   // (as many as DLSS Ray Reconstruction takes)
    now += 10;
    slots.FreeAll(free);
    CHECK(live.empty());
}

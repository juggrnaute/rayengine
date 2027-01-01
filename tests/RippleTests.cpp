// RayEngine - tests for the wakes (shaders/water/Ripples.h: the same code the step's shader runs;
// render/SceneOcean's WakeBodies).
// Copyright (c) 2026 RayEngine contributors.

#include "render/Zeroed.h"
#include "render/SceneOcean.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace ray;
using namespace ray::shader;
using donut::math::float2;
using donut::math::float3;

namespace
{
    // The step's shader on the CPU: a square of `n` cells, its corner at 0.
    struct Pond
    {
        int n;
        std::vector<RippleCell> cells, next;
        explicit Pond(int size) : n(size), cells(size_t(size) * size_t(size), RippleCell{ 0.f, 0.f }), next(cells) {}
        float At(int x, int z) const { return x < 0 || z < 0 || x >= n || z >= n ? 0.f : cells[size_t(z) * size_t(n) + size_t(x)].height; }
        void Step(const std::vector<RippleBody>& bodies, float dt)
        {
            for (int z = 0; z < n; ++z)
                for (int x = 0; x < n; ++x)
                {
                    const RippleCell here = cells[size_t(z) * size_t(n) + size_t(x)];
                    const float around = At(x + 1, z) + At(x - 1, z) + At(x, z + 1) + At(x, z - 1);
                    const float u = (float(x) + 0.5f) / float(n), v = (float(z) + 0.5f) / float(n);
                    // (The area's edge as the real one's: RIPPLE_EDGE metres, whatever this square's size.)
                    const float edge = std::min({ u, 1.f - u, v, 1.f - v }) * (float(n) * RIPPLE_CELL / RIPPLE_EDGE);
                    RippleCell out = RippleStepCell(here.height, here.rise, around, std::clamp(edge, 0.f, 1.f), dt);
                    for (const RippleBody& body : bodies)
                        out.height = RipplePushed(out.height, RipplePush((float(x) + 0.5f) * RIPPLE_CELL, (float(z) + 0.5f) * RIPPLE_CELL, body, dt));
                    out.height = std::clamp(out.height, -RIPPLE_MOST, RIPPLE_MOST);
                    next[size_t(z) * size_t(n) + size_t(x)] = out;
                }
            cells.swap(next);
        }
        float Highest() const
        {
            float most = 0.f;
            for (const RippleCell& c : cells)
                most = std::max(most, std::abs(c.height));
            return most;
        }
        double Sum() const
        {
            double sum = 0.0;
            for (const RippleCell& c : cells)
                sum += c.height;
            return sum;
        }
    };

    RippleBody Wader(float x, float z, float vx, float vz, float half = 0.3f)
    {
        RippleBody body = Zeroed<RippleBody>();
        body.minX = x - half;
        body.maxX = x + half;
        body.minZ = z - half;
        body.maxZ = z + half;
        body.velocityX = vx;
        body.velocityZ = vz;
        body.push = 1.f;
        return body;
    }
}

TEST_CASE("Wakes: a thing standing still makes no waves; one wading does, and they die away when it stops")
{
    Pond water(200);   // 20 m
    for (int i = 0; i < 120; ++i)
        water.Step({ Wader(10.f, 10.f, 0.f, 0.f) }, 1.f / 60.f);
    CHECK(water.Highest() == 0.f);

    // Wading at 1.5 m/s for two seconds.
    float x = 6.f;
    for (int i = 0; i < 120; ++i)
    {
        x += 1.5f / 60.f;
        water.Step({ Wader(x, 10.f, 1.5f, 0.f) }, 1.f / 60.f);
    }
    const float wading = water.Highest();
    CHECK(wading > 0.02f);    // (centimetres: seen)
    CHECK(wading < 0.2f);     // (not a wall of water)
    MESSAGE("wading at 1.5 m/s: the water " << wading * 100.f << " cm from flat at most");
    // Lower in front of it, higher behind: the water it pushed out of its way.
    CHECK(water.At(int((x + 0.35f) / RIPPLE_CELL), 100) < 0.f);
    CHECK(water.At(int((x - 0.45f) / RIPPLE_CELL), 100) > 0.f);
    // To the sides, a wake: water moved well away from its path.
    float beside = 0.f;
    for (int cx = 60; cx < 90; ++cx)
        beside = std::max(beside, std::abs(water.At(cx, 100 + 12)));
    CHECK(beside > 0.003f);
    // It stops: all but gone in the time the pass keeps stepping (kWakeSettle).
    for (int i = 0; i < int(kWakeSettle * 60.f); ++i)
        water.Step({ Wader(x, 10.f, 0.f, 0.f) }, 1.f / 60.f);
    CHECK(water.Highest() < 0.002f);
}

TEST_CASE("Wakes: twice as fast pushes twice as much; the steps hold at their longest; nothing grows by itself")
{
    auto after = [](float speed, float dt, int steps) {
        Pond water(160);
        float x = 5.f;
        for (int i = 0; i < steps; ++i)
        {
            x += speed * dt;
            water.Step({ Wader(x, 8.f, speed, 0.f) }, dt);
        }
        return water;
    };
    const float slow = after(0.75f, 1.f / 60.f, 30).Highest(), fast = after(1.5f, 1.f / 60.f, 30).Highest();
    MESSAGE("half a second at 0.75 m/s: " << slow * 100.f << " cm; at 1.5 m/s: " << fast * 100.f << " cm");
    CHECK(fast > slow * 1.2f);    // (faster pushes more)
    CHECK(fast < slow * 4.5f);    // (but its own wave doesn't pile up under it without end)
    CHECK(after(3.f, 1.f / 60.f, 240).Highest() < 0.25f);   // (running, four seconds)
    // At the longest step a frame takes (a slow frame): the same wake, not a different one.
    Pond longest = after(1.5f, RIPPLE_STEP, 60);
    Pond finest = after(1.5f, RIPPLE_STEP * 0.5f, 120);
    CHECK(longest.Highest() == doctest::Approx(finest.Highest()).epsilon(0.35));
    // Left alone, a splash only ever shrinks (no step makes waves grow), and never passes the most.
    Pond splash(160);
    splash.cells[size_t(80) * 160 + 80].height = RIPPLE_MOST;
    float before = 1e9f;
    for (int second = 0; second < 6; ++second)
    {
        for (int i = 0; i < 50; ++i)
            splash.Step({}, RIPPLE_STEP);
        CHECK(splash.Highest() <= before);
        CHECK(splash.Highest() <= RIPPLE_MOST);
        before = splash.Highest();
    }
    CHECK(before < 0.01f);
    // Rings travel at about RIPPLE_SPEED: a splash's ring a second later is about that far out.
    Pond ring(240);
    ring.cells[size_t(120) * 240 + 120].height = RIPPLE_MOST;
    for (int i = 0; i < 100; ++i)
        ring.Step({}, 0.01f);
    int far = 0;
    for (int cx = 120; cx < 240; ++cx)
        if (std::abs(ring.At(cx, 120)) > 1e-4f)
            far = cx - 120;
    CHECK(float(far) * RIPPLE_CELL > 0.6f * RIPPLE_SPEED);
    CHECK(float(far) * RIPPLE_CELL < 2.5f * RIPPLE_SPEED);
}

TEST_CASE("Wakes: the pass's steps, the area's corner in whole moves and in the map's first texels, the thin water's share")
{
    float each = 0.f;
    CHECK(WakeStepsFor(0.f, each) == 0);
    CHECK(WakeStepsFor(1.f / 120.f, each) == 1);
    CHECK(each == doctest::Approx(1.f / 120.f));
    CHECK(WakeStepsFor(1.f / 30.f, each) == 2);
    CHECK(each == doctest::Approx(1.f / 60.f));
    CHECK(WakeStepsFor(0.5f, each) == kWakeMostSteps);   // (a slow frame: the waves slow, they don't shake)
    CHECK(each == doctest::Approx(RIPPLE_STEP));
    CHECK(RIPPLE_SPEED * RIPPLE_STEP / RIPPLE_CELL < 0.7f);              // (stable)
    CHECK(float(RIPPLE_N) * RIPPLE_CELL == doctest::Approx(RIPPLE_AREA));
    CHECK(RIPPLE_ORIGIN_UNIT == doctest::Approx(RIPPLE_CELL * float(RIPPLE_MOVE)));

    for (const float3 camera : { float3(0.f), float3(123.4f, 5.f, -987.6f), float3(-15999.f, 0.f, 15999.f) })
    {
        const float2 origin = WakeOriginFor(camera);
        CHECK(std::abs(origin.x + 0.5f * RIPPLE_AREA - camera.x) <= RIPPLE_ORIGIN_UNIT);
        CHECK(std::abs(origin.y + 0.5f * RIPPLE_AREA - camera.z) <= RIPPLE_ORIGIN_UNIT);
        // As the shader writes it into the map and reads it back: digits a half float holds exactly.
        for (const float value : { origin.x, origin.y })
        {
            const float steps = std::round(value / RIPPLE_ORIGIN_UNIT);
            const float high = RippleOriginHigh(steps), low = RippleOriginLow(steps);
            CHECK(std::abs(high) <= 2048.f);
            CHECK(low >= 0.f);
            CHECK(low <= 1023.f);
            CHECK(high == std::floor(high));
            CHECK(RippleOriginFrom(high, low) == doctest::Approx(value).epsilon(1e-6));
        }
    }
    CHECK(RippleDepthShare(0.02f) == 0.f);     // (a beach's thin sheet: the swash's alone)
    CHECK(RippleDepthShare(0.3f) == 1.f);
    CHECK(RippleAlive(0.5f, 0.5f) == 1.f);
    CHECK(RippleAlive(0.f, 0.5f) == 0.f);
    CHECK(RippleAlive(2.5f / float(RIPPLE_N), 0.5f / float(RIPPLE_N)) == 0.f);   // (well past the corner's two texels and what a smooth read of them touches)
    // The wakes' map rides in the engine's block's ocean word, clear of the cascades' count and the rings' detail.
    CHECK((1u << OCEAN_WAKE_SHIFT) > (uint32_t(OCEAN_CASCADES) | (3u << 8)));
    CHECK(sizeof(RippleBody) == 32);
}

TEST_CASE("Wakes: what's in the water counts, by how far in; speeds from where each was; the nearest when there are too many")
{
    std::unordered_map<uint64_t, float2> last;
    std::vector<WakeBox> boxes = {
        { 1, float3(-0.3f, -1.f, -0.3f), float3(0.3f, 0.8f, 0.3f) },      // wading, waist deep
        { 2, float3(5.f, 2.f, 5.f), float3(6.f, 3.f, 6.f) },              // above the water
        { 3, float3(9.f, -6.f, 9.f), float3(10.f, -5.f, 10.f) },          // deep under it
        { 4, float3(3.f, -0.1f, 3.f), float3(3.05f, 0.4f, 3.05f) },       // a thin post, its foot just in
    };
    std::vector<RippleBody> bodies = WakeBodies(boxes, 0.f, 0.2f, float2(0.f, 0.f), 1.f / 60.f, last);
    REQUIRE(bodies.size() == 2);
    CHECK(bodies[0].push == 1.f);                       // (the nearest first: the wader)
    CHECK(bodies[0].velocityX == 0.f);                  // (new: no speed yet)
    CHECK(bodies[1].push == doctest::Approx(0.6f));     // (30 cm in, of 50)
    CHECK(bodies[1].maxX - bodies[1].minX == doctest::Approx(0.2f));   // (never thinner than the cells can see)
    // A frame later the wader has gone 3 cm; the post was put 10 m away (no wave for that).
    boxes[0].min.x += 0.03f;
    boxes[0].max.x += 0.03f;
    boxes[3].min.x += 10.f;
    boxes[3].max.x += 10.f;
    bodies = WakeBodies(boxes, 0.f, 0.2f, float2(0.f, 0.f), 1.f / 60.f, last);
    REQUIRE(bodies.size() == 2);
    CHECK(bodies[0].velocityX == doctest::Approx(1.8f));
    CHECK(bodies[1].velocityX == 0.f);
    // More than the step takes: the nearest RIPPLE_MAX_BODIES.
    std::vector<WakeBox> many;
    for (int i = 0; i < RIPPLE_MAX_BODIES + 10; ++i)
        many.push_back({ uint64_t(100 + i), float3(float(i), -0.5f, 0.f), float3(float(i) + 0.5f, 0.5f, 0.5f) });
    bodies = WakeBodies(many, 0.f, 0.2f, float2(0.f, 0.f), 1.f / 60.f, last);
    CHECK(bodies.size() == size_t(RIPPLE_MAX_BODIES));
    CHECK(bodies.back().minX < float(RIPPLE_MAX_BODIES));
    CHECK(last.size() == many.size());                  // (only what's in the water now is kept)
}

TEST_CASE("Wakes: foam where a wake churns the water (the bow, the water closing in behind), none on the rings spreading away")
{
    CHECK(RippleFoam(0.f, 0.f) == 0.f);
    CHECK(RippleFoam(0.05f, 0.1f) == 0.f);      // (a gentle ring)
    CHECK(RippleFoam(0.5f, 0.f) > 0.5f);        // (steep)
    CHECK(RippleFoam(0.f, 1.f) > 0.5f);         // (fast)
    CHECK(RippleFoam(5.f, 5.f) <= 1.f);
    CHECK(OceanSettings().wakeFoam == doctest::Approx(0.5f));   // (the Water's Wake Foam: a share of it, 0 none)
    // A wader two seconds on: foam at it, none well away where only its rings have got to.
    Pond water(200);
    float x = 6.f;
    for (int i = 0; i < 120; ++i)
    {
        x += 1.5f / 60.f;
        water.Step({ Wader(x, 10.f, 1.5f, 0.f) }, 1.f / 60.f);
    }
    auto foamAt = [&](int cx, int cz) {
        const float sx = (water.At(cx + 1, cz) - water.At(cx - 1, cz)) / (2.f * RIPPLE_CELL), sz = (water.At(cx, cz + 1) - water.At(cx, cz - 1)) / (2.f * RIPPLE_CELL);
        return RippleFoam(std::sqrt(sx * sx + sz * sz), std::abs(water.cells[size_t(cz) * size_t(water.n) + size_t(cx)].rise));
    };
    float nearIt = 0.f, farOff = 0.f;
    const int at = int(x / RIPPLE_CELL);
    for (int cz = 94; cz <= 106; ++cz)
        for (int cx = at - 8; cx <= at + 6; ++cx)
            nearIt = std::max(nearIt, foamAt(cx, cz));
    for (int cz = 20; cz < 180; ++cz)
        for (int cx = 20; cx < 180; ++cx)
            if (std::abs(cz - 100) > 25)
                farOff = std::max(farOff, foamAt(cx, cz));
    CHECK(nearIt > 0.4f);
    CHECK(farOff == 0.f);
}

// A picture of a wake, for looking at (RAY_WAKE_PICTURE=<file.ppm>): a wader walks a curve through
// still water, then stands; grey is flat, lighter higher, darker lower (a centimetre is a tenth of
// the way to white).
TEST_CASE("Wakes: a picture of one (written with RAY_WAKE_PICTURE)")
{
    const char* path = std::getenv("RAY_WAKE_PICTURE");
    if (!path || !*path)
        return;
    Pond water(256);
    float x = 5.f, z = 9.f;
    for (int i = 0; i < 420; ++i)
    {
        const float angle = float(i) * 0.006f;
        const float vx = 1.6f * std::cos(angle), vz = 1.6f * std::sin(angle);
        x += vx / 60.f;
        z += vz / 60.f;
        water.Step({ Wader(x, z, vx, vz), Wader(18.f, 6.f, 0.f, i < 120 ? 2.5f : 0.f, 0.5f + 0.f * float(i)) }, 1.f / 60.f);
    }
    std::FILE* file = std::fopen(path, "wb");
    REQUIRE(file);
    std::fprintf(file, "P6\n%d %d\n255\n", water.n, water.n);
    for (int cz = 0; cz < water.n; ++cz)
        for (int cx = 0; cx < water.n; ++cx)
        {
            const float h = water.At(cx, cz);
            const bool body = std::abs((float(cx) + 0.5f) * RIPPLE_CELL - x) < 0.3f && std::abs((float(cz) + 0.5f) * RIPPLE_CELL - z) < 0.3f;
            const int grey = std::clamp(int(128.f + h * 1280.f), 0, 255);
            const unsigned char pixel[3] = { static_cast<unsigned char>(body ? 230 : grey), static_cast<unsigned char>(body ? 120 : grey),
                static_cast<unsigned char>(body ? 40 : grey) };
            std::fwrite(pixel, 1, 3, file);
        }
    std::fclose(file);
}

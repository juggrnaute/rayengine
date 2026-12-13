// RayEngine - waves feeling the bottom (R4a, shaders/water/Shore.h): the wavenumber against the
// dispersion relation, shoaling and breaking against what's known of them, the hand-over from the
// open sea, and the travel times' relaxation on a CPU copy of the map (a sloping beach: crests
// square to it; a rock: crests wrapping round it).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "water/Shore.h"

using namespace ray::shader;

TEST_CASE("Shore: the wavenumber solves the dispersion relation, deep water to shallow")
{
    for (const float omega : { 0.4f, 0.8f, 1.6f, 3.f })
        for (const float depth : { 0.05f, 0.3f, 1.f, 4.f, 20.f, 200.f })
        {
            const float k = ShoreWaveNumber(omega, depth);
            CHECK(9.81f * k * std::tanh(k * depth) == doctest::Approx(omega * omega).epsilon(1e-3));
        }
    // Deep: the deep-water wavenumber; shallow: the speed sqrt(g h).
    CHECK(ShoreWaveNumber(1.f, 500.f) == doctest::Approx(1.f / 9.81f).epsilon(1e-3));
    CHECK(1.f / ShoreWaveNumber(1.f, 0.1f) == doctest::Approx(std::sqrt(9.81f * 0.1f)).epsilon(0.02));
}

TEST_CASE("Shore: waves grow coming in (shoaling) and break at about four fifths of the depth")
{
    const float omega = 6.2831853f / 8.f;   // (an 8 s swell)
    CHECK(ShoreShoaling(omega, 500.f) == doctest::Approx(1.f).epsilon(1e-2));
    // The well-known dip to about 0.91 at middling depths, then growth (Green's law near shore).
    float lowest = 10.f;
    for (float depth = 200.f; depth > 1.f; depth *= 0.95f)
        lowest = std::min(lowest, ShoreShoaling(omega, depth));
    CHECK(lowest == doctest::Approx(0.913f).epsilon(0.01));
    CHECK(ShoreShoaling(omega, 1.f) > 1.3f);
    CHECK(ShoreShoaling(omega, 0.5f) > ShoreShoaling(omega, 1.f));
    // A 1 m high swell (amplitude 0.5) in 1 m of water: capped at 0.78 m high, breaking.
    float breaking = 0.f;
    CHECK(ShoreAmplitude(0.5f, omega, 1.f, breaking) == doctest::Approx(0.39f));
    CHECK(breaking > 1.f);
    // In 10 m: grown a little, nowhere near breaking.
    const float deep = ShoreAmplitude(0.5f, omega, 10.f, breaking);
    CHECK(deep < 0.55f);
    CHECK(breaking < 0.2f);
    // Dry ground: nothing.
    CHECK(ShoreAmplitude(0.5f, omega, 0.f, breaking) == 0.f);
}

TEST_CASE("Shore: the open sea hands its long waves over to the shore's where it gets shallow for them")
{
    const float omega = 6.2831853f / 8.f;   // (100 m long in deep water)
    CHECK(ShoreBlend(omega, 100.f) == 0.f);
    CHECK(ShoreBlend(omega, 1.f) == 1.f);
    float last = 1.f;
    for (float depth = 0.5f; depth < 80.f; depth += 0.5f)
    {
        const float blend = ShoreBlend(omega, depth);
        CHECK(blend <= last);
        last = blend;
    }
}

namespace
{
    // The relaxation as water/Shore.hlsl runs it (ShoreArrival from the four neighbours, at the crest
    // speed here), on the CPU, until it settles.
    std::vector<float> Relax(const std::vector<float>& depth, int n, float cell, float omega)
    {
        std::vector<float> travel(depth.size());
        for (size_t i = 0; i < depth.size(); ++i)
            travel[i] = depth[i] <= 0.f ? 0.f : SHORE_FAR;
        for (int step = 0; step < 4 * n; ++step)
        {
            std::vector<float> next = travel;
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                {
                    const size_t i = size_t(y) * n + x;
                    if (depth[i] <= 0.f)
                        continue;
                    const float left = x > 0 ? travel[i - 1] : SHORE_FAR, right = x < n - 1 ? travel[i + 1] : SHORE_FAR;
                    const float down = y > 0 ? travel[i - n] : SHORE_FAR, up = y < n - 1 ? travel[i + n] : SHORE_FAR;
                    const float f = cell / std::max(ShoreCrestSpeed(omega, depth[i]), 0.05f);
                    next[i] = std::min(next[i], ShoreArrival(std::min(left, right), std::min(down, up), f));
                }
            travel.swap(next);
        }
        return travel;
    }
}

TEST_CASE("Shore: wave fronts come out round at every angle, not octagons (the blocky crests of 2026-10-23)")
{
    // ShoreArrival itself: from one side only, that side's time plus a crossing; from both alike,
    // a diagonal front: sooner than either alone plus a crossing.
    CHECK(ShoreArrival(2.f, SHORE_FAR, 1.f) == 3.f);
    CHECK(ShoreArrival(SHORE_FAR, SHORE_FAR, 1.f) == SHORE_FAR);
    CHECK(ShoreArrival(2.f, 2.f, 1.f) == doctest::Approx(2.f + 0.70710678f));
    // One land texel in deep, even water: the time out to a ring of points the same distance away,
    // at angles from along the grid to the diagonal, is the same within a few percent (the eight-
    // neighbour steps were 8% late at 22.5 degrees), and close to distance over speed.
    const int n = 97;
    const float cell = 1.f, omega = 6.2831853f / 8.f;
    std::vector<float> depth(size_t(n) * n, 20.f);
    depth[size_t(n / 2) * n + n / 2] = -1.f;
    const std::vector<float> travel = Relax(depth, n, cell, omega);
    const float speed = ShoreCrestSpeed(omega, 20.f);
    const float radius = 40.f;
    float lowest = 1e30f, highest = 0.f;
    for (int i = 0; i <= 8; ++i)
    {
        const float angle = 0.785398f * float(i) / 8.f;
        // (Read between the four nearest texels, as the shaders do.)
        const float fx = float(n / 2) + radius * std::cos(angle), fy = float(n / 2) + radius * std::sin(angle);
        const int x0 = int(fx), y0 = int(fy);
        const float tx = fx - float(x0), ty = fy - float(y0);
        auto at = [&](int x, int y) { return travel[size_t(y) * n + x]; };
        const float t = (1.f - ty) * ((1.f - tx) * at(x0, y0) + tx * at(x0 + 1, y0)) + ty * ((1.f - tx) * at(x0, y0 + 1) + tx * at(x0 + 1, y0 + 1));
        lowest = std::min(lowest, t);
        highest = std::max(highest, t);
    }
    CHECK(highest / lowest < 1.04f);
    CHECK(lowest == doctest::Approx(radius / speed).epsilon(0.08));
}

TEST_CASE("Shore: travel times to shore line crests up with a beach and wrap them round a rock")
{
    const int n = 64;
    const float cell = 1.f, omega = 6.2831853f / 6.f;
    // A beach along x = 0, the sea deepening by 5 cm a metre towards +x.
    std::vector<float> depth(size_t(n) * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            depth[size_t(y) * n + x] = 0.05f * (float(x) - 2.f);
    std::vector<float> travel = Relax(depth, n, cell, omega);
    // The same along the beach (crests parallel to it), more further out, at the shallow-water
    // speed's pace near shore (twice the distance over the speed there, on a straight slope).
    for (int x = 10; x < 40; x += 10)
    {
        const float t = travel[size_t(n / 2) * n + x];
        CHECK(travel[size_t(n / 4) * n + x] == doctest::Approx(t).epsilon(1e-3));
        CHECK(travel[size_t(n / 2) * n + x + 5] > t);
    }
    const float h = 0.05f * 8.f;   // (at x = 10: 8 m out)
    // (Within a quarter: metre cells on so gentle a slope cross the first, slowest metres too fast.)
    CHECK(travel[size_t(n / 2) * n + 10] == doctest::Approx(2.f * 8.f / std::sqrt(9.81f * h)).epsilon(0.25));

    // A rock standing out of deep water: crests reach the far side of it later than the near side,
    // and along its sides they run round it (the time grows with the distance round, not across).
    std::vector<float> sea(size_t(n) * n, 10.f);
    for (int y = 28; y < 36; ++y)
        for (int x = 28; x < 36; ++x)
            sea[size_t(y) * n + x] = -1.f;
    travel = Relax(sea, n, cell, omega);
    CHECK(travel[size_t(32) * n + 27] < travel[size_t(32) * n + 20]);   // (nearer the rock, sooner)
    CHECK(travel[size_t(32) * n + 20] == doctest::Approx(travel[size_t(32) * n + 43]).epsilon(1e-3));   // (either side alike)
    CHECK(travel[size_t(10) * n + 10] > travel[size_t(32) * n + 20]);   // (a corner, further)
}

namespace
{
    // The shore map's Finish for one texel (water/Shore.hlsl): how surely its crests are one shore's
    // (ShoreConfidence of the sharpest ridge along four lines through it).
    float Confidence(const std::vector<float>& travel, int n, int x, int y)
    {
        auto at = [&](int i, int j) { return travel[size_t(j) * n + i]; };
        const int lines[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, -1 } };
        const int r = SHORE_RIDGE_RADIUS;
        float ridge = 0.f;
        for (const auto& line : lines)
        {
            const int ax = x - line[0] * r, ay = y - line[1] * r, bx = x + line[0] * r, by = y + line[1] * r;
            if (std::min(ax, bx) < 1 || std::min(ay, by) < 1 || std::max(ax, bx) >= n - 1 || std::max(ay, by) >= n - 1)
                continue;
            float slope[2], share[2];
            const int cx[2] = { ax, bx }, cy[2] = { ay, by };
            const float length = std::hypot(float(line[0]), float(line[1]));
            for (int e = 0; e < 2; ++e)
            {
                const float gx = 0.5f * (at(cx[e] + 1, cy[e]) - at(cx[e] - 1, cy[e]));
                const float gy = 0.5f * (at(cx[e], cy[e] + 1) - at(cx[e], cy[e] - 1));
                slope[e] = gx * line[0] + gy * line[1];
                share[e] = slope[e] / length / std::max(std::hypot(gx, gy), 1e-6f);
            }
            ridge = std::max(ridge, ShoreRidge(at(ax, ay), at(bx, by), slope[0], slope[1], share[0], share[1], float(r)));
        }
        return ShoreConfidence(ridge);
    }
}

TEST_CASE("Shore: the shore's waves fade out where crests heading for two shores meet, nowhere else")
{
    const int n = 64;
    const float cell = 1.f, omega = 6.2831853f / 6.f;
    // A bay's corner: shores along x = 0 and y = 0, deep water out from both. The crests heading for
    // either meet along the diagonal (where the water either side would move apart and fold over).
    std::vector<float> corner(size_t(n) * n, 10.f);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if (x < 2 || y < 2)
                corner[size_t(y) * n + x] = -1.f;
    std::vector<float> travel = Relax(corner, n, cell, omega);
    CHECK(Confidence(travel, n, 32, 32) < 0.05f);   // (on the meeting line: none of the shore's waves)
    CHECK(Confidence(travel, n, 36, 28) < 0.5f);    // (beside it: fading)
    CHECK(Confidence(travel, n, 50, 15) > 0.95f);   // (well away: all)
    // A straight beach, and crests wrapping round a rock: no meeting anywhere near.
    std::vector<float> beach(size_t(n) * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            beach[size_t(y) * n + x] = 0.05f * (float(x) - 2.f);
    travel = Relax(beach, n, cell, omega);
    for (const int x : { 15, 25, 35 })
        CHECK(Confidence(travel, n, x, 32) > 0.95f);
    std::vector<float> sea(size_t(n) * n, 10.f);
    for (int y = 28; y < 36; ++y)
        for (int x = 28; x < 36; ++x)
            sea[size_t(y) * n + x] = -1.f;
    travel = Relax(sea, n, cell, omega);
    CHECK(Confidence(travel, n, 20, 32) > 0.95f);
    CHECK(Confidence(travel, n, 22, 22) > 0.95f);
}

TEST_CASE("Shore: the breaking crest (R8b): peaked, pitched forward, a lip curling into a tube over a wall, never crossing itself")
{
    // The stage through breaking: none until the wave is as high as the depth allows, all of it a
    // little shoreward, none again by where it has collapsed into white water.
    CHECK(ShoreCurlStage(0.9f) == 0.f);
    CHECK(ShoreCurlStage(1.0f) == 0.f);
    CHECK(ShoreCurlStage(1.45f) == doctest::Approx(1.f));
    CHECK(ShoreCurlStage(1.2f) > 0.f);
    CHECK(ShoreCurlStage(1.2f) < 1.f);
    CHECK(ShoreCurlStage(2.3f) == 0.f);
    // The crest's shape: a cosine far out, peaked as it nears breaking, its mean 0 and its crest to
    // trough 2 whatever the peaking (the amplitude keeps its meaning for the depth's cap).
    CHECK(ShoreCrestPeak(0.f) == 1.f);
    CHECK(ShoreCrestPeak(1.f) == 5.f);
    CHECK(ShoreCrestPeak(2.f) == 8.f);
    for (const float q : { 1.f, 2.5f, 5.f, 8.f })
    {
        double mean = 0.0;
        const int n = 4000;
        for (int i = 0; i < n; ++i)
            mean += ShoreCrestHeight(6.2831853f * (float(i) + 0.5f) / n, q) / n;
        CHECK(mean == doctest::Approx(0.0).epsilon(0.01));
        CHECK(ShoreCrestHeight(0.f, q) - ShoreCrestHeight(3.14159265f, q) == doctest::Approx(2.f).epsilon(1e-4));
        CHECK(ShoreCrestMean(q) == doctest::Approx(std::tgamma(q + 0.5f) / (std::sqrt(3.14159265f) * std::tgamma(q + 1.f))).epsilon(0.006));
    }
    CHECK(ShoreCrestHeight(0.f, 8.f) > 1.5f);   // (peaked: the crest well above the still water, the trough shallow)
    CHECK(ShoreCrestHeight(1.f, 1.f) == doctest::Approx(std::cos(1.f)).epsilon(0.01));   // (the mean's approximation)

    // The cross-section at every stage and steepness: a simple curve (no two of its segments cross,
    // the tip's cusp aside), continuous (no segment much longer than its neighbours' material), and
    // at the fullest a lip ahead of a steep face with a tube between.
    const auto cross = [](float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy) {
        const auto o = [](float px, float py, float qx, float qy, float rx, float ry) { return (qx - px) * (ry - py) - (qy - py) * (rx - px); };
        // (Segments on one straight line aren't crossings: a tolerance against float noise.)
        const float e = 1e-7f;
        const float o1 = o(ax, ay, bx, by, cx, cy), o2 = o(ax, ay, bx, by, dx, dy), o3 = o(cx, cy, dx, dy, ax, ay), o4 = o(cx, cy, dx, dy, bx, by);
        return o1 * o2 < -e * e && o3 * o4 < -e * e;
    };
    const float lipEnd = 2.f * SHORE_LIP_SHEET + SHORE_LIP_WALL + SHORE_LIP_TOE;
    for (const float ka : { 0.08f, 0.185f, 0.3f })
        for (const float q : { 3.f, 8.f })
            for (const float stage : { 0.05f, 0.3f, 0.6f, 1.f })
            {
                const int n = 600;
                std::vector<float> m(n), x(n), y(n);
                float longest = 0.f;
                for (int i = 0; i < n; ++i)
                {
                    m[size_t(i)] = -6.f + 13.f * float(i) / float(n - 1);
                    float inWindow;
                    ShoreBreakerProfile(m[size_t(i)], stage, ka, q, x[size_t(i)], y[size_t(i)], inWindow);
                    if (i > 0)
                        longest = std::max(longest, std::hypot(x[size_t(i)] - x[size_t(i) - 1], y[size_t(i)] - y[size_t(i) - 1]));
                }
                CHECK(longest < 5.f * 13.f / float(n - 1));   // (stretched at most five times: no jumps)
                int crossings = 0;
                for (int i = 0; i + 1 < n; ++i)
                    for (int j = i + 2; j + 1 < n; ++j)
                    {
                        if (std::fabs(m[size_t(i)] - SHORE_LIP_SHEET) < 0.1f && std::fabs(m[size_t(j)] - SHORE_LIP_SHEET) < 0.1f)
                            continue;   // (the tip, where the lip's two sides meet)
                        if (cross(x[size_t(i)], y[size_t(i)], x[size_t(i) + 1], y[size_t(i) + 1], x[size_t(j)], y[size_t(j)], x[size_t(j) + 1], y[size_t(j) + 1]))
                        {
                            if (crossings == 0)
                                MESSAGE("ka " << ka << " q " << q << " stage " << stage << ": m " << m[size_t(i)] << " (" << x[size_t(i)] << ", " << y[size_t(i)] << ") crosses m " << m[size_t(j)] << " (" << x[size_t(j)] << ", " << y[size_t(j)] << ")");
                            ++crossings;
                        }
                    }
                CHECK(crossings == 0);
            }
    // At the fullest (ka 0.185, q 8): the tip lands ahead of the wall's foot and below the crest, the
    // tube's roof (the lip's underside) well above the wall's foot, the wall near vertical.
    float xTip, yTip, xFoot, yFoot, xCrest, yCrest, xRoof, yRoof, xTop, yTop, w;
    ShoreBreakerProfile(SHORE_LIP_SHEET, 1.f, 0.185f, 8.f, xTip, yTip, w);
    ShoreBreakerProfile(2.f * SHORE_LIP_SHEET + SHORE_LIP_WALL, 1.f, 0.185f, 8.f, xFoot, yFoot, w);
    ShoreBreakerProfile(2.f * SHORE_LIP_SHEET, 1.f, 0.185f, 8.f, xTop, yTop, w);
    ShoreBreakerProfile(0.f, 1.f, 0.185f, 8.f, xCrest, yCrest, w);
    ShoreBreakerProfile(1.6f * SHORE_LIP_SHEET, 1.f, 0.185f, 8.f, xRoof, yRoof, w);
    CHECK(xTip > xFoot);
    CHECK(yTip < yCrest - 1.f);
    CHECK(yRoof > yFoot + 0.5f);
    CHECK(std::fabs(xFoot - xTop) < 0.3f * (yTop - yFoot));
    CHECK(xCrest == doctest::Approx(SHORE_LIP_SHIFT));
    // Stage 0 and outside the window: the undisturbed wave.
    ShoreBreakerProfile(1.f, 0.f, 0.185f, 8.f, xTip, yTip, w);
    CHECK(xTip == 1.f);
    CHECK(yTip == doctest::Approx(ShoreCrestHeight(-0.185f, 8.f)));
    CHECK(w == 0.f);
    ShoreBreakerProfile(lipEnd + 0.5f, 1.f, 0.185f, 8.f, xTip, yTip, w);
    CHECK(xTip == lipEnd + 0.5f);
    CHECK(w == 0.f);
}

TEST_CASE("Shore: the depth where the swell first breaks is where its grown height meets the depth's limit")
{
    const float omega = 6.2831853f / std::sqrt(6.2831853f * 40.f / 9.81f);   // (a 40 m swell)
    CHECK(ShoreBreakingDepth(omega, 0.f) == 0.f);
    float before = 0.f;
    for (const float height : { 0.25f, 0.5f, 1.f, 2.f, 6.f })
    {
        const float d = ShoreBreakingDepth(omega, 0.5f * height);
        const float grown = ShoreTrainsGrown(0.5f * height, omega, d);   // (the biggest wave of a set: the trains in step)
        CHECK(grown == doctest::Approx(0.5f * SHORE_BREAKING * d).epsilon(1e-3));
        CHECK(d > before);   // (bigger swells break further out)
        before = d;
    }
    // A metre of swell's biggest waves break in about 2 m of water (the trains in step: about 2.5 m
    // high there).
    const float d = ShoreBreakingDepth(omega, 0.5f);
    CHECK(d > 1.5f);
    CHECK(d < 2.6f);
}

TEST_CASE("Shore: the swell comes in sets (R8a): the trains' sum rises and falls, and the small waves between don't break where the big ones do")
{
    // The three trains' shares and rates: the biggest wave (all in step) about one and a half times
    // the swell, the smallest a fraction of it; no two groups alike (the third rate off the beat).
    float sum = 0.f, energy = 0.f;
    for (int train = 0; train < SHORE_TRAINS; ++train)
    {
        sum += ShoreTrainShare(train);
        energy += ShoreTrainShare(train) * ShoreTrainShare(train);
        CHECK(ShoreTrainRate(train) <= 1.f);
    }
    CHECK(sum == doctest::Approx(1.48f));
    CHECK(energy > 0.8f);   // (about the two trains' energy before R8a, 0.89)
    CHECK(std::fabs(ShoreTrainRate(2) / ShoreTrainRate(1) - ShoreTrainRate(1) / ShoreTrainRate(0)) > 0.015f);
    // Over time at one place, the envelope (what the depth caps and what breaks) swings between the
    // trains against each other and all in step.
    const float omega = 6.2831853f / std::sqrt(6.2831853f * 40.f / 9.81f);
    float lowest = 1e9f, highest = 0.f;
    for (int i = 0; i < 20000; ++i)
    {
        const float t = float(i) * 0.05f;
        float re = 0.f, im = 0.f;
        for (int train = 0; train < SHORE_TRAINS; ++train)
        {
            const float theta = omega * ShoreTrainRate(train) * t;
            re += ShoreTrainShare(train) * std::cos(theta);
            im += ShoreTrainShare(train) * std::sin(theta);
        }
        const float height = std::sqrt(re * re + im * im);
        lowest = std::min(lowest, height);
        highest = std::max(highest, height);
    }
    CHECK(highest > 1.4f);   // (nearly all in step at some moment)
    CHECK(lowest < 0.3f);    // (nearly cancelling at another)
    // At the depth where the biggest waves just break, a wave of the envelope's lowest height is far
    // from breaking (it breaks further in, or not at all).
    const float d = ShoreBreakingDepth(omega, 0.5f);
    const float most = 0.5f * SHORE_BREAKING * d;
    CHECK(ShoreTrainsGrown(0.5f, omega, d) / most == doctest::Approx(1.f).epsilon(1e-2));
    CHECK(lowest / sum * ShoreTrainsGrown(0.5f, omega, d) / most < 0.3f);
}

TEST_CASE("Shore: peeling (R8a): the trains of a set come from slightly different ways, so a set's peak slides along the crest; only the swell's way is used")
{
    const float omega = 1.f;
    const float2 swell(0.f, 1.f);   // (the swell travels towards +z)
    // The first train takes no offset: the offsets are the others' against it.
    CHECK(ShoreGroupOffset(omega, 0, float2(10.f, 3.f), swell) == 0.f);
    // The others' grow along the crest (x), not along the way (z), by their along-crest wavenumber.
    const float a = ShoreGroupOffset(omega, 1, float2(10.f, 0.f), swell);
    const float b = ShoreGroupOffset(omega, 1, float2(20.f, 0.f), swell);
    const float c = ShoreGroupOffset(omega, 1, float2(10.f, 40.f), swell);
    CHECK(b == doctest::Approx(2.f * a));
    CHECK(c == doctest::Approx(a));
    const float k1 = omega * SHORE_TRAIN_RATE_1 * omega * SHORE_TRAIN_RATE_1 / SHORE_GRAVITY;
    CHECK(std::abs(a) == doctest::Approx(k1 * std::sin(SHORE_TRAIN_SPREAD) * 10.f));
    // The second and third trains lean to either side, so the set's peak doesn't just slide one way.
    const float d = ShoreGroupOffset(omega, 2, float2(10.f, 0.f), swell);
    CHECK(a * d < 0.f);
    // A set's peak runs along the beach: the trains' difference in turning is made up by the offset
    // at a point further along; at a walking to running pace for a swell of this period.
    const float rateDifference = omega * (1.f - SHORE_TRAIN_RATE_1);
    const float speedAlong = rateDifference / std::abs(a / 10.f);   // (metres a second along the crest)
    CHECK(speedAlong > 1.f);
    CHECK(speedAlong < 100.f);
    // Along the crest, the peak comes round every few tens of metres at least (short-crested sets,
    // not a checkerboard): more than 50 m for a 16 m swell.
    const float omega16 = std::sqrt(SHORE_GRAVITY * 6.2831853f / 16.f);
    const float perMetre = std::abs(ShoreGroupOffset(omega16, 2, float2(1.f, 0.f), swell));
    CHECK(6.2831853f / perMetre > 50.f);
    // Turning the swell turns the pattern with it: along the swell's way the offset is 0 for any way.
    const float2 swell2 = normalize(float2(1.f, 1.f));
    CHECK(ShoreGroupOffset(omega, 1, swell2 * 30.f, swell2) == doctest::Approx(0.f).epsilon(1e-4));
}

TEST_CASE("Shore: where nothing curls, ShoreTrain's exact slopes match the shape's differences")
{
    const float a = 0.3f, k = 0.628f, depth = 1.f;
    for (const float limit : { 0.2f, 0.8f, 1.3f })
        for (float theta = 0.05f; theta < 6.2f; theta += 0.37f)
        {
            float along, up, alongSlope, upSlope, lip, al2, up2, s2, u2, l2, al0, up0, s0, u0, l0;
            ShoreTrain(theta, a, k, depth, limit, 0.f, 0.f, along, up, alongSlope, upSlope, lip);
            const float dtheta = 1e-3f;
            ShoreTrain(theta + dtheta, a, k, depth, limit, 0.f, 0.f, al2, up2, s2, u2, l2);
            ShoreTrain(theta - dtheta, a, k, depth, limit, 0.f, 0.f, al0, up0, s0, u0, l0);
            // (A step of dtheta in the turning is -dtheta / (k a) in m, in units of the amplitude.)
            const float dm = -dtheta / (k * a);
            CHECK(alongSlope == doctest::Approx((al2 - al0) / (2.f * dm * a)).epsilon(0.02).scale(0.05));
            CHECK(upSlope == doctest::Approx((up2 - up0) / (2.f * dm * a)).epsilon(0.02).scale(0.05));
            CHECK(lip == 0.f);
        }
}

TEST_CASE("Shore: a wave drawn by ShoreTrain (R8b): the breaking crest's shape where it curls, the plain wave where it doesn't, slopes matching")
{
    const float omega = 6.2831853f / std::sqrt(6.2831853f * 40.f / 9.81f);
    const float depth = 1.5f, a = 0.5f * SHORE_BREAKING * depth;
    const float k = ShoreWaveNumber(omega, depth);
    for (const float curl : { 0.f, 0.5f, 1.f })
    {
        const float limit = 1.0f + 0.45f * curl;
        bool folded = false;
        float last = -1e9f, highest = -1e9f;
        for (int i = 1; i < 2000; ++i)
        {
            const float theta = 6.2831853f * float(i) / 2000.f;   // (from just past the crest, round the back, to just before it)
            float along, up, alongSlope, upSlope, lip;
            ShoreTrain(theta, a, k, depth, limit, curl, 0.f, along, up, alongSlope, upSlope, lip);
            const float wrapped = theta > 3.14159265f ? theta - 6.2831853f : theta;
            const float xi = -wrapped / k;
            // (The slopes match the shape's own change a step along the way.)
            const float dtheta = -k * 0.002f;
            float along2, up2, s2, u2, lip2;
            ShoreTrain(std::fmod(theta + dtheta + 6.2831853f, 6.2831853f), a, k, depth, limit, curl, 0.f, along2, up2, s2, u2, lip2);
            // (Away from the design's joints, where the shape has a kink and the slope is a compromise.)
            const float m = xi / a;
            bool joint = false;
            for (const float at : { -SHORE_LIP_BACK, -SHORE_LIP_BACK + 1.5f, 0.f, SHORE_LIP_SHEET, 2.f * SHORE_LIP_SHEET,
                     2.f * SHORE_LIP_SHEET + SHORE_LIP_WALL, 2.f * SHORE_LIP_SHEET + SHORE_LIP_WALL + SHORE_LIP_TOE })
                joint = joint || std::fabs(m - at) < 0.04f;
            if (!joint || curl == 0.f)
            {
                CHECK((along2 - along) / 0.002f == doctest::Approx(alongSlope).epsilon(0.05).scale(1.f));
                CHECK((up2 - up) / 0.002f == doctest::Approx(upSlope).epsilon(0.05).scale(1.f));
            }
            if (curl == 0.f)
                CHECK(lip == 0.f);
            highest = std::max(highest, up);
            // Walking seaward up the front of the wave (theta rising from pi, the trough, towards 2 pi,
            // the crest, the still point coming back towards the crest's): the surface folds back where
            // the lip overhangs (its water further shoreward than the water before it).
            if (theta > 3.14159265f)
            {
                const float x = xi + along;
                if (last > -1e8f)
                    folded = folded || x > last + 1e-4f;
                last = x;
            }
        }
        if (curl == 1.f)
            CHECK(folded);
        if (curl == 0.f)
            CHECK_FALSE(folded);
        CHECK(highest > 0.9f * a);
        CHECK(highest < 1.8f * a);
    }
}

namespace
{
    // A ray straight down crossing surfaces at `hits` (heights, highest first), as
    // water/WaterBed.hlsli's WaterBedHeight goes through them.
    float BedUnder(std::initializer_list<float> hits, float waterLevel)
    {
        int above = 0;
        float top = 0.f, lowest = 0.f;
        int n = 0;
        for (const float height : hits)
        {
            if (n++ >= SHORE_BED_HITS)
                break;
            float bed;
            if (ShoreBedHit(height, waterLevel, above, top, lowest, bed))
                return bed;
        }
        return ShoreBedMissed(above, top, lowest, waterLevel);
    }
}


TEST_CASE("Shore: what's under the water passes things hanging over it in the open air")
{
    // The sea floor 2 m down, nothing above it: the floor.
    CHECK(BedUnder({ -2.f }, 0.f) == -2.f);
    // Terrain 3 m above the water (open underneath): land, as high as it is.
    CHECK(BedUnder({ 3.f }, 0.f) == 3.f);
    // A boulder floating 1 m above the water (its top, its underside), the floor 2 m down: the floor
    // (2026-10-22: "a rock ... placed above but not touching the ocean").
    CHECK(BedUnder({ 4.f, 1.f, -2.f }, 0.f) == -2.f);
    // A cliff hanging over the water: the same; the water runs in under it.
    CHECK(BedUnder({ 6.f, 0.5f, -1.f }, 0.f) == -1.f);
    // A closed rock standing in the water (its top 2 m up, its underside on the floor): land at its top.
    CHECK(BedUnder({ 2.f, -1.5f, -1.5f }, 0.f) == 2.f);
    // A rock with no underside standing in the water: land too.
    CHECK(BedUnder({ 2.f, -1.f }, 0.f) == 2.f);
    // A closed rock on dry ground (its top, its underside, the ground): land at its top.
    CHECK(BedUnder({ 3.f, 1.f, 1.f }, 0.f) == 3.f);
    // A rock with no underside on dry ground (its top, the ground, nothing below): land, at the ground.
    CHECK(BedUnder({ 3.f, 1.f }, 0.f) == 1.f);
    // A pier's deck, one face over the water: what's under it counts as solid (land at the deck).
    CHECK(BedUnder({ 1.f, -3.f }, 0.f) == 1.f);
    // Nothing at all: deep water.
    CHECK(BedUnder({}, 0.f) == -SHORE_BED_NONE);
    // The water's level counts: a floor at 10 m up, the water at 12 m, a boulder over it.
    CHECK(BedUnder({ 15.f, 13.f, 10.f }, 12.f) == 10.f);
}

TEST_CASE("Shore: the crests peak no narrower than the vertices drawing them can hold (the torn surface of 2026-10-23)")
{
    // No vertices to mind: no limit.
    CHECK(ShoreCrestDrawable(0.6f, 0.f) > 100.f);
    // A 10 m wave (k 0.63) seen by the nearest tiles' vertices (footprint 0.2 m): the sharpest crest
    // (8) is fine; 20 m from the camera (footprint 0.5 m): no sharper than about 6; 50 m (1.25 m): a cosine.
    CHECK(ShoreCrestDrawable(0.628f, 0.2f) > 8.f);
    CHECK(ShoreCrestDrawable(0.628f, 0.5f) == doctest::Approx(6.25f).epsilon(0.02));
    CHECK(ShoreCrestDrawable(0.628f, 1.25f) == doctest::Approx(1.f).epsilon(0.02));
    // The capped crest is at least four times the footprint wide at half its height, whatever the wave.
    for (const float k : { 0.3f, 0.63f, 1.2f })
        for (const float footprint : { 0.4f, 0.8f, 1.6f })
        {
            const float q = ShoreCrestDrawable(k, footprint);
            if (q <= 1.f)
                continue;   // (left to the wave's own fade)
            const float halfWidth = std::acos(2.f * std::pow(0.5f, 1.f / q) - 1.f) / k;
            CHECK(2.f * halfWidth >= 4.f * footprint * 0.95f);
        }
    // Through ShoreTrain: a breaking crest (limit 1.5, no curl) drawn by vertices 60 cm apart is
    // wider than the one the pixels alone would show: higher most of a radian from its top.
    const float a = 0.3f, k = 0.628f, depth = 1.f;
    float along, up, alongSlope, upSlope, lip, along2, up2, s2, u2, lip2;
    ShoreTrain(0.7f, a, k, depth, 1.5f, 0.f, 0.f, along, up, alongSlope, upSlope, lip);
    ShoreTrain(0.7f, a, k, depth, 1.5f, 0.f, 0.6f, along2, up2, s2, u2, lip2);
    CHECK(up2 > up + 0.02f);
    // And at its top the same height: the cap changes the width, not the height.
    ShoreTrain(0.f, a, k, depth, 1.5f, 0.f, 0.f, along, up, alongSlope, upSlope, lip);
    ShoreTrain(0.f, a, k, depth, 1.5f, 0.f, 0.6f, along2, up2, s2, u2, lip2);
    CHECK(up2 == doctest::Approx(up).epsilon(0.15));
}

TEST_CASE("Shore: the map read smoothly has no kink at a texel, keeps a straight slope as it is, and is what its two reads make")
{
    // (2026-11-26: crests near the shore in straight pieces with kinks between them, slabs of
    // water lifted at the waterline, staying put as the waves passed: the 50 cm map blended in straight
    // lines. Gone with Shore Waves off.)
    // A row of texels, read as the sampler does (a straight line between two neighbours).
    const std::vector<float> row = { 0.f, 0.2f, 1.5f, 1.4f, 3.f, 2.f, 2.1f, 0.5f, 0.f, 0.f };
    auto plain = [&](float at) {   // (at: texels, a texel's centre at a whole number)
        const float base = std::floor(at);
        const int i = int(base);
        return row[size_t(i)] + (row[size_t(i) + 1] - row[size_t(i)]) * (at - base);
    };
    auto smooth = [&](float at) {
        const float base = std::floor(at);
        float g0, t0, g1, t1;
        ShoreSmoothBlend(at - base, g0, t0, g1, t1);
        return g0 * plain(base - 1.f + t0) + g1 * plain(base + 1.f + t1);
    };
    // Its two reads stand for the four texels' weights, which add up to 1 and are never negative.
    for (float f = 0.f; f <= 1.f; f += 0.05f)
    {
        CAPTURE(f);
        float g0, t0, g1, t1;
        ShoreSmoothBlend(f, g0, t0, g1, t1);
        CHECK(g0 + g1 == doctest::Approx(1.f));
        CHECK(g0 >= 0.f);
        CHECK(g1 >= 0.f);
        CHECK(t0 >= 0.f);
        CHECK(t0 <= 1.f);
        CHECK(t1 >= 0.f);
        CHECK(t1 <= 1.f);
        const float w0 = g0 * (1.f - t0), w1 = g0 * t0, w2 = g1 * (1.f - t1), w3 = g1 * t1;
        const float direct = w0 * row[2] + w1 * row[3] + w2 * row[4] + w3 * row[5];
        CHECK(smooth(3.f + f) == doctest::Approx(direct).epsilon(1e-4));
    }
    // No kink: the slope just before a texel's centre is the slope just after it. The plain read's
    // jumps there (that was the kink in a crest).
    const float h = 1e-2f;
    float worstSmooth = 0.f, worstPlain = 0.f;
    for (float texel = 2.f; texel <= 6.f; texel += 1.f)
    {
        worstSmooth = std::max(worstSmooth, std::abs((smooth(texel + h) - smooth(texel)) - (smooth(texel) - smooth(texel - h))) / h);
        worstPlain = std::max(worstPlain, std::abs((plain(texel + h) - plain(texel)) - (plain(texel) - plain(texel - h))) / h);
    }
    CHECK(worstPlain > 1.f);
    CHECK(worstSmooth < 0.05f);
    // And no step in the value across a texel's centre, where the four texels read change.
    for (float texel = 2.f; texel <= 6.f; texel += 1.f)
        CHECK(smooth(texel - 1e-4f) == doctest::Approx(smooth(texel + 1e-4f)).epsilon(1e-3));
    // A steady slope (the sea bed shelving evenly, the travel time rising evenly) is read as it is.
    const std::vector<float> ramp = { 0.f, 0.5f, 1.f, 1.5f, 2.f, 2.5f, 3.f };
    for (float at = 1.f; at <= 4.f; at += 0.13f)
    {
        const float base = std::floor(at);
        float g0, t0, g1, t1;
        ShoreSmoothBlend(at - base, g0, t0, g1, t1);
        auto line = [&](float x) { return 0.5f * x; };
        CHECK(g0 * line(base - 1.f + t0) + g1 * line(base + 1.f + t1) == doctest::Approx(0.5f * at).epsilon(1e-4));
    }
    (void)ramp;
    // A lone texel unlike its neighbours counts for two thirds of itself: smoothed, not kept.
    const std::vector<float> spike = { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f };
    {
        float g0, t0, g1, t1;
        ShoreSmoothBlend(0.f, g0, t0, g1, t1);
        auto read = [&](float at) {
            const float base = std::floor(at);
            return spike[size_t(base)] + (spike[size_t(base) + 1] - spike[size_t(base)]) * (at - base);
        };
        CHECK(g0 * read(2.f + t0) + g1 * read(4.f + t1) == doctest::Approx(2.f / 3.f).epsilon(1e-3));
    }
}

TEST_CASE("Shore: the shore's waves read the map smoothly, the swash and the rest as before; the measurement switch's bit")
{
    const std::string ocean = [] {
        std::ifstream in(std::string(RAY_SOURCE_DIR) + "/shaders/surface/Ocean.hlsli", std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }();
    // Where the waves are placed (the mesh's vertices, the pixels' slopes, what's too small to see):
    // the smooth read, three times; the swash handed the plain one each time.
    size_t waves = 0, swash = 0;
    for (size_t at = 0; (at = ocean.find("const ShoreHere here = OceanShoreWavesAt(position, shore);", at)) != std::string::npos; ++at)
        ++waves;
    for (size_t at = 0; (at = ocean.find("OceanSwashAt(position, OceanShoreForSwash(position, shore, here))", at)) != std::string::npos; ++at)
        ++swash;
    CHECK(waves == 3);
    CHECK(swash == 3);
    // (The wakes' share reads the plain map and hands the swash that: one use of the plain `here`.)
    CHECK(ocean.find("const ShoreHere here = OceanShoreAt(position, OceanShoreParameters());\n    if (!here.known)\n        return 1.0;\n    const SwashHere swash = OceanSwashAt(position, here);") != std::string::npos);
    // The bit is far above any texture's number and leaves "no map" (-1) alone.
    CHECK(SHORE_TEXTURE_PLAIN == 0x40000000);
    CHECK((-1 | SHORE_TEXTURE_PLAIN) < 0);
    CHECK(((1234 | SHORE_TEXTURE_PLAIN) & ~SHORE_TEXTURE_PLAIN) == 1234);
}

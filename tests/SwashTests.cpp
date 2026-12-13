// RayEngine - the swash (R4b, shaders/water/Swash.h): the GPU's steps run on the CPU over a small
// grid. Still water on a sloping beach stays still; without the sea holding it, the water is kept
// (none made or lost, but for what soaks in); a wave arriving runs up the sand past the still
// water's edge and drains back; the sheet never goes below empty.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "water/Swash.h"
#include "surface/EngineBlock.h"

#include <cstddef>
#include "water/Shore.h"
#include "surface/Wet.h"

using namespace ray;
using namespace ray::shader;

TEST_CASE("Swash: the engine's block carries the swash's map where surface/Ocean.hlsli reads it")
{
    // (OceanShoreParameters, OceanShoreAt and OceanSwashAt load these byte offsets.)
    CHECK(offsetof(shader::EngineBlock, shoreTexture) == 160);
    CHECK(offsetof(shader::EngineBlock, shoreSwellWay) == 184);
    CHECK(offsetof(shader::EngineBlock, swashTexture) == 192);
    CHECK(offsetof(shader::EngineBlock, breakingDepth) == 196);
    CHECK(offsetof(shader::EngineBlock, swashOrigin) == 200);
    CHECK(SWASH_AREA == doctest::Approx(SWASH_N * SWASH_CELL));
}

TEST_CASE("Swash: tracing the beds again keeps the water where it is (drained cells stay dry)")
{
    // A cell below the sea's level the backwash has drained stays dry, not refilled to the sea.
    CHECK(SwashKept(true, 0.f, -0.2f, -0.2f, 0.2f) == 0.f);
    // Water standing keeps its height on the bed as it is now; a cell new to the grid starts still.
    CHECK(SwashKept(true, 0.3f, -0.1f, -0.1f, 0.1f) == doctest::Approx(0.3f));
    CHECK(SwashKept(true, 0.3f, -0.1f, 0.f, 0.f) == doctest::Approx(0.2f));
    CHECK(SwashKept(false, 0.f, 0.f, -0.5f, 0.5f) == doctest::Approx(0.5f));
    // A dry cell whose ground was taken away (something moved off it) gets no water from its old height.
    CHECK(SwashKept(true, 0.f, 1.8f, 0.1f, -0.1f) == 0.f);
}

TEST_CASE("Swash: the water drawn sinks smoothly under the sand as the sheet drains")
{
    // Sand 30 cm above the sea: a thinning sheet's drawn surface goes from its own to under the sand
    // and the sea without a jump (the water's edge slides back rather than snapping a cell at a time).
    const float bed = 0.3f;
    CHECK(SwashShownSurface(0.05f, bed, bed, 0.f) == doctest::Approx(0.35f));
    CHECK(SwashShownSurface(0.f, bed, bed, 0.f) == doctest::Approx(-0.05f));
    float last = SwashShownSurface(0.02f, bed, bed, 0.f);
    float biggest = 0.f;
    for (int i = 1; i <= 400; ++i)
    {
        const float now = SwashShownSurface(0.02f * (1.f - float(i) / 400.f), bed, bed, 0.f);
        CHECK(now <= last + 1e-6f);
        biggest = std::max(biggest, last - now);
        last = now;
    }
    CHECK(biggest < 0.01f);
    // A sheet as thin as it's drawn whole (SWASH_SHOWN) stands clear of the sand between the cells'
    // centres: at least SWASH_LIFT above its bed; a deep one at its own height; thinner ones sink.
    CHECK(SwashShownSurface(SWASH_SHOWN, bed, bed, 0.f) >= bed + SWASH_LIFT - 1e-6f);
    CHECK(SwashShownSurface(0.1f, bed, bed, 0.f) == doctest::Approx(bed + 0.1f));
    CHECK(SwashShownSurface(0.5f * SWASH_SHOWN, bed, bed, 0.f) < bed);
    // Beside a rock on dry sand: under the sand, not up the rock.
    CHECK(SwashShownSurface(0.f, 1.0f, 0.3f, 0.f) < 0.f);
}

TEST_CASE("Swash: the sheet's look fades out as it thins, over the Edge Softness, unevenly by the Edge Breakup")
{
    const float soft = 0.3f, breakup = 0.6f;
    // Nothing of water's look over the whole ramp the thin sheet is drawn on (up to SWASH_SHOWN): no
    // lip, and a cell that has just got wet (a few millimetres) doesn't pop in. Whatever the softness.
    for (const float softness : { 0.f, 0.05f, 0.3f, 1.f })
    {
        CHECK(SwashFilm(0.f, 0.f, softness, breakup) == 0.f);
        CHECK(SwashFilm(2.f * SWASH_DRY, 0.f, softness, breakup) == 0.f);
        CHECK(SwashFilm(SWASH_SHOWN, 0.f, softness, breakup) == 0.f);
    }
    // All of it from the reach (whatever the pattern), and well past; rising smoothly between.
    CHECK(SwashFilm(SwashFilmReach(soft, breakup), 1.f, soft, breakup) == doctest::Approx(1.f));
    CHECK(SwashFilm(SwashFilmReach(soft, breakup), 0.f, soft, breakup) == 1.f);
    CHECK(SwashFilm(2.f, 1.f, soft, breakup) == 1.f);
    float last = 0.f;
    for (float depth = 0.f; depth < 0.6f; depth += 0.001f)
    {
        const float film = SwashFilm(depth, 0.5f, soft, breakup);
        CHECK(film >= last);
        CHECK(film - last < 0.02f);
        last = film;
    }
    // A softer edge shows less of the water at the same depth: the fade is longer.
    CHECK(SwashFilm(0.1f, 0.f, 0.1f, 0.f) > SwashFilm(0.1f, 0.f, 0.3f, 0.f));
    CHECK(SwashFilm(0.1f, 0.f, 0.3f, 0.f) > SwashFilm(0.1f, 0.f, 1.f, 0.f));
    // Softness 0: a hard edge, just past the ramp.
    CHECK(SwashFilm(SWASH_FILM_FROM + 0.001f, 0.f, 0.f, 0.f) == 1.f);
    // Where the pattern is high the water must be deeper to show: the edge isn't one depth's line;
    // with no breakup it is.
    CHECK(SwashFilm(0.1f, 0.f, soft, breakup) > 0.f);
    CHECK(SwashFilm(0.1f, 1.f, soft, breakup) == 0.f);
    CHECK(SwashFilm(0.1f, 0.f, soft, 0.f) == SwashFilm(0.1f, 1.f, soft, 0.f));
}

TEST_CASE("Swash: it takes over from the shore's waves past where their breaking lips fall")
{
    // Small swells (or none): held to the waves from 1 m deep, its own below 50 cm.
    CHECK(SwashShare(1.0f, 0.f) == 0.f);
    CHECK(SwashShare(0.5f, 0.f) == doctest::Approx(1.f));
    CHECK(SwashShare(0.75f, 0.f) == doctest::Approx(0.5f));
    // A swell breaking in 4 m of water: the waves' own down to 2 m (where the lip has fallen: the
    // curl over by about half the breaking depth, ShoreCurlStage), the swash's below 1 m.
    CHECK(SwashShare(2.0f, 4.f) == 0.f);
    CHECK(SwashShare(1.0f, 4.f) == doctest::Approx(1.f));
    const float omega = 6.2831853f / std::sqrt(6.2831853f * 40.f / 9.81f);
    for (const float height : { 1.f, 2.f, 4.f })
    {
        const float breaking = ShoreBreakingDepth(omega, 0.5f * height);
        // Where the swash first has a say, the lip has (nearly) fallen.
        const float d = SwashHandover(breaking);
        if (d > 1.0f)
        {
            const float grown = ShoreTrainsGrown(0.5f * height, omega, d);
            CHECK(ShoreCurlStage(grown / (0.5f * SHORE_BREAKING * d)) < 0.2f);
        }
        CHECK(SwashHandover(breaking) - SwashOwn(breaking) >= 0.5f - 1e-5f);
        CHECK(SwashOwn(breaking) >= 0.5f - 1e-5f);
    }
    // The forcing is the waves' share: full where the swash has none, none where it has all.
    CHECK(SwashForcing(2.5f, 50.f, 4.f) == doctest::Approx(1.f));
    CHECK(SwashForcing(0.5f, 50.f, 4.f) == 0.f);
    CHECK(SwashForcing(0.5f, 0.f, 4.f) == doctest::Approx(1.f));   // (and at the grid's edges)
}

TEST_CASE("Swash: the water drawn over a rock standing in deep water stays at the sea's level")
{
    // A rock's top 2 m up (dry) beside the sea 3 m deep (wet, its floor 3 m down): the water drawn
    // over the rock (hidden in it) a little under the sea's level, not down at the sea floor, so
    // between them it doesn't hang in spikes along the rock (2026-10-22).
    float lowest = 2.f;
    lowest = SwashLowestDryBed(lowest, -3.f, 3.f);   // (the deep water beside it)
    lowest = SwashLowestDryBed(lowest, 2.f, 0.f);    // (more of the rock)
    CHECK(lowest == 2.f);
    CHECK(SwashShownSurface(0.f, 2.f, lowest, 0.f) == doctest::Approx(-0.05f));
    // A drained hollow beside dry sand still takes the sand's water under the hollow's floor.
    lowest = SwashLowestDryBed(0.3f, -0.2f, 0.f);
    CHECK(SwashShownSurface(0.f, 0.3f, lowest, 0.f) == doctest::Approx(-0.25f));
}

// ---- The run-up solver (2026-10-23): the same SwashCellStep the GPU's Step runs ----
namespace
{
    struct RunUp
    {
        int nx, nz;
        std::vector<SwashCell> cells;
        std::vector<float> still;
        RunUp(int x, int z) : nx(x), nz(z), cells(size_t(x) * z), still(size_t(x) * z) {}
        SwashCell& At(int x, int z) { return cells[size_t(z) * nx + x]; }
        const SwashCell& At(int x, int z) const { return cells[size_t(z) * nx + x]; }

        // A step as water/Swash.hlsl's Step: every cell from its neighbours (walls at the edges), then
        // the cells out in deeper water held to the sea `rise` above its level, moving with it
        // shoreward (towards -x) when `forced`.
        void Step(float dt, float rise, bool forced, float breakingDepth = 2.f)
        {
            std::vector<SwashCell> next = cells;
            for (int z = 0; z < nz; ++z)
                for (int x = 0; x < nx; ++x)
                {
                    const SwashCell here = At(x, z);
                    const SwashCell l = x > 0 ? At(x - 1, z) : SwashWall(here, true);
                    const SwashCell r = x < nx - 1 ? At(x + 1, z) : SwashWall(here, true);
                    const SwashCell d = z > 0 ? At(x, z - 1) : SwashWall(here, false);
                    const SwashCell u = z < nz - 1 ? At(x, z + 1) : SwashWall(here, false);
                    SwashCell n = SwashCellStep(here, l, r, d, u, dt, here.bed > 0.f);
                    const float st = still[size_t(z) * nx + x];
                    const float forcing = forced ? SwashForcing(st, float(std::min(x, nx - 1 - x)), breakingDepth) : 0.f;
                    if (forcing > 0.f)
                    {
                        const float h = std::max(rise - here.bed, 0.f);
                        n = SwashCellForced(n, rise, -h * SwashWaveSpeed(rise, st), 0.f, forcing, dt);
                    }
                    next[size_t(z) * nx + x] = n;
                }
            cells.swap(next);
        }

        double Water() const
        {
            double total = 0.0;
            for (const SwashCell& c : cells)
                total += c.h;
            return total * SWASH_CELL * SWASH_CELL;
        }
    };

    // A beach rising `slope` towards -x, the sea's level at 0 (0.5 m above it at x = 0).
    RunUp RunUpBeach(int nx, int nz, float slope)
    {
        RunUp s(nx, nz);
        for (int z = 0; z < nz; ++z)
            for (int x = 0; x < nx; ++x)
            {
                SwashCell& c = s.At(x, z);
                c.bed = 0.5f - slope * SWASH_CELL * float(x);
                s.still[size_t(z) * nx + x] = std::max(-c.bed, 0.f);
                c.h = std::max(-c.bed, 0.f);
                c.hu = c.hv = 0.f;
            }
        return s;
    }
}

TEST_CASE("Swash run-up solver: still water stays still on any slope and round rocks and steps, keeping all its water")
{
    RunUp s = RunUpBeach(80, 12, 0.1f);
    // A rock standing out of the water, a step in the floor, a hollow on the dry sand above.
    for (int z = 4; z < 8; ++z)
        for (int x = 40; x < 44; ++x)
            s.At(x, z).bed = 0.6f, s.At(x, z).h = 0.f;
    for (int z = 0; z < 12; ++z)
        for (int x = 60; x < 80; ++x)
            s.At(x, z).bed -= 0.5f, s.At(x, z).h = std::max(-s.At(x, z).bed, 0.f);
    s.At(5, 6).bed -= 0.2f;
    const double water = s.Water();
    for (int i = 0; i < 120 * 10; ++i)
        s.Step(SWASH_STEP, 0.f, false);
    float most = 0.f;
    for (const SwashCell& c : s.cells)
        most = std::max(most, std::abs(c.hu) + std::abs(c.hv));
    CHECK(most < 1e-4f);                                       // (no flow at all)
    CHECK(s.Water() == doctest::Approx(water).epsilon(1e-5));  // (none made, none lost: nothing soaks below the sea)
}

TEST_CASE("Swash run-up solver: water let go on a dry slope runs down without making or losing any, never below nothing")
{
    // A block of water 30 cm deep on dry sand 1 in 10 above the sea, the sand not soaking (below
    // the sea's level: the bed lowered by a metre, the sea's level still 0, so nothing counts as above it).
    RunUp s = RunUpBeach(80, 4, 0.1f);
    for (SwashCell& c : s.cells)
        c.bed -= 3.f, c.h = 0.f;
    for (int z = 0; z < 4; ++z)
        for (int x = 0; x < 8; ++x)
            s.At(x, z).h = 0.3f;
    const double water = s.Water();
    float lowest = 0.f;
    for (int i = 0; i < 120 * 6; ++i)
    {
        s.Step(SWASH_STEP, 0.f, false);
        for (const SwashCell& c : s.cells)
            lowest = std::min(lowest, c.h);
    }
    CHECK(lowest >= 0.f);
    CHECK(s.Water() == doctest::Approx(water).epsilon(1e-4));
    // It ran down the slope: most of it past the middle by now.
    double lower = 0.0;
    for (int z = 0; z < 4; ++z)
        for (int x = 40; x < 80; ++x)
            lower += s.At(x, z).h;
    CHECK(lower * SWASH_CELL * SWASH_CELL > 0.5 * water);
}

TEST_CASE("Swash run-up solver: the uprush is a sheet centimetres thick, and slides back over seconds, its edge never jumping (2026-10-23)")
{
    int measured = 0;   // (backwashes seen through to a quarter of the reach: on the gentlest beach the next wave comes first)
    for (const float slope : { 0.05f, 0.1f, 0.2f })
    {
        CAPTURE(slope);
        // 30 m of beach, a 0.3 m swell 8 s long held in the deep cells.
        RunUp s = RunUpBeach(120, 4, slope);
        int edge = 0;
        while (edge < s.nx && s.At(edge, 1).bed > 0.f)
            ++edge;
        std::vector<std::pair<float, float>> reach;   // (time, metres up the sand drawn wet)
        float thickest = 0.f;                         // the sheet's thickest, a metre up from the still edge
        float t = 0.f;
        bool finite = true;
        for (int i = 0; i < 120 * 40; ++i)
        {
            s.Step(SWASH_STEP, 0.15f * std::sin(6.2831853f * t / 8.f), true);
            t += SWASH_STEP;
            for (const SwashCell& c : s.cells)
                finite = finite && std::isfinite(c.h) && c.h >= 0.f;
            if (t > 32.f && i % 12 == 0)
            {
                int shown = edge;
                for (int x = 0; x < edge; ++x)
                    if (s.At(x, 1).h > SWASH_SHOWN) { shown = x; break; }
                reach.push_back({ t, float(edge - shown) * SWASH_CELL });
                const int up = edge - int(1.f / SWASH_CELL);
                if (up >= 0)
                    thickest = std::max(thickest, s.At(up, 1).h);
            }
        }
        CHECK(finite);
        float best = 0.f, tTop = 0.f;
        for (const auto& [time, r] : reach)
            if (r > best) { best = r; tTop = time; }
        CHECK(best * slope > 0.15f);     // (it runs up at least as high as the swell's crest)
        CHECK(thickest > 0.02f);         // (centimetres of water a metre up the sand, not a film of millimetres)
        // After the top: back down to a quarter of the way, over more than a second and a half, the
        // drawn edge never moving more than two cells in a tenth of a second.
        float tDown = -1.f;
        for (const auto& [time, r] : reach)
            if (time > tTop && tDown < 0.f && r <= 0.25f * best)
                tDown = time;
        if (tDown > 0.f)
        {
            ++measured;
            CHECK(tDown - tTop > 1.5f);
            for (size_t i = 1; i < reach.size(); ++i)
                if (reach[i].first > tTop && reach[i].first <= tDown)
                    CHECK(reach[i - 1].second - reach[i].second <= 2.f * SWASH_CELL + 1e-3f);
        }
    }
    CHECK(measured >= 2);
}

TEST_CASE("Swash run-up solver: a beach turned a quarter turn behaves the same (x and z alike)")
{
    // Water let go on a 1 in 10 slope running down x, and the same turned to run down z.
    RunUp a = RunUpBeach(40, 6, 0.1f);
    RunUp b(6, 40);
    for (int z = 0; z < 6; ++z)
        for (int x = 0; x < 40; ++x)
        {
            SwashCell& c = a.At(x, z);
            c.h = x < 6 ? 0.2f : 0.f;
            c.bed -= 3.f;   // (below the sea's level: no soaking)
            b.At(z, x) = c;
        }
    for (int i = 0; i < 120 * 3; ++i)
    {
        a.Step(SWASH_STEP, 0.f, false);
        b.Step(SWASH_STEP, 0.f, false);
    }
    for (int z = 0; z < 6; ++z)
        for (int x = 0; x < 40; ++x)
        {
            const SwashCell& p = a.At(x, z);
            const SwashCell& q = b.At(z, x);
            CHECK(q.h == doctest::Approx(p.h).epsilon(1e-4).scale(1e-3));
            CHECK(q.hv == doctest::Approx(p.hu).epsilon(1e-4).scale(1e-3));
            CHECK(q.hu == doctest::Approx(p.hv).epsilon(1e-4).scale(1e-3));
        }
}

TEST_CASE("Swash run-up solver: the drawn waterline turns at the top of the run-up without stopping for long (2026-10-23)")
{
    // The waterline as drawn: walking down the beach, where each cell's drawn surface (read between
    // cell centres, as the shaders read it) first stands above the sand. It should be still at the
    // top only as long as the water takes to turn, not the second and a half it sat on one cell.
    for (const float slope : { 0.05f, 0.1f, 0.2f })
    {
        CAPTURE(slope);
        RunUp s = RunUpBeach(120, 4, slope);
        int edge = 0;
        while (edge < s.nx && s.At(edge, 1).bed > 0.f)
            ++edge;
        const float still = float(edge) - 0.5f;   // (the still waterline, in cells)
        auto waterline = [&]() {
            auto drawn = [&](int x) {
                const SwashCell& c = s.At(x, 1);
                return SwashShownSurface(c.h, c.bed, c.bed, 0.f);
            };
            for (float fx = 0.f; fx < still; fx += 0.04f)
            {
                const int x0 = int(fx);
                const float f = fx - float(x0);
                if ((1.f - f) * drawn(x0) + f * drawn(x0 + 1) > (1.f - f) * s.At(x0, 1).bed + f * s.At(x0 + 1, 1).bed)
                    return (still - fx) * SWASH_CELL;
            }
            return 0.f;
        };
        std::vector<std::pair<float, float>> line;
        float t = 0.f;
        for (int i = 0; i < 120 * 40; ++i)
        {
            s.Step(SWASH_STEP, 0.15f * std::sin(6.2831853f * t / 8.f), true);
            t += SWASH_STEP;
            if (t > 28.f && i % 12 == 0)
                line.push_back({ t, waterline() });
        }
        size_t top = 0;
        for (size_t i = 0; i < line.size(); ++i)
            if (line[i].second > line[top].second)
                top = i;
        size_t first = top, last = top;
        while (first > 0 && std::abs(line[first - 1].second - line[first].second) < 0.01f)
            --first;
        while (last + 1 < line.size() && std::abs(line[last + 1].second - line[last].second) < 0.01f)
            ++last;
        CHECK(line[last].first - line[first].first < 0.5f);
        CHECK(line[top].second > 0.5f);   // (and it does run up the sand)
    }
}

// ---- Wet ground (decision 0015) ----

TEST_CASE("Wet sand: wet while the water covers it, drying to about a third in twenty seconds after it leaves")
{
    CHECK(SwashWetness(0.f, 0.05f, 0.01f) == 1.f);          // (covered: soaked)
    CHECK(SwashWetness(0.3f, SWASH_SOAKED_DEPTH, 0.01f) == 1.f);
    // By how much water, not whether there is any (the wet band's border follows the water's depth,
    // not the cells: no sawtooth, no tile popping in with a cell's first millimetres).
    CHECK(SwashWetness(0.f, SWASH_DRY, 0.01f) == 0.f);
    CHECK(SwashWetness(0.f, SWASH_DRY * 2.f, 0.01f) < 0.2f);
    float lastWet = 0.f;
    for (float depth = 0.f; depth <= 0.03f; depth += 0.0005f)
    {
        const float wet = SwashWetness(0.f, depth, 0.01f);
        CHECK(wet >= lastWet);
        CHECK(wet - lastWet < 0.05f);
        lastWet = wet;
    }
    // A little water on sand still wet from the last wave doesn't dry it.
    CHECK(SwashWetness(0.8f, SWASH_DRY * 2.f, 0.01f) > 0.79f);
    float w = 1.f;
    for (int i = 0; i < 120 * 20; ++i)
        w = SwashWetness(w, 0.f, SWASH_STEP);
    CHECK(w == doctest::Approx(std::exp(-1.f)).epsilon(0.01));
    CHECK(SwashWetness(0.f, 0.f, 1.f) == 0.f);              // (dry sand stays dry)
}

TEST_CASE("Wet sand: darker by about half when soaked, shiny only while a film of water lies on it")
{
    const float3 sand(0.6f, 0.5f, 0.35f);
    CHECK(WetAlbedo(sand, 0.f).x == doctest::Approx(sand.x));
    CHECK(WetAlbedo(sand, 1.f).x == doctest::Approx(sand.x * (1.f - WET_DARKEN)));
    CHECK(WetAlbedo(sand, 0.5f).y < sand.y);
    // The film: on the freshly wetted sand, gone once it starts drying properly (about two seconds).
    CHECK(WetFilm(1.f) == 1.f);
    CHECK(WetFilm(0.5f) == 0.f);
    float w = 1.f;
    int frames = 0;
    while (WetFilm(w) > 0.f && frames < 10000)
    {
        w = SwashWetness(w, 0.f, 1.f / 60.f);
        ++frames;
    }
    CHECK(float(frames) / 60.f == doctest::Approx(2.1f).epsilon(0.1));
    // Under the film, no rougher than water; dry, as it was; a smooth surface never made rougher.
    CHECK(WetRoughness(0.9f, 1.f) == doctest::Approx(WET_FILM_ROUGHNESS));
    CHECK(WetRoughness(0.9f, 0.5f) == doctest::Approx(0.9f));
    CHECK(WetRoughness(0.02f, 1.f) == doctest::Approx(0.02f));
}

TEST_CASE("Wet sand: each wave leaves the sand it ran over wet, after its water has drained away")
{
    // The run-up solver's beach (1 in 10, a 0.3 m swell), each cell's wetness kept as the Step pass
    // keeps it.
    RunUp s = RunUpBeach(120, 4, 0.1f);
    std::vector<float> wet(s.cells.size(), 0.f);
    int edge = 0;
    while (edge < s.nx && s.At(edge, 1).bed > 0.f)
        ++edge;
    int highest = edge;   // (the highest cell any water reached)
    float t = 0.f;
    for (int i = 0; i < 120 * 30; ++i)
    {
        s.Step(SWASH_STEP, 0.15f * std::sin(6.2831853f * t / 8.f), true);
        t += SWASH_STEP;
        for (size_t k = 0; k < wet.size(); ++k)
            wet[k] = SwashWetness(wet[k], s.cells[k].h, SWASH_STEP);
        for (int x = 0; x < edge; ++x)
            if (s.At(x, 1).h > SWASH_DRY) { highest = std::min(highest, x); break; }
    }
    REQUIRE(highest < edge - 2);
    // Sand the water ran over is wet; sand it never reached is dry.
    CHECK(wet[size_t(1) * s.nx + highest] > 0.3f);
    CHECK(wet[size_t(1) * s.nx + (highest - 3)] == 0.f);
    // Between the still water's edge and the top: wet sand with no water drawn on it (the band the
    // backwash leaves behind), somewhere in the last wave.
    bool band = false;
    for (int x = highest; x < edge; ++x)
        if (s.At(x, 1).h < SWASH_SHOWN && wet[size_t(1) * s.nx + x] > 0.5f)
            band = true;
    CHECK(band);
}

TEST_CASE("Wet sand: shown on bare sand and under a thin sheet, the drawn-down strip included; not on the sea floor under real depth")
{
    CHECK(SwashWetShown(1.f, 0.f) == 1.f);                        // (bare: the strip the backwash uncovers, below the still level or not)
    CHECK(SwashWetShown(1.f, 0.02f) > 0.9f);                      // (under an uprush's thin sheet: wet ground seen through it)
    CHECK(SwashWetShown(1.f, SWASH_WET_SEEN) == 0.f);             // (the sea floor under real depth: as it is)
    CHECK(SwashWetShown(0.4f, 0.f) == doctest::Approx(0.4f));     // (drying: as dry as it is)
}

TEST_CASE("Wet sand on distant beaches: damp at the waterline, dry by the waves' reach, never the fresh film")
{
    const float amplitude = 0.125f;   // (a 0.25 m swell)
    CHECK(SwashDampBand(0.f, amplitude) == doctest::Approx(SWASH_DAMP_MOST));
    CHECK(SwashDampBand(0.f, amplitude) < WET_FILM_START);                     // (no gloss: only the swash knows a wave just left)
    CHECK(SwashDampBand(-0.1f, amplitude) < SwashDampBand(-0.02f, amplitude)); // (drier up the beach)
    CHECK(SwashDampBand(-(SWASH_DAMP_REACH * amplitude + 0.1f), amplitude) == doctest::Approx(0.f));
    CHECK(SwashDampBand(-2.f, amplitude) == 0.f);                              // (high on the beach: dry)
    CHECK(SwashDampBand(-0.5f, 1.f) > 0.3f);                                   // (bigger waves reach higher)
    CHECK(SwashDampBand(SWASH_WET_SEEN, amplitude) == 0.f);                    // (the sea floor under real depth: as it is)
    CHECK(SwashDampBand(0.05f, amplitude) > 0.5f);                             // (just under: as the swash shows it)
}

TEST_CASE("Swash: beside water almost level with it, a dry cell's drawn surface lies just under its own sand")
{
    // (2026-10-27: sawtooth edges where the shoreline slants across the grid.) Up a beach, a dry
    // cell 3 cm above the water beside it: just under its sand, not down at the sea's level.
    const float bed = 0.30f, water = 0.27f;
    const float beside = SwashHighestWetSurface(-1e30f, 0.25f, water - 0.25f);
    CHECK(beside == doctest::Approx(water));
    const float shown = SwashShownSurfaceBeside(0.f, bed, 0.25f, 0.f, beside);
    CHECK(shown == doctest::Approx(bed - SWASH_UNDER));
    // The edge between this cell and the wet one (blended between their centres) meets the sand about
    // halfway: the wet cell's surface above its sand by its water, this one under by SWASH_UNDER.
    const float wetShown = SwashShownSurfaceBeside(water - 0.25f, 0.25f, 0.25f, 0.f, beside);
    const float above = wetShown - 0.25f, below = shown - bed;
    const float meets = above / (above - below);
    CHECK(meets > 0.3f);
    CHECK(meets < 0.8f);
    // A rock standing well above the water beside it: as before, under the lowest ground round it.
    CHECK(SwashShownSurfaceBeside(0.f, 1.0f, 0.3f, 0.f, 0.2f) == doctest::Approx(SwashShownSurface(0.f, 1.0f, 0.3f, 0.f)));
    // No water beside it at all: as before.
    CHECK(SwashShownSurfaceBeside(0.f, bed, bed, 0.f, -1e30f) == doctest::Approx(SwashShownSurface(0.f, bed, bed, 0.f)));
    CHECK(SwashHighestWetSurface(0.5f, 1.f, 0.f) == doctest::Approx(0.5f));   // (a dry neighbour doesn't count)
}

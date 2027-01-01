// RayEngine - the simulated ocean (the Water shader, R1): its spectrum (swell and wind sea), the
// starting waves, the settings read from a `simulated` shader, and the GPU's FFT steps run on the
// CPU against a direct sum, so the heights and slopes the GPU makes are what the waves say.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include <complex>
#include <vector>
#include "render/Zeroed.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneOcean.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"
#include "scene/ValueComponents.h"
#include "water/Glitter.h"
#include "water/OceanSpectrum.h"

using namespace ray;
using namespace donut::math;

namespace
{
    constexpr float kPi = 3.14159265f;

    float SignificantHeight(const OceanSettings& s)
    {
        double m0 = 0.0;
        constexpr int kSteps = 20000;
        constexpr float kTop = 20.f;
        for (int i = 0; i < kSteps; ++i)
            m0 += OceanFrequencySpectrum(s, (float(i) + 0.5f) * (kTop / kSteps)) * (kTop / kSteps);
        return float(4.0 * std::sqrt(m0));
    }

    // The GPU's inverse FFT of one row, as Ocean.hlsl runs it: loaded bit-reversed, then the stages.
    void InverseFft(std::vector<std::complex<float>>& values)
    {
        std::vector<std::complex<float>> a(OCEAN_N);
        for (uint i = 0; i < uint(OCEAN_N); ++i)
            a[shader::OceanBitReverse(i)] = values[i];
        for (uint length = 2; length <= uint(OCEAN_N); length *= 2)
            for (uint p = 0; p < uint(OCEAN_N) / 2; ++p)
            {
                uint first = 0, second = 0;
                float2 twiddle;
                shader::OceanButterfly(p, length, first, second, twiddle);
                const std::complex<float> top = a[first];
                const std::complex<float> bottom = a[second] * std::complex<float>(twiddle.x, twiddle.y);
                a[first] = top + bottom;
                a[second] = top - bottom;
            }
        values = a;
    }
}

TEST_CASE("The ocean's spectrum: the swell is as high as its Swell Height; more wind and more fetch, bigger seas")
{
    OceanSettings swell;
    swell.enabled = true;
    swell.windSpeed = 0.f;
    swell.swellHeight = 1.2f;
    swell.swellLength = 60.f;
    CHECK(SignificantHeight(swell) == doctest::Approx(1.2f).epsilon(0.02));
    // Its peak is at the wave of Swell Length's frequency.
    const float peak = shader::OceanFrequency(2.f * kPi / 60.f);
    CHECK(OceanFrequencySpectrum(swell, peak) > OceanFrequencySpectrum(swell, peak * 0.8f));
    CHECK(OceanFrequencySpectrum(swell, peak) > OceanFrequencySpectrum(swell, peak * 1.2f));

    OceanSettings wind;
    wind.enabled = true;
    wind.swellHeight = 0.f;
    wind.windSpeed = 8.f;
    wind.fetch = 50.f;
    const float breeze = SignificantHeight(wind);
    CHECK(breeze > 0.3f);   // (8 m/s over 50 km: a moderate sea, about a metre)
    CHECK(breeze < 2.f);
    wind.windSpeed = 15.f;
    CHECK(SignificantHeight(wind) > breeze);
    wind.windSpeed = 8.f;
    wind.fetch = 5.f;
    CHECK(SignificantHeight(wind) < breeze);
    // A stronger wind's waves peak longer (lower frequency).
    CHECK(shader::OceanWindPeak(15.f, 50000.f) < shader::OceanWindPeak(8.f, 50000.f));
}

TEST_CASE("The starting waves: each cascade its own wavenumbers; together they hold the swell's height")
{
    OceanSettings s;
    s.enabled = true;
    s.windSpeed = 0.f;
    s.swellHeight = 1.f;
    s.swellLength = 40.f;
    double variance = 0.0;
    for (int cascade = 0; cascade < OCEAN_CASCADES; ++cascade)
    {
        const std::vector<float4> waves = OceanStartingWaves(s, cascade);
        REQUIRE(waves.size() == size_t(OCEAN_N) * OCEAN_N);
        for (const float4& w : waves)
            variance += w.x * w.x + w.y * w.y + w.z * w.z + w.w * w.w;   // (h0(k) and h0(-k): both waves)
        // The opposite cell's conjugate is there: cell (x, m)'s zw is cell (N - x, N - m)'s xy, conjugated.
        const size_t a = size_t(100) * OCEAN_N + 37, b = size_t(OCEAN_N - 100) * OCEAN_N + (OCEAN_N - 37);
        CHECK(waves[a].z == doctest::Approx(waves[b].x));
        CHECK(waves[a].w == doctest::Approx(-waves[b].y));
    }
    // The grid holds nearly all of it (random draws: within a fifth).
    CHECK(4.0 * std::sqrt(variance) == doctest::Approx(1.0).epsilon(0.2));
    // The same seed, the same sea; another, another.
    CHECK(OceanStartingWaves(s, 0, 3)[5000].x == OceanStartingWaves(s, 0, 3)[5000].x);
    CHECK(OceanStartingWaves(s, 0, 3)[size_t(130) * OCEAN_N + 131].x != OceanStartingWaves(s, 0, 4)[size_t(130) * OCEAN_N + 131].x);
}

TEST_CASE("The GPU's FFT steps, run on the CPU, are an inverse Fourier transform")
{
    std::vector<std::complex<float>> values(OCEAN_N);
    for (int i = 0; i < OCEAN_N; ++i)
        values[i] = { std::sin(0.37f * i) + 0.1f * i / OCEAN_N, std::cos(1.3f * i * i) };
    std::vector<std::complex<float>> fast = values;
    InverseFft(fast);
    for (int n : { 0, 1, 17, 128, 255 })
    {
        std::complex<double> direct = 0.0;
        for (int m = 0; m < OCEAN_N; ++m)
            direct += std::complex<double>(values[m]) * std::polar(1.0, 2.0 * 3.14159265358979 * m * n / OCEAN_N);
        CHECK(fast[n].real() == doctest::Approx(direct.real()).epsilon(1e-3));
        CHECK(fast[n].imag() == doctest::Approx(direct.imag()).epsilon(1e-3));
    }
}

TEST_CASE("The waves at a moment, through the GPU's steps (evolve, transforms, sign): the heights and slopes of the waves summed directly")
{
    OceanSettings s;
    s.enabled = true;
    s.swellHeight = 0.8f;
    s.swellLength = 30.f;
    s.windSpeed = 6.f;
    const int cascade = 1;   // (64 m: chop)
    const float size = shader::OceanCascadeSize(cascade);
    const std::vector<float4> h0 = OceanStartingWaves(s, cascade);
    const float t = 3.7f;
    // Evolve every cell, then the rows, then the columns, as the GPU does.
    std::vector<std::complex<float>> f[4];
    for (auto& field : f)
        field.assign(size_t(OCEAN_N) * OCEAN_N, 0.f);
    for (int m = 0; m < OCEAN_N; ++m)
        for (int x = 0; x < OCEAN_N; ++x)
        {
            float4 a, b;
            shader::OceanEvolve(h0[size_t(m) * OCEAN_N + x], shader::OceanWaveNumber(x, m, size), t / OCEAN_REPEAT, a, b);
            const size_t i = size_t(m) * OCEAN_N + x;
            f[0][i] = { a.x, a.y };
            f[1][i] = { a.z, a.w };
            f[2][i] = { b.x, b.y };
            f[3][i] = { b.z, b.w };
        }
    for (auto& field : f)
    {
        std::vector<std::complex<float>> line(OCEAN_N);
        for (int m = 0; m < OCEAN_N; ++m)
        {
            for (int x = 0; x < OCEAN_N; ++x)
                line[x] = field[size_t(m) * OCEAN_N + x];
            InverseFft(line);
            for (int x = 0; x < OCEAN_N; ++x)
                field[size_t(m) * OCEAN_N + x] = line[x];
        }
        for (int x = 0; x < OCEAN_N; ++x)
        {
            for (int m = 0; m < OCEAN_N; ++m)
                line[m] = field[size_t(m) * OCEAN_N + x];
            InverseFft(line);
            for (int m = 0; m < OCEAN_N; ++m)
                field[size_t(m) * OCEAN_N + x] = line[m];
        }
    }
    // At a few points, against the waves summed directly: height = sum of Re(h(k, t) e^(i k.x)).
    float largest = 0.f;
    for (const int2 at : { int2(0, 0), int2(17, 200), int2(128, 64), int2(255, 3) })
    {
        const float sign = shader::OceanGridSign(uint(at.x), uint(at.y));
        const float2 position = float2(float(at.x), float(at.y)) * (size / OCEAN_N);
        double sums[8] = {};
        for (int m = 0; m < OCEAN_N; ++m)
            for (int x = 0; x < OCEAN_N; ++x)
            {
                const float2 k = shader::OceanWaveNumber(x, m, size);
                // Each wave as the waves are: h(k, t) = h0(k) e^(-i w t) + conj(h0(-k)) e^(i w t), moving
                // the surface sideways by i k / |k| h; every field its own sum, checked against the
                // packed transforms' real and imaginary parts.
                const float4 w = h0[size_t(m) * OCEAN_N + x];
                const double omega = shader::OceanTurnRate(length(k));
                const std::complex<double> h = std::complex<double>(w.x, w.y) * std::polar(1.0, -omega * t)
                    + std::complex<double>(w.z, w.w) * std::polar(1.0, omega * t);
                const std::complex<double> e = std::polar(1.0, double(k.x * position.x + k.y * position.y));
                const std::complex<double> i(0.0, 1.0);
                const double kl = length(k);
                const std::complex<double> he = h * e;
                sums[0] += he.real();
                sums[1] += (i * double(k.x) * he).real();
                sums[2] += (i * double(k.y) * he).real();
                if (kl > 0.0)
                {
                    sums[3] += (i * (k.x / kl) * he).real();            // sideways x
                    sums[4] += (i * (k.y / kl) * he).real();            // sideways z
                    sums[5] += (-(k.x * k.y / kl) * he).real();         // d(sideways x)/dz
                    sums[6] += (-(k.x * k.x / kl) * he).real();         // d(sideways x)/dx
                    sums[7] += (-(k.y * k.y / kl) * he).real();         // d(sideways z)/dz
                }
            }
        const size_t at_ = size_t(at.y) * OCEAN_N + at.x;
        auto near = [](double v) { return doctest::Approx(v).epsilon(1e-3).scale(0.05); };
        CHECK(sign * f[1][at_].real() == near(sums[0]));   // height
        CHECK(sign * f[2][at_].real() == near(sums[1]));   // d(height)/dx
        CHECK(sign * f[2][at_].imag() == near(sums[2]));   // d(height)/dz
        CHECK(sign * f[0][at_].real() == near(sums[3]));   // sideways x
        CHECK(sign * f[0][at_].imag() == near(sums[4]));   // sideways z
        CHECK(sign * f[1][at_].imag() == near(sums[5]));   // d(sideways x)/dz
        CHECK(sign * f[3][at_].real() == near(sums[6]));   // d(sideways x)/dx
        CHECK(sign * f[3][at_].imag() == near(sums[7]));   // d(sideways z)/dz
        const double height = sums[0];
        largest = std::max(largest, float(std::abs(height)));
    }
    CHECK(largest > 0.01f);   // (there are waves: the comparison isn't of zeros)
}

TEST_CASE("A `simulated` water shader's settings: swell from its own, the chop from the scene's Wind unless it says otherwise")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"W\" model Transparent deform simulated\n"
                              "// [Property] float SwellHeight = 1 \"Swell Height\"\n"
                              "// [Property] float SwellLength = 50 \"Swell Length\"\n"
                              "// [Property] float SwellDirection = 90 \"Swell Direction\"\n"
                              "// [Property] toggle SceneWind = true \"Scene Wind\"\n"
                              "// [Property] float WindSpeed = 4 \"Wind Speed\"\n"
                              "// [Property] float WindDirection = 30 \"Wind Direction\"\n"
                              "// [Property] float Fetch = 20 \"Fetch\"\n"
                              "// [Property] float Choppiness = 1.2 \"Choppiness\"\n",
        header, errors));
    CHECK(errors.empty());
    CHECK(header.simulated);
    shader::EngineBlock wind = Zeroed<shader::EngineBlock>();
    wind.windDirection = float3(1.f, 0.f, 0.f);   // (towards +X: 90 degrees)
    wind.windStrength = 4.f;
    MaterialValues values;
    OceanSettings s = OceanSettingsFrom(header, values, wind);
    CHECK(s.enabled);
    CHECK(s.swellHeight == doctest::Approx(1.f));
    CHECK(s.swellLength == doctest::Approx(50.f));
    CHECK(s.swellDirection == doctest::Approx(90.f));
    CHECK(s.windSpeed == doctest::Approx(6.f));   // (Strength 4 x 1.5 m/s)
    CHECK(s.windDirection == doctest::Approx(90.f));
    CHECK(s.fetch == doctest::Approx(20.f));
    CHECK(s.choppiness == doctest::Approx(1.2f));
    // Its own wind instead.
    values["SceneWind"] = MaterialValue::MakeToggle(false);
    s = OceanSettingsFrom(header, values, wind);
    CHECK(s.windSpeed == doctest::Approx(4.f));
    CHECK(s.windDirection == doctest::Approx(30.f));
    // `simulated` only on a water shader (Transparent, deform).
    errors.clear();
    ShaderHeader wrong;
    ParseShaderHeader("// [Shader] name \"W\" model Standard simulated\n", wrong, errors);
    CHECK_FALSE(errors.empty());
}

TEST_CASE("The library's Water (simulated): a simulated water shader the Water component offers, whose settings the engine reads")
{
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    CHECK(warnings.empty());
    const int index = library.IndexOf(kWaterRealisticShader);
    REQUIRE(index >= 0);
    const ShaderHeader& header = library.Shaders()[size_t(index)].header;
    CHECK(header.name == "Water");
    CHECK(header.simulated);
    CHECK(header.model == ShadingModel::Transparent);
    CHECK(header.deform);
    // Water Simple isn't simulated.
    CHECK_FALSE(library.Shaders()[size_t(library.IndexOf(kWaterSimpleShader))].header.simulated);
    // Every setting the engine reads is there, with sensible defaults.
    shader::EngineBlock wind = Zeroed<shader::EngineBlock>();
    const OceanSettings s = OceanSettingsFrom(header, {}, wind);
    CHECK(s.enabled);
    CHECK(s.swellHeight == doctest::Approx(0.25f));
    CHECK(s.swellLength == doctest::Approx(40.f));   // (2026-10-23)
    CHECK(s.choppiness == doctest::Approx(0.9f));
    CHECK(s.fetch == doctest::Approx(0.25f));
    CHECK(s.windSpeed == doctest::Approx(0.f));   // (Scene Wind on, and no Wind in this scene)
    CHECK(s.whitecaps == doctest::Approx(0.5f));
    CHECK(s.foamLifetime == doctest::Approx(0.5f));
    CHECK(s.shoreWaves);
    CHECK(s.surf);
    CHECK(s.caustics);
    CHECK(s.sprayAmount == doctest::Approx(1.f));
    for (const char* name : { "SwellHeight", "SwellLength", "SwellDirection", "SceneWind", "WindSpeed", "WindDirection", "Fetch", "Choppiness",
                              "Whitecaps", "FoamLifetime", "FoamSize", "FoamColor", "FoamTexture", "ScatterColor", "ShoreWaves", "Surf", "SprayAmount", "Caustics" })
        CHECK_MESSAGE(header.Find(name), name);
    // Gone (R7: their work done by the living foam, or by Spray Amount at 0).
    for (const char* name : { "ShoreFoam", "SurfFoamSize", "Spray", "CrestFoam" })
        CHECK_MESSAGE(!header.Find(name), name);
}

TEST_CASE("One wave: it travels the way its wavenumber points, and choppiness bunches the surface at its crest (fold below 1), not its trough")
{
    // A single wave along +Z, 1 m high (amplitude 0.5), 8 m long, in the 64 m cascade: its cell, and
    // the opposite cell holding its conjugate, as OceanStartingWaves lays them out.
    const float size = 64.f;
    const int j = 8;   // (8 cycles across 64 m)
    const float amplitude = 0.5f;
    const float2 k = shader::OceanWaveNumber(OCEAN_N / 2, OCEAN_N / 2 + j, size);
    const float4 here(amplitude * 0.5f, 0.f, 0.f, 0.f);       // h0(k), and conj(h0(-k)) = 0
    const float4 there(0.f, 0.f, amplitude * 0.5f, 0.f);      // h0(-k) = 0, and conj(h0(k))
    const float2 minusK = -k;
    // The fields at a point: both cells' packed values, summed as the transforms would.
    auto at = [&](float z, float t, float chop, float& height, float& sidewaysZ, float& dzdz) {
        float4 a0, b0, a1, b1;
        const float cycle = float(std::fmod(double(t), double(OCEAN_REPEAT)) / double(OCEAN_REPEAT));   // (as OceanPass)
        shader::OceanEvolve(here, k, cycle, a0, b0);
        shader::OceanEvolve(there, minusK, cycle, a1, b1);
        const std::complex<float> e0 = std::polar(1.f, k.y * z), e1 = std::polar(1.f, minusK.y * z);
        auto field = [&](float re0, float im0, float re1, float im1) {
            return std::complex<float>(re0, im0) * e0 + std::complex<float>(re1, im1) * e1;
        };
        height = field(a0.z, a0.w, a1.z, a1.w).real();
        sidewaysZ = field(a0.x, a0.y, a1.x, a1.y).imag() * chop;
        dzdz = field(b0.z, b0.w, b1.z, b1.w).imag() * chop;
    };
    float height, sideways, dzdz;
    at(0.f, 0.f, 1.f, height, sideways, dzdz);
    CHECK(height == doctest::Approx(amplitude).epsilon(1e-3));   // (the crest at z = 0, t = 0)
    // At the crest the surface bunches up: its fold (here 1 + d(sideways z)/dz) below 1.
    CHECK(1.f + dzdz < 1.f);
    at(4.f, 0.f, 1.f, height, sideways, dzdz);                   // (the trough, half a wave on)
    CHECK(height == doctest::Approx(-amplitude).epsilon(1e-3));
    CHECK(1.f + dzdz > 1.f);
    // Just past the crest, points move back towards it.
    at(1.f, 0.f, 1.f, height, sideways, dzdz);
    CHECK(sideways < 0.f);
    // A second later the crest has moved along +Z by the wave's speed (omega / k).
    const float omega = shader::OceanTurnRate(length(k));
    const float travelled = omega / length(k);
    at(travelled, 1.f, 1.f, height, sideways, dzdz);
    CHECK(height == doctest::Approx(amplitude).epsilon(1e-3));
    at(-travelled, 1.f, 1.f, height, sideways, dzdz);
    CHECK(height < amplitude * 0.9f);
    // The sea repeats every OCEAN_REPEAT seconds exactly (so the time can wrap round).
    at(0.3f, 0.7f, 1.f, height, sideways, dzdz);
    float later, s2, d2;
    at(0.3f, 0.7f + OCEAN_REPEAT, 1.f, later, s2, d2);
    CHECK(later == doctest::Approx(height).epsilon(1e-2).scale(0.01));
}

TEST_CASE("Every wave's angle stays between -pi and pi (where the GPU's cos and sin are exact), and matches its turning worked out in double")
{
    // The smallest ripples of the 8 m cascade turn fastest: a long way round in a repeat.
    for (const float kLength : { 0.05f, 1.f, 10.f, 60.f, 150.f })
        for (int i = 0; i <= 200; ++i)
        {
            const double seconds = double(i) * 4.987;   // (across the whole repeat)
            const float cycle = float(seconds / double(OCEAN_REPEAT));
            const float phase = shader::OceanPhase(kLength, cycle);
            CHECK(std::abs(phase) <= 3.1416f);
            const double exact = std::fmod(double(shader::OceanTurnRate(kLength)) * seconds, 2.0 * 3.14159265358979);
            const double off = std::remainder(double(phase) - exact, 2.0 * 3.14159265358979);
            CHECK(std::abs(off) < 0.02);   // (about a degree, at worst, for the fastest ripple)
        }
}

TEST_CASE("A new Water starts on the Water shader; one saved without a shader is still Water Simple")
{
    CHECK(std::string(kNewWaterShader) == kWaterRealisticShader.ToString());
    const ValueType* water = FindValueType("Water");
    REQUIRE(water);
    const Json::Value fields = WithDefaults(*water, Json::Value(Json::objectValue));
    CHECK(fields["shader"].asString() == kWaterRealisticShader.ToString());
    // (Sky's and Clouds' shader fields still start empty: their own defaults decide.)
    for (const char* type : { "Sky", "Clouds" })
        for (const ValueField& field : FindValueType(type)->fields)
            if (field.kind == ValueKind::Shader)
                CHECK(DefaultValue(field).asString().empty());
}

TEST_CASE("Underwater Bounces: Global by default, the lowest a Water sets counts, never more than the global Bounces")
{
    const ValueType* type = FindValueType("Water");
    REQUIRE(type);
    const ValueField* field = FindValueField(*type, "underwaterBounces");
    REQUIRE(field);
    CHECK(field->upToGlobalBounces);   // (the Inspector lists up to the global Bounces)
    const Json::Value defaults = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(defaults["underwaterBounces"].asString() == "Global");

    SceneWorld world;
    flecs::entity sea = world.CreateEntity("Sea", Transform());
    flecs::entity pond = world.CreateEntity("Pond", Transform());
    CHECK(SceneUnderwaterBounces(world) == 0);   // (no Water)
    type->set(sea, defaults, true);
    CHECK(sea.try_get<Water>()->underwaterBounces == 0);
    CHECK(SceneUnderwaterBounces(world) == 0);   // (Global)
    Json::Value two = defaults;
    two["underwaterBounces"] = "2";
    type->set(sea, two, true);
    CHECK(sea.try_get<Water>()->underwaterBounces == 2);
    CHECK(SceneUnderwaterBounces(world) == 2);
    Json::Value three = defaults;
    three["underwaterBounces"] = "3";
    type->set(pond, three, true);
    CHECK(SceneUnderwaterBounces(world) == 2);   // (the lowest set)
    Json::Value off = two;
    off["enabled"] = false;
    type->set(sea, off, true);
    CHECK(SceneUnderwaterBounces(world) == 3);   // (a Water that's off doesn't count)

    CHECK(EffectiveUnderwaterBounces(0, 4) == 4);   // Global: as the global Bounces
    CHECK(EffectiveUnderwaterBounces(2, 4) == 2);
    CHECK(EffectiveUnderwaterBounces(3, 2) == 2);   // never more than the global
}

TEST_CASE("The sun's glitter: the slopes of the waves too small to draw add up, level by level, to the sea's own")
{
    // (Water R7, 2026-10-22: far off, the Water shader's sun was a dot, not Water Simple's long
    // glitter path. The waves its textures' smaller levels average away still tilt the surface.)
    double previous = 0.0;
    for (const float wind : { 3.f, 6.f, 10.f })
    {
        OceanSettings s;
        s.enabled = true;
        s.windSpeed = wind;
        double total = 0.0;
        for (int c = 0; c < OCEAN_CASCADES; ++c)
        {
            const auto table = OceanUnseenSlopeTable(s, c);
            const float3 capillary = c == OCEAN_CASCADES - 1 ? OceanCapillarySlopes(s) : float3(0.f);
            CHECK(table[0].x + table[0].y == doctest::Approx(capillary.x + capillary.y));   // (the full-size textures hold every wave but the capillaries)
            for (int level = 1; level <= OCEAN_LOG2_N; ++level)
            {
                CHECK(table[size_t(level)].x >= table[size_t(level) - 1].x);   // (each smaller level loses more)
                CHECK(table[size_t(level)].y >= table[size_t(level) - 1].y);
            }
            // The smallest level loses every wave: the cascade's whole slope covariance.
            const shader::OceanSpectrumParameters p = OceanSpectrumFrom(s, c);
            double all = 0.0;
            for (int m = 0; m < OCEAN_N; ++m)
                for (int x = 0; x < OCEAN_N; ++x)
                {
                    const float3 v = shader::OceanCellSlopeCovariance(x, m, p);
                    all += v.x + v.y;
                }
            CHECK(table[OCEAN_LOG2_N].x + table[OCEAN_LOG2_N].y == doctest::Approx(all + capillary.x + capillary.y).epsilon(1e-3));
            total += all + capillary.x + capillary.y;
        }
        // The sea's mean square slope, capillary ripples included, against what Cox and Munk measured
        // from the sun's glitter on the open sea (0.003 + 0.00512 x the wind's speed): the same order
        // (here 1.3 to 2 times).
        const double measured = 0.003 + 0.00512 * wind;
        CHECK(total > 0.7 * measured);
        CHECK(total < 2.5 * measured);
        CHECK(total > previous);   // (more wind, steeper small waves)
        previous = total;
    }
    // The random starts are standard normal draws, each cell its own.
    double sum = 0.0, square = 0.0;
    int count = 0;
    for (int m = 1; m < 200; ++m)
        for (int x = 1; x < 200; ++x)
        {
            const float2 g = shader::OceanCellGauss(x, m, 1, 1);
            sum += g.x + g.y;
            square += g.x * g.x + g.y * g.y;
            count += 2;
        }
    CHECK(sum / count == doctest::Approx(0.0).epsilon(0.02));
    CHECK(square / count == doctest::Approx(1.0).epsilon(0.02));
    CHECK(shader::OceanCellGauss(5, 7, 1, 1).x != shader::OceanCellGauss(7, 5, 1, 1).x);
    CHECK(shader::OceanStartingWave(0, 9, OceanSpectrumFrom(OceanSettings(), 1)).x == 0.f);   // (the grid's edge)
}

TEST_CASE("The starting waves on the GPU: each cell's opposite is its mirror's conjugate; only the wind changing a little keeps last frame's waves")
{
    OceanSettings s;
    s.enabled = true;
    const shader::OceanSpectrumParameters p = OceanSpectrumFrom(s, 1);
    for (const int n : { 3, 100, 128, 200 })
        for (const int m : { 7, 128, 250 })
        {
            const float4 here = shader::OceanStartingWave(n, m, p);
            const float4 mirror = shader::OceanStartingWave(OCEAN_N - n, OCEAN_N - m, p);
            CHECK(here.z == doctest::Approx(mirror.x));    // (the mirror's own wave, conjugated)
            CHECK(here.w == doctest::Approx(-mirror.y));
        }
    CHECK(shader::OceanAngleAway(3.1f, -3.1f) == doctest::Approx(6.2f - 2.f * 3.14159265f));
    CHECK(shader::OceanAngleAway(-3.1f, 3.1f) == doctest::Approx(2.f * 3.14159265f - 6.2f));
    CHECK(shader::OceanAngleAway(0.5f, 0.2f) == doctest::Approx(0.3f));

    OceanSettings windier = s;
    windier.windSpeed += 0.2f;
    windier.windDirection += 3.f;
    CHECK(OceanChangeIsContinuous(s, windier));   // (the wind changing over time while playing)
    windier.windSpeed += 5.f;
    CHECK_FALSE(OceanChangeIsContinuous(s, windier));   // (a jump)
    OceanSettings swell = s;
    swell.swellHeight += 0.1f;
    CHECK_FALSE(OceanChangeIsContinuous(s, swell));   // (another setting: a new sea)
    OceanSettings round = s;
    round.windDirection = 359.f;
    OceanSettings back = s;
    back.windDirection = 2.f;
    CHECK(OceanChangeIsContinuous(round, back));   // (across north: 3 degrees)
}

TEST_CASE("The sun's glitter: all the sun's light the facets reflect goes somewhere, and the path lies towards the sun")
{
    // (Water R7: Cox and Munk's glitter, water/Glitter.h.) The share over every way to the eye, times
    // the cosine there (radiance to the light leaving), adds up to 1 for a sea with these slopes, the
    // sun at several heights; a little is lost to grazing facets (whose half way the formula leaves
    // out below 1 degree) and to the facets that would face away.
    for (const float sunHeight : { 0.9f, 0.5f, 0.25f })
    {
        const float3 toSun = normalize(float3(0.f, sunHeight, std::sqrt(1.f - sunHeight * sunHeight)));
        const float3 spread(0.02f, 0.015f, 0.f);
        double total = 0.0;
        const int steps = 600;
        for (int i = 0; i < steps; ++i)
            for (int j = 0; j < 2 * steps; ++j)
            {
                const float cosTheta = (float(i) + 0.5f) / float(steps);
                const float phi = (float(j) + 0.5f) * 3.14159265f / float(steps);
                const float sinTheta = std::sqrt(1.f - cosTheta * cosTheta);
                const float3 toEye(sinTheta * std::cos(phi), cosTheta, sinTheta * std::sin(phi));
                float reach;
                const float share = shader::GlitterShare(toEye, toSun, float3(0.f, 1.f, 0.f), spread, reach);
                total += double(share) * cosTheta * (1.0 / steps) * (3.14159265 / steps);
            }
        // (Integrated as the light leaving per unit of the sun's irradiance on a level surface.)
        CHECK(total / sunHeight == doctest::Approx(1.0).epsilon(0.08));   // (1.00, 0.99, 0.94 high to low)
    }
    // Brightest towards the mirror of the sun, fading off to the sides.
    const float3 toSun = normalize(float3(0.f, 0.3f, 1.f));
    float reach;
    const float mirror = shader::GlitterShare(normalize(float3(0.f, 0.3f, -1.f)), toSun, float3(0.f, 1.f, 0.f), float3(0.02f, 0.02f, 0.f), reach);
    CHECK(reach == doctest::Approx(0.f).epsilon(1e-3));
    const float aside = shader::GlitterShare(normalize(float3(0.6f, 0.3f, -1.f)), toSun, float3(0.f, 1.f, 0.f), float3(0.02f, 0.02f, 0.f), reach);
    CHECK(aside < 0.5f * mirror);
    CHECK(reach > 1.f);
}

TEST_CASE("The sun's glitter: capillary ripples, none in calm air, more with more wind, a little more along it")
{
    OceanSettings s;
    s.windSpeed = 0.3f;
    CHECK(OceanCapillarySlopes(s).x + OceanCapillarySlopes(s).y == 0.f);
    double previous = 0.0;
    for (const float wind : { 3.f, 6.f, 10.f, 15.f })
    {
        s.windSpeed = wind;
        s.windDirection = 0.f;   // (towards +Z: along z)
        const float3 c = OceanCapillarySlopes(s);
        CHECK(c.x + c.y > previous);
        CHECK(c.y > c.x);
        CHECK(c.z == doctest::Approx(0.f).epsilon(1e-6));
        previous = c.x + c.y;
    }
    s.windSpeed = 6.f;
    CHECK(OceanCapillarySlopes(s).x + OceanCapillarySlopes(s).y == doctest::Approx(0.0089).epsilon(0.05));   // (Elfouhaily's, 6 m/s)
    s.windDirection = 90.f;   // (towards +X: along x now)
    CHECK(OceanCapillarySlopes(s).x > OceanCapillarySlopes(s).y);
    s.windDirection = 45.f;
    CHECK(OceanCapillarySlopes(s).z > 0.f);
}

TEST_CASE("The sky through the small waves: nine fixed facets whose weights add up to 1 and whose slopes spread as the waves' do")
{
    const float3 spread(0.03f, 0.012f, 0.008f);
    double total = 0.0, xx = 0.0, zz = 0.0, xz = 0.0, mx = 0.0, mz = 0.0;
    for (uint32_t i = 0; i < 9; ++i)
    {
        float weight;
        const float2 offset = shader::GlitterSkyTap(i, spread, weight);
        total += weight;
        mx += weight * offset.x;
        mz += weight * offset.y;
        xx += weight * offset.x * offset.x;
        zz += weight * offset.y * offset.y;
        xz += weight * offset.x * offset.y;
    }
    CHECK(total == doctest::Approx(1.0));
    CHECK(mx == doctest::Approx(0.0).epsilon(1e-6));   // (centred on the resolved surface)
    CHECK(mz == doctest::Approx(0.0).epsilon(1e-6));
    CHECK(xx == doctest::Approx(spread.x));
    CHECK(zz == doctest::Approx(spread.y));
    CHECK(xz == doctest::Approx(spread.z));
}

TEST_CASE("The sun's glitter: its slopes scaled to the measured sea where the simulated one is steeper")
{
    // (2026-10-22: the reference renderer's glitter path narrower and sparkling, the real-time
    // one wide and milky; the simulated sea's slopes 1.3 to 2 times Cox and Munk's.)
    for (const float wind : { 3.f, 6.f, 10.f })
    {
        OceanSettings s;
        s.enabled = true;
        s.windSpeed = wind;
        double total = 0.0;
        for (int c = 0; c < OCEAN_CASCADES; ++c)
        {
            const float3 all = OceanUnseenSlopeTable(s, c)[OCEAN_LOG2_N];
            total += double(all.x) + double(all.y);
        }
        const float scale = OceanGlitterScale(s);
        CHECK(scale < 1.f);
        CHECK(scale > 0.3f);
        const float target = shader::OceanMeasuredSlopes(wind) + OceanSwellSlopes(s);
        CHECK(total * scale == doctest::Approx(target).epsilon(1e-3));
        CHECK(OceanSpectrumFrom(s, 0).measuredSlopes == doctest::Approx(target));
    }
    // A sea gentler than the measured one (no wind, a low swell) isn't scaled up.
    OceanSettings calm;
    calm.enabled = true;
    calm.windSpeed = 0.f;
    calm.swellHeight = 0.2f;
    CHECK(OceanGlitterScale(calm) == 1.f);
}

TEST_CASE("Wave Detail: all the waves at every distance by default, passed to the GPU with the spectrum")
{
    // (2026-10-22: "I care more about accurate reflections than shimmer".)
    OceanSettings s;
    CHECK(s.waveDetail == 0.5f);   // (2026-10-22: 0.5 by default)
    CHECK(OceanSpectrumFrom(s, 1).waveDetail == 0.5f);
    s.waveDetail = 0.25f;
    CHECK(OceanSpectrumFrom(s, 2).waveDetail == doctest::Approx(0.25f));
    s.waveDetail = 3.f;
    CHECK(OceanSpectrumFrom(s, 0).waveDetail == 1.f);   // (kept within 0 to 1)
}

// ---- Glints (water R8e) ----

TEST_CASE("Glints: the counts average to 1 at any density, sparse where few facets are expected, steady where many are")
{
    for (const float mean : { 0.01f, 0.3f, 3.f, 30.f, 300.f })
    {
        CAPTURE(mean);
        double sum = 0.0, sumSquares = 0.0;
        int zeros = 0;
        const int n = 200000;
        for (int i = 0; i < n; ++i)
        {
            const float r = shader::GlintCountRatio(mean, shader::GlintHash(uint32_t(i), 7u, 11u), shader::GlintHash(uint32_t(i), 13u, 17u));
            sum += r;
            sumSquares += double(r) * r;
            zeros += r == 0.f ? 1 : 0;
        }
        const double average = sum / n, variance = sumSquares / n - average * average;
        CHECK(average == doctest::Approx(1.0).epsilon(mean < 0.1f ? 0.1 : 0.02));   // (all the sun's light, on average)
        CHECK(variance == doctest::Approx(1.0 / mean).epsilon(0.15));            // (a Poisson count's spread)
        if (mean < 0.1f)
            CHECK(zeros > int(0.98 * n));   // (near the camera: nearly every pixel dark, a few sparks)
    }
}

TEST_CASE("Glints: the share of facets catching the sun matches a count of them")
{
    // Facets' slopes a Gaussian about flat water; the eye low over the water looking towards a low sun.
    const float3 spread(0.01f, 0.012f, 0.002f);
    const float disc = 0.00465f;
    const float3 toSun = normalize(float3(0.f, 0.25f, 1.f));
    const float3 toEye = normalize(float3(0.05f, 0.3f, -1.f));
    const float3 up(0.f, 1.f, 0.f);
    float reach;
    const float3 widened = spread + float3(disc * disc / 16.f, disc * disc / 16.f, 0.f);
    const float share = shader::GlitterShare(toEye, toSun, up, widened, reach);
    const float expected = shader::GlintCatching(share, toEye, toSun, up, disc);
    // Count: facets drawn from the slopes' law (its Cholesky factor), each catching the sun if the
    // eye's mirror of the sun off it falls within the disc.
    const double l11 = std::sqrt(spread.x), l21 = spread.z / l11, l22 = std::sqrt(spread.y - l21 * l21);
    const double cosDisc = std::cos(disc);
    long caught = 0;
    const long n = 20000000;
    for (long i = 0; i < n; ++i)
    {
        const float u1 = shader::GlintHash(uint32_t(i), 1u, 2u), u2 = shader::GlintHash(uint32_t(i), 3u, 4u);
        const float u3 = shader::GlintHash(uint32_t(i), 5u, 6u), u4 = shader::GlintHash(uint32_t(i), 8u, 9u);
        const double a = std::sqrt(-2.0 * std::log(std::max(u1, 1e-7f))) * std::cos(6.2831853 * u2);
        const double b = std::sqrt(-2.0 * std::log(std::max(u3, 1e-7f))) * std::cos(6.2831853 * u4);
        const double sx = l11 * a, sz = l21 * a + l22 * b;
        const float3 facet = normalize(float3(float(-sx), 1.f, float(-sz)));
        const float3 mirror = facet * (2.f * dot(toEye, facet)) - toEye;   // (the eye's direction mirrored about the facet)
        if (dot(mirror, toSun) >= cosDisc)
            ++caught;
    }
    CHECK(double(caught) / double(n) == doctest::Approx(expected).epsilon(0.1));
}

TEST_CASE("Glints: over the water and over time they add up to the smooth glitter, stay put, and change smoothly")
{
    // A pixel a centimetre across near the camera, 2% of facets catching the sun there: averaged over
    // many places and moments, 1 (the glitter's average, so the sun's path keeps its brightness).
    const float catching = 0.02f;
    double sum = 0.0;
    int n = 0;
    for (int i = 0; i < 400; ++i)
        for (int j = 0; j < 50; ++j)
        {
            sum += shader::GlintRatio(float2(0.013f * float(i), 0.017f * float(j)), 0.01f, catching, 0.37f * float(j), 1.0e6f);
            ++n;
        }
    CHECK(sum / n == doctest::Approx(1.0).epsilon(0.08));
    // The same place at the same moment: the same (it's the water's, not the frame's).
    CHECK(shader::GlintRatio(float2(3.1f, -2.2f), 0.01f, catching, 5.f, 1.0e6f) == shader::GlintRatio(float2(3.1f, -2.2f), 0.01f, catching, 5.f, 1.0e6f));
    // From one frame to the next (1/60 s) a glint changes by no more than a fifth of its range: it
    // fades in and out rather than blinking.
    float biggest = 0.f, highest = 0.f;
    for (int i = 0; i < 2000; ++i)
    {
        const float2 p(0.011f * float(i), 0.5f);
        for (int f = 0; f < 30; ++f)
        {
            const float a = shader::GlintRatio(p, 0.01f, catching, float(f) / 60.f, 1.0e6f);
            const float b = shader::GlintRatio(p, 0.01f, catching, float(f + 1) / 60.f, 1.0e6f);
            biggest = std::max(biggest, std::fabs(b - a));
            highest = std::max(highest, std::max(a, b));
        }
    }
    CHECK(highest > 10.f);                // (sparks: far brighter than the average)
    CHECK(biggest < 0.25f * highest);
    // Far off, a pixel covering 16 square metres of water (a hundred metres out, looking along it),
    // the same share catching: within a few percent of the average everywhere (hundreds of facets
    // catching the sun in each: the smooth path).
    float lowest = 1e9f, top = 0.f;
    for (int i = 0; i < 500; ++i)
    {
        const float r = shader::GlintRatio(float2(4.3f * float(i), 7.f), 4.f, catching, 2.f, 1.0e6f);
        lowest = std::min(lowest, r);
        top = std::max(top, r);
    }
    CHECK(lowest > 0.85f);
    CHECK(top < 1.15f);
    // Never brighter than allowed (the sun mirrored in a facet filling the pixel).
    for (int i = 0; i < 2000; ++i)
        CHECK(shader::GlintRatio(float2(0.01f * float(i), 1.f), 0.01f, 1e-4f, 1.f, 50.f) <= 50.f);
}

TEST_CASE("Glints: on by default, a Water's Glints toggle turns them off, passed to the GPU with the spectrum")
{
    OceanSettings s;
    CHECK(s.glints);
    CHECK(OceanSpectrumFrom(s, 0).glints == 1.f);
    s.glints = false;
    CHECK(OceanSpectrumFrom(s, 2).glints == 0.f);
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"W\" model Transparent deform simulated\n"
                              "// [Property] toggle Glints = true \"Glints\"\n", header, errors));
    shader::EngineBlock wind = Zeroed<shader::EngineBlock>();
    MaterialValues values;
    CHECK(OceanSettingsFrom(header, values, wind).glints);
    values["Glints"] = MaterialValue::MakeToggle(false);
    CHECK_FALSE(OceanSettingsFrom(header, values, wind).glints);
}

TEST_CASE("Glints: a spark is a ripple's size in the world, so near it covers several pixels and far off many merge (2026-10-23)")
{
    const float catching = 0.02f;
    // Near the camera, pixels a few millimetres across: no cell smaller than a facet, so pixels a few
    // millimetres apart on the same ripple show the same spark (it covers them all).
    for (int i = 0; i < 500; ++i)
    {
        const float2 p(0.0137f * float(i), 2.f);
        CHECK(shader::GlintRatio(p, 0.002f, catching, 1.f, 1.0e6f) == shader::GlintRatio(p, 0.0025f, catching, 1.f, 1.0e6f));
    }
    // A pixel a ripple across shows a spark at full strength; one 30 cm across (far off) holds
    // hundreds of facets, its sparks merged into the path: its brightest far dimmer, its darkest lit.
    float nearTop = 0.f, farTop = 0.f, farLowest = 1e9f;
    for (int i = 0; i < 4000; ++i)
    {
        nearTop = std::max(nearTop, shader::GlintRatio(float2(0.0101f * float(i), 3.f), 0.01f, catching, 1.f, 1.0e6f));
        const float far = shader::GlintRatio(float2(0.31f * float(i), 3.f), 0.3f, catching, 1.f, 1.0e6f);
        farTop = std::max(farTop, far);
        farLowest = std::min(farLowest, far);
    }
    CHECK(nearTop > 20.f);
    CHECK(farTop < 0.2f * nearTop);
    CHECK(farLowest > 0.f);
}

TEST_CASE("Glints: near the camera a spark is a round dot, not its cell's square (2026-11-16)")
{
    // Round only where a cell covers pixels enough to show a shape: under two pixels across not at
    // all (far off no cell is bigger: the smooth path as before), from three fully.
    CHECK(shader::GlintRound(0.01f, 0.01f) == 0.f);
    CHECK(shader::GlintRound(0.02f, 0.01f) == 0.f);
    CHECK(shader::GlintRound(0.03f, 0.01f) == 1.f);
    CHECK(shader::GlintRound(0.025f, 0.01f) == doctest::Approx(0.5f));

    // A dot leaves its cell's four corners dark, is lit at its middle, and averages 1 over the cell
    // (the same light as the even cell it replaces), whatever its size and place.
    for (uint32_t cell = 0; cell < 200; ++cell)
    {
        CAPTURE(cell);
        for (const float2 corner : { float2(0.01f, 0.01f), float2(0.99f, 0.01f), float2(0.01f, 0.99f), float2(0.99f, 0.99f) })
            CHECK(shader::GlintDot(corner, cell, 7u, 3u) == 0.f);
        double sum = 0.0;
        float top = 0.f;
        const int n = 64;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
            {
                const float v = shader::GlintDot(float2((float(i) + 0.5f) / n, (float(j) + 0.5f) / n), cell, 7u, 3u);
                sum += v;
                top = std::max(top, v);
            }
        CHECK(sum / (n * n) == doctest::Approx(1.0).epsilon(0.03));
        CHECK(top > 1.7f);
        CHECK(top < 5.f);
    }
    // The same from frame to frame at one place (the dot is the water's), and the whole of it adds up
    // to the smooth glitter still, for pixels a few millimetres across.
    const float catching = 0.02f;
    double sum = 0.0;
    int count = 0;
    for (int i = 0; i < 600; ++i)
        for (int j = 0; j < 60; ++j)
        {
            sum += shader::GlintRatio(float2(0.00313f * float(i), 0.00417f * float(j)), 0.002f, catching, 0.37f * float(j), 1.0e6f);
            ++count;
        }
    CHECK(sum / count == doctest::Approx(1.0).epsilon(0.1));
    // Square before: every point of a lit cell the same. Now points of one cell differ (its corner
    // dark where its dot is lit).
    bool differs = false;
    for (int i = 0; i < 400 && !differs; ++i)
    {
        const float x = 0.0078125f * float(i), z = 0.0078125f * 5.f;   // (a smallest cell's corner)
        const float corner = shader::GlintRatio(float2(x + 0.0001f, z + 0.0001f), 0.002f, catching, 1.f, 1.0e6f);
        const float middle = shader::GlintRatio(float2(x + 0.0039f, z + 0.0039f), 0.002f, catching, 1.f, 1.0e6f);
        differs = middle > 5.f && corner < 0.5f * middle;
    }
    CHECK(differs);
}

TEST_CASE("Wet Sand: on by default, a Water's Wet Sand toggle turns it off")
{
    OceanSettings s;
    CHECK(s.wetSand);
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"W\" model Transparent deform simulated\n"
                              "// [Property] toggle WetSand = true \"Wet Sand\"\n", header, errors));
    shader::EngineBlock wind = Zeroed<shader::EngineBlock>();
    MaterialValues values;
    CHECK(OceanSettingsFrom(header, values, wind).wetSand);
    values["WetSand"] = MaterialValue::MakeToggle(false);
    CHECK_FALSE(OceanSettingsFrom(header, values, wind).wetSand);
}

TEST_CASE("Ocean detail: each ring's squares a whole number of times the ring inside it, the far water's too (no cracks)")
{
    // (2026-11-10: the rings' Deform and refit about 1 ms; Medium and Low make the outer rings
    // coarser. A coarser ring's edge must land on the finer one's vertices: OceanRingOffset.)
    using shader::OceanRingQuads;
    for (uint32_t detail : { OCEAN_DETAIL_HIGH, OCEAN_DETAIL_MEDIUM, OCEAN_DETAIL_LOW })
    {
        CHECK(OceanRingQuads(detail, 0) == doctest::Approx(OCEAN_RING_QUADS));   // (the nearest ring always 10 cm)
        float vertices = 0.f;
        for (int level = 0; level < OCEAN_RING_LEVELS; ++level)
        {
            const float spacing = OCEAN_RING_TILE * std::exp2(float(level)) / OceanRingQuads(detail, level);
            const float next = OCEAN_RING_TILE * std::exp2(float(level + 1)) / OceanRingQuads(detail, level + 1);
            const float ratio = next / spacing;
            CHECK(ratio >= 1.f);
            CHECK(ratio == doctest::Approx(std::round(ratio)));
            const float q = OceanRingQuads(detail, level) + 1.f;
            vertices += (level == 0 ? 16.f : 12.f) * q * q;
        }
        // Fewer vertices to move and refit: Medium about a third fewer, Low over half.
        const float high = (16.f + 3.f * 12.f) * 81.f * 81.f;
        if (detail == OCEAN_DETAIL_MEDIUM)
            CHECK(vertices < 0.7f * high);
        if (detail == OCEAN_DETAIL_LOW)
            CHECK(vertices < 0.5f * high);
    }
}

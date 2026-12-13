// RayEngine - the specular reflectance table the light factors read (shaders/lighting/Denoising.hlsli,
// ReflectanceSplit; made by tools/shading/make_reflectance_table.py): its entries against the same integral worked
// out here, so a table left stale after the lobe changes, or a wrong one, fails.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <algorithm>
#include <cmath>

namespace
{
    constexpr int kSize = 16;
    const float kTable[kSize * kSize * 2] = {
#include "lighting/ReflectanceTable.generated.inc"
    };

    struct Split { double scale, bias; };

    // The split sum (Karis, 2013) for the engine's lobe: GGX with alpha = roughness squared, the height-correlated
    // Smith term and Schlick's Fresnel (shaders/Brdf.hlsli), by sampling the lobe's half vectors.
    Split Integral(double nDotV, double roughness)
    {
        const double pi = 3.14159265358979323846;
        const double alpha = std::max(roughness * roughness, 1e-4), a2 = alpha * alpha;
        const double vx = std::sqrt(std::max(0.0, 1 - nDotV * nDotV)), vz = nDotV;
        const int samples = 1 << 16;
        double scale = 0, bias = 0;
        for (int i = 0; i < samples; ++i)
        {
            const double u1 = (i + 0.5) / samples, u2 = std::fmod((i + 0.5) * 0.6180339887498949, 1.0);
            const double cosH = std::sqrt((1 - u1) / (1 + (a2 - 1) * u1)), sinH = std::sqrt(std::max(0.0, 1 - cosH * cosH));
            const double hx = sinH * std::cos(2 * pi * u2), hz = cosH;
            const double vDotH = hx * vx + hz * vz;
            const double nDotL = 2 * vDotH * hz - vz;
            if (!(nDotL > 0) || !(vDotH > 0))
                continue;
            const double g1 = nDotV * std::sqrt(a2 + (1 - a2) * nDotL * nDotL), g2 = nDotL * std::sqrt(a2 + (1 - a2) * nDotV * nDotV);
            const double weight = 2 * nDotL / (g1 + g2) * vDotH / std::max(cosH, 1e-6);
            const double fresnel = std::pow(1 - std::min(vDotH, 1.0), 5);
            scale += weight * (1 - fresnel);
            bias += weight * fresnel;
        }
        return { scale / samples, bias / samples };
    }

    // As ReflectanceSplit reads it: between the four entries around.
    Split Lookup(double nDotV, double roughness)
    {
        const double x = std::clamp(nDotV, 0.0, 1.0) * (kSize - 1), y = std::clamp(roughness, 0.0, 1.0) * (kSize - 1);
        const int i = std::min(int(x), kSize - 2), j = std::min(int(y), kSize - 2);
        const double fx = x - i, fy = y - j;
        auto entry = [](int across, int row, int part) { return double(kTable[(row * kSize + across) * 2 + part]); };
        auto mix = [&](int part) {
            return (entry(i, j, part) * (1 - fx) + entry(i + 1, j, part) * fx) * (1 - fy)
                + (entry(i, j + 1, part) * (1 - fx) + entry(i + 1, j + 1, part) * fx) * fy;
        };
        return { mix(0), mix(1) };
    }
}

TEST_CASE("Reflectance table: its entries are the split sum of the engine's own lobe")
{
    for (int row : { 0, 3, 7, 11, 15 })
        for (int across : { 1, 4, 8, 12, 15 })
        {
            const Split made = Integral(across / double(kSize - 1), row / double(kSize - 1));
            CHECK(kTable[(row * kSize + across) * 2] == doctest::Approx(made.scale).epsilon(0.01).scale(1.0));
            CHECK(std::abs(kTable[(row * kSize + across) * 2 + 1] - made.bias) < 0.003);
        }
}

TEST_CASE("Reflectance table: read between its entries, a plain surface's reflectance is within 5% of the integral")
{
    // (F0 0.04: most surfaces. Away from the last few degrees of a grazing view, where the table is coarsest.)
    for (double roughness : { 0.1, 0.33, 0.5, 0.71, 0.9, 1.0 })
        for (double nDotV : { 0.1, 0.23, 0.45, 0.62, 0.87, 1.0 })
        {
            const Split made = Integral(nDotV, roughness), read = Lookup(nDotV, roughness);
            const double truth = 0.04 * made.scale + made.bias, table = 0.04 * read.scale + read.bias;
            CHECK_MESSAGE(std::abs(table / truth - 1) < 0.05, "roughness ", roughness, " N.V ", nDotV, ": ", table, " against ", truth);
        }
    // A mirror seen head-on reflects F0; nothing here is negative (the fitted curve it replaced was, on rough surfaces).
    CHECK(Lookup(1.0, 0.0).scale == doctest::Approx(1.0).epsilon(0.01));
    for (float value : kTable)
        CHECK(value >= 0.f);
}

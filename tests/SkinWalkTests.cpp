// RayEngine - light inside skin (shaders/SkinWalk.h, decision 0027): walked here on the CPU, as the Reference
// walks it, in a flat, endless slab of skin. What comes out has to be the colour asked for.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "SkinCurve.h"
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"

#include <cmath>
#include <random>
#include <string>
#include <vector>

using namespace ray;
using namespace ray::shader;

namespace
{
    struct Out
    {
        double back = 0.0;      // the share that comes out
        double away = 0.0;      // how far off, on average, metres
    };

    // `count` walks into flat skin (z < 0) of this albedo and distance.
    Out Walk(float albedo, float distance, int count)
    {
        std::mt19937 random(7);
        std::uniform_real_distribution<double> u(0.0, 1.0);
        const double share = SkinScatteredShare(albedo), sigma = SkinMeetingsPerMetre(albedo, distance);
        Out out;
        for (int i = 0; i < count; ++i)
        {
            double x = 0.0, y = 0.0, z = 0.0, weight = 1.0;
            const double r = std::sqrt(u(random)), turn = 6.283185307 * u(random);
            double dx = r * std::cos(turn), dy = r * std::sin(turn), dz = -std::sqrt(1.0 - r * r);
            for (int step = 0; step < 2000 && weight > 1e-4; ++step)
            {
                const double t = -std::log(1.0 - u(random)) / sigma;
                if (z + dz * t > 0.0)
                {
                    const double s = -z / dz;
                    x += dx * s;
                    y += dy * s;
                    out.back += weight;
                    out.away += weight * std::sqrt(x * x + y * y);
                    break;
                }
                x += dx * t;
                y += dy * t;
                z += dz * t;
                weight *= share;
                dz = 1.0 - 2.0 * u(random);
                const double across = std::sqrt(1.0 - dz * dz), phi = 6.283185307 * u(random);
                dx = across * std::cos(phi);
                dy = across * std::sin(phi);
            }
        }
        out.away /= out.back;
        out.back /= count;
        return out;
    }
}

TEST_CASE("Skin: light that wanders about under it comes out in the colour asked for")
{
    for (const float albedo : { 0.05f, 0.2f, 0.36f, 0.62f, 0.8f, 0.95f })
    {
        CAPTURE(albedo);
        const Out out = Walk(albedo, 0.001f, 60000);
        CHECK(out.back == doctest::Approx(albedo).scale(1.0).epsilon(0.02));
    }
    CHECK(SkinScatteredShare(0.f) == 0.f);
    CHECK(SkinScatteredShare(1.f) < 1.f);   // (never all of it: a walk ends)
}

TEST_CASE("Skin: twice the distance spreads it twice as far")
{
    const Out near = Walk(0.62f, 0.001f, 40000), far = Walk(0.62f, 0.002f, 40000);
    CHECK(far.away == doctest::Approx(2.0 * near.away).epsilon(0.001));
    MESSAGE("a distance of 1 mm, albedo 0.62: out " << near.away * 1000.0 << " mm off on average");
    CHECK(near.away > 0.0005);
    CHECK(near.away < 0.004);
    CHECK(std::isfinite(SkinMeetingsPerMetre(0.5f, 0.f)));   // (no distance: a plain surface, not a division by nothing)
}

TEST_CASE("Skin: a model a mesh's surface can have, and the library's shader on it")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Wax\" model Skin\n", header, errors));
    CHECK(header.model == ShadingModel::Skin);
    CHECK(IsSurfaceModel(header.model));
    CHECK(std::string(ShadingModelName(header.model)) == "Skin");

    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    const SurfaceShader* skin = library.Find(kSkinShader);
    REQUIRE(skin);
    CHECK(skin->header.name == "Skin");
    CHECK(skin->header.model == ShadingModel::Skin);
    CHECK(MeshShaderIndex(library, kSkinShader) == library.IndexOf(kSkinShader));   // (drawn as itself on a mesh)
    CHECK(GenerateSurfaceShaders(library.Shaders()).find("SHADING_MODEL_SKIN") != std::string::npos);
}

TEST_CASE("Skin: the curve real time draws from adds up to one, and is the one drawn from")
{
    const float d = 0.002f;
    double all = 0.0, near = 0.0;
    const double step = 1e-6;
    for (double r = step * 0.5; r < SKIN_CURVE_REACH * d; r += step)
    {
        const double ring = double(SkinCurve(float(r), d)) * 6.283185307 * r * step;
        all += ring;
        if (r < d)
            near += ring;
    }
    CHECK(all == doctest::Approx(0.9964).epsilon(0.001));   // (the reach's 0.4% left out)
    std::mt19937 random(3);
    std::uniform_real_distribution<float> u(0.f, 0.999999f);
    int inside = 0;
    for (int i = 0; i < 100000; ++i)
        inside += SkinCurveDraw(d, u(random), u(random)) < d ? 1 : 0;
    CHECK(inside / 100000.0 == doctest::Approx(near).epsilon(0.02));
}

TEST_CASE("Skin: the curve spreads light about as far as the walk does")
{
    // (On average a quarter of d and three quarters of 3 d: 2.5 distances.)
    for (const float albedo : { 0.25f, 0.36f, 0.62f, 0.8f })
    {
        CAPTURE(albedo);
        const Out out = Walk(albedo, 0.001f, 60000);
        MESSAGE("albedo " << albedo << ": the walk " << out.away * 1000.0 << " mm, the curve 2.5 mm");
        CHECK(out.away > 0.0018);
        CHECK(out.away < 0.0032);
    }
}

TEST_CASE("Skin: its distances fit the G-buffer's ten bits")
{
    for (const float metres : { 1e-5f, 0.00068f, 0.00137f, 0.00367f, 0.05f, 2.f })
        CHECK(SkinUnpackDistance(SkinPackDistance(metres)) == doctest::Approx(metres).epsilon(0.008));
    CHECK(SkinPackDistance(0.f) == 0u);
    CHECK(SkinPackDistance(1000.f) == 1023u);
}

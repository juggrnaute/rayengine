// RayEngine - hair cards' light (shaders/BrdfHair.h, decision 0029): its two highlights against a strand's own (HairScatter.h) averaged
// over the strand's width, what they send back in all, and the strands' way in the coat's place and back.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include <string>
#include <vector>
#include "BrdfCloth.h"
#include "BrdfHair.h"
#include "HairScatter.h"
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"

using namespace ray::shader;

namespace
{
    // The strand's white highlight and its second, for light at sine `sinIn` along it and `round` radians round it, over its width.
    void StrandHighlights(float sinIn, float sinOut, float round, float roughness, double& white, double& second)
    {
        const HairStrand strand = MakeHairStrand(donut::math::float3(0.995f), roughness, 0.3f, BRDF_HAIR_TILT);
        const float cosIn = std::sqrt(1.f - sinIn * sinIn), cosOut = std::sqrt(1.f - sinOut * sinOut);
        const int across = 100;
        white = second = 0.0;
        for (int i = 0; i < across; ++i)
        {
            const HairMeeting m = MeetHair(strand, donut::math::float3(sinOut, cosOut, 0.f), -1.f + 2.f * (float(i) + 0.5f) / float(across));
            white += m.share[0].x * HairAlong(cosIn, m.cosOut[0], sinIn, m.sinOut[0], strand.along[0]) * HairAround(round, 0, strand.around, m.gammaOut, m.gammaIn) / across;
            second += m.share[2].x * HairAlong(cosIn, m.cosOut[2], sinIn, m.sinOut[2], strand.along[2]) * HairAround(round, 2, strand.around, m.gammaOut, m.gammaIn) / across;
        }
    }
}

TEST_CASE("Hair cards: a strand's highlights, averaged over its width")
{
    for (const float roughness : { 0.2f, 0.3f, 0.5f })
        for (const float sinOut : { 0.f, 0.4f, -0.4f, 0.8f })
        {
            CAPTURE(roughness);
            CAPTURE(sinOut);
            // Where each is brightest, light from the view's own side.
            double white, second;
            StrandHighlights(-sinOut + 0.07f, sinOut, 0.f, roughness, white, second);
            const donut::math::float2 card = BrdfHairHighlights(-sinOut + 0.07f, sinOut, 1.f, roughness);
            CHECK(card.x == doctest::Approx(white).epsilon(0.25));
            CHECK(card.y == doctest::Approx(second).epsilon(0.35));
            // Both added up over every way light can come: what BrdfHairShares says.
            double whole[2] = {};
            const int along = 400, round = 180;
            for (int i = 0; i < along; ++i)
                for (int j = 0; j < round; ++j)
                {
                    const donut::math::float2 f = BrdfHairHighlights(-1.f + 2.f * (float(i) + 0.5f) / along, sinOut,
                        std::cos(BRDF_HAIR_TWO_PI * (float(j) + 0.5f) / round), roughness);
                    whole[0] += f.x * (2.0 / along) * (BRDF_HAIR_TWO_PI / round);
                    whole[1] += f.y * (2.0 / along) * (BRDF_HAIR_TWO_PI / round);
                }
            const donut::math::float2 share = BrdfHairShares(std::sqrt(1.f - sinOut * sinOut));
            CHECK(whole[0] == doctest::Approx(share.x).epsilon(0.12));
            CHECK(whole[1] == doctest::Approx(share.y).epsilon(0.12));
        }
    // A strand's shares of the light, white hair's (HairScatter.h): 0.075 and 0.056 square on, 0.30 and 0.13 at a sine of 0.95.
    CHECK(BrdfHairShares(1.f).x == doctest::Approx(0.075).epsilon(0.05));
    CHECK(BrdfHairShares(1.f).y == doctest::Approx(0.056).epsilon(0.05));
    CHECK(BrdfHairShares(0.312f).x == doctest::Approx(0.301).epsilon(0.05));
    CHECK(BrdfHairShares(0.312f).y == doctest::Approx(0.133).epsilon(0.05));
}

TEST_CASE("Hair cards: finite and never more than all the light, at every way in and out")
{
    for (float roughness = 0.f; roughness <= 1.f; roughness += 0.25f)
        for (float in = -1.f; in <= 1.f; in += 0.125f)
            for (float out = -1.f; out <= 1.f; out += 0.125f)
                for (const float round : { -1.f, 0.f, 1.f })
                {
                    const donut::math::float2 f = BrdfHairHighlights(in, out, round, roughness);
                    REQUIRE(std::isfinite(f.x));
                    REQUIRE(std::isfinite(f.y));
                    REQUIRE(f.x >= 0.f);
                    REQUIRE(f.y >= 0.f);
                }
    for (float out = -1.f; out <= 1.f; out += 0.05f)
    {
        const donut::math::float2 r = BrdfHairReflectance(out);
        CHECK(r.x + r.y < 0.75f);
    }
    // The second highlight's colour: near white for fair hair, darker than it for black.
    CHECK(BrdfHairSecondColour(0.9f) > 0.99f);
    CHECK(BrdfHairSecondColour(0.02f) < 0.25f);
}

TEST_CASE("Hair cards: the strands' way travels in the coat's place")
{
    const donut::math::float3 normals[] = { { 0, 0, 1 }, { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 }, { -0.6f, 0.f, 0.8f }, { 0.36f, 0.48f, 0.8f } };
    for (const donut::math::float3& n : normals)
        for (int i = 0; i < 24; ++i)
        {
            const donut::math::float3 a = BrdfHairAcross(n), b = cross(n, a);
            const float turn = float(i) / 24.f * BRDF_HAIR_TWO_PI;
            const donut::math::float3 way = a * std::cos(turn) + b * std::sin(turn);
            const float coat = BrdfHairCoat(n, way);
            CHECK(coat <= -2.f);
            CHECK(coat >= -3.f);
            CHECK(BrdfIsHair(coat));
            CHECK_FALSE(BrdfIsCloth(coat));
            CHECK(dot(BrdfHairAlong(n, coat), way) > 0.9999f);
        }
    CHECK(BrdfIsCloth(BRDF_CLOTH_COAT));
    CHECK_FALSE(BrdfIsHair(BRDF_CLOTH_COAT));
    CHECK_FALSE(BrdfIsHair(0.f));
}

TEST_CASE("Hair Simple: the library's shader, cut out by its Opacity Map or its colour's alpha")
{
    using namespace ray;
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    const SurfaceShader* hair = library.Find(kHairSimpleShader);
    REQUIRE(hair);
    CHECK(hair->header.name == "Hair Simple");
    CHECK(hair->header.model == ShadingModel::HairSimple);
    CHECK(IsSurfaceModel(hair->header.model));
    CHECK(std::string(ShadingModelName(hair->header.model)) == "HairSimple");
    CHECK(hair->header.cutout);
    CHECK(GenerateSurfaceShaders(library.Shaders()).find("SHADING_MODEL_HAIR_SIMPLE") != std::string::npos);
    for (const Guid& id : { kHairSimpleShader, kStandardShader, kTranslucentShader, kClothShader })
    {
        const SurfaceShader* shader = library.Find(id);
        REQUIRE(shader);
        CHECK(shader->header.opacityTexture == "BaseColorMap");
        CHECK(shader->header.opacityMap == "OpacityMap");
    }
}

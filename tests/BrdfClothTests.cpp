// RayEngine - cloth's sheen (shaders/BrdfCloth.h, decision 0026): the formulas added up over the hemisphere
// against the fit the renderer dims the cloth with, and that no cloth gives back more light than it gets.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include <string>
#include <vector>
#include "BrdfCloth.h"
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"

using namespace ray::shader;

namespace
{
    // What a white sheen sends back towards `cosView` of even light from all round, added up.
    double SheenAlbedo(float cosView, float roughness)
    {
        const int across = 200, round = 200;
        const double pi = 3.14159265358979;
        const double sinView = std::sqrt(1.0 - double(cosView) * cosView);
        double total = 0.0;
        for (int i = 0; i < across; ++i)
        {
            const double cosLight = (i + 0.5) / across;
            const double sinLight = std::sqrt(1.0 - cosLight * cosLight);
            for (int j = 0; j < round; ++j)
            {
                const double phi = (j + 0.5) / round * 2.0 * pi;
                const double hx = sinLight * std::cos(phi) + sinView, hy = sinLight * std::sin(phi), hz = cosLight + cosView;
                const double cosHalf = hz / std::sqrt(hx * hx + hy * hy + hz * hz);
                total += BrdfClothSheen(float(cosHalf), float(cosLight), cosView, roughness) * cosLight;
            }
        }
        return total * 2.0 * pi / (across * round);
    }
}

TEST_CASE("Cloth: how much its sheen sends back, against the formulas added up; never more than arrives")
{
    for (const float roughness : { 0.2f, 0.3f, 0.5f, 0.75f, 1.f })
        for (const float cosView : { 0.02f, 0.05f, 0.1f, 0.25f, 0.5f, 0.75f, 1.f })
        {
            CAPTURE(roughness);
            CAPTURE(cosView);
            const double added = SheenAlbedo(cosView, roughness);
            const float fit = BrdfClothReflectance(cosView, roughness);
            CHECK(std::abs(fit - added) < 0.012);
            CHECK(fit > 0.f);
            // White cloth under a white sheen: the sheen, and all the rest from the cloth under it.
            CHECK(added + (1.0 - fit) < 1.012);
        }
    // Edge-on and past it, and rougher or smoother than there is: still a share.
    for (const float cosView : { -1.f, 0.f, 0.01f, 2.f })
        for (const float roughness : { 0.f, 0.2f, 1.f, 3.f })
        {
            const float fit = BrdfClothReflectance(cosView, roughness);
            CHECK(fit >= 0.f);
            CHECK(fit <= 1.f);
        }
}

TEST_CASE("Cloth: the sheen is at the edges, sharper the smoother it is; marked where no clear coat can be")
{
    for (const float roughness : { 0.2f, 0.5f, 1.f })
        CHECK(BrdfClothReflectance(0.1f, roughness) > 3.f * BrdfClothReflectance(1.f, roughness));
    CHECK(BrdfClothReflectance(1.f, 0.2f) < BrdfClothReflectance(1.f, 1.f));   // (velvet dark head-on, wool hazy)
    CHECK(BrdfIsCloth(BRDF_CLOTH_COAT));
    CHECK_FALSE(BrdfIsCloth(0.f));
    CHECK_FALSE(BrdfIsCloth(1.f));
}

TEST_CASE("Cloth: a model a mesh's surface can have, and the library's shader on it")
{
    using namespace ray;
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Wool\" model Cloth cutout\n", header, errors));
    CHECK(header.model == ShadingModel::Cloth);
    CHECK(IsSurfaceModel(header.model));
    CHECK(std::string(ShadingModelName(header.model)) == "Cloth");
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    const SurfaceShader* cloth = library.Find(kClothShader);
    REQUIRE(cloth);
    CHECK(cloth->header.model == ShadingModel::Cloth);
    CHECK(cloth->header.opacityTexture == "BaseColorMap");
    const int number = library.IndexOf(kClothShader);
    CHECK(MeshShaderIndex(library, kClothShader) == number);   // (drawn as itself on a mesh)
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    const size_t at = generated.find("case " + std::to_string(number) + ":");
    REQUIRE(at != std::string::npos);
    CHECK(generated.find("SHADING_MODEL_CLOTH") != std::string::npos);
}

TEST_CASE("The library's Eye: on Standard, with the settings the guide names")
{
    using namespace ray;
    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    const SurfaceShader* eye = library.Find(kEyeShader);
    REQUIRE(eye);
    CHECK(eye->header.name == "Eye");
    CHECK(eye->header.model == ShadingModel::Standard);   // (its wet film is the clear coat)
    for (const char* setting : { "SphereMapping", "IrisInner", "IrisOuter", "IrisMap", "IrisSize", "PupilSize", "LimbalRing", "IrisDepth", "Bulge", "EyeRadius",
             "ScleraColor", "ScleraMap", "Bloodshot", "Wetness", "FilmRoughness", "Emission", "EmissionStrength" })
    {
        CAPTURE(setting);
        CHECK(eye->header.Find(setting));
    }
}

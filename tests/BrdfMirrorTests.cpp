// RayEngine - perfect mirrors (shaders/BrdfMirror.h): which roughness is a mirror, how much a
// mirror reflects, how often it is picked, and that a mirror reflects as much as the narrowest GGX
// lobe does (so going from 0.05 to 0.049 sharpens the reflection without brightening or dimming it).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include "BrdfMirror.h"

using namespace ray::shader;

namespace
{
    // How much a GGX lobe of `roughness` reflects in all, light arriving at `cosView` from the normal
    // (Schlick's Fresnel, Smith's height-correlated masking, as shaders/Brdf.hlsli's GGX), integrated
    // by drawing half vectors in proportion to D(H) cos(theta_H) on an even grid.
    float GgxAlbedo(float f0, float roughness, float cosView)
    {
        const float alpha = roughness * roughness;
        const float a2 = alpha * alpha;
        const float pi = 3.14159265f;
        const float3 v(std::sqrt(1.f - cosView * cosView), 0.f, cosView);
        const int n = 256;
        double total = 0.0;
        for (int i = 0; i < n; ++i)
        {
            for (int j = 0; j < n; ++j)
            {
                const float u1 = (float(i) + 0.5f) / float(n);
                const float u2 = (float(j) + 0.5f) / float(n);
                const float phi = 2.f * pi * u1;
                const float cosH = std::sqrt((1.f - u2) / (1.f + (a2 - 1.f) * u2));
                const float sinH = std::sqrt(std::max(0.f, 1.f - cosH * cosH));
                const float3 h(sinH * std::cos(phi), sinH * std::sin(phi), cosH);
                const float vh = dot(v, h);
                const float3 l = h * (2.f * vh) - v;
                if (vh <= 0.f || l.z <= 0.f)
                    continue;
                const float nl = l.z;
                const float nv = cosView;
                const float g2 = 2.f * nl * nv
                    / (nv * std::sqrt(a2 + (1.f - a2) * nl * nl) + nl * std::sqrt(a2 + (1.f - a2) * nv * nv));
                const float x = 1.f - vh;
                const float fresnel = f0 + (1.f - f0) * x * x * x * x * x;
                // BRDF x cosine / pdf, with pdf = D cos(theta_H) / (4 v.h): F G2 v.h / (n.v n.h)
                total += fresnel * g2 * vh / (nv * cosH);
            }
        }
        return float(total / double(n * n));
    }
}

TEST_CASE("Mirror: below a roughness of 0.05 a lobe is a mirror, from 0.05 up its own GGX")
{
    CHECK(BrdfRoughness(0.f) == 0.f);
    CHECK(BrdfRoughness(0.049f) == 0.f);
    CHECK(BrdfRoughness(0.05f) == doctest::Approx(0.05f));
    CHECK(BrdfRoughness(0.3f) == doctest::Approx(0.3f));
    CHECK(BrdfIsMirror(BrdfRoughness(0.02f)));
    CHECK_FALSE(BrdfIsMirror(BrdfRoughness(0.05f)));
    CHECK_FALSE(BrdfIsMirror(BrdfRoughness(1.f)));
}

TEST_CASE("Mirror: reflects its colour head-on, everything at grazing angles")
{
    const float3 gold(1.f, 0.78f, 0.34f);
    const float3 headOn = BrdfMirrorFresnel(gold, 1.f);
    CHECK(headOn.y == doctest::Approx(0.78f));
    const float3 grazing = BrdfMirrorFresnel(gold, 0.f);
    CHECK(grazing.z == doctest::Approx(1.f));
    // Paint (4%) at 60 degrees: a little more than head-on.
    const float3 paint = BrdfMirrorFresnel(float3(0.04f, 0.04f, 0.04f), 0.5f);
    CHECK(paint.x > 0.04f);
    CHECK(paint.x < 0.1f);
}

TEST_CASE("Mirror: a clear coat's reflection adds to the base's, which it dims")
{
    const float3 f0(0.04f, 0.04f, 0.04f);
    const float c = 1.f;   // looking straight on: the coat reflects 4%
    // Both mirrors: the base's 4% of the 96% the coat lets through, plus the coat's 4%.
    const float3 both = BrdfMirrorReflectance(f0, 0.f, 1.f, 0.f, c);
    CHECK(both.x == doctest::Approx(0.04f * 0.96f + 0.04f));
    // Only the coat is a mirror (a rough base under a smooth lacquer).
    const float3 coatOnly = BrdfMirrorReflectance(f0, 0.5f, 1.f, 0.f, c);
    CHECK(coatOnly.x == doctest::Approx(0.04f));
    // Only the base (no coat at all).
    const float3 baseOnly = BrdfMirrorReflectance(f0, 0.f, 0.f, 0.f, c);
    CHECK(baseOnly.x == doctest::Approx(0.04f));
    // Neither: nothing reflects as a mirror.
    const float3 neither = BrdfMirrorReflectance(f0, 0.3f, 1.f, 0.2f, c);
    CHECK(neither.x == 0.f);
    // A coat of roughness 0 with no coat on the material doesn't count.
    CHECK(BrdfMirrorReflectance(f0, 0.3f, 0.f, 0.f, c).x == 0.f);
}

TEST_CASE("Mirror: picked as often as the lobes that are mirrors")
{
    CHECK(BrdfMirrorChance(0.3f, 0.f, 0.2f, 0.f) == doctest::Approx(0.5f));
    CHECK(BrdfMirrorChance(0.3f, 0.f, 0.2f, 0.4f) == doctest::Approx(0.3f));
    CHECK(BrdfMirrorChance(0.3f, 0.4f, 0.2f, 0.f) == doctest::Approx(0.2f));
    CHECK(BrdfMirrorChance(0.3f, 0.4f, 0.f, 0.f) == 0.f);   // (no coat: its roughness doesn't matter)
}

TEST_CASE("Mirror: reflects as much as the narrowest GGX lobe, at every angle")
{
    // Paint and silver, from head-on to fairly grazing: the step from 0.05 to a mirror changes the
    // reflection's sharpness, not its brightness.
    for (const float f0 : { 0.04f, 0.95f })
    {
        for (const float cosView : { 1.f, 0.7f, 0.4f, 0.2f })
        {
            const float ggx = GgxAlbedo(f0, BRDF_MIN_ROUGHNESS, cosView);
            const float mirror = BrdfMirrorFresnel(float3(f0, f0, f0), cosView).x;
            CAPTURE(f0);
            CAPTURE(cosView);
            CHECK(mirror == doctest::Approx(ggx).epsilon(0.02));
        }
    }
}

TEST_CASE("Camera's surface: smooth ones give their reflection at least half their samples")
{
    CHECK(BrdfPrimaryReflectFloor(0.f) == doctest::Approx(0.5f));
    CHECK(BrdfPrimaryReflectFloor(0.2f) == doctest::Approx(0.5f));
    CHECK(BrdfPrimaryReflectFloor(0.35f) == doctest::Approx(0.25f));
    CHECK(BrdfPrimaryReflectFloor(0.5f) == 0.f);
    CHECK(BrdfPrimaryReflectFloor(0.9f) == 0.f);
}

TEST_CASE("Camera's surface: raising the reflection's chance keeps the chances adding up")
{
    // White paint: the base's reflection 0.1, no coat, no transmission (diffuse 0.9).
    float2 scale = BrdfRaisedReflectScales(0.1f, 0.5f);
    CHECK(0.1f * scale.x == doctest::Approx(0.5f));
    CHECK(0.9f * scale.y == doctest::Approx(0.5f));
    // A smooth coat (0.1) over a rough base (0.15) with transmission (0.3): only the coat raised,
    // everything else down alike, still summing to 1.
    const float coat = 0.1f, specular = 0.15f, transmission = 0.3f;   // diffuse 0.45
    scale = BrdfRaisedReflectScales(coat, 0.5f);
    const float raisedCoat = coat * scale.x;
    const float rest = (specular + transmission + 0.45f) * scale.y;
    CHECK(raisedCoat == doctest::Approx(0.5f));
    CHECK(raisedCoat + rest == doctest::Approx(1.f));
    // Already enough (a metal: 0.9), or nothing to raise: unchanged.
    scale = BrdfRaisedReflectScales(0.9f, 0.5f);
    CHECK(scale.x == 1.f);
    CHECK(scale.y == 1.f);
    scale = BrdfRaisedReflectScales(0.f, 0.5f);
    CHECK(scale.x == 1.f);
}

TEST_CASE("Camera's surface: a mirror lobe gets no extra samples (the reflection layer has it)")
{
    // Roughness 0 paint: its reflection is the layer's, the usual chances stay.
    CHECK(BrdfPrimaryReflectFloorFor(0.f, 0.f, 0.f) == 0.f);
    // Glossy paint (0.1): raised as before.
    CHECK(BrdfPrimaryReflectFloorFor(0.1f, 0.f, 0.f) == doctest::Approx(0.5f));
    // A mirror coat over glossy paint: the paint's lobe decides.
    CHECK(BrdfPrimaryReflectFloorFor(0.35f, 1.f, 0.f) == doctest::Approx(0.25f));
    // A glossy coat over a mirror base: the coat decides.
    CHECK(BrdfPrimaryReflectFloorFor(0.f, 1.f, 0.1f) == doctest::Approx(0.5f));
    // No coat: its roughness doesn't count.
    CHECK(BrdfPrimaryReflectFloorFor(0.8f, 0.f, 0.1f) == 0.f);
}

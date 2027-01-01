// RayEngine - RayDenoiser's light coupling (docs/plans/raydenoiser-light-coupling.md): shaders/raydenoiser/Couple.hlsl's own code run on
// the processor, against the training code's numbers (tools/denoiser/coupling.py on the research branch), and when it runs.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "render/RayDenoiserFile.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

// As much of HLSL as the shader uses. (Its tests' own names, so nothing of it meets the engine's types.)
namespace couple_shader
{
    using uint = uint32_t;
    struct uint2 { uint x = 0, y = 0; };
    struct float3
    {
        float x = 0, y = 0, z = 0;
        float3(double a, double b, double c) : x(float(a)), y(float(b)), z(float(c)) {}
    };
    struct float4
    {
        float x = 0, y = 0, z = 0, w = 0;
        float4() = default;
        float4(double a, double b, double c, double d) : x(float(a)), y(float(b)), z(float(c)), w(float(d)) {}
        float4& operator+=(const float4& o) { x += o.x; y += o.y; z += o.z; w += o.w; return *this; }
    };
    struct uint4 { uint x = 0, y = 0, z = 0, w = 0; };
    float4 operator*(float s, const float4& v) { return float4(s * v.x, s * v.y, s * v.z, s * v.w); }
    float4 operator*(const float4& v, float s) { return s * v; }
    float max(float a, float b) { return a > b ? a : b; }
    float min(float a, float b) { return a < b ? a : b; }
    uint min(uint a, uint b) { return a < b ? a : b; }
    float clamp(float v, float a, float b) { return min(max(v, a), b); }
    int clamp(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
    float exp(double v) { return std::exp(float(v)); }
    float log(double v) { return std::log(float(v)); }
    float pow(double a, double b) { return std::pow(float(a), float(b)); }
    bool isnan(float v) { return std::isnan(v); }
    bool isinf(float v) { return std::isinf(v); }
    float3 lerp(const float3& a, const float3& b, float t) { return float3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t); }
    float asfloat(uint v) { float f; std::memcpy(&f, &v, 4); return f; }
    uint asuint(float v) { uint u; std::memcpy(&u, &v, 4); return u; }
    float4 asfloat(const uint4& v) { return float4(asfloat(v.x), asfloat(v.y), asfloat(v.z), asfloat(v.w)); }
    uint4 asuint(const float4& v) { return { asuint(v.x), asuint(v.y), asuint(v.z), asuint(v.w) }; }
    // (Halves, to the nearest: enough for 0 to 1.)
    float f16tof32(uint h)
    {
        const uint e = (h >> 10) & 31u, m = h & 1023u;
        return e == 0u ? std::ldexp(float(m), -24) : std::ldexp(float(m + 1024u), int(e) - 25);
    }
    uint f32tof16(float v)
    {
        if (v < 6.1035e-5f)
            return uint(std::lround(v * 16777216.f));
        int e = 0;
        const float m = std::frexp(v, &e);   // (0.5 to 1)
        return uint((e + 14) << 10) + uint(std::lround((m * 2.f - 1.f) * 1024.f));
    }
    struct Bytes
    {
        std::vector<uint> words;
        uint Load(uint at) const { return words.at(at / 4); }
        uint2 Load2(uint at) const { return { Load(at), Load(at + 4) }; }
        uint4 Load4(uint at) const { return { Load(at), Load(at + 4), Load(at + 8), Load(at + 12) }; }
        void Store(uint at, uint v) { words.at(at / 4) = v; }
        void Store2(uint at, uint2 v) { Store(at, v.x); Store(at + 4, v.y); }
        void Store4(uint at, uint4 v) { Store(at, v.x); Store(at + 4, v.y); Store(at + 8, v.z); Store(at + 12, v.w); }
    };
#define RAY_COUPLE_TEST 1
#define groupshared static
    extern Bytes RawCells, Output, SmallA, SmallB, Gain;
    extern Bytes& LightGain;
    struct CoupleConstants;
    extern CoupleConstants g_Couple;
#include "../shaders/raydenoiser/Couple.hlsl"
#include "../shaders/raydenoiser/CoupleGain.hlsli"
#undef groupshared
    Bytes RawCells, Output, SmallA, SmallB, Gain;
    Bytes& LightGain = Gain;
    CoupleConstants g_Couple;

    template <typename Fill, typename Write>
    void Lines(uint groupsX, uint groupsY, Fill fill, Write write)
    {
        for (uint y = 0; y < groupsY; ++y)
            for (uint x = 0; x < groupsX; ++x)
            {
                for (uint t = 0; t < 64; ++t)
                    fill(uint2{ x, y }, t);
                for (uint t = 0; t < 64; ++t)
                    write(uint2{ x, y }, t);
            }
    }

    constexpr uint kWidth = 126, kHeight = 108, kPaddedWidth = 128, kPaddedHeight = 112, kChannels = 16;

    // What a pixel's surface and lights are: the network's light, the raw light, the reflectance, each one channel.
    struct Pixel { float net[3], raw[3], reflect[3]; };

    // Pack's part (Frame.hlsl, PackCoupled_main), the shader's three passes, and Finish's part, over a made-up scene.
    template <typename Scene>
    std::vector<float> Run(Scene scene)
    {
        g_Couple = { kPaddedWidth, kPaddedHeight, kChannels };
        const uint pixels = kPaddedWidth * kPaddedHeight;
        auto at = [&](uint x, uint y) { return scene(min(x, kWidth - 1), min(y, kHeight - 1)); };
        auto counts = [](const Pixel& p) { return min(p.reflect[0], min(p.reflect[1], p.reflect[2])) > kCoupleUsable; };
        Output.words.assign(pixels * kChannels / 2, 0u);
        RawCells.words.assign(pixels / 4, 0u);
        SmallA.words.assign(pixels / 2, 0u);
        SmallB.words.assign(pixels / 2, 0u);
        Gain.words.assign(pixels / 8, 0u);
        for (uint y = 0; y < kPaddedHeight; ++y)
            for (uint x = 0; x < kPaddedWidth; ++x)
            {
                const Pixel p = at(x, y);
                uint h[3];
                for (int c = 0; c < 3; ++c)
                    h[c] = f32tof16(min(PuForward(p.net[c]) * PuNormScale(), 1.f));
                Output.Store2((y * kPaddedWidth + x) * kChannels * 2, { h[0] | (h[1] << 16), h[2] });
            }
        for (uint y = 0; y < CellsDown(); ++y)
            for (uint x = 0; x < CellsAcross(); ++x)
            {
                float sum[3] = {};
                uint which = 0;
                for (uint i = 0; i < 16; ++i)
                    if (const Pixel p = at(x * 4 + i % 4, y * 4 + i / 4); counts(p))
                    {
                        which |= 1u << i;
                        for (int c = 0; c < 3; ++c)
                            sum[c] += p.raw[c] / 16.f;
                    }
                RawCells.Store4((y * CellsAcross() + x) * 16, { asuint(sum[0]), asuint(sum[1]), asuint(sum[2]), which });
            }
        for (uint y = 0; y < CellsDown(); ++y)
            for (uint x = 0; x < CellsAcross(); ++x)
                ShrinkCell({ x, y });
        Lines((CellsAcross() + 63) / 64, CellsDown(), WideXFill, WideXWrite);
        Lines(CellsAcross(), (CellsDown() + 63) / 64, WideYFill, WideYWrite);
        std::vector<float> light(pixels * 3);
        for (uint y = 0; y < kPaddedHeight; ++y)
            for (uint x = 0; x < kPaddedWidth; ++x)
            {
                const float3 l = NetLight(x, y);
                const float3 g = counts(at(x, y)) ? GainAt({ x, y }, CellsAcross(), CellsDown()) : float3(1.0, 1.0, 1.0);
                light[(y * kPaddedWidth + x) * 3] = l.x * g.x;
                light[(y * kPaddedWidth + x) * 3 + 1] = l.y * g.y;
                light[(y * kPaddedWidth + x) * 3 + 2] = l.z * g.z;
            }
        return light;
    }
    float At(const std::vector<float>& light, uint x, uint y, uint c) { return light[(y * kPaddedWidth + x) * 3 + c]; }

    // A wall lit by a soft gradient, a window 200 times brighter, a strip with no colour to divide by, and a network that is
    // wrong in a different way in each channel. Made of sines, so the training code can make the same picture.
    Pixel Room(uint x, uint y)
    {
        Pixel p{};
        const bool window = x >= 40 && x < 60 && y >= 30 && y < 70;
        const bool black = x >= 100 && x < 106;
        for (int c = 0; c < 3; ++c)
        {
            const float truth = (window ? 20.f : 0.1f) * (1.f + 0.3f * std::sin(float(x) * 0.05f + float(c)));
            p.net[c] = truth * (1.15f - 0.1f * float(c)) * (1.f + 0.1f * std::sin(float(y) * 0.9f));
            p.raw[c] = truth * (1.f + 0.9f * std::sin(float(x * 7 + y * 13 + uint(c) * 5)));
            p.reflect[c] = black ? 0.01f : 0.3f + 0.1f * float(c);
        }
        return p;
    }
}

TEST_CASE("Light coupling: the shader gives the training code's numbers")
{
    using namespace couple_shader;
    const std::vector<float> light = Run(Room);
    // (From the research branch's coupling.py, tools/denoiser/couple_reference.py: x, y, then red, green, blue.)
    const float expected[][5] = {
        { 5, 5, 0.0973396f, 0.116174f, 0.111329f },
        { 30, 50, 0.141543f, 0.128222f, 0.0970281f },
        { 38, 50, 0.139875f, 0.116515f, 0.0860693f },
        { 45, 50, 26.8758f, 21.0381f, 15.8664f },
        { 59, 69, 19.7856f, 14.6276f, 13.1931f },
        { 62, 40, 0.0915877f, 0.0681359f, 0.0650768f },
        { 80, 90, 0.0724858f, 0.0667466f, 0.085461f },
        { 103, 60, 0.0790711f, 0.0951835f, 0.110202f },
        { 110, 20, 0.0732336f, 0.0989263f, 0.118773f },
        { 125, 107, 0.107882f, 0.135986f, 0.138254f },
        { 64, 0, 0.0986435f, 0.0740706f, 0.0735825f },
        { 0, 111, 0.108702f, 0.135905f, 0.137784f },
    };
    for (const auto& e : expected)
        for (uint c = 0; c < 3; ++c)
        {
            CAPTURE(e[0]);
            CAPTURE(e[1]);
            CAPTURE(c);
            CHECK(At(light, uint(e[0]), uint(e[1]), c) == doctest::Approx(e[2 + c]).epsilon(0.01));
        }
}

TEST_CASE("Light coupling: a broad error goes, and a sunlit floor beside a dark wall gives the wall nothing")
{
    using namespace couple_shader;
    // (The network 25% too bright and short of blue everywhere; the raw light right.)
    const std::vector<float> broad = Run([](uint, uint) {
        return Pixel{ { 0.125f, 0.125f, 0.08f }, { 0.1f, 0.1f, 0.1f }, { 0.5f, 0.5f, 0.5f } };
    });
    for (uint c = 0; c < 3; ++c)
        CHECK(At(broad, 64, 56, c) == doctest::Approx(0.1f).epsilon(0.01));
    // (Sun on the left 500 times the wall's light, and the network 10% short on both: the wall gets its own tenth and no more, right up
    // to the edge. Shared through a softened brightness, as first built, its first pixels glowed: 2027-01-01.)
    const std::vector<float> edge = Run([](uint x, uint) {
        const float raw = x < 64 ? 50.f : 0.1f, net = raw * 0.9f;
        return Pixel{ { net, net, net }, { raw, raw, raw }, { 0.5f, 0.5f, 0.5f } };
    });
    for (uint x : { 20u, 62u, 63u })
        CHECK(At(edge, x, 56, 0) == doctest::Approx(50.f).epsilon(0.02));
    for (uint x : { 64u, 65u, 66u, 68u, 72u, 90u })
        CHECK(At(edge, x, 56, 0) == doctest::Approx(0.1f).epsilon(0.02));
}

TEST_CASE("Light coupling: on for a network trained with it, else only where the check asks; never where it can't be")
{
    ray::RayDenoiserFile file;
    const uint64_t on = uint64_t(1) << 43, off = uint64_t(2) << 43;
    CHECK_FALSE(ray::RayDenoiserCouples(file, on));   // (no demod, no light_blend, not blind)
    file.demod = file.lightBlend = file.blindEstimate = true;
    CHECK_FALSE(ray::RayDenoiserCouples(file, 0));
    CHECK(ray::RayDenoiserCouples(file, on));
    file.couple = true;
    CHECK(ray::RayDenoiserCouples(file, 0));
    CHECK_FALSE(ray::RayDenoiserCouples(file, off));
    CHECK(ray::RayDenoiserTestsWord(on | off) == 0u);   // (the shader's own checks don't see it)
}

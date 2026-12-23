// RayEngine - hair (decision 0029): the light one strand scatters (shaders/HairScatter.h), and .hair files made into strands
// of triangles (assets/ImportHair).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "HairPack.h"
#include "HairScatter.h"
#include "assets/MeshImport.h"
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace ray;
using namespace ray::shader;

namespace
{
    std::mt19937 g_random(11);
    float U()
    {
        return std::uniform_real_distribution<float>(0.f, 0.99999f)(g_random);
    }
    float3 OnSphere()
    {
        const float x = 1.f - 2.f * U(), r = std::sqrt(1.f - x * x), phi = 6.2831853f * U();
        return float3(x, r * std::cos(phi), r * std::sin(phi));
    }

    // A .hair file of `strands` straight strands of `points` points, `length` long, side by side along x, going up (z).
    void WriteHair(const std::filesystem::path& path, uint32_t strands, uint32_t points, float length, float thickness, bool perPoint)
    {
        std::vector<char> header(128, 0);
        const uint32_t flags = 2u | (perPoint ? 4u : 0u), segments = points - 1, total = strands * points;
        std::memcpy(header.data(), "HAIR", 4);
        std::memcpy(header.data() + 4, &strands, 4);
        std::memcpy(header.data() + 8, &total, 4);
        std::memcpy(header.data() + 12, &flags, 4);
        std::memcpy(header.data() + 16, &segments, 4);
        std::memcpy(header.data() + 20, &thickness, 4);
        std::ofstream out(path, std::ios::binary);
        out.write(header.data(), std::streamsize(header.size()));
        for (uint32_t s = 0; s < strands; ++s)
            for (uint32_t i = 0; i < points; ++i)
            {
                const float p[3] = { float(s) * 0.01f, 0.f, length * float(i) / float(segments) };
                out.write(reinterpret_cast<const char*>(p), 12);
            }
        if (perPoint)
            for (uint32_t i = 0; i < total; ++i)
                out.write(reinterpret_cast<const char*>(&thickness), 4);
    }
}

TEST_CASE("Hair: a strand that soaks up nothing gives back all the light it gets")
{
    for (const float rough : { 0.15f, 0.3f, 0.6f, 0.9f })
    {
        CAPTURE(rough);
        HairStrand strand = MakeHairStrand(float3(0.9f), rough, rough, 0.035f);
        strand.absorption = float3(0.f);
        double sum = 0.0;
        const int count = 200000;
        const float3 out = normalize(float3(0.3f, 0.8f, 0.2f));
        for (int i = 0; i < count; ++i)
        {
            float chance;
            sum += HairScattered(strand, MeetHair(strand, out, 1.f - 2.f * U()), OnSphere(), chance).x * 12.566371f;
        }
        CHECK(sum / count == doctest::Approx(1.0).epsilon(0.04));
    }
}

TEST_CASE("Hair: directions are drawn as often as it says they are")
{
    // Drawn directions weighed by what they carry over their chance: the same light as looking every way.
    for (const float rough : { 0.2f, 0.4f, 0.8f })
        for (const float along : { 0.f, 0.6f, -0.85f })
        {
            CAPTURE(rough);
            CAPTURE(along);
            const HairStrand strand = MakeHairStrand(float3(0.6f, 0.35f, 0.15f), rough, 0.3f, 0.035f);
            const float3 out(along, std::sqrt(1.f - along * along), 0.f);
            double drawn = 0.0, looked = 0.0, chances = 0.0;
            const int count = 200000;
            for (int i = 0; i < count; ++i)
            {
                const HairMeeting m = MeetHair(strand, out, 1.f - 2.f * U());
                float chance;
                const float3 to = HairDraw(strand, m, float4(U(), U(), U(), U()));
                CHECK_MESSAGE(std::abs(length(to) - 1.f) < 1e-3f, "unit length");
                const float3 light = HairScattered(strand, m, to, chance);
                if (chance > 0.f)
                    drawn += light.x / chance;
                looked += HairScattered(strand, m, OnSphere(), chance).x * 12.566371f;
                chances += chance * 12.566371f;
            }
            CHECK(drawn / count == doctest::Approx(looked / count).epsilon(0.05));
            CHECK(chances / count == doctest::Approx(1.0).epsilon(0.05));
        }
}

TEST_CASE("Hair: darker hair soaks up more, and blue before red in brown hair")
{
    CHECK(HairAbsorption(0.05f, 0.3f) > HairAbsorption(0.5f, 0.3f));
    const HairStrand brown = MakeHairStrand(float3(0.4f, 0.2f, 0.1f), 0.3f, 0.3f, 0.035f);
    CHECK(brown.absorption.z > brown.absorption.y);
    CHECK(brown.absorption.y > brown.absorption.x);
    CHECK(std::isfinite(MakeHairStrand(float3(0.f), 0.f, 0.f, 0.f).absorption.x));
}

TEST_CASE("Hair: a strand fits the G-buffer")
{
    for (int i = 0; i < 2000; ++i)
    {
        const float3 way = OnSphere();
        CHECK(dot(HairUnpackWay(HairPackWay(way)), way) > 0.99999f);
    }
    for (const float3 way : { float3(0, 0, -1), float3(0, 0, 1), float3(1, 0, 0), float3(0, -1, 0) })
        CHECK(dot(HairUnpackWay(HairPackWay(way)), way) > 0.99999f);
    for (const float radius : { 1e-6f, 0.00004f, 0.0005f, 0.01f })
        CHECK(HairUnpackRadius(HairPackRadius(radius)) == doctest::Approx(radius).epsilon(0.006));
    CHECK(HairPackRadius(5.f) == 1023u);
}

TEST_CASE("Hair: the highlight is part of the light, and less than all of it")
{
    const HairStrand strand = MakeHairStrand(float3(0.6f, 0.35f, 0.15f), 0.3f, 0.3f, 0.035f);
    for (int i = 0; i < 5000; ++i)
    {
        const HairMeeting m = MeetHair(strand, OnSphere(), 1.f - 2.f * U());
        const float3 in = OnSphere();
        float chance;
        const float3 all = HairScattered(strand, m, in, chance), glance = HairGlance(strand, m, in);
        CHECK(glance.x >= 0.f);
        CHECK(glance.y <= all.y * 1.0001f + 1e-6f);
    }
}

TEST_CASE("Hair: a .hair file comes in as strands")
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "rayengine-hair-test";
    std::filesystem::create_directories(folder);
    for (const bool perPoint : { false, true })
    {
        CAPTURE(perPoint);
        WriteHair(folder / "Straight.hair", 3, 5, 0.2f, 0.0001f, perPoint);
        MeshData mesh;
        std::string error;
        std::vector<std::string> warnings;
        REQUIRE_MESSAGE(ImportMeshFile(folder / "Straight.hair", mesh, error, warnings), error);
        CHECK(mesh.VertexCount() == 3 * 5 * 3);
        CHECK(mesh.TriangleCount() == 3 * 4 * 6);
        CHECK(mesh.slots.size() == 1);
        CHECK(mesh.slots[0].name == "Hair");
        // Up in the file (z) is up here (y).
        CHECK(mesh.bounds.m_maxs.y == doctest::Approx(0.2f).epsilon(0.001));
        // The tangent runs from root to tip, and U with it; each strand has a V of its own.
        CHECK(mesh.tangents[0].y == doctest::Approx(1.f));
        CHECK(mesh.uvs[0].x == 0.f);
        CHECK(mesh.uvs[4 * 3].x == 1.f);
        CHECK(mesh.uvs[0].y != mesh.uvs[5 * 3].y);
        // The triangles face out: each one's normal agrees with its corners'.
        for (size_t t = 0; t < mesh.indices.size(); t += 3)
        {
            const uint32_t a = mesh.indices[t], b = mesh.indices[t + 1], c = mesh.indices[t + 2];
            const float3 n = cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]);
            CHECK(dot(n, mesh.normals[a] + mesh.normals[b] + mesh.normals[c]) > 0.f);
        }
    }
    // A cut-off file is refused, in words.
    std::filesystem::resize_file(folder / "Straight.hair", 200);
    MeshData mesh;
    std::string error;
    std::vector<std::string> warnings;
    CHECK_FALSE(ImportMeshFile(folder / "Straight.hair", mesh, error, warnings));
    CHECK_FALSE(error.empty());
    std::filesystem::remove_all(folder);
}

TEST_CASE("Hair: a model a mesh's surface can have, and the library's shader on it")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Fur\" model Hair\n", header, errors));
    CHECK(header.model == ShadingModel::Hair);
    CHECK(IsSurfaceModel(header.model));
    CHECK(std::string(ShadingModelName(header.model)) == "Hair");

    SurfaceShaderLibrary library;
    std::vector<std::string> warnings;
    library.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
    REQUIRE(warnings.empty());
    const SurfaceShader* hair = library.Find(kHairShader);
    REQUIRE(hair);
    CHECK(hair->header.model == ShadingModel::Hair);
    CHECK(MeshShaderIndex(library, kHairShader) == library.IndexOf(kHairShader));
    CHECK(GenerateSurfaceShaders(library.Shaders()).find("SHADING_MODEL_HAIR") != std::string::npos);
}

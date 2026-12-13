// RayEngine - a mesh file's objects (Split objects): recorded by the importers' builder, kept in the
// mesh cache, and one taken out at its own origin (MeshData.h ExtractObject).

#include <doctest/doctest.h>
#include "assets/MeshBuilder.h"
#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "assets/ImportGuess.h"
#include "assets/PackFiles.h"
#include "project/Guid.h"

#include <filesystem>

using namespace ray;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    // Two 1 m quads, "Barrel" at x = 10 and "Crate" at x = -5, a second slot on the crate's top.
    MeshData PropsSheet()
    {
        MeshBuilder builder;
        const uint32_t wood = builder.AddSlot({ "Wood" });
        const uint32_t metal = builder.AddSlot({ "Metal" });
        builder.SetHasUvs();
        auto quad = [&](uint32_t slot, float y) {
            MeshBuilder::Vertex a{ float3(0.f, y, 0.f), float3(0.f, 1.f, 0.f), float2(0.f) };
            MeshBuilder::Vertex b{ float3(1.f, y, 0.f), float3(0.f, 1.f, 0.f), float2(1.f, 0.f) };
            MeshBuilder::Vertex c{ float3(1.f, y, -1.f), float3(0.f, 1.f, 0.f), float2(1.f) };
            MeshBuilder::Vertex d{ float3(0.f, y, -1.f), float3(0.f, 1.f, 0.f), float2(0.f, 1.f) };
            builder.AddTriangle(slot, a, b, c);
            builder.AddTriangle(slot, a, c, d);
        };
        builder.BeginObject("Barrel", float3(10.f, 0.f, 0.f));
        builder.SetTransform(affine3(float3x3::identity(), float3(10.f, 0.f, 0.f)));
        quad(metal, 0.f);
        builder.BeginObject("Crate", float3(-5.f, 0.f, 0.f));
        builder.SetTransform(affine3(float3x3::identity(), float3(-5.f, 0.f, 0.f)));
        quad(wood, 0.f);
        quad(metal, 1.f);
        return builder.Finish();
    }
}

TEST_CASE("Mesh objects: recorded per triangle, one taken out at its own origin with the file's slots")
{
    const MeshData sheet = PropsSheet();
    REQUIRE(sheet.objects.size() == 2);
    CHECK(sheet.objects[0].name == "Barrel");
    CHECK(sheet.objects[1].name == "Crate");
    CHECK(sheet.triangleObjects.size() == sheet.TriangleCount());
    CHECK(ValidateMesh(sheet).empty());

    const MeshData crate = ExtractObject(sheet, 1);
    CHECK(crate.TriangleCount() == 4);
    CHECK(crate.slots.size() == 2);          // wood and metal, both its own
    CHECK(crate.parts.size() == 2);          // wood and metal
    CHECK(crate.bounds.m_mins.x == doctest::Approx(0.f));   // at its own origin, not 5 m away
    CHECK(crate.bounds.m_maxs.x == doctest::Approx(1.f));
    CHECK(crate.bounds.m_maxs.y == doctest::Approx(1.f));
    CHECK(crate.uvs.size() == crate.positions.size());
    CHECK(ValidateMesh(crate).empty());

    const MeshData barrel = ExtractObject(sheet, 0);
    CHECK(barrel.TriangleCount() == 2);
    REQUIRE(barrel.parts.size() == 1);
    REQUIRE(barrel.slots.size() == 1);       // only the slot it uses (as the modelling program shows it)
    CHECK(barrel.slots[0].name == "Metal");
    CHECK(barrel.parts[0].slot == 0);
    CHECK(ExtractObject(sheet, 7).TriangleCount() == 0);

    // A file of one object offers nothing to split.
    MeshBuilder one;
    const uint32_t slot = one.AddSlot({ "A" });
    one.BeginObject("Only", float3(0.f));
    one.AddTriangle(slot, { float3(0.f), float3(0.f, 1.f, 0.f) }, { float3(1.f, 0.f, 0.f), float3(0.f, 1.f, 0.f) },
        { float3(0.f, 0.f, -1.f), float3(0.f, 1.f, 0.f) });
    const MeshData single = one.Finish();
    CHECK(single.objects.empty());
    CHECK(single.triangleObjects.empty());

    // Two nodes of the same name stay apart.
    MeshBuilder twins;
    const uint32_t s = twins.AddSlot({ "A" });
    for (int i = 0; i < 2; ++i)
    {
        twins.BeginObject("Rock", float3(float(i), 0.f, 0.f));
        twins.AddTriangle(s, { float3(float(i), 0.f, 0.f), float3(0.f, 1.f, 0.f) }, { float3(float(i) + 1.f, 0.f, 0.f), float3(0.f, 1.f, 0.f) },
            { float3(float(i), 0.f, -1.f), float3(0.f, 1.f, 0.f) });
    }
    const MeshData rocks = twins.Finish();
    REQUIRE(rocks.objects.size() == 2);
    CHECK(rocks.objects[1].name == "Rock 2");
}

TEST_CASE("Mesh objects: kept in the mesh cache")
{
    const fs::path file = fs::temp_directory_path() / ("rayengine-objects-" + Guid::Generate().ToString() + ".mesh");
    const MeshData sheet = PropsSheet();
    const MeshCacheKey key{ 1234, 99, kMeshImporterVersion };
    REQUIRE(WriteMeshCache(file, sheet, key));
    MeshData back;
    REQUIRE(ReadMeshCache(file, key, back));
    REQUIRE(back.objects.size() == 2);
    CHECK(back.objects[1].name == "Crate");
    CHECK(back.objects[1].origin.x == doctest::Approx(-5.f));
    CHECK(back.triangleObjects == sheet.triangleObjects);
    std::error_code ec;
    fs::remove(file, ec);
}

TEST_CASE("Mesh objects: a sheet of props is told from one thing in parts, and measured object by object")
{
    const MeshData sheet = PropsSheet();
    CHECK(LooksLikeSeparateObjects(sheet));   // the barrel and the crate 15 m apart
    const std::vector<MeshFacts> objects = MeasureObjects("Meshes/Sheet.fbx", sheet);
    REQUIRE(objects.size() == 2);
    CHECK(objects[0].path == "Meshes/Sheet.fbx>Barrel");
    CHECK(objects[0].slots == std::vector<std::string>{ "Metal" });   // only the slots it uses
    CHECK(objects[1].slots.size() == 2);
    CHECK(objects[1].surfaces.size() == 2);
    CHECK(objects[1].bounds.m_mins.x == doctest::Approx(0.f));      // at its own origin
    CHECK(objects[1].origin.x == doctest::Approx(-5.f));            // and where that is in the file (a part goes there)

    // A car and its wheels: the wheels inside the body's box.
    MeshBuilder builder;
    const uint32_t slot = builder.AddSlot({ "Paint" });
    auto box = [&](float3 lo, float3 hi) {
        MeshBuilder::Vertex a{ lo, float3(0.f, 1.f, 0.f) }, b{ float3(hi.x, lo.y, lo.z), float3(0.f, 1.f, 0.f) },
            c{ hi, float3(0.f, 1.f, 0.f) };
        builder.AddTriangle(slot, a, b, c);
    };
    builder.BeginObject("Body", float3(0.f));
    box(float3(0.f), float3(4.f, 1.5f, 2.f));
    builder.BeginObject("Wheel", float3(0.5f, 0.f, 0.f));
    box(float3(0.2f, 0.f, 0.f), float3(0.8f, 0.6f, 0.6f));
    CHECK_FALSE(LooksLikeSeparateObjects(builder.Finish()));

    // The guesses: a prefab for each object, none for the file.
    MeshFacts file = MeasureMesh("Meshes/Sheet.fbx", sheet);
    file.split = true;
    std::vector<MeshFacts> meshes = { file };
    meshes.insert(meshes.end(), objects.begin(), objects.end());
    const ImportGuesses guesses = GuessImport({}, meshes, PackFiles());
    REQUIRE(guesses.prefabs.size() == 2);
    CHECK(guesses.prefabs[0].name == "Barrel");
    CHECK(guesses.prefabs[0].mesh == "Meshes/Sheet.fbx>Barrel");
}

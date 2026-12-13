// RayEngine - mesh import tests: glTF and FBX into the engine's convention (Y-up, right-handed,
// metres), node transforms baked, material slots, the mesh cache and the preview stage.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "assets/MeshBuilder.h"
#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "assets/PreviewStage.h"
#include "project/AssetDatabase.h"

#include <cstring>

using namespace ray;
using namespace ray::test;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    const fs::path kSource = RAY_SOURCE_DIR;

    MeshData Import(const fs::path& path)
    {
        MeshData mesh;
        std::string error;
        std::vector<std::string> warnings;
        INFO("importing ", path.generic_string(), ": ", error);
        REQUIRE(ImportMeshFile(path, mesh, error, warnings));
        return mesh;
    }

    bool Near(const float3& a, const float3& b, float tolerance = 1e-4f) { return length(a - b) <= tolerance; }

    // The direction a triangle faces, from its winding (counter-clockwise = front).
    float3 FaceNormal(const MeshData& mesh, uint32_t triangle)
    {
        const float3& a = mesh.positions[mesh.indices[triangle * 3 + 0]];
        const float3& b = mesh.positions[mesh.indices[triangle * 3 + 1]];
        const float3& c = mesh.positions[mesh.indices[triangle * 3 + 2]];
        return normalize(cross(b - a, c - a));
    }

    std::string Base64(const std::string& bytes)
    {
        static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        for (size_t i = 0; i < bytes.size(); i += 3)
        {
            uint32_t n = uint32_t(uint8_t(bytes[i])) << 16;
            if (i + 1 < bytes.size()) n |= uint32_t(uint8_t(bytes[i + 1])) << 8;
            if (i + 2 < bytes.size()) n |= uint32_t(uint8_t(bytes[i + 2]));
            out += table[(n >> 18) & 63];
            out += table[(n >> 12) & 63];
            out += i + 1 < bytes.size() ? table[(n >> 6) & 63] : '=';
            out += i + 2 < bytes.size() ? table[n & 63] : '=';
        }
        return out;
    }

    // A glTF with one triangle at (0,0,0), (1,0,0), (0,1,0) (facing +Z), no normals and no
    // material, placed by a child node under a parent node with the given extra JSON.
    std::string TriangleGltf(const std::string& parentNodeJson)
    {
        const float positions[9] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
        std::string bytes(reinterpret_cast<const char*>(positions), sizeof(positions));
        return std::string(R"({
  "asset": { "version": "2.0" },
  "scene": 0,
  "scenes": [ { "nodes": [ 0 ] } ],
  "nodes": [ { "name": "Parent", "children": [ 1 ] )") + parentNodeJson + R"( }, { "name": "Child", "mesh": 0 } ],
  "meshes": [ { "primitives": [ { "attributes": { "POSITION": 0 } } ] } ],
  "accessors": [ { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0] } ],
  "bufferViews": [ { "buffer": 0, "byteLength": 36 } ],
  "buffers": [ { "byteLength": 36, "uri": "data:application/octet-stream;base64,)" + Base64(bytes) + R"(" } ]
})";
    }

    // A one-triangle FBX in Blender's convention (Z up, -Y forward) with a given unit scale
    // (centimetres per unit: 100 = metres, 1 = centimetres). The triangle stands 2 units tall
    // along Z and faces -Y (towards the front view).
    std::string TriangleFbx(int unitScaleFactor)
    {
        return std::string(R"(; FBX 7.4.0 project file
FBXHeaderExtension:  {
	FBXHeaderVersion: 1003
	FBXVersion: 7400
}
GlobalSettings:  {
	Version: 1000
	Properties70:  {
		P: "UpAxis", "int", "Integer", "",2
		P: "UpAxisSign", "int", "Integer", "",1
		P: "FrontAxis", "int", "Integer", "",1
		P: "FrontAxisSign", "int", "Integer", "",-1
		P: "CoordAxis", "int", "Integer", "",0
		P: "CoordAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",)") + std::to_string(unitScaleFactor) + R"(
	}
}
Objects:  {
	Geometry: 1000, "Geometry::Tri", "Mesh" {
		Vertices: *9 {
			a: 0,0,0,1,0,0,0,0,2
		}
		PolygonVertexIndex: *3 {
			a: 0,1,-3
		}
		GeometryVersion: 124
	}
	Model: 2000, "Model::Tri", "Mesh" {
		Version: 232
	}
	Material: 3000, "Material::M_Red", "" {
		Version: 102
		ShadingModel: "phong"
		Properties70:  {
			P: "DiffuseColor", "Color", "", "A",1,0,0
		}
	}
}
Connections:  {
	C: "OO",1000,2000
	C: "OO",2000,0
	C: "OO",3000,2000
}
)";
    }
}

TEST_CASE("Mesh import: the built-in Cornell box (glTF) with its material slots")
{
    const MeshData mesh = Import(kSource / "tests/data/CornellBox.gltf");
    CHECK(ValidateMesh(mesh).empty());
    REQUIRE(mesh.slots.size() == 4);
    CHECK(mesh.slots[0].name == "White");
    CHECK(mesh.slots[1].name == "Red");
    CHECK(mesh.slots[3].name == "Light");
    CHECK(Near(mesh.slots[0].baseColor, float3(0.73f)));
    CHECK(mesh.slots[0].roughness == doctest::Approx(1.f));
    // KHR_materials_emissive_strength is folded into the emissive colour.
    CHECK(Near(mesh.slots[3].emissive, float3(1.f, 0.85f, 0.6f) * 17.f, 1e-3f));
    CHECK(mesh.parts.size() == 4);
    CHECK(Near(mesh.bounds.m_mins, float3(-1.f, 0.f, -1.f)));
    CHECK(Near(mesh.bounds.m_maxs, float3(1.f, 2.f, 1.f)));
    CHECK(mesh.uvs.empty());   // the file has no texture coordinates
}

TEST_CASE("Mesh import: glTF node transforms are baked; missing normals become flat ones")
{
    TempFolder folder;
    WriteFile(folder / "Tri.gltf", TriangleGltf(R"(, "translation": [ 5, 0, 0 ])"));
    const MeshData mesh = Import(folder / "Tri.gltf");
    REQUIRE(mesh.TriangleCount() == 1);
    CHECK(Near(mesh.bounds.m_mins, float3(5.f, 0.f, 0.f)));
    CHECK(Near(mesh.bounds.m_maxs, float3(6.f, 1.f, 0.f)));
    for (const float3& n : mesh.normals)
        CHECK(Near(n, float3(0.f, 0.f, 1.f)));
    // No material in the file: a "Default" slot.
    REQUIRE(mesh.slots.size() == 1);
    CHECK(mesh.slots[0].name == "Default");
}

TEST_CASE("Mesh import: a mirroring transform keeps front faces facing out")
{
    TempFolder folder;
    WriteFile(folder / "Mirrored.gltf", TriangleGltf(R"(, "scale": [ -1, 1, 1 ])"));
    const MeshData mesh = Import(folder / "Mirrored.gltf");
    REQUIRE(mesh.TriangleCount() == 1);
    CHECK(Near(mesh.bounds.m_mins, float3(-1.f, 0.f, 0.f)));
    // Mirroring in X doesn't change which way a Z-facing triangle faces; the winding and the
    // normals must both still say +Z.
    CHECK(Near(FaceNormal(mesh, 0), float3(0.f, 0.f, 1.f)));
    for (const float3& n : mesh.normals)
        CHECK(Near(n, float3(0.f, 0.f, 1.f)));
}

TEST_CASE("Mesh import: FBX from Blender (Z-up, metres) arrives Y-up and the right size")
{
    TempFolder folder;
    WriteFile(folder / "SM_Tri.fbx", TriangleFbx(100));
    const MeshData mesh = Import(folder / "SM_Tri.fbx");
    REQUIRE(mesh.TriangleCount() == 1);
    // 2 units tall along Blender's Z is 2 metres along our Y.
    CHECK(Near(mesh.bounds.m_mins, float3(0.f, 0.f, 0.f)));
    CHECK(Near(mesh.bounds.m_maxs, float3(1.f, 2.f, 0.f)));
    // It faced Blender's front (-Y), which is +Z for us.
    CHECK(Near(FaceNormal(mesh, 0), float3(0.f, 0.f, 1.f)));
    CHECK(Near(mesh.normals[0], float3(0.f, 0.f, 1.f)));
    REQUIRE(mesh.slots.size() == 1);
    CHECK(mesh.slots[0].name == "M_Red");
    CHECK(Near(mesh.slots[0].baseColor, float3(1.f, 0.f, 0.f)));
}

TEST_CASE("Mesh import: FBX in centimetres is scaled to metres")
{
    TempFolder folder;
    WriteFile(folder / "SM_Tri_cm.fbx", TriangleFbx(1));
    const MeshData mesh = Import(folder / "SM_Tri_cm.fbx");
    CHECK(Near(mesh.bounds.m_maxs, float3(0.01f, 0.02f, 0.f)));
}

TEST_CASE("Mesh import: Blender's default cube (binary FBX, from ufbx's test files)")
{
    const MeshData mesh = Import(kSource / "external/ufbx/data/blender_272_cube_7400_binary.fbx");
    CHECK(mesh.TriangleCount() == 12);
    CHECK(mesh.VertexCount() == 24);   // 4 per face: corners differ in normal between faces
    CHECK(Near(mesh.bounds.m_mins, float3(-1.f)));
    CHECK(Near(mesh.bounds.m_maxs, float3(1.f)));
    // Every face's winding agrees with its normals (outward).
    for (uint32_t t = 0; t < mesh.TriangleCount(); ++t)
        CHECK(dot(FaceNormal(mesh, t), mesh.normals[mesh.indices[t * 3]]) > 0.99f);
}

TEST_CASE("Mesh import: unusable files give a plain reason")
{
    TempFolder folder;
    MeshData mesh;
    std::string error;
    std::vector<std::string> warnings;

    WriteFile(folder / "Broken.fbx", "this is not an FBX file");
    CHECK_FALSE(ImportMeshFile(folder / "Broken.fbx", mesh, error, warnings));
    CHECK_FALSE(error.empty());

    WriteFile(folder / "Empty.gltf", R"({ "asset": { "version": "2.0" } })");
    CHECK_FALSE(ImportMeshFile(folder / "Empty.gltf", mesh, error, warnings));
    CHECK(error == "it has no triangles");

    CHECK_FALSE(ImportMeshFile(folder / "Missing.gltf", mesh, error, warnings));
    CHECK_FALSE(ImportMeshFile(folder / "Notes.txt", mesh, error, warnings));

    CHECK(IsMeshFile("SM_Rock.FBX"));
    CHECK(IsMeshFile("SM_Rock.glb"));
    CHECK_FALSE(IsMeshFile("T_Rock_BC.png"));
}

TEST_CASE("Mesh builder: identical corners share a vertex; degenerate triangles are dropped")
{
    MeshBuilder builder;
    const uint32_t slot = builder.AddSlot(SlotMaterial{ "Stone" });
    const MeshBuilder::Vertex a{ float3(0, 0, 0), float3(0, 0, 1) }, b{ float3(1, 0, 0), float3(0, 0, 1) },
        c{ float3(1, 1, 0), float3(0, 0, 1) }, d{ float3(0, 1, 0), float3(0, 0, 1) };
    builder.AddTriangle(slot, a, b, c);
    builder.AddTriangle(slot, a, c, d);
    builder.AddTriangle(slot, a, b, b);   // zero area
    const MeshData quad = builder.Finish();
    CHECK(quad.VertexCount() == 4);
    CHECK(quad.TriangleCount() == 2);
    CHECK(ValidateMesh(quad).empty());
}

TEST_CASE("Mesh cache: round trip, and stale or damaged files are refused")
{
    TempFolder folder;
    const MeshData mesh = Import(kSource / "tests/data/CornellBox.gltf");
    const MeshCacheKey key{ 0x1234, 999, kMeshImporterVersion };
    const fs::path file = MeshCachePath(folder.Path(), Guid::Parse("0123456789abcdef0123456789abcdef").value());
    CHECK(file.filename() == "0123456789abcdef0123456789abcdef.mesh");
    REQUIRE(WriteMeshCache(file, mesh, key));

    MeshData loaded;
    REQUIRE(ReadMeshCache(file, key, loaded));
    CHECK(loaded.positions.size() == mesh.positions.size());
    CHECK(loaded.indices == mesh.indices);
    CHECK(loaded.tangents.size() == mesh.tangents.size());   // (normal maps' tangents, when the mesh has UVs)
    CHECK(loaded.slots.size() == 4);
    CHECK(loaded.slots[3].name == "Light");
    CHECK(Near(loaded.slots[3].emissive, mesh.slots[3].emissive));
    CHECK(Near(loaded.bounds.m_maxs, mesh.bounds.m_maxs));

    // Source changed, or a newer importer: not used.
    CHECK_FALSE(ReadMeshCache(file, MeshCacheKey{ 0x9999, 999, kMeshImporterVersion }, loaded));
    CHECK_FALSE(ReadMeshCache(file, MeshCacheKey{ 0x1234, 999, kMeshImporterVersion + 1 }, loaded));

    // Cut short: not used.
    std::string bytes = ReadFile(file);
    WriteFile(file, bytes.substr(0, bytes.size() / 2));
    CHECK_FALSE(ReadMeshCache(file, key, loaded));
    CHECK_FALSE(ReadMeshCache(folder / "nothing.mesh", key, loaded));
}

TEST_CASE("Mesh cache: LoadMeshAsset imports once, then reads the cache")
{
    TempFolder folder;
    WriteFile(folder / "SM_Tri.fbx", TriangleFbx(100));
    const MeshCacheKey key{ 42, 7, kMeshImporterVersion };
    const fs::path cache = folder / "Cache/Meshes/tri.mesh";
    MeshData mesh;
    std::string error;
    std::vector<std::string> warnings;
    bool fromCache = true;

    REQUIRE(LoadMeshAsset(folder / "SM_Tri.fbx", cache, key, mesh, error, warnings, fromCache));
    CHECK_FALSE(fromCache);
    CHECK(fs::exists(cache));
    REQUIRE(LoadMeshAsset(folder / "SM_Tri.fbx", cache, key, mesh, error, warnings, fromCache));
    CHECK(fromCache);
    CHECK(mesh.slots[0].name == "M_Red");
}

TEST_CASE("Preview stage: meshes stand in a row on the floor, lit from above")
{
    const std::vector<box3> bounds = {
        box3(float3(-1.f, -1.f, -1.f), float3(1.f, 1.f, 1.f)),   // a 2 m cube centred on its origin
        box3(float3(0.f, 0.f, 5.f), float3(0.5f, 3.f, 6.f)),     // a tall thin thing, off to the side
    };
    const PreviewStage stage = BuildPreviewStage(bounds, 0.5f);
    REQUIRE(stage.positions.size() == 2);

    const box3 first(bounds[0].m_mins + stage.positions[0], bounds[0].m_maxs + stage.positions[0]);
    const box3 second(bounds[1].m_mins + stage.positions[1], bounds[1].m_maxs + stage.positions[1]);
    CHECK(first.m_mins.y == doctest::Approx(0.f));    // standing on the floor
    CHECK(second.m_mins.y == doctest::Approx(0.f));
    CHECK(second.m_mins.x == doctest::Approx(first.m_maxs.x + 0.5f));   // side by side, gap between
    CHECK(first.center().z == doctest::Approx(0.f));  // lined up in depth
    CHECK(second.center().z == doctest::Approx(0.f));
    CHECK((first.m_mins.x + second.m_maxs.x) == doctest::Approx(0.f));  // row centred on x = 0

    CHECK(stage.floor.bounds.m_maxs.y == doctest::Approx(0.f));
    CHECK(stage.floor.bounds.m_mins.x < first.m_mins.x);
    CHECK(Near(stage.floor.normals[0], float3(0.f, 1.f, 0.f)));
    CHECK(Near(FaceNormal(stage.floor, 0), float3(0.f, 1.f, 0.f)));
    CHECK(stage.light.bounds.m_mins.y > 3.f);   // above the tallest mesh
    CHECK(Near(FaceNormal(stage.light, 0), float3(0.f, -1.f, 0.f)));
    CHECK(stage.light.slots[0].emissive.x > 0.f);
    CHECK(ValidateMesh(stage.floor).empty());
    CHECK(ValidateMesh(stage.light).empty());

    const PreviewStage empty = BuildPreviewStage({});
    CHECK(empty.positions.empty());
    CHECK(ValidateMesh(empty.floor).empty());
    CHECK(ValidateMesh(empty.light).empty());
}

TEST_CASE("Mesh cache: a project's mesh is read from the cache on the next start")
{
    // The same steps the viewer takes at startup, run twice (two engine starts).
    TempFolder folder;
    WriteFile(folder / "Assets/SM_Tri.fbx", TriangleFbx(100));
    const fs::path hashes = folder / "Cache/AssetHashes.json";

    auto start = [&]() {
        AssetDatabase database(folder / "Assets", hashes);
        database.Refresh();
        const AssetRecord* record = database.FindByPath("SM_Tri.fbx");
        REQUIRE(record);
        const MeshCacheKey key{ record->contentHash, record->state.size, kMeshImporterVersion };
        MeshData mesh;
        std::string error;
        std::vector<std::string> warnings;
        bool fromCache = false;
        REQUIRE(LoadMeshAsset(folder / "Assets/SM_Tri.fbx", MeshCachePath(folder / "Cache", record->guid), key, mesh, error,
            warnings, fromCache));
        return fromCache;
    };
    CHECK_FALSE(start());   // first start imports
    CHECK(start());         // second start uses the cache
}

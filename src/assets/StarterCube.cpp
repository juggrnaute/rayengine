// RayEngine - the starter cube, and the test scenes' sphere and quad, as ASCII FBX 7.4.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/StarterCube.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <vector>

namespace ray
{
    namespace
    {
        // A mesh as FBX keeps it: corner positions, polygons as lists of them (counter-clockwise
        // seen from outside), and per polygon corner (in the same order) a normal and a UV.
        // Positions in the file's own units, centimetres (FBX's default), so 100 = 1 m.
        struct FbxMesh
        {
            std::vector<float> positions;           // x, y, z per corner
            std::vector<std::vector<int>> polygons;
            std::vector<float> normals;             // x, y, z per polygon corner
            std::vector<float> uvs;                 // u, v per polygon corner
        };

        // (Tiny values as 0: the sphere's sines at the poles would print as 1e-15.)
        float Clean(float v)
        {
            return std::abs(v) < 1e-6f ? 0.f : v;
        }

        std::string Join(const std::vector<float>& values)
        {
            std::ostringstream out;
            for (size_t i = 0; i < values.size(); ++i)
                out << (i ? "," : "") << Clean(values[i]);
            return out.str();
        }

        std::string FormatFbx(const FbxMesh& mesh, const char* name, const char* slot, const char* description)
        {
            std::ostringstream polygons, uvIndex;
            size_t corners = 0;
            for (const std::vector<int>& polygon : mesh.polygons)
                for (size_t i = 0; i < polygon.size(); ++i)
                {
                    // The last corner of each polygon is written as -(index + 1), FBX's end marker.
                    polygons << (corners ? "," : "") << (i + 1 == polygon.size() ? -(polygon[i] + 1) : polygon[i]);
                    uvIndex << (corners ? "," : "") << corners;
                    ++corners;
                }

            std::ostringstream fbx;
            fbx << "; FBX 7.4.0 project file\n"
                   "; Made by RayEngine " << description << "\n"
                   "FBXHeaderExtension:  {\n\tFBXHeaderVersion: 1003\n\tFBXVersion: 7400\n\tCreator: \"RayEngine\"\n}\n"
                   "GlobalSettings:  {\n\tVersion: 1000\n\tProperties70:  {\n"
                   "\t\tP: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
                   "\t\tP: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
                   "\t\tP: \"FrontAxis\", \"int\", \"Integer\", \"\",2\n"
                   "\t\tP: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1\n"
                   "\t\tP: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
                   "\t\tP: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
                   "\t\tP: \"UnitScaleFactor\", \"double\", \"Number\", \"\",1\n"
                   "\t}\n}\n"
                   "Objects:  {\n"
                   "\tGeometry: 1000, \"Geometry::" << name << "\", \"Mesh\" {\n"
                   "\t\tVertices: *" << mesh.positions.size() << " {\n\t\t\ta: " << Join(mesh.positions) << "\n\t\t}\n"
                   "\t\tPolygonVertexIndex: *" << corners << " {\n\t\t\ta: " << polygons.str() << "\n\t\t}\n"
                   "\t\tGeometryVersion: 124\n"
                   "\t\tLayerElementNormal: 0 {\n\t\t\tVersion: 101\n\t\t\tName: \"\"\n"
                   "\t\t\tMappingInformationType: \"ByPolygonVertex\"\n\t\t\tReferenceInformationType: \"Direct\"\n"
                   "\t\t\tNormals: *" << mesh.normals.size() << " {\n\t\t\t\ta: " << Join(mesh.normals) << "\n\t\t\t}\n\t\t}\n"
                   "\t\tLayerElementUV: 0 {\n\t\t\tVersion: 101\n\t\t\tName: \"UVMap\"\n"
                   "\t\t\tMappingInformationType: \"ByPolygonVertex\"\n\t\t\tReferenceInformationType: \"IndexToDirect\"\n"
                   "\t\t\tUV: *" << mesh.uvs.size() << " {\n\t\t\t\ta: " << Join(mesh.uvs) << "\n\t\t\t}\n"
                   "\t\t\tUVIndex: *" << corners << " {\n\t\t\t\ta: " << uvIndex.str() << "\n\t\t\t}\n\t\t}\n"
                   "\t\tLayerElementMaterial: 0 {\n\t\t\tVersion: 101\n\t\t\tName: \"\"\n"
                   "\t\t\tMappingInformationType: \"AllSame\"\n\t\t\tReferenceInformationType: \"IndexToDirect\"\n"
                   "\t\t\tMaterials: *1 {\n\t\t\t\ta: 0\n\t\t\t}\n\t\t}\n"
                   "\t\tLayer: 0 {\n\t\t\tVersion: 100\n"
                   "\t\t\tLayerElement:  {\n\t\t\t\tType: \"LayerElementNormal\"\n\t\t\t\tTypedIndex: 0\n\t\t\t}\n"
                   "\t\t\tLayerElement:  {\n\t\t\t\tType: \"LayerElementUV\"\n\t\t\t\tTypedIndex: 0\n\t\t\t}\n"
                   "\t\t\tLayerElement:  {\n\t\t\t\tType: \"LayerElementMaterial\"\n\t\t\t\tTypedIndex: 0\n\t\t\t}\n"
                   "\t\t}\n\t}\n"
                   "\tModel: 2000, \"Model::" << name << "\", \"Mesh\" {\n\t\tVersion: 232\n\t\tProperties70:  {\n\t\t}\n"
                   "\t\tShading: T\n\t\tCulling: \"CullingOff\"\n\t}\n"
                   "\tMaterial: 3000, \"Material::" << slot << "\", \"\" {\n\t\tVersion: 102\n\t\tShadingModel: \"phong\"\n"
                   "\t\tMultiLayer: 0\n\t\tProperties70:  {\n"
                   "\t\t\tP: \"DiffuseColor\", \"Color\", \"\", \"A\",0.8,0.8,0.8\n\t\t}\n\t}\n"
                   "}\n"
                   "Connections:  {\n"
                   "\tC: \"OO\",2000,0\n"
                   "\tC: \"OO\",1000,2000\n"
                   "\tC: \"OO\",3000,2000\n"
                   "}\n";
            return fbx.str();
        }
    }

    std::string StarterCubeFbx()
    {
        struct Face
        {
            int corners[4];         // counter-clockwise seen from outside
            float normal[3];
        };
        // From 0 to 1 m on every axis: the pivot on a corner (2026-10-15), so cubes snap and
        // scale from an edge, as blocking out walls and floors wants.
        const float corners[8][3] = {
            { 0, 0, 0 }, { 100, 0, 0 }, { 100, 0, 100 }, { 0, 0, 100 },              // bottom
            { 0, 100, 0 }, { 100, 100, 0 }, { 100, 100, 100 }, { 0, 100, 100 },      // top
        };
        const Face faces[6] = {
            { { 3, 2, 6, 7 }, { 0, 0, 1 } },    // front  (+Z)
            { { 1, 0, 4, 5 }, { 0, 0, -1 } },   // back   (-Z)
            { { 2, 1, 5, 6 }, { 1, 0, 0 } },    // right  (+X)
            { { 0, 3, 7, 4 }, { -1, 0, 0 } },   // left   (-X)
            { { 7, 6, 5, 4 }, { 0, 1, 0 } },    // top    (+Y)
            { { 0, 1, 2, 3 }, { 0, -1, 0 } },   // bottom (-Y)
        };
        const float squareUvs[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        FbxMesh mesh;
        for (const auto& corner : corners)
            mesh.positions.insert(mesh.positions.end(), { corner[0], corner[1], corner[2] });
        for (const Face& face : faces)
        {
            mesh.polygons.push_back({ face.corners[0], face.corners[1], face.corners[2], face.corners[3] });
            for (int i = 0; i < 4; ++i)
            {
                mesh.normals.insert(mesh.normals.end(), { face.normal[0], face.normal[1], face.normal[2] });
                mesh.uvs.insert(mesh.uvs.end(), { squareUvs[i][0], squareUvs[i][1] });
            }
        }
        return FormatFbx(mesh, "SM_Cube", kStarterCubeSlot, "for a new project: a 1 m cube, pivot on a corner.");
    }

    std::string SampleSphereFbx(bool centred)
    {
        const float base = centred ? -50.f : 0.f;   // (the bottom pole's height, centimetres)
        // A UV sphere: 32 slices around, 16 rings from the bottom pole to the top; quads, with
        // triangles at the poles. Smooth normals (the direction from the centre).
        const int slices = 32;
        const int rings = 16;
        const double pi = 3.14159265358979323846;
        // In double precision, then rounded to a millionth: every system's sine and cosine then give the same text (in
        // single precision a Mac's differed from a PC's in the last digit written).
        auto rounded = [](double value) { return float(std::round(value * 1e6) / 1e6 + 0.0); };   // (+ 0: no "-0")
        FbxMesh mesh;
        std::vector<float> directions;   // each corner's, from the centre
        auto addDirection = [&](double x, double y, double z) {
            directions.insert(directions.end(), { rounded(x), rounded(y), rounded(z) });
            mesh.positions.insert(mesh.positions.end(), { rounded(50.0 * x), rounded(base + 50.0 + 50.0 * y), rounded(50.0 * z) });
        };
        // Corners: the bottom pole, the rings in between, the top pole.
        addDirection(0.0, -1.0, 0.0);
        for (int r = 1; r < rings; ++r)
        {
            const double theta = pi * r / rings;   // from the bottom
            for (int s = 0; s < slices; ++s)
            {
                const double phi = 2.0 * pi * s / slices;
                addDirection(std::sin(theta) * std::cos(phi), -std::cos(theta), std::sin(theta) * std::sin(phi));
            }
        }
        addDirection(0.0, 1.0, 0.0);
        const int top = 1 + (rings - 1) * slices;
        auto ringCorner = [&](int r, int s) { return 1 + (r - 1) * slices + (s % slices); };   // r from 1 to rings - 1
        auto addCorner = [&](int corner, float u, float v) {
            mesh.normals.insert(mesh.normals.end(), directions.begin() + corner * 3, directions.begin() + corner * 3 + 3);
            mesh.uvs.insert(mesh.uvs.end(), { u, v });
        };
        // Built going up a ring and back along it, which (phi turning from +X towards +Z) is
        // clockwise seen from outside: turned around below.
        for (int r = 0; r < rings; ++r)
            for (int s = 0; s < slices; ++s)
            {
                const float u0 = float(s) / float(slices), u1 = float(s + 1) / float(slices);
                const float v0 = float(r) / float(rings), v1 = float(r + 1) / float(rings);
                if (r == 0)
                {
                    mesh.polygons.push_back({ 0, ringCorner(1, s + 1), ringCorner(1, s) });
                    addCorner(0, (u0 + u1) * 0.5f, v0);
                    addCorner(ringCorner(1, s + 1), u1, v1);
                    addCorner(ringCorner(1, s), u0, v1);
                }
                else if (r == rings - 1)
                {
                    mesh.polygons.push_back({ ringCorner(r, s), ringCorner(r, s + 1), top });
                    addCorner(ringCorner(r, s), u0, v0);
                    addCorner(ringCorner(r, s + 1), u1, v0);
                    addCorner(top, (u0 + u1) * 0.5f, v1);
                }
                else
                {
                    mesh.polygons.push_back({ ringCorner(r, s), ringCorner(r, s + 1), ringCorner(r + 1, s + 1), ringCorner(r + 1, s) });
                    addCorner(ringCorner(r, s), u0, v0);
                    addCorner(ringCorner(r, s + 1), u1, v0);
                    addCorner(ringCorner(r + 1, s + 1), u1, v1);
                    addCorner(ringCorner(r + 1, s), u0, v1);
                }
            }
        // Counter-clockwise seen from outside: each polygon's corners (and their normals and UVs) reversed.
        size_t first = 0;
        for (std::vector<int>& polygon : mesh.polygons)
        {
            const size_t n = polygon.size();
            std::reverse(polygon.begin(), polygon.end());
            for (size_t i = 0; i < n / 2; ++i)
            {
                for (int k = 0; k < 3; ++k)
                    std::swap(mesh.normals[(first + i) * 3 + k], mesh.normals[(first + n - 1 - i) * 3 + k]);
                for (int k = 0; k < 2; ++k)
                    std::swap(mesh.uvs[(first + i) * 2 + k], mesh.uvs[(first + n - 1 - i) * 2 + k]);
            }
            first += n;
        }
        return FormatFbx(mesh, "SM_Sphere", kSampleSphereSlot,
            centred ? "for a new project: a 1 m sphere, pivot at its centre." : "for a test scene: a 1 m sphere, pivot at the bottom.");
    }

    std::string PlaneFbx()
    {
        // In centimetres, as the file's units: corners at +-5 m, counter-clockwise seen from above.
        FbxMesh mesh;
        mesh.positions = { -500, 0, 500, 500, 0, 500, 500, 0, -500, -500, 0, -500 };
        mesh.polygons.push_back({ 0, 1, 2, 3 });
        const float uvs[4][2] = { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
        for (int i = 0; i < 4; ++i)
        {
            mesh.normals.insert(mesh.normals.end(), { 0.f, 1.f, 0.f });
            mesh.uvs.insert(mesh.uvs.end(), { uvs[i][0], uvs[i][1] });
        }
        return FormatFbx(mesh, "SM_Plane", kPlaneSlot, "the engine's plane: 10 m square, facing up, pivot at its centre.");
    }

    std::string SampleQuadFbx()
    {
        // Upright, facing +Z (towards the editor's camera, which starts looking along -Z): x from
        // -0.5 to 0.5, y from 0 to 1. One sheet, no back: a window pane for Transparent's Thin.
        FbxMesh mesh;
        mesh.positions = { -50, 0, 0, 50, 0, 0, 50, 100, 0, -50, 100, 0 };
        mesh.polygons.push_back({ 0, 1, 2, 3 });
        const float uvs[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        for (int i = 0; i < 4; ++i)
        {
            mesh.normals.insert(mesh.normals.end(), { 0.f, 0.f, 1.f });
            mesh.uvs.insert(mesh.uvs.end(), { uvs[i][0], uvs[i][1] });
        }
        return FormatFbx(mesh, "SM_Quad", kSampleQuadSlot, "for a test scene: a 1 m square, upright, pivot at the bottom.");
    }

    std::string SampleGrassFbx()
    {
        // A clump of 24 blades (Deform D2's test): each a strip 8 segments tall, tapering from 5 cm
        // wide to a point, 60 to 100 cm tall, turned its own way and scattered within 15 cm of the
        // pivot, which is on the ground at the clump's centre. Enough vertices to bend smoothly.
        FbxMesh mesh;
        uint32_t state = 7u;
        auto random = [&]() {
            state = state * 1664525u + 1013904223u;
            return float(state >> 8) / float(1u << 24);
        };
        const int segments = 8;
        for (int b = 0; b < 24; ++b)
        {
            const float angle = random() * 6.2831853f;
            const float distance = std::sqrt(random()) * 15.f;
            const float baseX = std::cos(angle) * distance, baseZ = std::sin(angle) * distance;
            const float yaw = random() * 6.2831853f;
            const float across[2] = { std::cos(yaw), std::sin(yaw) };
            const float normal[3] = { -across[1], 0.f, across[0] };
            const float height = 60.f + 40.f * random();
            const int first = int(mesh.positions.size() / 3);
            for (int r = 0; r <= segments; ++r)
            {
                const float v = float(r) / float(segments);
                const float half = 2.5f * (1.f - v) + 0.05f;
                for (int side = -1; side <= 1; side += 2)
                    mesh.positions.insert(mesh.positions.end(),
                        { baseX + across[0] * half * float(side), height * v, baseZ + across[1] * half * float(side) });
            }
            for (int r = 0; r < segments; ++r)
            {
                const int a = first + r * 2;
                mesh.polygons.push_back({ a, a + 1, a + 3, a + 2 });
                const float v0 = float(r) / float(segments), v1 = float(r + 1) / float(segments);
                const float uvs[4][2] = { { 0, v0 }, { 1, v0 }, { 1, v1 }, { 0, v1 } };
                for (int i = 0; i < 4; ++i)
                {
                    mesh.normals.insert(mesh.normals.end(), { normal[0], normal[1], normal[2] });
                    mesh.uvs.insert(mesh.uvs.end(), { uvs[i][0], uvs[i][1] });
                }
            }
        }
        return FormatFbx(mesh, "SM_Grass", kSampleGrassSlot, "for a test scene: a clump of grass blades, up to 1 m tall, pivot at the base.");
    }

    std::string SampleWaterTileFbx()
    {
        // Corners shared by their quads (so the importer has one vertex per grid point), in
        // centimetres like the other sample meshes.
        FbxMesh mesh;
        constexpr int kQuads = 80;
        const float size = kSampleWaterTileSize * 100.f;
        for (int z = 0; z <= kQuads; ++z)
            for (int x = 0; x <= kQuads; ++x)
                mesh.positions.insert(mesh.positions.end(),
                    { (float(x) / kQuads - 0.5f) * size, 0.f, (float(z) / kQuads - 0.5f) * size });
        for (int z = 0; z < kQuads; ++z)
            for (int x = 0; x < kQuads; ++x)
            {
                const int a = z * (kQuads + 1) + x;
                // Counter-clockwise seen from above (+Y), as the cube's faces are seen from outside.
                const int corners[4] = { a, a + kQuads + 1, a + kQuads + 2, a + 1 };
                mesh.polygons.push_back({ corners[0], corners[1], corners[2], corners[3] });
                for (const int c : corners)
                {
                    const int cx = c % (kQuads + 1), cz = c / (kQuads + 1);
                    mesh.normals.insert(mesh.normals.end(), { 0.f, 1.f, 0.f });
                    mesh.uvs.insert(mesh.uvs.end(), { float(cx) / kQuads, float(cz) / kQuads });
                }
            }
        return FormatFbx(mesh, "SM_WaterTile", kSampleWaterTileSlot, "for a test scene: a flat 8 m water tile of 80 by 80 quads, pivot at its centre.");
    }
}

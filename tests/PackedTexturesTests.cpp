// RayEngine - textures packed inside mesh files (PackedTextures.h, ImportMake's UnpackTextures): found,
// named, written out once, and wired into the materials that use them.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "ImportMake.h"
#include "assets/MeshImport.h"
#include "assets/PackedTextures.h"

#include <cstring>
#include <fstream>
#include <iterator>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    const fs::path kSource = RAY_SOURCE_DIR;

    // A PNG of 1 x 1, one colour (its checksum isn't looked at by what's tested here), padded to differ.
    std::string Picture(char mark)
    {
        std::string png("\x89PNG\r\n\x1a\n", 8);
        return png + std::string(40, mark);
    }

    std::string ReadAll(const fs::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }

    // A .glb: one triangle, a material "Door" with a base colour and a normal picture inside it. `names`:
    // the pictures' own ("" none).
    std::string Glb(const std::string& colour, const std::string& normal, const std::string& name = {}, size_t claimed = 0)
    {
        const float triangle[] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
        std::string bin(reinterpret_cast<const char*>(triangle), sizeof(triangle));
        const size_t c = bin.size();
        bin += colour;
        const size_t n = bin.size();
        bin += normal;
        while (bin.size() % 4)
            bin += '\0';
        const std::string named = name.empty() ? std::string() : "\"name\": \"" + name + "\", ";
        std::string json = R"({ "asset": { "version": "2.0" }, "scene": 0, "scenes": [ { "nodes": [ 0 ] } ], "nodes": [ { "mesh": 0 } ],
            "meshes": [ { "primitives": [ { "attributes": { "POSITION": 0 }, "material": 0 } ] } ],
            "materials": [ { "name": "Door", "pbrMetallicRoughness": { "baseColorTexture": { "index": 0 } }, "normalTexture": { "index": 1 } } ],
            "textures": [ { "source": 0 }, { "source": 1 } ],
            "images": [ { )" + named + R"("bufferView": 1, "mimeType": "image/png" }, { "bufferView": 2, "mimeType": "image/png" } ],
            "accessors": [ { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0] } ],
            "bufferViews": [ { "buffer": 0, "byteOffset": 0, "byteLength": 36 }, { "buffer": 0, "byteOffset": )" + std::to_string(c) + ", \"byteLength\": "
            + std::to_string(claimed ? claimed : colour.size()) + " }, { \"buffer\": 0, \"byteOffset\": " + std::to_string(n) + ", \"byteLength\": " + std::to_string(normal.size())
            + " } ], \"buffers\": [ { \"byteLength\": " + std::to_string(bin.size()) + " } ] }";
        while (json.size() % 4)
            json += ' ';
        auto word = [](uint32_t v) { return std::string(reinterpret_cast<const char*>(&v), 4); };
        return "glTF" + word(2) + word(uint32_t(28 + json.size() + bin.size())) + word(uint32_t(json.size())) + "JSON" + json + word(uint32_t(bin.size()))
            + std::string("BIN\0", 4) + bin;
    }

    void Write(const fs::path& path, const std::string& bytes)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << bytes;
    }

    const PackMaterial* Material(const PackScan& scan, const std::string& mesh, const std::string& name)
    {
        for (const PackMaterial& m : scan.pack.materials)
            if (m.path == mesh + "|" + name)
                return &m;
        return nullptr;
    }

    std::string Map(const PackMaterial& material, const std::string& map)
    {
        for (const auto& [key, path] : material.textures)
            if (key == map)
                return path;
        return {};
    }
}

TEST_CASE("Packed textures: a name safe to write, its extension what the picture really is")
{
    auto bytes = [](const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); };
    const std::vector<uint8_t> png = bytes(Picture('a')), none = bytes("nothing known");
    CHECK(PackedTextureName("C:\\Users\\them\\Textures\\Door_BaseColor.tga", png) == "Door_BaseColor.png");
    CHECK(PackedTextureName("../../../Windows/evil.png", png) == "evil.png");   // (none of its folders)
    CHECK(PackedTextureName("Metal.001", png) == "Metal.001.png");
    CHECK(PackedTextureName("a:b?.png", png) == "a-b-.png");
    CHECK(PackedTextureName("Skin.tga", none) == "Skin.tga");
    CHECK(PackedTextureName("Skin", none) == "Skin.tga");
    CHECK(PackedTextureName("con.png", png) == "_con.png");
    CHECK(PackedTextureName("..", png) == "Texture.png");
    CHECK(PackedTextureName("Leaf.jpeg", bytes("\xff\xd8\xff\xe0")) == "Leaf.jpeg");
    CHECK(PictureExtension(bytes("RIFF1234WEBPVP8 ")) == ".webp");
    CHECK(PictureExtension({}).empty());
}

TEST_CASE("Packed textures: a .glb's are unpacked once, and its material uses them")
{
    TempFolder f;
    Write(f.Path() / "Pack" / "Door.glb", Glb(Picture('c'), Picture('n')));
    const PackScan scan = ScanPack(f.Path(), "Pack");
    CHECK(scan.unpacked == 2);
    CHECK(scan.problems.empty());
    // (No names of their own: named by the material and map they're for.)
    CHECK(ReadAll(f.Path() / "Pack" / "Door Textures" / "Door_BaseColor.png") == Picture('c'));
    CHECK(ReadAll(f.Path() / "Pack" / "Door Textures" / "Door_Normal.png") == Picture('n'));
    const PackMaterial* door = Material(scan, "Pack/Door.glb", "Door");
    REQUIRE(door);
    CHECK(Map(*door, "BaseColor") == "Pack/Door Textures/Door_BaseColor.png");
    CHECK(Map(*door, "Normal") == "Pack/Door Textures/Door_Normal.png");
    CHECK(door->missing.empty());
    // The material the Assistant suggests from it.
    const ImportGuesses guesses = GuessImport(scan.textures, scan.meshes, scan.pack);
    REQUIRE(guesses.materials.size() == 1);
    bool colour = false;
    for (const SlotGuess& slot : guesses.materials[0].slots)
        colour = colour || (slot.property == "BaseColorMap" && slot.texture == "Pack/Door Textures/Door_BaseColor.png");
    CHECK(colour);

    // Read again (an import taken up again): nothing written twice, still wired.
    const PackScan again = ScanPack(f.Path(), "Pack");
    CHECK(again.unpacked == 0);
    CHECK(again.files.size() == scan.files.size());
    REQUIRE(Material(again, "Pack/Door.glb", "Door"));
    CHECK(Map(*Material(again, "Pack/Door.glb", "Door"), "Normal") == "Pack/Door Textures/Door_Normal.png");
    // And after the layout has moved them.
    fs::create_directories(f.Path() / "Pack" / "Textures");
    fs::rename(f.Path() / "Pack" / "Door Textures" / "Door_Normal.png", f.Path() / "Pack" / "Textures" / "Door_Normal.png");
    const PackScan moved = ScanPack(f.Path(), "Pack");
    CHECK(moved.unpacked == 0);
    CHECK(Map(*Material(moved, "Pack/Door.glb", "Door"), "Normal") == "Pack/Textures/Door_Normal.png");
}

TEST_CASE("Packed textures: two files' pictures of one name stay apart; kinds that can't be read are said")
{
    TempFolder f;
    Write(f.Path() / "Pack" / "A.glb", Glb(Picture('a'), Picture('n'), "Color"));
    Write(f.Path() / "Pack" / "B.glb", Glb(Picture('b'), Picture('n'), "Color"));
    const PackScan scan = ScanPack(f.Path(), "Pack");
    CHECK(scan.unpacked == 3);   // (the normal is the same picture: once)
    REQUIRE(Material(scan, "Pack/A.glb", "Door"));
    REQUIRE(Material(scan, "Pack/B.glb", "Door"));
    CHECK(ReadAll(f.Path() / Map(*Material(scan, "Pack/A.glb", "Door"), "BaseColor")) == Picture('a'));
    CHECK(ReadAll(f.Path() / Map(*Material(scan, "Pack/B.glb", "Door"), "BaseColor")) == Picture('b'));
    CHECK(Map(*Material(scan, "Pack/A.glb", "Door"), "Normal") == Map(*Material(scan, "Pack/B.glb", "Door"), "Normal"));

    TempFolder g;
    Write(g.Path() / "Pack" / "Web.glb", Glb("RIFF1234WEBPVP8 and so on", Picture('n')));
    const PackScan web = ScanPack(g.Path(), "Pack");
    CHECK(web.unpacked == 1);
    REQUIRE_FALSE(web.problems.empty());
    CHECK(web.problems[0].find("can't read") != std::string::npos);

    // A damaged file whose picture runs past its end: left out, nothing read beyond it.
    TempFolder h;
    Write(h.Path() / "Pack" / "Bad.glb", Glb(Picture('c'), Picture('n'), {}, 900000));
    std::vector<EmbeddedTexture> textures;
    std::string error;
    ReadPackedTextures(h.Path() / "Pack" / "Bad.glb", textures, error);
    CHECK(textures.size() <= 1);
}

TEST_CASE("Packed textures: an FBX's, by its own file names; a loose copy in the pack is used instead")
{
    const fs::path source = kSource / "external/ufbx/data/blender_293_embedded_textures_7400_binary.fbx";
    if (!fs::exists(source))
        return;
    std::vector<EmbeddedTexture> textures;
    std::string error;
    REQUIRE(ReadPackedTextures(source, textures, error));
    REQUIRE_FALSE(textures.empty());
    for (const EmbeddedTexture& t : textures)
    {
        CHECK(t.readable);
        CHECK_FALSE(t.links.empty());
        CHECK(PictureExtension(t.bytes) == ".png");
    }
    TempFolder f;
    fs::create_directories(f.Path() / "Pack");
    fs::copy_file(source, f.Path() / "Pack" / "Cube.fbx");
    const PackScan scan = ScanPack(f.Path(), "Pack");
    CHECK(scan.unpacked == textures.size());
    CHECK(scan.problems.empty());
    REQUIRE_FALSE(scan.pack.materials.empty());
    CHECK_FALSE(scan.pack.materials[0].textures.empty());
    CHECK(scan.pack.materials[0].missing.empty());

    // Shipped loose as well: those are used, nothing unpacked.
    TempFolder g;
    fs::create_directories(g.Path() / "Pack" / "Tex");
    fs::copy_file(source, g.Path() / "Pack" / "Cube.fbx");
    for (const EmbeddedTexture& t : textures)
        Write(g.Path() / "Pack" / "Tex" / t.name, std::string(t.bytes.begin(), t.bytes.end()));
    const PackScan loose = ScanPack(g.Path(), "Pack");
    CHECK(loose.unpacked == 0);
    CHECK_FALSE(fs::exists(g.Path() / "Pack" / "Cube Textures"));
    REQUIRE_FALSE(loose.pack.materials.empty());
    CHECK(loose.pack.materials[0].textures[0].second.rfind("Pack/Tex/", 0) == 0);
}

TEST_CASE("Packed textures: a mesh copied in without the Assistant says they're inside, until they're unpacked")
{
    TempFolder f;
    const fs::path file = f.Path() / "Pack" / "Door.glb";
    Write(file, Glb(Picture('c'), Picture('n')));
    MeshData mesh;
    std::string error;
    std::vector<std::string> warnings;
    REQUIRE(ImportMeshFile(file, mesh, error, warnings));
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].find("2 textures are packed inside") != std::string::npos);
    ScanPack(f.Path(), "Pack");
    warnings.clear();
    REQUIRE(ImportMeshFile(file, mesh, error, warnings));
    CHECK(warnings.empty());
}

TEST_CASE("Mesh import: an older FBX material's cut-out map, linked as its transparent colour, is its Opacity")
{
    TempFolder f;
    const fs::path file = f.Path() / "Card.fbx";
    Write(file, R"(; FBX 7.4.0 project file
FBXHeaderExtension:  { FBXVersion: 7400 }
Objects:  {
    Geometry: 100, "Geometry::Card", "Mesh" {
        Vertices: *9 { a: 0,0,0,1,0,0,0,1,0 }
        PolygonVertexIndex: *3 { a: 0,1,-3 }
        LayerElementMaterial: 0 { Version: 101
            Name: ""
            MappingInformationType: "AllSame"
            ReferenceInformationType: "IndexToDirect"
            Materials: *1 { a: 0 } }
    }
    Model: 200, "Model::Card", "Mesh" { Version: 232 }
    Material: 300, "Material::Hair", "" { Version: 102
        ShadingModel: "phong" }
    Texture: 400, "Texture::Colour", "" { RelativeFilename: "Hair_Diffuse.png" }
    Texture: 500, "Texture::Cut", "" { RelativeFilename: "Hair_Opacity.png" }
}
Connections:  {
    C: "OO",200,0
    C: "OO",100,200
    C: "OO",300,200
    C: "OP",400,300, "DiffuseColor"
    C: "OP",500,300, "TransparentColor"
}
)");
    MeshData mesh;
    std::string error;
    std::vector<std::string> warnings;
    const bool imported = ImportMeshFile(file, mesh, error, warnings);
    INFO(error);
    REQUIRE(imported);
    CHECK(warnings.empty());   // (linked, not packed inside: nothing to say)
    REQUIRE(mesh.slots.size() == 1);
    using Links = std::vector<std::pair<std::string, std::string>>;
    CHECK(Links(mesh.slots[0].textures.begin(), mesh.slots[0].textures.end()) == Links{ { "BaseColor", "Hair_Diffuse.png" }, { "Opacity", "Hair_Opacity.png" } });
}

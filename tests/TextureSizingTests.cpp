// RayEngine - how big a pack's textures need to be (TextureSizing.h), and making them so (ImportMake.h:
// a Max Size at Finish, or the files resized).

#include <doctest/doctest.h>
#include "ImportMake.h"
#include "assets/TextureCompress.h"
#include "assets/TextureSizing.h"
#include "project/AssetMeta.h"

#include <filesystem>
#include <map>

using namespace ray;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    // A width x height TGA of 24-bit colour (no alpha), one colour.
    std::string Tga(int width, int height, uint8_t r, uint8_t g, uint8_t b)
    {
        std::string tga(18, '\0');
        tga[2] = 2;
        tga[12] = char(width & 0xff), tga[13] = char(width >> 8);
        tga[14] = char(height & 0xff), tga[15] = char(height >> 8);
        tga[16] = 24;
        tga[17] = 0x20;   // (rows from the top)
        for (int i = 0; i < width * height; ++i)
            tga += std::string{ char(b), char(g), char(r) };
        return tga;
    }

    struct Folder
    {
        fs::path root, bin;
        Folder()
        {
            root = fs::temp_directory_path() / ("rayengine-sizing-" + Guid::Generate().ToString());
            bin = root.parent_path() / (root.filename().string() + "-bin");
            fs::create_directories(root);
            fs::create_directories(bin);
        }
        ~Folder()
        {
            std::error_code ec;
            fs::remove_all(root, ec);
            fs::remove_all(bin, ec);
        }
        RecycleCallback Recycle()
        {
            return [this](const std::vector<fs::path>& files) {
                std::error_code ec;
                for (const fs::path& file : files)
                    fs::rename(file, bin / file.filename(), ec);
                return true;
            };
        }
    };
}

TEST_CASE("Texture sizing: texel density, and the size a target asks for")
{
    // A 1024 texture once over a 2 x 2 m surface: 512 px/m.
    CHECK(TexelDensity(1024, 1024, { 4.0, 1.0 }) == doctest::Approx(512.0));
    CHECK(TexelDensity(1024, 1024, { 4.0, 4.0 }) == doctest::Approx(1024.0));   // tiled twice each way
    CHECK(TexelDensity(1024, 1024, { 0.0, 1.0 }) == 0.0);                       // unknown
    // 4096 at 2048 px/m, 1024 wanted: 2048 is enough.
    CHECK(SuggestedTextureSize(4096, 2048.0, 1024.0) == 2048);
    CHECK(SuggestedTextureSize(4096, 512.0, 1024.0) == 4096);      // already short of it: as it is
    CHECK(SuggestedTextureSize(4096, 0.0, 1024.0) == 4096);        // unknown: as it is
    CHECK(SuggestedTextureSize(4096, 100000.0, 1024.0) == 256);    // never below 256
    CHECK(SuggestedTextureSize(128, 100000.0, 1024.0) == 128);     // (nor grown)

    // A mesh's surfaces by slot: a 2 x 2 m quad, its UVs once over the texture.
    MeshData quad;
    quad.positions = { float3(0.f), float3(2.f, 0.f, 0.f), float3(2.f, 0.f, 2.f), float3(0.f, 0.f, 2.f) };
    quad.uvs = { float2(0.f), float2(1.f, 0.f), float2(1.f, 1.f), float2(0.f, 1.f) };
    quad.indices = { 0, 1, 2, 0, 2, 3 };
    quad.slots.push_back({ "Body" });
    quad.parts.push_back({ 0, 6, 0 });
    const MeshFacts facts = MeasureMesh("M/Crate.fbx", quad);
    REQUIRE(facts.surfaces.size() == 1);
    CHECK(facts.surfaces[0].worldArea == doctest::Approx(4.0));
    CHECK(facts.surfaces[0].uvArea == doctest::Approx(1.0));
}

TEST_CASE("Texture sizing: a pack's textures measured on the meshes their materials are on; the most stretched decides")
{
    std::vector<TextureInput> textures(2);
    textures[0].path = "T/Wood.png", textures[0].width = 4096, textures[0].height = 4096;
    textures[1].path = "T/Loose.png", textures[1].width = 2048, textures[1].height = 2048;
    MaterialGuess wood;
    wood.key = "Wood";
    wood.slots.push_back({ "BaseColorMap", "T/Wood.png" });
    MaterialGuess loose;
    loose.key = "Loose";
    loose.slots.push_back({ "BaseColorMap", "T/Loose.png" });
    MeshFacts crate;
    crate.path = "M/Crate.fbx";
    crate.slots = { "Body" };
    crate.surfaces = { { 4.0, 1.0 } };   // 4096 over 2 m: 2048 px/m
    PrefabGuess prefab;
    prefab.mesh = crate.path;
    prefab.materials.push_back({ "Body", "Wood" });

    std::vector<TextureSizing> sizes = PlanTextureSizes(textures, { wood, loose }, { prefab }, { crate }, 1024.0);
    REQUIRE(sizes.size() == 2);
    CHECK(sizes[0].path == "T/Wood.png");   // biggest first
    CHECK(sizes[0].density == doctest::Approx(2048.0));
    CHECK(sizes[0].mesh == "M/Crate.fbx");
    CHECK(sizes[0].suggested == 2048);
    CHECK(sizes[1].density == 0.0);          // on no mesh: no suggestion
    CHECK(sizes[1].suggested == 2048);

    // The same texture stretched over a bigger mesh too: that one decides (shrinking would blur it most).
    MeshFacts floor;
    floor.path = "M/Floor.fbx";
    floor.slots = { "Body" };
    floor.surfaces = { { 16.0, 1.0 } };   // 4096 over 4 m: 1024 px/m
    PrefabGuess second;
    second.mesh = floor.path;
    second.materials.push_back({ "Body", "Wood" });
    sizes = PlanTextureSizes(textures, { wood, loose }, { prefab, second }, { crate, floor }, 1024.0);
    CHECK(sizes[0].density == doctest::Approx(1024.0));
    CHECK(sizes[0].mesh == "M/Floor.fbx");
    CHECK(sizes[0].suggested == 4096);
}

TEST_CASE("Texture sizing: files made smaller, the full-size ones to the Recycle Bin together, sidecars kept")
{
    Folder folder;
    const fs::path big = folder.root / "T_Big.tga", small = folder.root / "T_Small.tga";
    WriteTextFile(big, Tga(64, 32, 200, 100, 50));
    WriteTextFile(small, Tga(8, 8, 1, 2, 3));
    std::string error;
    const Guid guid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(big), guid, error));
    size_t calls = 0;
    const RecycleCallback recycle = folder.Recycle();
    const std::vector<std::string> problems = ResizeTextureFiles({ { big, 16 }, { small, 16 } }, [&](const std::vector<fs::path>& files) {
        ++calls;
        return recycle(files);
    });
    CHECK(problems.empty());
    CHECK(calls == 1);
    std::string text;
    REQUIRE(ReadTextFile(big, text));
    const std::vector<uint8_t> bytes(text.begin(), text.end());
    int w = 0, h = 0;
    REQUIRE(ReadTextureSize(bytes, w, h));
    CHECK(w == 16);
    CHECK(h == 8);                                   // its shape kept
    CHECK(TextureChannelCount(bytes) == 3);          // its channels kept
    TextureImage image;
    REQUIRE(DecodeTextureImage(bytes, image, error));
    CHECK(int(image.rgba[0]) == 200);                // the colour unchanged
    CHECK(fs::exists(folder.bin / "T_Big.tga"));     // the full-size one in the Recycle Bin
    Guid kept;
    REQUIRE(ReadMetaGuid(MetaPathFor(big), kept, error) == MetaReadResult::Ok);
    CHECK(kept == guid);                             // the same asset
    CHECK_FALSE(fs::exists(folder.bin / "T_Small.tga"));   // already small: untouched
    CHECK_FALSE(fs::exists(folder.root / "T_Big.tga.resizing~"));
}

TEST_CASE("Texture sizing: Finish limits a texture's size in its sidecar, the file kept")
{
    Folder folder;
    const std::string pack = "Packages/Kit";
    const fs::path texture = folder.root / pack / "T_Big.tga";
    fs::create_directories(texture.parent_path());
    WriteTextFile(texture, Tga(64, 64, 9, 9, 9));
    std::string error;
    REQUIRE(WriteMetaGuid(MetaPathFor(texture), Guid::Generate(), error));
    ImportPlan plan;
    plan.pack = pack;
    plan.files = { pack + "/T_Big.tga" };
    plan.layout = false;
    plan.textureSizes = { { pack + "/T_Big.tga", 32 } };
    const ImportResult result = FinishImport(folder.root, plan, folder.Recycle());
    CHECK(result.problems.empty());
    TextureImportSettings settings;
    REQUIRE(ReadMetaTextureImport(MetaPathFor(texture), settings, error));
    CHECK(settings.maxSize == 32);
    std::string text;
    REQUIRE(ReadTextFile(texture, text));
    int w = 0, h = 0;
    REQUIRE(ReadTextureSize(std::vector<uint8_t>(text.begin(), text.end()), w, h));
    CHECK(w == 64);   // the file as it was
}

TEST_CASE("Convert to PNG: TGA rewritten losslessly, its sidecar and GUID with it, the original to the Recycle Bin")
{
    Folder folder;
    const fs::path tga = folder.root / "T_Rock.tga", png = folder.root / "T_Moss.png";
    WriteTextFile(tga, Tga(16, 8, 10, 20, 30));
    WriteTextFile(png, "already a png");
    std::string error;
    const Guid guid = Guid::Generate();
    REQUIRE(WriteMetaGuid(MetaPathFor(tga), guid, error));
    std::map<fs::path, fs::path> converted;
    const std::vector<std::string> problems = ConvertTexturesToPng({ tga, png }, folder.Recycle(), &converted);
    CHECK(problems.empty());
    const fs::path made = folder.root / "T_Rock.png";
    REQUIRE(converted.count(tga));
    CHECK(converted[tga] == made);
    CHECK(converted.size() == 1);                          // the PNG left as it was
    CHECK_FALSE(fs::exists(tga));
    CHECK(fs::exists(folder.bin / "T_Rock.tga"));
    Guid kept;
    REQUIRE(ReadMetaGuid(MetaPathFor(made), kept, error) == MetaReadResult::Ok);
    CHECK(kept == guid);                                   // the same asset
    CHECK_FALSE(fs::exists(MetaPathFor(tga)));
    std::string text;
    REQUIRE(ReadTextFile(made, text));
    const std::vector<uint8_t> bytes(text.begin(), text.end());
    TextureImage image;
    REQUIRE(DecodeTextureImage(bytes, image, error));
    CHECK(image.width == 16);
    CHECK(int(image.rgba[0]) == 10);                       // the same pixels
    CHECK(int(image.rgba[2]) == 30);
    CHECK(TextureChannelCount(bytes) == 3);
}

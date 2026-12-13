// RayEngine - tests: texture packing B (assets/TexturePack.h): which of a material's single-value maps
// go into one texture and where, the packed picture, and its compressed file.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TerrainContent.h"
#include "TestFiles.h"
#include "assets/ShaderHeader.h"
#include "assets/MaterialAsset.h"
#include "assets/TexturePack.h"
#include "project/AssetMeta.h"
#include "TerrainContent.h"
#include "scene/ValueComponents.h"

#include <array>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    ShaderHeader StandardLike()
    {
        ShaderHeader header;
        std::vector<std::string> errors;
        REQUIRE(ParseShaderHeader("// [Shader] name \"S\" model Standard\n"
                                  "// [Property] texture BaseColorMap \"Base Color Map\" srgb white\n"
                                  "// [Property] texture RoughnessMap \"Roughness Map\" white channel\n"
                                  "// [Property] texture MetallicMap \"Metallic Map\" white channel\n"
                                  "// [Property] texture HeightMap \"Height Map\" white channel\n", header, errors));
        return header;
    }

    struct Textures
    {
        std::map<Guid, AssetRecord> records;
        Guid Add(const std::string& path, uint64_t hash)
        {
            AssetRecord record;
            record.guid = Guid::Generate();
            record.path = path;
            record.type = AssetType::Texture;
            record.contentHash = hash;
            records[record.guid] = record;
            return record.guid;
        }
        std::function<const AssetRecord*(const Guid&)> Find() const
        {
            return [this](const Guid& guid) {
                const auto found = records.find(guid);
                return found == records.end() ? nullptr : &found->second;
            };
        }
    };
}

TEST_CASE("Texture packing: a material's single-value maps are packed, even from one texture; height in alpha")
{
    const ShaderHeader header = StandardLike();
    Textures textures;
    const Guid orm = textures.Add("Rock_ORM.png", 11), height = textures.Add("Rock_Height.png", 12), color = textures.Add("Rock.png", 13);
    MaterialValues values;
    values["BaseColorMap"] = MaterialValue::MakeTexture(color);   // (not a single-value map: never packed)
    values["RoughnessMap"] = MaterialValue::MakeTexture(orm, 1);
    values["MetallicMap"] = MaterialValue::MakeTexture(orm, 2);
    // One texture (an ORM in both slots): packed too (its occlusion dropped; a uniform metallic too,
    // then roughness alone, at half the memory); the material's Metallic takes a uniform metallic.
    TexturePack pack;
    REQUIRE(PlanTexturePack(header, values, textures.Find(), pack));
    CHECK(pack.sources.size() == 2);
    CHECK(pack.metallicMustBeZero);   // (this header has no Metallic number)
    // With a height map from another texture: packed, roughness red, metallic green, height alpha.
    values["HeightMap"] = MaterialValue::MakeTexture(height, 0, false);
    REQUIRE(PlanTexturePack(header, values, textures.Find(), pack));
    REQUIRE(pack.sources.size() == 3);
    std::map<std::string, TexturePackSource> by;
    for (const TexturePackSource& source : pack.sources)
        by[source.property] = source;
    CHECK(by["RoughnessMap"].into == 0);
    CHECK(by["RoughnessMap"].channel == 1);
    CHECK(by["MetallicMap"].into == 1);
    CHECK(by["MetallicMap"].channel == 2);
    CHECK(by["HeightMap"].into == 3);
    CHECK(pack.FileName().rfind("packed-", 0) == 0);
    // The name follows what decides the picture: an edited source, or another channel, is a new file.
    const std::string name = pack.FileName();
    textures.records[height].contentHash = 99;
    TexturePack edited;
    REQUIRE(PlanTexturePack(header, values, textures.Find(), edited));
    CHECK(edited.FileName() != name);
    values["RoughnessMap"].invert = true;
    TexturePack inverted;
    REQUIRE(PlanTexturePack(header, values, textures.Find(), inverted));
    CHECK(inverted.FileName() != edited.FileName());
    // A texture the compressor can't read (an HDR picture) stays a source; nothing left, no pack.
    textures.records[height].path = "Rock_Height.exr";
    values.erase("MetallicMap");
    values.erase("RoughnessMap");
    CHECK_FALSE(PlanTexturePack(header, values, textures.Find(), pack));
    // Import settings are part of the name: the picture is made from them.
    values["RoughnessMap"] = MaterialValue::MakeTexture(orm, 1);
    REQUIRE(PlanTexturePack(header, values, textures.Find(), pack));
    const std::string plain = pack.FileName();
    textures.records[orm].textureImport.maxSize = 1024;
    REQUIRE(PlanTexturePack(header, values, textures.Find(), pack));
    CHECK(pack.FileName() != plain);
    CHECK(pack.sources[0].import.maxSize == 1024);
}

TEST_CASE("Texture packing: the packed picture holds each map's channel, inverted where asked, at the largest size")
{
    TextureImage a, b;
    a.width = 2;
    a.height = 2;
    a.rgba = { 10, 20, 30, 40, 11, 21, 31, 41, 12, 22, 32, 42, 13, 23, 33, 43 };
    b.width = 1;
    b.height = 1;
    b.rgba = { 200, 0, 0, 255 };
    const TextureImage packed = PackTextureImages({ { &a, 1, false, 0 }, { &a, 2, true, 1 }, { &b, 0, false, 3 } });
    REQUIRE(packed.width == 2);
    REQUIRE(packed.height == 2);
    for (int i = 0; i < 4; ++i)
    {
        CHECK(packed.rgba[size_t(i) * 4 + 0] == a.rgba[size_t(i) * 4 + 1]);            // a's green in red
        CHECK(packed.rgba[size_t(i) * 4 + 1] == 255 - a.rgba[size_t(i) * 4 + 2]);      // a's blue, inverted, in green
        CHECK(packed.rgba[size_t(i) * 4 + 2] == 255);                                  // nothing: white
        CHECK(packed.rgba[size_t(i) * 4 + 3] == 200);                                  // b's red, stretched, in alpha
    }
}

TEST_CASE("Texture packing: the packed file is a BC7 texture with its mips, made from the sources")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    fs::create_directories(assets);
    std::vector<uint8_t> orm(64 * 64 * 3), height(32 * 32);
    for (size_t i = 0; i < orm.size(); ++i)
        orm[i] = uint8_t(i * 7);
    for (size_t i = 0; i < height.size(); ++i)
        height[i] = uint8_t(i);
    REQUIRE(WritePng(assets / "Rock_ORM.png", 64, 64, 3, orm));
    REQUIRE(WritePng(assets / "Rock_Height.png", 32, 32, 1, height));
    TexturePack pack;
    pack.sources = { { "RoughnessMap", "Rock_ORM.png", {}, Guid::Generate(), 1, 1, false, 0 },
                     { "HeightMap", "Rock_Height.png", {}, Guid::Generate(), 2, 0, false, 3 } };
    const fs::path file = folder / "Cache" / "Textures" / pack.FileName();
    std::string error;
    REQUIRE_MESSAGE(PackTextureFile(pack, assets, file, error, 1), error);
    std::ifstream in(file, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    DdsInfo info;
    REQUIRE(ReadDdsInfo(bytes, info));
    CHECK(info.bc7);
    CHECK_FALSE(info.srgb);
    CHECK(info.width == 64);
    CHECK(info.height == 64);
    CHECK(info.mips == 7);
    // A missing source is named.
    pack.sources[1].path = "Missing.png";
    CHECK_FALSE(PackTextureFile(pack, assets, folder / "other.dds", error, 1));
    CHECK(error.find("Missing.png") != std::string::npos);
}

TEST_CASE("Texture packing: a terrain packs each layer's maps, as its saved fields say")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"T\" model Standard terrain\n", header, errors));
    for (const char* field : { "RoughnessMap", "MetallicMap", "HeightMap" })
        CHECK_MESSAGE(header.Find(TerrainLayerProperty(0, field))->channel, field);
    CHECK_FALSE(header.Find(TerrainLayerProperty(0, "ColorMap"))->channel);

    Textures textures;
    const Guid orm = textures.Add("Ground_ORM.png", 21), height = textures.Add("Ground_Height.png", 22), rock = textures.Add("Rock_Rough.png", 23);
    // Layer 0: an ORM and a height map; layer 1: a roughness map alone (packed too: BC4).
    Json::Value layers(Json::arrayValue);
    Json::Value ground(Json::objectValue);
    ground["roughness"] = orm.ToString();
    ground["roughnessChannel"] = "Green";
    ground["metallic"] = orm.ToString();
    ground["metallicChannel"] = "Blue";
    ground["height"] = height.ToString();
    ground["heightInvert"] = true;
    layers.append(ground);
    Json::Value stone(Json::objectValue);
    stone["roughness"] = rock.ToString();
    layers.append(stone);
    MaterialValues values;
    std::string error;
    REQUIRE(ReadMaterialValues(TerrainLayerSettings(layers, 100.f, 100.f, nullptr), values, error));
    CHECK(values[TerrainLayerProperty(0, "RoughnessMap")].channel == 1);
    CHECK(values[TerrainLayerProperty(0, "HeightMap")].invert);
    const std::vector<TexturePack> packs = PlanTexturePacks(header, values, textures.Find());
    REQUIRE(packs.size() == 2);
    CHECK(packs[0].metallicMustBeZero);   // (a terrain layer's metallic is 0 without a map)
    // The same pack from the layer's saved fields (a game build's): the same file.
    TexturePack fromLayer;
    REQUIRE(PlanTerrainLayerPack(ground, textures.Find(), fromLayer));
    CHECK(fromLayer.FileName() == packs[0].FileName());
    for (const TexturePackSource& source : packs[0].sources)
        CHECK((source.into == 3) == (source.property == TerrainLayerProperty(0, "HeightMap")));
    TexturePack alone;
    REQUIRE(PlanTerrainLayerPack(stone, textures.Find(), alone));
    CHECK(alone.FileName() == packs[1].FileName());
    TexturePack none;
    CHECK_FALSE(PlanTerrainLayerPack(Json::Value(Json::objectValue), textures.Find(), none));
}

TEST_CASE("Texture packing: a terrain layer's Channel shows once its map is set; an ORM fills both maps")
{
    const ValueField* layersField = FindValueField(*FindValueType("Terrain"), "layers");
    REQUIRE(layersField);
    const ValueField* roughness = nullptr;
    const ValueField* channel = nullptr;
    for (const ValueField& field : *layersField->entries)
    {
        if (std::string(field.name) == "roughness")
            roughness = &field;
        if (std::string(field.name) == "roughnessChannel")
            channel = &field;
        CHECK(std::string(field.name) != "orm");
    }
    REQUIRE(roughness);
    REQUIRE(channel);
    Json::Value entry = NewListEntry(*layersField);
    CHECK_FALSE(EntryFieldShown(*layersField, *channel, entry));
    entry["roughness"] = "0123456789abcdef0123456789abcdef";
    CHECK(EntryFieldShown(*layersField, *channel, entry));
    // An ORM put in Roughness Map: Metallic Map filled too, green and blue.
    REQUIRE(roughness->textureChanged);
    roughness->textureChanged(entry, "roughness", "", "Textures/Ground_ORM.png");
    CHECK(entry["roughnessChannel"].asString() == "Green");
    CHECK(entry["metallic"].asString() == entry["roughness"].asString());
    CHECK(entry["metallicChannel"].asString() == "Blue");
    // A Mask Map: roughness from alpha, inverted.
    roughness->textureChanged(entry, "roughness", entry["roughness"].asString(), "Textures/Ground_MaskMap.png");
    CHECK(entry["roughnessChannel"].asString() == "Alpha");
    CHECK(entry["roughnessInvert"].asBool());
    CHECK(entry["metallicChannel"].asString() == "Red");
}

TEST_CASE("Texture packing: a packed texture is described by what its sources share and what's in it")
{
    TexturePack pack;
    pack.sources = { { "RoughnessMap", "Packages/Boulder/T_boulder_03_ORM.png", {}, Guid::Generate(), 1, 1, false, 0 },
                     { "MetallicMap", "Packages/Boulder/T_boulder_03_ORM.png", {}, Guid::Generate(), 1, 2, false, 1 },
                     { "HeightMap", "Packages/Boulder/T_boulder_03_Height.png", {}, Guid::Generate(), 2, 0, false, 3 } };
    CHECK(pack.Description() == "Packages/Boulder/T_boulder_03 (packed: Roughness, Metallic, Height)");
    // Names with nothing in common but their folder: the folder.
    pack.sources[2].path = "Packages/Boulder/Displacement.png";
    CHECK(pack.Description() == "Packages/Boulder (packed: Roughness, Metallic, Height)");
    // Nothing in common: the first source's name. A terrain layer's slots read the same.
    pack.sources = { { "Layer2RoughnessMap", "Rough.png", {}, Guid::Generate(), 1, 0, false, 0 },
                     { "Layer2HeightMap", "Other/Height.png", {}, Guid::Generate(), 2, 0, false, 3 } };
    CHECK(pack.Description() == "Rough (packed: Roughness, Height)");
}

namespace
{
    // A small picture whose red, green, blue and alpha follow `pixel(x, y)`.
    TextureImage Picture(int size, const std::function<std::array<uint8_t, 4>(int, int)>& pixel)
    {
        TextureImage image;
        image.width = image.height = size;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                for (uint8_t v : pixel(x, y))
                    image.rgba.push_back(v);
        return image;
    }

    void WriteTga(const fs::path& file, const TextureImage& image)
    {
        // (Uncompressed 32-bit TGA, rows from the top.)
        std::vector<uint8_t> bytes(18, 0);
        bytes[2] = 2;
        bytes[12] = uint8_t(image.width & 255);
        bytes[13] = uint8_t(image.width >> 8);
        bytes[14] = uint8_t(image.height & 255);
        bytes[15] = uint8_t(image.height >> 8);
        bytes[16] = 32;
        bytes[17] = 0x28;
        for (size_t p = 0; p < image.rgba.size(); p += 4)
            for (int c : { 2, 1, 0, 3 })
                bytes.push_back(image.rgba[p + size_t(c)]);
        fs::create_directories(file.parent_path());
        std::ofstream out(file, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    }

    TexturePackLayout ReadLayout(const fs::path& packedFile)
    {
        std::ifstream in(TexturePackLayoutPath(packedFile));
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        TexturePackLayout layout;
        REQUIRE(ParseTexturePackLayout(text, layout));
        return layout;
    }
}

TEST_CASE("Texture packing: an ORM with a black metallic packs its roughness alone, in BC4 at half the memory")
{
    TempFolder folder;
    const fs::path assets = folder / "Assets";
    // An ORM: occlusion and roughness vary, metallic black everywhere.
    WriteTga(assets / "Rock_ORM.tga", Picture(16, [](int x, int y) { return std::array<uint8_t, 4>{ uint8_t(x * 9), uint8_t(y * 15), 0, 255 }; }));
    TexturePack pack;
    pack.sources = { { "RoughnessMap", "Rock_ORM.tga", {}, Guid::Generate(), 1, 1, false, 0 },
                     { "MetallicMap", "Rock_ORM.tga", {}, pack.sources.empty() ? Guid() : Guid(), 1, 2, false, 1 } };
    pack.sources[1].guid = pack.sources[0].guid;
    std::string error;
    const fs::path file = folder / "Cache" / "Textures" / pack.FileName();
    REQUIRE_MESSAGE(PackTextureFile(pack, assets, file, error, 1), error);
    std::ifstream in(file, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    DdsInfo info;
    REQUIRE(ReadDdsInfo(bytes, info));
    CHECK(info.bc4);
    CHECK_FALSE(info.bc7);
    CHECK(info.width == 16);
    // (BC4: 8 bytes a 4 x 4 block: 16 + 4 + 1 + 1 + 1 blocks over its five mips.)
    CHECK(bytes.size() == info.dataOffset + (16 + 4 + 1 + 1 + 1) * 8);
    const TexturePackLayout layout = ReadLayout(file);
    CHECK(layout.oneChannel);
    REQUIRE(layout.channels.size() == 2);
    CHECK(layout.channels[0] == 0);    // roughness in red
    CHECK(layout.channels[1] == -1);   // metallic dropped
    CHECK(layout.metallic == doctest::Approx(0.f));
    // Texture Quality drops BC4's mips too.
    std::vector<uint8_t> smaller = bytes;
    REQUIRE(DropDdsMips(smaller, 1));
    CHECK(smaller.size() == info.dataOffset + (4 + 1 + 1 + 1) * 8);

    // A metallic that varies stays (BC7, roughness red and metallic green).
    WriteTga(assets / "Rock_ORM.tga", Picture(16, [](int x, int y) { return std::array<uint8_t, 4>{ 255, uint8_t(y * 15), uint8_t(x * 16), 255 }; }));
    pack.sources[0].contentHash = pack.sources[1].contentHash = 2;
    const fs::path varied = folder / "Cache" / "Textures" / pack.FileName();
    REQUIRE_MESSAGE(PackTextureFile(pack, assets, varied, error, 1), error);
    const TexturePackLayout both = ReadLayout(varied);
    CHECK_FALSE(both.oneChannel);
    CHECK(both.channels[0] == 0);
    CHECK(both.channels[1] == 1);
    CHECK(both.metallic < 0.f);

    // A uniform metallic that isn't 0 (all grey): dropped as its value where the material has a Metallic
    // number; kept where it can't (a terrain layer: none without its map).
    WriteTga(assets / "Rock_ORM.tga", Picture(16, [](int x, int y) { return std::array<uint8_t, 4>{ 255, uint8_t(x * 15 + y), 128, 255 }; }));
    pack.sources[0].contentHash = pack.sources[1].contentHash = 3;
    const fs::path grey = folder / "Cache" / "Textures" / pack.FileName();
    REQUIRE_MESSAGE(PackTextureFile(pack, assets, grey, error, 1), error);
    CHECK(ReadLayout(grey).metallic == doctest::Approx(128.f / 255.f));
    pack.metallicMustBeZero = true;
    const fs::path layerFile = folder / "Cache" / "Textures" / pack.FileName();
    REQUIRE_MESSAGE(PackTextureFile(pack, assets, layerFile, error, 1), error);
    CHECK(ReadLayout(layerFile).channels[1] == 1);
}

TEST_CASE("Texture import settings: kept in the sidecar, named into the copies, applied to the picture")
{
    TempFolder folder;
    const fs::path meta = folder / "Rock_N.png.meta";
    WriteFile(meta, "{ \"guid\": \"0123456789abcdef0123456789abcdef\" }");
    TextureImportSettings settings;
    std::string error;
    REQUIRE(ReadMetaTextureImport(meta, settings, error));
    CHECK(settings.IsDefault());
    settings.flipGreen = true;
    settings.maxSize = 2048;
    bool changed = false;
    REQUIRE(WriteMetaTextureImport(meta, settings, changed, error));
    CHECK(changed);
    TextureImportSettings back;
    REQUIRE(ReadMetaTextureImport(meta, back, error));
    CHECK(back == settings);
    Guid guid;
    REQUIRE(ReadMetaGuid(meta, guid, error) == MetaReadResult::Ok);   // (its GUID kept)
    // The defaults keep a texture's copies' names; any setting changes them.
    CHECK(TextureCacheHash(1234, TextureImportSettings()) == 1234);
    CHECK(TextureCacheHash(1234, settings) != 1234);
    TextureImportSettings flipOnly;
    flipOnly.flipGreen = true;
    CHECK(TextureCacheHash(1234, flipOnly) != TextureCacheHash(1234, settings));
    // Back to the defaults: "import" left out of the sidecar.
    REQUIRE(WriteMetaTextureImport(meta, TextureImportSettings(), changed, error));
    std::ifstream in(meta);
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    CHECK(text.find("import") == std::string::npos);

    // Applied: green flipped, then halved until the longer side fits.
    TextureImage image = Picture(64, [](int, int) { return std::array<uint8_t, 4>{ 10, 200, 30, 255 }; });
    ApplyTextureImport(image, settings, TextureUse::Normal);
    CHECK(image.width == 64);   // (under 2048: as it is)
    CHECK(image.rgba[1] == 55);
    TextureImportSettings small;
    small.maxSize = 16;
    ApplyTextureImport(image, small, TextureUse::Data);
    CHECK(image.width == 16);
    CHECK(image.height == 16);
    CHECK(image.rgba[1] == 55);

    // A game's asset table carries them (its copies are named by them).
    AssetRecord record;
    record.guid = Guid::Generate();
    record.path = "Rock_N.png";
    record.contentHash = 77;
    record.textureImport = settings;
    std::vector<AssetRecord> parsed;
    REQUIRE(ParseAssetTable(FormatAssetTable({ record }), parsed, error));
    REQUIRE(parsed.size() == 1);
    CHECK(parsed[0].textureImport == settings);
    CHECK(parsed[0].TextureHash() == record.TextureHash());
}

TEST_CASE("Texture packing: an edit in place keeps a number its map took over (a packed uniform metallic's)")
{
    const ShaderHeader header = StandardLike();
    ShaderHeader withNumber;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"S\" model Standard\n"
                              "// [Property] texture MetallicMap \"Metallic Map\" white channel\n"
                              "// [Property] float Metallic = 0 range(0, 1) \"Metallic\" ignoredWith(MetallicMap)\n"
                              "// [Property] float Roughness = 0.5 range(0, 1) \"Roughness\"\n", withNumber, errors));
    MaterialValues values;
    values["MetallicMap"] = MaterialValue::MakeTexture(Guid::Generate());
    values["Metallic"] = MaterialValue::MakeFloat(0.f);
    values["Roughness"] = MaterialValue::MakeFloat(0.5f);
    // As drawn: the map dropped (uniform), its value in Metallic.
    MaterialValues drawn = values;
    drawn["MetallicMap"] = MaterialValue::MakeTexture(Guid());
    drawn["Metallic"] = MaterialValue::MakeFloat(0.8f);
    SurfaceBlock block = FillSurfaceBlock(0, withNumber, drawn, {});
    std::vector<uint32_t> words;
    REQUIRE(PropertyWords(withNumber, words));
    // Roughness moved: done in place, the 0.8 kept.
    MaterialValues next = values;
    next["Roughness"] = MaterialValue::MakeFloat(0.2f);
    REQUIRE(UpdateBlockInPlace(0, withNumber, values, next, block));
    float metallic, roughness;
    std::memcpy(&metallic, &block[words[1]], 4);
    std::memcpy(&roughness, &block[words[2]], 4);
    CHECK(metallic == doctest::Approx(0.8f));
    CHECK(roughness == doctest::Approx(0.2f));
    (void)header;
}

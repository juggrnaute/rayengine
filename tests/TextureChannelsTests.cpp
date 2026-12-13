// RayEngine - tests: single-value maps' channels (texture packing A, 2026-11-18): a material slot
// reading one channel of a texture, written in its file, carried in its block, and picked from a
// texture's name (an ORM, a Mask Map).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "assets/MaterialAsset.h"
#include "assets/SurfaceShaders.h"
#include "assets/TextureChannels.h"

#include <cstring>
#include <json/json.h>

using namespace ray;
using namespace ray::test;

TEST_CASE("Texture channels: a texture's name says which channel each slot reads")
{
    // An ORM (or ARM) in either slot fills both: roughness green, metallic blue.
    for (const char* name : { "Rock_ORM.png", "Textures/rock-orm.tga", "Crate_ARM.png", "BrickOcclusionRoughnessMetallic.png" })
    {
        const std::vector<ChannelPick> picks = ChannelPicksForTexture(name, kRoughnessMapProperty);
        REQUIRE_MESSAGE(picks.size() == 2, name);
        CHECK(picks[0].property == kRoughnessMapProperty);
        CHECK(picks[0].channel == 1);
        CHECK_FALSE(picks[0].invert);
        CHECK(picks[1].property == kMetallicMapProperty);
        CHECK(picks[1].channel == 2);
    }
    // Put in the Metallic Map: that slot first.
    const std::vector<ChannelPick> fromMetallic = ChannelPicksForTexture("Rock_ORM.png", kMetallicMapProperty);
    REQUIRE(fromMetallic.size() == 2);
    CHECK(fromMetallic[0].property == kMetallicMapProperty);
    CHECK(fromMetallic[0].channel == 2);
    // A Mask Map: metallic red, smoothness in alpha read inverted as roughness.
    for (const char* name : { "Rock_MaskMap.png", "rock_mask_map.tga" })
    {
        const std::vector<ChannelPick> picks = ChannelPicksForTexture(name, kRoughnessMapProperty);
        REQUIRE_MESSAGE(picks.size() == 2, name);
        CHECK(picks[0].channel == 3);
        CHECK(picks[0].invert);
        CHECK(picks[1].channel == 0);
        CHECK_FALSE(picks[1].invert);
    }
    // Plain maps: red; a smoothness or gloss map as roughness is inverted; "mask" alone (an opacity
    // mask) and words inside other words ("storm", "farm") aren't packed.
    for (const char* name : { "Rock_Roughness.png", "Rock_Mask.png", "Storm.png", "Farm_Height.png" })
    {
        const std::vector<ChannelPick> picks = ChannelPicksForTexture(name, kRoughnessMapProperty);
        REQUIRE_MESSAGE(picks.size() == 1, name);
        CHECK(picks[0].channel == 0);
        CHECK_FALSE(picks[0].invert);
    }
    CHECK(ChannelPicksForTexture("Rock_Smoothness.png", kRoughnessMapProperty)[0].invert);
    CHECK(ChannelPicksForTexture("Rock_Gloss.png", kRoughnessMapProperty)[0].invert);
    CHECK_FALSE(ChannelPicksForTexture("Rock_Gloss.png", "HeightMap")[0].invert);
    // An ORM put in a Height Map is only that slot (red): the name fills only roughness and metallic.
    CHECK(ChannelPicksForTexture("Rock_ORM.png", "HeightMap").size() == 1);
}

TEST_CASE("Texture channels: a slot's channel and invert are written in the material file, and read back")
{
    TempFolder folder;
    const Guid texture = Guid::Parse("0123456789abcdef0123456789abcdef").value();
    MaterialAsset material;
    material.Set("RoughnessMap", MaterialValue::MakeTexture(texture, 3, true));
    material.Set("MetallicMap", MaterialValue::MakeTexture(texture, 0));
    std::string error;
    REQUIRE(WriteMaterialFile(folder / "M.material", material, error));
    const Json::Value json = MaterialValuesJson(material.values);
    CHECK(json["MetallicMap"].isString());   // (red, not inverted: just the texture)
    CHECK(json["RoughnessMap"]["channel"].asString() == "A");
    CHECK(json["RoughnessMap"]["invert"].asBool());
    MaterialAsset back;
    REQUIRE(ReadMaterialFile(folder / "M.material", back, error));
    CHECK(back.values["RoughnessMap"] == material.values["RoughnessMap"]);
    CHECK(back.values["MetallicMap"] == material.values["MetallicMap"]);
    // A hand-written one, lower case; and mistakes named.
    MaterialValues values;
    Json::Value hand(Json::objectValue);
    hand["RoughnessMap"]["texture"] = texture.ToString();
    hand["RoughnessMap"]["channel"] = "g";
    REQUIRE(ReadMaterialValues(hand, values, error));
    CHECK(values["RoughnessMap"].channel == 1);
    hand["RoughnessMap"]["channel"] = "Q";
    CHECK_FALSE(ReadMaterialValues(hand, values, error));
    CHECK(error.find("channel") != std::string::npos);
}

TEST_CASE("Texture channels: a slot's word in the block carries the index, channel and invert")
{
    CHECK(TextureWord(-1, 3, true) == -1);
    const int32_t word = TextureWord(1234, 2, true);
    CHECK(word > 0);
    CHECK(TextureWordIndex(word) == 1234);
    CHECK(((uint32_t(word) >> 28) & 3u) == 2u);
    CHECK(((uint32_t(word) >> 30) & 1u) == 1u);
    CHECK(TextureWord(1234) == 1234);   // (a plain texture's word is its index, as before)
    CHECK(TextureWordIndex(-1) == -1);

    // Filled from a material: only a `channel` property carries them.
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"S\" model Standard\n"
                              "// [Property] texture ColorMap \"Color\" srgb white\n"
                              "// [Property] texture RoughnessMap \"Roughness Map\" white channel\n", header, errors));
    const Guid texture = Guid::Parse("0123456789abcdef0123456789abcdef").value();
    MaterialValues values;
    values["ColorMap"] = MaterialValue::MakeTexture(texture, 2, true);   // (ignored: not a channel slot)
    values["RoughnessMap"] = MaterialValue::MakeTexture(texture, 1, true);
    SurfaceBlock block = FillSurfaceBlock(0, header, values, [](const ShaderProperty&, const MaterialValue&) { return 77; });
    std::vector<uint32_t> words;
    REQUIRE(PropertyWords(header, words));
    int32_t color, roughness;
    std::memcpy(&color, &block[words[0]], 4);
    std::memcpy(&roughness, &block[words[1]], 4);
    CHECK(color == 77);
    CHECK(roughness == TextureWord(77, 1, true));
    // Changing the channel is the full update (what's packed is decided again: TexturePack.h); other
    // edits keep a texture's word as it is (a packed map's points at the packed texture's channel).
    MaterialValues next = values;
    next["RoughnessMap"].channel = 3;
    CHECK_FALSE(UpdateBlockInPlace(0, header, values, next, block));
    const int32_t packedWord = TextureWord(91, 0, false);
    std::memcpy(&block[words[1]], &packedWord, 4);
    MaterialValues same = values;
    REQUIRE(UpdateBlockInPlace(0, header, values, same, block));
    std::memcpy(&roughness, &block[words[1]], 4);
    CHECK(roughness == packedWord);
}

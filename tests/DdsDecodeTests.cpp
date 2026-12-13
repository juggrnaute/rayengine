// DDS pictures read as plain colour (assets/DdsDecode.h), so DDS textures (Amazon Lumberyard Bistro's,
// say) go through the same compression as a PNG.

#include <doctest/doctest.h>

#include "assets/DdsDecode.h"
#include "assets/TextureCompress.h"
#include "project/AssetDatabase.h"

#include <cmath>
#include <cstring>

using namespace ray;

namespace
{
    void Put32(std::vector<uint8_t>& f, size_t at, uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
            f[at + i] = uint8_t(v >> (8 * i));
    }

    // A DDS header: a four-character code ("" for plain pixels with masks), optionally a DX10 format.
    std::vector<uint8_t> Header(uint32_t width, uint32_t height, const char* fourCc, uint32_t dxgi = 0, uint32_t bits = 0,
        const uint32_t masks[4] = nullptr)
    {
        std::vector<uint8_t> f(dxgi ? 148 : 128, 0);
        std::memcpy(f.data(), "DDS ", 4);
        Put32(f, 4, 124);
        Put32(f, 12, height);
        Put32(f, 16, width);
        Put32(f, 28, 1);
        Put32(f, 76, 32);
        if (fourCc[0])
        {
            Put32(f, 80, 0x4);
            std::memcpy(&f[84], fourCc, 4);
        }
        else
        {
            Put32(f, 80, 0x40 | (masks[3] ? 0x1 : 0));
            Put32(f, 88, bits);
            for (int i = 0; i < 4; ++i)
                Put32(f, 92 + 4 * size_t(i), masks[i]);
        }
        if (dxgi)
            Put32(f, 128, dxgi);
        return f;
    }

    const uint8_t* Pixel(const DdsPicture& p, int x, int y) { return &p.rgba[(size_t(y) * p.width + x) * 4]; }
}

TEST_CASE("DDS: BC1 blocks decode to their two colours and what's between")
{
    // One 4 x 4 block: colour 0 red (565: 0xF800), colour 1 blue (0x001F), four-colour mode (c0 > c1);
    // its rows' indices: all 0 (red), all 1 (blue), all 2 (two thirds red), all 3.
    std::vector<uint8_t> f = Header(4, 4, "DXT1");
    const uint8_t block[8] = { 0x00, 0xF8, 0x1F, 0x00, 0x00, 0x55, 0xAA, 0xFF };
    f.insert(f.end(), block, block + 8);
    DdsPicture p;
    std::string error;
    REQUIRE(DecodeDds(f, p, error));
    CHECK(p.width == 4);
    CHECK(p.channels == 3);
    CHECK(Pixel(p, 0, 0)[0] == 255);
    CHECK(Pixel(p, 0, 0)[2] == 0);
    CHECK(Pixel(p, 3, 1)[0] == 0);
    CHECK(Pixel(p, 3, 1)[2] == 255);
    CHECK(Pixel(p, 1, 2)[0] > Pixel(p, 1, 2)[2]);   // (two thirds of the way from blue: mostly red)
    CHECK(Pixel(p, 1, 3)[0] < Pixel(p, 1, 3)[2]);
    CHECK(Pixel(p, 2, 2)[3] == 255);
}

TEST_CASE("DDS: a picture compressed to BC7 by the engine reads back nearly as it was, edges too")
{
    TextureImage image;
    image.width = 37;   // (not a multiple of four: the last blocks are cut)
    image.height = 21;
    image.rgba.resize(size_t(image.width) * image.height * 4);
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            uint8_t* c = &image.rgba[(size_t(y) * image.width + x) * 4];
            c[0] = uint8_t(x * 6);
            c[1] = uint8_t(y * 11);
            c[2] = uint8_t(128);
            c[3] = 255;
        }
    const std::vector<uint8_t> dds = CompressTexture(image, TextureUse::Data, 1);
    TextureImage back;
    std::string error;
    REQUIRE(DecodeTextureImage(dds, back, error));
    CHECK(back.width == 37);
    CHECK(back.height == 21);
    int worst = 0;
    for (size_t i = 0; i < image.rgba.size(); ++i)
        worst = std::max(worst, std::abs(int(image.rgba[i]) - int(back.rgba[i])));
    CHECK(worst <= 12);
    int width = 0, height = 0;
    REQUIRE(ReadTextureSize(dds, width, height));
    CHECK(width == 37);
    CHECK(height == 21);
    CHECK(!TextureIs16Bit(dds));
    CHECK(TextureChannelCount(dds) == 4);
}

TEST_CASE("DDS: BC4 is grey in one channel; BC5 is a normal map, its blue made from red and green")
{
    // BC4: both ends 200, every index 0.
    std::vector<uint8_t> grey = Header(4, 4, "ATI1");
    const uint8_t bc4[8] = { 200, 200, 0, 0, 0, 0, 0, 0 };
    grey.insert(grey.end(), bc4, bc4 + 8);
    DdsPicture p;
    std::string error;
    REQUIRE(DecodeDds(grey, p, error));
    CHECK(p.channels == 1);
    CHECK(int(Pixel(p, 2, 2)[0]) == 200);
    CHECK(int(Pixel(p, 2, 2)[1]) == 200);
    CHECK(TextureChannelCount(grey) == 1);

    // BC5 as DX10 (format 83): red and green both about the middle, so the normal points straight out.
    std::vector<uint8_t> normal = Header(4, 4, "DX10", 83);
    const uint8_t half[8] = { 128, 128, 0, 0, 0, 0, 0, 0 };
    normal.insert(normal.end(), half, half + 8);
    normal.insert(normal.end(), half, half + 8);
    REQUIRE(DecodeDds(normal, p, error));
    CHECK(p.channels == 3);
    CHECK(int(Pixel(p, 1, 1)[2]) >= 253);
    CHECK(std::abs(int(Pixel(p, 1, 1)[0]) - 128) <= 1);
}

TEST_CASE("DDS: plain pixels by their channels' masks; BGRA as DX10")
{
    const uint32_t bgra[4] = { 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000 };
    std::vector<uint8_t> f = Header(2, 1, "", 0, 32, bgra);
    const uint8_t pixels[8] = { 10, 20, 30, 40, 50, 60, 70, 80 };   // (B, G, R, A each)
    f.insert(f.end(), pixels, pixels + 8);
    DdsPicture p;
    std::string error;
    REQUIRE(DecodeDds(f, p, error));
    CHECK(int(Pixel(p, 0, 0)[0]) == 30);
    CHECK(int(Pixel(p, 0, 0)[2]) == 10);
    CHECK(int(Pixel(p, 1, 0)[3]) == 80);
    CHECK(p.channels == 4);

    std::vector<uint8_t> dx10 = Header(2, 1, "DX10", 87);
    dx10.insert(dx10.end(), pixels, pixels + 8);
    REQUIRE(DecodeDds(dx10, p, error));
    CHECK(int(Pixel(p, 1, 0)[0]) == 70);
    CHECK(int(Pixel(p, 1, 0)[2]) == 50);
}

TEST_CASE("DDS: formats it can't read, and files cut short, say so")
{
    DdsPicture p;
    std::string error;
    std::vector<uint8_t> hdr = Header(4, 4, "DX10", 95);   // BC6H: light beyond 0 to 1
    hdr.resize(hdr.size() + 16);
    CHECK(!DecodeDds(hdr, p, error));
    CHECK(error.find("not read here") != std::string::npos);
    std::vector<uint8_t> shortFile = Header(8, 8, "DXT5");   // four 16-byte blocks expected, none there
    CHECK(!DecodeDds(shortFile, p, error));
    CHECK(error.find("cut short") != std::string::npos);
    CHECK(!IsDds({ 'P', 'N', 'G' }));
    TextureImage image;
    CHECK(!DecodeTextureImage(shortFile, image, error));
}

TEST_CASE("DDS: a .dds file in a project is a texture, compressed like a PNG")
{
    CHECK(AssetTypeFromPath("Textures/Bistro_Wall_BaseColor.dds") == AssetType::Texture);
    CHECK(AssetTypeFromPath("Textures/Floor.DDS") == AssetType::Texture);
    CHECK(CanCompressTexture("Textures/Bistro_Wall_BaseColor.dds"));
    CHECK(CanCompressTexture("Textures/Floor.DDS"));
}

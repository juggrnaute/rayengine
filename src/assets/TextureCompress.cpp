// RayEngine - textures compressed for the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/TextureCompress.h"

#include "project/AssetMeta.h"
#include "assets/DdsDecode.h"

#include <bc7decomp.h>
#include <bc7enc.h>
#include <rgbcx.h>
#include <ert.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>

// Donut's copy of stb_image, private to this file (as TerrainContent's).
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        constexpr uint32_t kDxgiBc7 = 98, kDxgiBc7Srgb = 99, kDxgiBc4 = 80;

        float ToLinear(uint8_t value)
        {
            const float c = value / 255.f;
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }

        uint8_t FromLinear(float value)
        {
            value = std::clamp(value, 0.f, 1.f);
            const float c = value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.f / 2.4f) - 0.055f;
            return uint8_t(std::clamp(c * 255.f + 0.5f, 0.f, 255.f));
        }

        // The next mip: each pixel the average of up to four (an odd edge's last one alone), colours as
        // light for Color, a normal map's direction made unit length again, alpha as a number.
        TextureImage HalfSize(const TextureImage& image, TextureUse use, const float* toLinear)
        {
            const bool srgb = use == TextureUse::Color;
            TextureImage half;
            half.width = std::max(1, image.width / 2);
            half.height = std::max(1, image.height / 2);
            half.rgba.resize(size_t(half.width) * half.height * 4);
            for (int y = 0; y < half.height; ++y)
                for (int x = 0; x < half.width; ++x)
                {
                    float sum[4] = {};
                    int count = 0;
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx)
                        {
                            const int sx = std::min(x * 2 + dx, image.width - 1), sy = std::min(y * 2 + dy, image.height - 1);
                            const uint8_t* p = &image.rgba[(size_t(sy) * image.width + sx) * 4];
                            for (int c = 0; c < 3; ++c)
                                sum[c] += srgb ? toLinear[p[c]] : p[c] / 255.f;
                            sum[3] += p[3] / 255.f;
                            ++count;
                        }
                    uint8_t* q = &half.rgba[(size_t(y) * half.width + x) * 4];
                    if (use == TextureUse::Normal)
                    {
                        // (0..1 back to -1..1, the average's length back to 1; a flat (0, 0) average up.)
                        float n[3] = { sum[0] / count * 2.f - 1.f, sum[1] / count * 2.f - 1.f, sum[2] / count * 2.f - 1.f };
                        const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                        if (length > 1e-4f)
                            for (float& v : n)
                                v /= length;
                        else
                            n[0] = n[1] = 0.f, n[2] = 1.f;
                        for (int c = 0; c < 3; ++c)
                            sum[c] = (n[c] * 0.5f + 0.5f) * count;
                    }
                    for (int c = 0; c < 3; ++c)
                        q[c] = srgb ? FromLinear(sum[c] / count) : uint8_t(std::clamp(sum[c] / count * 255.f + 0.5f, 0.f, 255.f));
                    q[3] = uint8_t(std::clamp(sum[3] / count * 255.f + 0.5f, 0.f, 255.f));
                }
            return half;
        }

        // One mip's BC7 blocks (a 4 x 4 block a 16 bytes; edges past the picture repeat its last row
        // and column), rows of blocks shared among threads.
        void CompressMip(const TextureImage& image, const bc7enc_compress_block_params& params, unsigned threads, uint8_t* out)
        {
            const int blocksX = (image.width + 3) / 4, blocksY = (image.height + 3) / 4;
            std::atomic<int> nextRow = 0;
            auto work = [&] {
                uint8_t pixels[16 * 4];
                for (int by = nextRow++; by < blocksY; by = nextRow++)
                    for (int bx = 0; bx < blocksX; ++bx)
                    {
                        for (int py = 0; py < 4; ++py)
                            for (int px = 0; px < 4; ++px)
                            {
                                const int sx = std::min(bx * 4 + px, image.width - 1), sy = std::min(by * 4 + py, image.height - 1);
                                std::memcpy(&pixels[(py * 4 + px) * 4], &image.rgba[(size_t(sy) * image.width + sx) * 4], 4);
                            }
                        bc7enc_compress_block(out + (size_t(by) * blocksX + bx) * 16, pixels, &params);
                    }
            };
            const unsigned count = std::max(1u, std::min(threads, unsigned(blocksY)));
            std::vector<std::thread> pool;
            for (unsigned i = 1; i < count; ++i)
                pool.emplace_back(work);
            work();
            for (std::thread& thread : pool)
                thread.join();
        }

        // One mip's BC4 blocks (its red alone, 8 bytes a 4 x 4 block), as CompressMip.
        void CompressMipBc4(const TextureImage& image, unsigned threads, uint8_t* out)
        {
            const int blocksX = (image.width + 3) / 4, blocksY = (image.height + 3) / 4;
            std::atomic<int> nextRow = 0;
            auto work = [&] {
                uint8_t pixels[16 * 4];
                for (int by = nextRow++; by < blocksY; by = nextRow++)
                    for (int bx = 0; bx < blocksX; ++bx)
                    {
                        for (int py = 0; py < 4; ++py)
                            for (int px = 0; px < 4; ++px)
                            {
                                const int sx = std::min(bx * 4 + px, image.width - 1), sy = std::min(by * 4 + py, image.height - 1);
                                std::memcpy(&pixels[(py * 4 + px) * 4], &image.rgba[(size_t(sy) * image.width + sx) * 4], 4);
                            }
                        rgbcx::encode_bc4_hq(out + (size_t(by) * blocksX + bx) * 8, pixels, 4);
                    }
            };
            const unsigned count = std::max(1u, std::min(threads, unsigned(blocksY)));
            std::vector<std::thread> pool;
            for (unsigned i = 1; i < count; ++i)
                pool.emplace_back(work);
            work();
            for (std::thread& thread : pool)
                thread.join();
        }

        // The blocks made more alike where that costs little (bc7enc_rdo's entropy reduction): each block
        // may take a recent block's bytes, if what it shows stays close enough. In pieces, one a thread
        // (a piece looks back only within itself).
        void ReduceEntropy(const TextureImage& image, float lambda, unsigned threads, uint8_t* blocks)
        {
            const int blocksX = (image.width + 3) / 4, blocksY = (image.height + 3) / 4;
            const uint32_t count = uint32_t(blocksX * blocksY);
            if (lambda <= 0.f || count < 2)
                return;
            std::vector<ert::color_rgba> pixels(size_t(count) * 16);
            for (int by = 0; by < blocksY; ++by)
                for (int bx = 0; bx < blocksX; ++bx)
                    for (int py = 0; py < 4; ++py)
                        for (int px = 0; px < 4; ++px)
                        {
                            const int sx = std::min(bx * 4 + px, image.width - 1), sy = std::min(by * 4 + py, image.height - 1);
                            std::memcpy(&pixels[(size_t(by) * blocksX + bx) * 16 + py * 4 + px], &image.rgba[(size_t(sy) * image.width + sx) * 4], 4);
                        }
            ert::reduce_entropy_params params;
            params.m_lambda = lambda;
            // (How far back, in bytes, a block looks for bytes to copy: 32, the two blocks before it, keeps
            // nine tenths of 256's saving in a fifth of the time; measured 2026-10-27 on a photo and game art.)
            params.m_lookback_window_size = 32;
            const uint32_t piece = 4096;
            std::atomic<uint32_t> next = 0;
            auto work = [&] {
                for (uint32_t first = next.fetch_add(piece); first < count; first = next.fetch_add(piece))
                {
                    const uint32_t n = std::min(piece, count - first);
                    uint32_t modified = 0;
                    ert::reduce_entropy(blocks + size_t(first) * 16, n, 16, 16, 4, 4, 4, &pixels[size_t(first) * 16], params, modified,
                        [](const void* block, ert::color_rgba* out, uint32_t, void*) {
                            return bc7decomp::unpack_bc7(block, reinterpret_cast<bc7decomp::color_rgba*>(out));
                        }, nullptr);
                }
            };
            const unsigned count_threads = std::max(1u, std::min(threads, (count + piece - 1) / piece));
            std::vector<std::thread> pool;
            for (unsigned i = 1; i < count_threads; ++i)
                pool.emplace_back(work);
            work();
            for (std::thread& thread : pool)
                thread.join();
        }

        void Put32(std::vector<uint8_t>& out, uint32_t value)
        {
            for (int i = 0; i < 4; ++i)
                out.push_back(uint8_t(value >> (8 * i)));
        }

        uint32_t Get32(const std::vector<uint8_t>& in, size_t at)
        {
            return uint32_t(in[at]) | uint32_t(in[at + 1]) << 8 | uint32_t(in[at + 2]) << 16 | uint32_t(in[at + 3]) << 24;
        }
    }

    bool CanCompressTexture(const std::string& path)
    {
        std::string extension = ToUtf8(FromUtf8(path).extension());
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".tga" || extension == ".bmp"
            || extension == ".dds";
    }

    bool ReadTextureSize(const std::vector<uint8_t>& file, int& width, int& height)
    {
        if (IsDds(file))
        {
            DdsPicture header;
            std::string error;
            if (!ReadDdsHeader(file, header, error))
                return false;
            width = header.width;
            height = header.height;
            return true;
        }
        int channels = 0;
        return !file.empty() && stbi_info_from_memory(file.data(), int(file.size()), &width, &height, &channels) == 1;
    }

    bool TextureIs16Bit(const std::vector<uint8_t>& file)
    {
        return !IsDds(file) && !file.empty() && stbi_is_16_bit_from_memory(file.data(), int(file.size())) == 1;
    }

    int TextureChannelCount(const std::vector<uint8_t>& file)
    {
        if (IsDds(file))
        {
            DdsPicture header;
            std::string error;
            return ReadDdsHeader(file, header, error) ? header.channels : 4;
        }
        int width = 0, height = 0, channels = 4;
        if (file.empty() || !stbi_info_from_memory(file.data(), int(file.size()), &width, &height, &channels))
            return 4;
        return std::clamp(channels, 1, 4);
    }

    bool DecodeTextureImage(const std::vector<uint8_t>& file, TextureImage& out, std::string& error)
    {
        if (IsDds(file))
        {
            DdsPicture picture;
            if (!DecodeDds(file, picture, error))
                return false;
            out.width = picture.width;
            out.height = picture.height;
            out.rgba = std::move(picture.rgba);
            return true;
        }
        int width = 0, height = 0, channels = 0;
        stbi_uc* pixels = file.empty() ? nullptr : stbi_load_from_memory(file.data(), int(file.size()), &width, &height, &channels, 4);
        if (!pixels)
        {
            error = std::string("not a picture that can be read (") + (stbi_failure_reason() ? stbi_failure_reason() : "empty") + ")";
            return false;
        }
        out.width = width;
        out.height = height;
        out.rgba.assign(pixels, pixels + size_t(width) * height * 4);
        stbi_image_free(pixels);
        return true;
    }

    std::vector<uint8_t> CompressTexture(const TextureImage& image, TextureUse use, unsigned threads, float sizeLambda, bool oneChannel)
    {
        if (oneChannel)
            use = TextureUse::Data;
        const bool srgb = use == TextureUse::Color;
        static std::once_flag initialized;
        std::call_once(initialized, [] {
            bc7enc_compress_block_init();
            rgbcx::init();
        });
        const uint32_t blockBytes = oneChannel ? 8 : 16;
        if (threads == 0)
            threads = std::max(1u, std::thread::hardware_concurrency());
        // Colour weighed as the eye sees it; data channels alike.
        bc7enc_compress_block_params params;
        bc7enc_compress_block_params_init(&params);
        if (!srgb)
            bc7enc_compress_block_params_init_linear_weights(&params);
        float toLinear[256];
        for (int i = 0; i < 256; ++i)
            toLinear[i] = ToLinear(uint8_t(i));

        std::vector<TextureImage> mips{ image };
        while (mips.back().width > 1 || mips.back().height > 1)
            mips.push_back(HalfSize(mips.back(), use, toLinear));

        // The DDS header (124 bytes after "DDS "), its DX10 extension, then each mip's blocks.
        std::vector<uint8_t> out = { 'D', 'D', 'S', ' ' };
        const uint32_t topSize = uint32_t((image.width + 3) / 4) * uint32_t((image.height + 3) / 4) * blockBytes;
        Put32(out, 124);
        Put32(out, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000);   // caps, height, width, pixel format, mip count, linear size
        Put32(out, uint32_t(image.height));
        Put32(out, uint32_t(image.width));
        Put32(out, topSize);
        Put32(out, 0);                          // depth
        Put32(out, uint32_t(mips.size()));
        for (int i = 0; i < 11; ++i)
            Put32(out, 0);
        Put32(out, 32);                         // the pixel format: a four-character code, "DX10"
        Put32(out, 0x4);
        out.insert(out.end(), { 'D', 'X', '1', '0' });
        for (int i = 0; i < 5; ++i)
            Put32(out, 0);
        Put32(out, 0x1000 | 0x400000 | 0x8);    // a texture, with mips, complex
        for (int i = 0; i < 4; ++i)
            Put32(out, 0);
        Put32(out, oneChannel ? kDxgiBc4 : srgb ? kDxgiBc7Srgb : kDxgiBc7);
        Put32(out, 3);                          // a 2D texture
        Put32(out, 0);
        Put32(out, 1);                          // one in the array
        Put32(out, 0);
        for (const TextureImage& mip : mips)
        {
            const size_t start = out.size();
            out.resize(start + size_t((mip.width + 3) / 4) * size_t((mip.height + 3) / 4) * blockBytes);
            if (oneChannel)
            {
                CompressMipBc4(mip, threads, out.data() + start);   // (BC4 blocks are small and plain already)
                continue;
            }
            CompressMip(mip, params, threads, out.data() + start);
            if (use != TextureUse::Normal)   // (a normal map's blocks stay as they are: TextureCompress.h, kTextureSizeLambda)
                ReduceEntropy(mip, sizeLambda, threads, out.data() + start);
        }
        return out;
    }

    void ApplyTextureImport(TextureImage& image, const TextureImportSettings& settings, TextureUse use)
    {
        if (settings.flipGreen)
            for (size_t i = 1; i < image.rgba.size(); i += 4)
                image.rgba[i] = uint8_t(255 - image.rgba[i]);
        if (settings.maxSize == 0)
            return;
        float toLinear[256];
        for (int i = 0; i < 256; ++i)
            toLinear[i] = ToLinear(uint8_t(i));
        while (uint32_t(std::max(image.width, image.height)) > settings.maxSize && (image.width > 1 || image.height > 1))
            image = HalfSize(image, use, toLinear);
    }

    std::string CompressedTextureName(const Guid& guid, uint64_t contentHash, TextureUse use)
    {
        char hash[17];
        std::snprintf(hash, sizeof hash, "%016llx", static_cast<unsigned long long>(contentHash));
        const char* kind = use == TextureUse::Color ? "c" : use == TextureUse::Normal ? "n" : "d";
        const uint32_t version = use == TextureUse::Normal ? kNormalMapCompressorVersion : kTextureCompressorVersion;
        return guid.ToString() + "-" + hash + "-" + std::to_string(version) + "-" + kind + ".dds";
    }

    fs::path CompressedTexturePath(const fs::path& cacheFolder, const Guid& guid, uint64_t contentHash, TextureUse use)
    {
        return cacheFolder / "Textures" / CompressedTextureName(guid, contentHash, use);
    }

    fs::path FindCompressedTexture(const fs::path& cacheFolder, const Guid& guid, uint64_t contentHash, TextureUse use,
        const std::function<bool(const fs::path&)>& exists)
    {
        for (const TextureUse candidate : { use, TextureUse::Color, TextureUse::Normal, TextureUse::Data })
        {
            const fs::path path = CompressedTexturePath(cacheFolder, guid, contentHash, candidate);
            if (exists(path))
                return path;
        }
        return {};
    }

    bool CompressTextureFile(const fs::path& source, TextureUse use, const fs::path& destination, std::string& error, unsigned threads,
        const TextureImportSettings& settings)
    {
        // Read, then closed at once: open, Windows won't let the file move, and the compression below takes
        // seconds (2026-11-20: the Import Assistant's Finish left textures being compressed behind).
        std::vector<uint8_t> bytes;
        {
            std::ifstream in(source, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(in), {});
        }
        TextureImage image;
        if (bytes.empty())
        {
            error = "couldn't read " + ToUtf8(source.filename());
            return false;
        }
        if (!DecodeTextureImage(bytes, image, error))
        {
            error = ToUtf8(source.filename()) + ": " + error;
            return false;
        }
        ApplyTextureImport(image, settings, use);
        const std::vector<uint8_t> dds = CompressTexture(image, use, threads);
        std::error_code ec;
        fs::create_directories(destination.parent_path(), ec);
        fs::path temporary = destination;
        temporary += ".tmp";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(dds.data()), std::streamsize(dds.size()));
            if (!out)
            {
                error = "couldn't write " + ToUtf8(temporary);
                return false;
            }
        }
        fs::rename(temporary, destination, ec);
        if (ec)
        {
            fs::remove(temporary, ec);
            error = "couldn't write " + ToUtf8(destination) + " (" + ec.message() + ")";
            return false;
        }
        // The same texture's older files for this use (made before it was edited, or by an older
        // compressor): "<guid>-...-<use>.dds", but not this one; its copies for other uses stay.
        const std::string name = destination.filename().string();
        const std::string prefix = name.substr(0, 33), ending = name.size() >= 6 ? name.substr(name.size() - 6) : name;
        for (const auto& entry : fs::directory_iterator(destination.parent_path(), ec))
        {
            const std::string other = entry.path().filename().string();
            if (other.rfind(prefix, 0) == 0 && other != name
                && (other.size() < 6 || other.compare(other.size() - 6, 6, ending) == 0 || other.find("-1.dds") != std::string::npos))
                fs::remove(entry.path(), ec);
        }
        return true;
    }

    bool ReadDdsInfo(const std::vector<uint8_t>& file, DdsInfo& info)
    {
        if (file.size() < 128 || std::memcmp(file.data(), "DDS ", 4) != 0)
            return false;
        info.height = Get32(file, 12);
        info.width = Get32(file, 16);
        info.mips = std::max(1u, Get32(file, 28));
        const bool dx10 = std::memcmp(&file[84], "DX10", 4) == 0;
        info.dataOffset = dx10 ? 148 : 128;
        if (dx10 && file.size() >= 148)
        {
            const uint32_t format = Get32(file, 128);
            info.bc7 = format == kDxgiBc7 || format == kDxgiBc7Srgb;
            info.bc4 = format == kDxgiBc4;
            info.srgb = format == kDxgiBc7Srgb;
        }
        return true;
    }

    uint32_t TextureMipsToDrop(uint32_t width, uint32_t height, uint32_t mips, uint32_t quality)
    {
        uint32_t drop = 0;
        uint32_t longer = std::max(width, height);
        while (drop < std::min(quality, kTextureQualityMost) && drop + 1 < mips && longer / 2 >= kTextureQualityFloor)
        {
            ++drop;
            longer /= 2;
        }
        return drop;
    }

    bool DropDdsMips(std::vector<uint8_t>& file, uint32_t drop)
    {
        DdsInfo info;
        if (drop == 0 || !ReadDdsInfo(file, info) || (!info.bc7 && !info.bc4) || drop >= info.mips)
            return false;
        const size_t blockBytes = info.bc4 ? 8 : 16;
        // Each mip's blocks follow the last's: skip the dropped ones'.
        uint32_t width = info.width, height = info.height;
        size_t skip = 0;
        for (uint32_t i = 0; i < drop; ++i)
        {
            skip += size_t((width + 3) / 4) * size_t((height + 3) / 4) * blockBytes;
            width = std::max(1u, width / 2);
            height = std::max(1u, height / 2);
        }
        if (info.dataOffset + skip >= file.size())
            return false;
        file.erase(file.begin() + std::ptrdiff_t(info.dataOffset), file.begin() + std::ptrdiff_t(info.dataOffset + skip));
        auto set32 = [&](size_t at, uint32_t value) { std::memcpy(&file[at], &value, 4); };
        set32(12, height);
        set32(16, width);
        set32(20, uint32_t((width + 3) / 4) * uint32_t((height + 3) / 4) * uint32_t(blockBytes));   // the top mip's size
        set32(28, info.mips - drop);
        return true;
    }
}

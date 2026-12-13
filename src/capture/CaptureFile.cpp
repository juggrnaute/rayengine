// RayEngine - one captured frame on disk (CaptureFile.h).
// Copyright (c) 2026 RayEngine contributors.

#include "capture/CaptureFile.h"

#include <json/json.h>
#include <zstd.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>

namespace ray
{
    namespace
    {
        constexpr char kMagic[8] = { 'R', 'A', 'Y', 'C', 'A', 'P', '1', '\n' };

        Json::Value Array(const float* v, int n)
        {
            Json::Value a(Json::arrayValue);
            for (int i = 0; i < n; ++i)
                a.append(double(v[i]));
            return a;
        }
        Json::Value Array(const uint32_t* v, int n)
        {
            Json::Value a(Json::arrayValue);
            for (int i = 0; i < n; ++i)
                a.append(Json::UInt(v[i]));
            return a;
        }
        void Read(const Json::Value& a, float* v, int n)
        {
            for (int i = 0; i < n && i < int(a.size()); ++i)
                v[i] = a[i].asFloat();
        }
        void Read(const Json::Value& a, uint32_t* v, int n)
        {
            for (int i = 0; i < n && i < int(a.size()); ++i)
                v[i] = a[i].asUInt();
        }
    }

    const CaptureImage* CaptureFrame::Find(const std::string& imageName) const
    {
        for (const CaptureImage& image : images)
            if (image.name == imageName)
                return &image;
        return nullptr;
    }

    uint16_t CaptureFloatToHalf(float f)
    {
        uint32_t x;
        std::memcpy(&x, &f, sizeof(x));
        const uint32_t sign = (x >> 16) & 0x8000u;
        const int32_t exponent = int32_t((x >> 23) & 0xffu) - 127 + 15;
        uint32_t mantissa = x & 0x7fffffu;
        if (((x >> 23) & 0xffu) == 0xffu)
            return uint16_t(sign | 0x7c00u | (mantissa ? 0x200u : 0u));   // (infinity, NaN)
        if (exponent >= 31)
            return uint16_t(sign | 0x7c00u);
        if (exponent <= 0)
        {
            if (exponent < -10)
                return uint16_t(sign);
            mantissa |= 0x800000u;
            const uint32_t shift = uint32_t(14 - exponent);
            uint32_t half = mantissa >> shift;
            if ((mantissa >> (shift - 1)) & 1u)
                ++half;
            return uint16_t(sign | half);
        }
        uint32_t half = sign | (uint32_t(exponent) << 10) | (mantissa >> 13);
        if (mantissa & 0x1000u)
            ++half;   // (rounding up may carry into the exponent: still right)
        return uint16_t(half);
    }

    float CaptureHalfToFloat(uint16_t h)
    {
        const uint32_t sign = uint32_t(h & 0x8000u) << 16, exponent = (h >> 10) & 0x1fu, mantissa = h & 0x3ffu;
        uint32_t bits;
        if (exponent == 0)
        {
            if (mantissa == 0)
                bits = sign;
            else
            {
                int e = -1;
                uint32_t m = mantissa;
                do { ++e; m <<= 1; } while ((m & 0x400u) == 0);
                bits = sign | uint32_t(127 - 15 - e) << 23 | (m & 0x3ffu) << 13;
            }
        }
        else if (exponent == 31)
            bits = sign | 0x7f800000u | mantissa << 13;
        else
            bits = sign | (exponent + 127 - 15) << 23 | mantissa << 13;
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }

    std::string CaptureFileName(const std::string& kind, uint32_t frame)
    {
        char name[64];
        std::snprintf(name, sizeof(name), "%s_%05u.raycap", kind.c_str(), frame);
        return name;
    }

    bool WriteCaptureFile(const std::filesystem::path& path, const CaptureFrame& frame, int compressionLevel)
    {
        // Each image compressed first: the header records the sizes.
        std::vector<std::vector<uint8_t>> blobs;
        Json::Value header;
        header["version"] = 1;
        header["kind"] = frame.kind;
        header["frame"] = frame.frame;
        header["time"] = frame.time;
        header["eye"] = Array(frame.eye, 3);
        header["forward"] = Array(frame.forward, 3);
        header["jitter"] = Array(frame.jitter, 2);
        header["renderSize"] = Array(frame.renderSize, 2);
        header["outputSize"] = Array(frame.outputSize, 2);
        header["frames"] = frame.frames;
        header["scene"] = frame.scene;
        header["compression"] = compressionLevel > 0 ? "zstd" : "none";
        Json::Value images(Json::arrayValue);
        for (const CaptureImage& image : frame.images)
        {
            if (image.data.size() != size_t(image.width) * image.height * image.bytesPerTexel)
                return false;   // (a caller's mistake: the sizes don't describe the bytes)
            std::vector<uint8_t> blob;
            if (compressionLevel > 0)
            {
                blob.resize(ZSTD_compressBound(image.data.size()));
                const size_t made = ZSTD_compress(blob.data(), blob.size(), image.data.data(), image.data.size(), compressionLevel);
                if (ZSTD_isError(made))
                    return false;
                blob.resize(made);
            }
            else
                blob = image.data;
            Json::Value entry;
            entry["name"] = image.name;
            entry["width"] = image.width;
            entry["height"] = image.height;
            entry["format"] = image.format;
            entry["bytesPerTexel"] = image.bytesPerTexel;
            entry["bytes"] = Json::UInt64(image.data.size());
            entry["storedBytes"] = Json::UInt64(blob.size());
            images.append(entry);
            blobs.push_back(std::move(blob));
        }
        header["images"] = images;

        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        const std::string text = Json::writeString(builder, header);

        // Written beside the target first, then moved over it: a run stopped half way leaves no
        // half-written frame behind.
        const std::filesystem::path partial = path.string() + ".partial";
        {
            std::ofstream out(partial, std::ios::binary | std::ios::trunc);
            if (!out)
                return false;
            out.write(kMagic, sizeof(kMagic));
            const uint32_t length = uint32_t(text.size());
            const uint8_t lengthBytes[4] = { uint8_t(length), uint8_t(length >> 8), uint8_t(length >> 16), uint8_t(length >> 24) };
            out.write(reinterpret_cast<const char*>(lengthBytes), 4);
            out.write(text.data(), std::streamsize(text.size()));
            for (const std::vector<uint8_t>& blob : blobs)
                out.write(reinterpret_cast<const char*>(blob.data()), std::streamsize(blob.size()));
            if (!out)
                return false;
        }
        std::error_code error;
        std::filesystem::rename(partial, path, error);
        return !error;
    }

    bool ReadCaptureFile(const std::filesystem::path& path, CaptureFrame& frame, bool withImages)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return false;
        char magic[sizeof(kMagic)];
        uint8_t lengthBytes[4];
        if (!in.read(magic, sizeof(magic)) || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0 || !in.read(reinterpret_cast<char*>(lengthBytes), 4))
            return false;
        const uint32_t length = lengthBytes[0] | (uint32_t(lengthBytes[1]) << 8) | (uint32_t(lengthBytes[2]) << 16) | (uint32_t(lengthBytes[3]) << 24);
        std::string text(length, '\0');
        if (!in.read(text.data(), length))
            return false;
        Json::Value header;
        Json::CharReaderBuilder builder;
        std::string errors;
        std::istringstream stream(text);
        if (!Json::parseFromStream(builder, stream, &header, &errors) || header["version"].asInt() != 1)
            return false;

        frame = CaptureFrame();
        frame.kind = header["kind"].asString();
        frame.frame = header["frame"].asUInt();
        frame.time = header["time"].asDouble();
        Read(header["eye"], frame.eye, 3);
        Read(header["forward"], frame.forward, 3);
        Read(header["jitter"], frame.jitter, 2);
        Read(header["renderSize"], frame.renderSize, 2);
        Read(header["outputSize"], frame.outputSize, 2);
        frame.frames = header["frames"].asUInt();
        frame.scene = header["scene"].asString();
        const bool compressed = header["compression"].asString() == "zstd";
        for (const Json::Value& entry : header["images"])
        {
            CaptureImage image;
            image.name = entry["name"].asString();
            image.width = entry["width"].asUInt();
            image.height = entry["height"].asUInt();
            image.format = entry["format"].asString();
            image.bytesPerTexel = entry["bytesPerTexel"].asUInt();
            const size_t bytes = size_t(entry["bytes"].asUInt64());
            const size_t stored = size_t(entry["storedBytes"].asUInt64());
            if (bytes != size_t(image.width) * image.height * image.bytesPerTexel)
                return false;
            if (withImages)
            {
                std::vector<uint8_t> blob(stored);
                if (!in.read(reinterpret_cast<char*>(blob.data()), std::streamsize(stored)))
                    return false;
                if (compressed)
                {
                    image.data.resize(bytes);
                    const size_t made = ZSTD_decompress(image.data.data(), bytes, blob.data(), blob.size());
                    if (ZSTD_isError(made) || made != bytes)
                        return false;
                }
                else if (stored == bytes)
                    image.data = std::move(blob);
                else
                    return false;
            }
            else
                in.seekg(std::streamoff(stored), std::ios::cur);
            frame.images.push_back(std::move(image));
        }
        return true;
    }
}

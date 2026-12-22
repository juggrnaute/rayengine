// What the no-window NRI tests share: error checks, reading shaders, writing the picture.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>
#include <vector>

#include "NRI.h"
#include "Extensions/NRIDeviceCreation.h"
#include "Extensions/NRIHelper.h"

namespace trial
{
constexpr uint32_t kWidth = 640;
constexpr uint32_t kHeight = 480;

inline uint32_t Align(uint32_t value, uint32_t to)
{
    return to ? (value + to - 1) / to * to : value;
}

inline void Check(nri::Result result, const char* what)
{
    if (result == nri::Result::SUCCESS)
        return;
    std::fprintf(stderr, "FAILED: %s (NRI result %d)\n", what, int(result));
    std::exit(1);
}

inline std::vector<char> ReadFile(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.empty())
    {
        std::fprintf(stderr, "FAILED: can't read %s\n", path.c_str());
        std::exit(1);
    }
    return data;
}

// 32-bit BMP: rows bottom up, bytes blue, green, red, alpha.
inline bool WriteBmp(const char* path, const uint8_t* rgba, uint32_t rowPitch)
{
    const uint32_t dataSize = kWidth * kHeight * 4;
    uint8_t header[54] = { 'B', 'M' };
    auto put = [&](int at, uint32_t value) { std::memcpy(header + at, &value, 4); };
    put(2, 54 + dataSize);
    put(10, 54);
    put(14, 40);
    put(18, kWidth);
    put(22, kHeight);
    put(26, 1 | (32u << 16)); // one plane, 32 bits a pixel
    put(34, dataSize);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(header), sizeof(header));
    std::vector<uint8_t> row(kWidth * 4);
    for (uint32_t y = kHeight; y-- > 0;)
    {
        const uint8_t* source = rgba + size_t(y) * rowPitch;
        for (uint32_t x = 0; x < kWidth; x++)
        {
            row[x * 4 + 0] = source[x * 4 + 2];
            row[x * 4 + 1] = source[x * 4 + 1];
            row[x * 4 + 2] = source[x * 4 + 0];
            row[x * 4 + 3] = 255;
        }
        file.write(reinterpret_cast<const char*>(row.data()), std::streamsize(row.size()));
    }
    return bool(file.flush());
}
}

// RayEngine - SHA-256 (FIPS 180-4, section 6.2).
// Copyright (c) 2026 RayEngine contributors.

#include "project/Sha256.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <vector>

namespace ray
{
    namespace
    {
        // The standard's constants (section 4.2.2): the first 32 bits of the fractional parts of the cube roots
        // of the first 64 primes.
        constexpr uint32_t kRound[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
        };

        uint32_t RotateRight(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

        struct Hasher
        {
            std::array<uint32_t, 8> h = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
            uint8_t block[64] = {};
            size_t filled = 0;
            uint64_t bytes = 0;

            void Block(const uint8_t* p)
            {
                uint32_t w[64];
                for (int t = 0; t < 16; ++t)
                    w[t] = uint32_t(p[t * 4]) << 24 | uint32_t(p[t * 4 + 1]) << 16 | uint32_t(p[t * 4 + 2]) << 8 | uint32_t(p[t * 4 + 3]);
                for (int t = 16; t < 64; ++t)
                {
                    const uint32_t s0 = RotateRight(w[t - 15], 7) ^ RotateRight(w[t - 15], 18) ^ (w[t - 15] >> 3);
                    const uint32_t s1 = RotateRight(w[t - 2], 17) ^ RotateRight(w[t - 2], 19) ^ (w[t - 2] >> 10);
                    w[t] = w[t - 16] + s0 + w[t - 7] + s1;
                }
                uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7];
                for (int t = 0; t < 64; ++t)
                {
                    const uint32_t big1 = RotateRight(e, 6) ^ RotateRight(e, 11) ^ RotateRight(e, 25);
                    const uint32_t choose = (e & f) ^ (~e & g);
                    const uint32_t t1 = k + big1 + choose + kRound[t] + w[t];
                    const uint32_t big0 = RotateRight(a, 2) ^ RotateRight(a, 13) ^ RotateRight(a, 22);
                    const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
                    const uint32_t t2 = big0 + majority;
                    k = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
                }
                h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += k;
            }

            void Add(const uint8_t* data, size_t size)
            {
                bytes += size;
                while (size > 0)
                {
                    const size_t take = std::min(size, sizeof(block) - filled);
                    std::copy(data, data + take, block + filled);
                    filled += take;
                    data += take;
                    size -= take;
                    if (filled == sizeof(block))
                    {
                        Block(block);
                        filled = 0;
                    }
                }
            }

            std::string Finish()
            {
                // Padding (section 5.1.1): a 1 bit, zeros, then the message's length in bits as 64 bits.
                const uint64_t bits = bytes * 8;
                const uint8_t one = 0x80, zero = 0;
                Add(&one, 1);
                while (filled != 56)
                    Add(&zero, 1);
                uint8_t length[8];
                for (int i = 0; i < 8; ++i)
                    length[i] = uint8_t(bits >> (56 - i * 8));
                Add(length, 8);
                static const char* digits = "0123456789abcdef";
                std::string hex;
                for (const uint32_t word : h)
                    for (int shift = 28; shift >= 0; shift -= 4)
                        hex += digits[(word >> shift) & 15];
                return hex;
            }
        };
    }

    std::string Sha256Hex(const uint8_t* data, size_t size)
    {
        Hasher hasher;
        hasher.Add(data, size);
        return hasher.Finish();
    }

    std::string Sha256HexOfFile(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        if (!in)
            return {};
        Hasher hasher;
        std::vector<char> buffer(1 << 20);
        while (in)
        {
            in.read(buffer.data(), std::streamsize(buffer.size()));
            hasher.Add(reinterpret_cast<const uint8_t*>(buffer.data()), size_t(in.gcount()));
        }
        return in.eof() ? hasher.Finish() : std::string();
    }
}

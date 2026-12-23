// RayEngine - hair as strands, from Cem Yuksel's .hair files (www.cemyuksel.com/research/hairmodels; decision 0029).
// The file holds each strand as a line of points, and how thick it is. Here each becomes a tube of three sides, which every
// graphics card can trace: rays then meet a real strand, with light on all sides of it, and the Hair shader works out
// what a round one does with the light (shaders/HairScatter.h). U runs from root (0) to tip (1), V is a random number of the strand's
// own, and the tangent points along it, which is how the shader knows which way the hair runs.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshImport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr uint32_t kHasSegments = 1u, kHasPoints = 2u, kHasThickness = 4u;
        // The most triangles a file becomes: past this strands are left out, the rest drawn thicker for them (a full head at
        // this is about 60,000 strands of 16 pieces).
        constexpr uint64_t kMostTriangles = 6'000'000;
        // How far out a corner of the tube is, in strand radii: a three-sided tube then looks, on average over every side, as wide as
        // the round strand (a convex shape's average width is its outline over pi: 3 root 3 of its corners' distance).
        constexpr float kCorner = 2.f * 3.14159265f / (3.f * 1.7320508f);

        uint32_t Hash(uint32_t v)
        {
            v = v * 747796405u + 2891336453u;
            v = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
            return (v >> 22u) ^ v;
        }

        float3 AnyAcross(const float3& along)
        {
            return normalize(std::abs(along.y) < 0.9f ? cross(along, float3(0.f, 1.f, 0.f)) : cross(along, float3(1.f, 0.f, 0.f)));
        }
    }

    bool ImportHair(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
        {
            error = "the file can't be read";
            return false;
        }
        in.seekg(0, std::ios::end);
        const uint64_t size = uint64_t(in.tellg());
        in.seekg(0);
        std::array<char, 128> header{};
        in.read(header.data(), std::streamsize(header.size()));
        if (!in || std::memcmp(header.data(), "HAIR", 4) != 0)
        {
            error = "not a .hair file (it should start with HAIR)";
            return false;
        }
        const auto word = [&](size_t at) { uint32_t v; std::memcpy(&v, header.data() + at, 4); return v; };
        const uint32_t strands = word(4), points = word(8), flags = word(12), evenSegments = word(16);
        float evenThickness;
        std::memcpy(&evenThickness, header.data() + 20, 4);
        if (strands == 0 || points == 0 || (flags & kHasPoints) == 0)
        {
            error = "the file holds no strands";
            return false;
        }
        const uint64_t needed = 128 + ((flags & kHasSegments) ? uint64_t(strands) * 2 : 0) + uint64_t(points) * 12
            + ((flags & kHasThickness) ? uint64_t(points) * 4 : 0);
        if (size < needed)
        {
            error = "the file is cut short (" + std::to_string(size) + " bytes of " + std::to_string(needed) + ")";
            return false;
        }
        std::vector<uint16_t> segments;
        if (flags & kHasSegments)
        {
            segments.resize(strands);
            in.read(reinterpret_cast<char*>(segments.data()), std::streamsize(segments.size() * 2));
        }
        std::vector<float3> line(points);
        in.read(reinterpret_cast<char*>(line.data()), std::streamsize(line.size() * 12));
        std::vector<float> thickness;
        if (flags & kHasThickness)
        {
            thickness.resize(points);
            in.read(reinterpret_cast<char*>(thickness.data()), std::streamsize(thickness.size() * 4));
        }

        uint64_t pieces = 0;
        for (uint32_t s = 0; s < strands; ++s)
            pieces += segments.empty() ? evenSegments : segments[s];
        if (pieces + strands != points)
        {
            error = "the file's strands and points don't add up";
            return false;
        }
        const uint32_t every = uint32_t(std::max<uint64_t>((pieces * 6 + kMostTriangles - 1) / kMostTriangles, 1));
        if (every > 1)
            warnings.push_back("one strand in " + std::to_string(every) + " is kept (" + std::to_string(strands / every) + " of "
                + std::to_string(strands) + "), each drawn " + std::to_string(every) + " times as thick to cover as much.");

        mesh.slots.push_back({});
        mesh.slots[0].name = "Hair";
        mesh.slots[0].baseColor = float3(0.25f, 0.14f, 0.07f);
        mesh.slots[0].roughness = 0.3f;
        const size_t kept = size_t(points / every) + 64;
        mesh.positions.reserve(kept * 3);
        mesh.normals.reserve(kept * 3);
        mesh.uvs.reserve(kept * 3);
        mesh.tangents.reserve(kept * 3);
        mesh.indices.reserve(kept * 18);

        // (The files' up is z; ours is y.)
        const auto turned = [](const float3& p) { return float3(p.x, p.z, -p.y); };
        std::vector<float3> strand;
        std::vector<float> radius;
        uint32_t first = 0;
        for (uint32_t s = 0; s < strands; ++s)
        {
            const uint32_t count = (segments.empty() ? evenSegments : segments[s]) + 1;
            const uint32_t start = first;
            first += count;
            if (s % every != 0)
                continue;
            strand.clear();
            radius.clear();
            for (uint32_t i = 0; i < count; ++i)
            {
                const float3 p = turned(line[start + i]);
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || (!strand.empty() && length(p - strand.back()) < 1e-7f))
                    continue;
                strand.push_back(p);
                const float t = thickness.empty() ? evenThickness : thickness[start + i];
                radius.push_back(0.5f * float(every) * (t > 0.f && std::isfinite(t) ? t : 0.00007f));
            }
            if (strand.size() < 2)
                continue;
            float all = 0.f;
            for (size_t i = 1; i < strand.size(); ++i)
                all += length(strand[i] - strand[i - 1]);
            const float own = float(Hash(s) >> 8) / 16777216.f;
            const uint32_t base = uint32_t(mesh.positions.size());
            float3 across = AnyAcross(normalize(strand[1] - strand[0]));
            // (Each strand turned about itself at random, so their flat sides don't line up.)
            const float turn = 6.2831853f * float(Hash(s + 77u) >> 8) / 16777216.f;
            float gone = 0.f;
            for (size_t i = 0; i < strand.size(); ++i)
            {
                if (i > 0)
                    gone += length(strand[i] - strand[i - 1]);
                const float3 before = i > 0 ? normalize(strand[i] - strand[i - 1]) : normalize(strand[1] - strand[0]);
                const float3 after = i + 1 < strand.size() ? normalize(strand[i + 1] - strand[i]) : before;
                const float3 sum = before + after;
                const float3 along = dot(sum, sum) > 1e-6f ? normalize(sum) : after;
                // (Carried along the strand, turned no more than it bends.)
                const float3 flat = across - along * dot(across, along);
                across = dot(flat, flat) > 1e-8f ? normalize(flat) : AnyAcross(along);
                const float3 other = cross(along, across);
                for (uint32_t c = 0; c < 3; ++c)
                {
                    const float angle = turn + 6.2831853f * float(c) / 3.f;
                    const float3 out = across * std::cos(angle) + other * std::sin(angle);
                    mesh.positions.push_back(strand[i] + out * (radius[i] * kCorner));
                    mesh.normals.push_back(out);
                    mesh.uvs.push_back(float2(i + 1 == strand.size() ? 1.f : (all > 0.f ? gone / all : 0.f), own));
                    mesh.tangents.push_back(float4(along.x, along.y, along.z, 1.f));
                }
            }
            for (uint32_t i = 0; i + 1 < uint32_t(strand.size()); ++i)
                for (uint32_t c = 0; c < 3; ++c)
                {
                    const uint32_t a = base + i * 3 + c, b = base + i * 3 + (c + 1) % 3, d = a + 3, e = b + 3;
                    mesh.indices.insert(mesh.indices.end(), { a, b, e, a, e, d });
                }
        }
        if (mesh.indices.empty())
        {
            error = "every strand in the file is a single point";
            return false;
        }
        mesh.parts.push_back({ 0, uint32_t(mesh.indices.size()), 0 });
        ComputeBounds(mesh);
        return true;
    }
}

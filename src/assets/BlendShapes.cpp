// RayEngine - blend shapes.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/BlendShapes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace ray
{
    std::string PlainShapeName(const std::string& name)
    {
        std::string out;
        for (const char c : name)
            if (std::isalnum(static_cast<unsigned char>(c)))
                out += char(std::tolower(static_cast<unsigned char>(c)));
        auto shorten = [&](const std::string& word, char letter) {
            if (out.size() > word.size() && out.compare(out.size() - word.size(), word.size(), word) == 0)
            {
                out.resize(out.size() - word.size());
                out += letter;
            }
        };
        shorten("left", 'l');
        shorten("right", 'r');
        return out;
    }

    ShapeNames::ShapeNames(const std::vector<std::string>& names)
    {
        for (size_t i = 0; i < names.size(); ++i)
        {
            m_exact.try_emplace(names[i], int(i));
            m_plain.try_emplace(PlainShapeName(names[i]), int(i));
        }
    }

    int ShapeNames::Find(const std::string& name) const
    {
        if (const auto found = m_exact.find(name); found != m_exact.end())
            return found->second;
        const auto found = m_plain.find(PlainShapeName(name));
        return found != m_plain.end() ? found->second : -1;
    }

    void SampleShapes(const AnimationClip& clip, float time, bool loop, std::vector<float>& weights)
    {
        const size_t count = clip.shapes.size();
        weights.assign(count, 0.f);
        if (count == 0 || clip.frameCount == 0 || clip.shapeFrames.size() < size_t(clip.frameCount) * count)
            return;
        const float duration = clip.Duration();
        float t = std::isfinite(time) ? time : 0.f;
        if (loop && duration > 0.f)
        {
            t = std::fmod(t, duration);
            t += t < 0.f ? duration : 0.f;
        }
        const float frame = std::clamp(t, 0.f, duration) * clip.frameRate;
        const uint32_t first = std::min(uint32_t(frame), clip.frameCount - 1);
        const uint32_t second = std::min(first + 1, clip.frameCount - 1);
        const float blend = std::clamp(frame - float(first), 0.f, 1.f);
        const float* a = &clip.shapeFrames[size_t(first) * count];
        const float* b = &clip.shapeFrames[size_t(second) * count];
        for (size_t s = 0; s < count; ++s)
            weights[s] = a[s] + (b[s] - a[s]) * blend;
    }

    PackedShapes PackShapes(const MeshData& mesh)
    {
        PackedShapes packed;
        const size_t vertices = mesh.positions.size();
        const size_t shapes = std::min(mesh.shapes.size(), kMaxBlendShapes);
        if (mesh.shapePoints.size() != vertices)
            return packed;
        // Only the points a vertex uses, up to the last (a file's loose points move nothing seen).
        uint32_t points = 0;
        for (const uint32_t point : mesh.shapePoints)
            points = point == MeshData::kNoShapePoint ? points : std::max(points, point + 1);
        std::vector<uint32_t> start(size_t(points) + 1, 0);
        for (size_t s = 0; s < shapes; ++s)
            for (const BlendShape::Offset& o : mesh.shapes[s].offsets)
                if (o.point < points)
                    ++start[size_t(o.point) + 1];
        for (size_t p = 0; p < points; ++p)
            start[p + 1] += start[p];
        if (start.back() == 0)
            return packed;
        packed.points = points;
        packed.words.resize(vertices + points + 1 + size_t(start.back()) * 3);
        std::copy(mesh.shapePoints.begin(), mesh.shapePoints.end(), packed.words.begin());
        std::copy(start.begin(), start.end(), packed.words.begin() + ptrdiff_t(vertices));
        auto low = [](int16_t v) { return uint32_t(uint16_t(v)); };
        auto ten = [](int16_t v) { return uint32_t(int32_t(std::lround(float(v) / 32767.f * 511.f))) & 0x3FFu; };
        for (size_t s = 0; s < shapes; ++s)
            for (const BlendShape::Offset& o : mesh.shapes[s].offsets)
            {
                if (o.point >= points)
                    continue;
                uint32_t* entry = &packed.words[vertices + points + 1 + size_t(start[o.point]++) * 3];
                entry[0] = uint32_t(s) | (low(o.position[0]) << 16);
                entry[1] = low(o.position[1]) | (low(o.position[2]) << 16);
                entry[2] = ten(o.normal[0]) | (ten(o.normal[1]) << 10) | (ten(o.normal[2]) << 20);
            }
        return packed;
    }

    std::vector<std::pair<std::string, std::vector<std::string>>> GroupShapes(const std::vector<std::string>& names)
    {
        // "Mouth_Smile_L" and "mouthSmileLeft": "Mouth".
        auto firstWord = [](const std::string& name) {
            std::string word;
            for (size_t i = 0; i < name.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(name[i]);
                if (!std::isalpha(c) || (i > 0 && std::isupper(c) && !std::isupper(static_cast<unsigned char>(name[i - 1]))))
                    break;
                word += i == 0 ? char(std::toupper(c)) : char(c);
            }
            return word;
        };
        std::map<std::string, size_t> count;
        for (const std::string& name : names)
            ++count[firstWord(name)];
        std::vector<std::pair<std::string, std::vector<std::string>>> groups;
        std::vector<std::string> other;
        for (const std::string& name : names)
        {
            const std::string word = firstWord(name);
            if (word.empty() || count[word] < 3)
            {
                other.push_back(name);
                continue;
            }
            auto found = std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.first == word; });
            if (found == groups.end())
                found = groups.insert(groups.end(), { word, {} });
            found->second.push_back(name);
        }
        if (!other.empty())
            groups.push_back({ groups.empty() ? "Shapes" : "Other", std::move(other) });
        return groups;
    }
}

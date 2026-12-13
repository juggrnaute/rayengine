// RayEngine - which channel of a texture a single-value map is in, from its name.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/TextureChannels.h"

#include <algorithm>
#include <cctype>

namespace ray
{
    namespace
    {
        std::vector<std::string> NameWords(const std::string& fileName)
        {
            std::string stem = fileName;
            if (const size_t slash = stem.find_last_of("/\\"); slash != std::string::npos)
                stem = stem.substr(slash + 1);
            if (const size_t dot = stem.find_last_of('.'); dot != std::string::npos && dot > 0)
                stem = stem.substr(0, dot);
            std::vector<std::string> words;
            std::string word;
            auto end = [&] {
                if (!word.empty())
                    words.push_back(word);
                word.clear();
            };
            for (size_t i = 0; i < stem.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(stem[i]);
                if (!std::isalnum(c))
                {
                    end();
                    continue;
                }
                if (std::isupper(c) && i > 0 && std::islower(static_cast<unsigned char>(stem[i - 1])))
                    end();
                word.push_back(char(std::tolower(c)));
            }
            end();
            return words;
        }

        bool Has(const std::vector<std::string>& words, const char* w)
        {
            return std::find(words.begin(), words.end(), w) != words.end();
        }

        bool HasPair(const std::vector<std::string>& words, const char* a, const char* b)
        {
            for (size_t i = 0; i + 1 < words.size(); ++i)
                if (words[i] == a && words[i + 1] == b)
                    return true;
            return false;
        }
    }

    std::vector<std::string> TextureNameWords(const std::string& fileName) { return NameWords(fileName); }

    std::vector<ChannelPick> ChannelPicksForTexture(const std::string& fileName, const std::string& property)
    {
        const std::vector<std::string> words = NameWords(fileName);
        const bool roughnessOrMetallic = property == kRoughnessMapProperty || property == kMetallicMapProperty;
        std::vector<ChannelPick> picks;
        auto both = [&](uint8_t roughness, bool invertRoughness, uint8_t metallic) {
            const ChannelPick r{ kRoughnessMapProperty, roughness, invertRoughness };
            const ChannelPick m{ kMetallicMapProperty, metallic, false };
            if (property == kRoughnessMapProperty)
                picks = { r, m };
            else
                picks = { m, r };
        };
        // ORM and ARM (glTF's layout: occlusion red, roughness green, metallic blue).
        if (roughnessOrMetallic && (Has(words, "orm") || Has(words, "arm") || Has(words, "occlusionroughnessmetallic")
                || (HasPair(words, "occlusion", "roughness") && HasPair(words, "roughness", "metallic"))))
            both(1, false, 2);
        // A Mask Map: metallic red, occlusion green, detail mask blue, smoothness alpha.
        else if (roughnessOrMetallic && (Has(words, "maskmap") || HasPair(words, "mask", "map")))
            both(3, true, 0);
        else
        {
            const bool smooth = Has(words, "smoothness") || Has(words, "smooth") || Has(words, "gloss") || Has(words, "glossiness");
            picks.push_back({ property, 0, smooth && property == kRoughnessMapProperty });
        }
        return picks;
    }
}

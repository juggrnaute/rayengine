// RayEngine - texture packing B: a material's single-value maps in one texture.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/TexturePack.h"

#include "project/AssetMeta.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <iterator>
#include <set>

namespace fs = std::filesystem;

namespace ray
{
    std::string TexturePack::FileName() const
    {
        // FNV-1a over what decides the picture: each source's texture, content, channel, invert and place.
        uint64_t hash = 1469598103934665603ull;
        auto mix = [&](const void* data, size_t size) {
            const uint8_t* bytes = static_cast<const uint8_t*>(data);
            for (size_t i = 0; i < size; ++i)
            {
                hash ^= bytes[i];
                hash *= 1099511628211ull;
            }
        };
        for (const TexturePackSource& source : sources)
        {
            const std::string guid = source.guid.ToString();
            mix(guid.data(), guid.size());
            mix(&source.contentHash, sizeof(source.contentHash));
            const uint8_t bits[3] = { source.channel, uint8_t(source.invert ? 1 : 0), source.into };
            mix(bits, sizeof(bits));
        }
        const uint8_t zero = metallicMustBeZero ? 1 : 0;
        mix(&zero, 1);
        char name[64];
        std::snprintf(name, sizeof(name), "packed-%016llx-%u.dds", static_cast<unsigned long long>(hash), kTexturePackVersion);
        return name;
    }

    namespace
    {
        bool EndsWith(const std::string& text, const char* end)
        {
            const size_t n = std::char_traits<char>::length(end);
            return text.size() >= n && text.compare(text.size() - n, n, end) == 0;
        }

        // A map to pack, if its texture is one the compressor reads (an HDR picture, a missing one: drawn
        // from its source, as before).
        void AddSource(std::vector<TexturePackSource>& sources, const std::string& property, const MaterialValue& value,
            const TextureRecordFor& find)
        {
            if (value.texture.IsNull() || !find)
                return;
            const AssetRecord* record = find(value.texture);
            if (!record || record->type != AssetType::Texture || record->contentHash == 0 || !CanCompressTexture(record->path))
                return;
            TexturePackSource source;
            source.property = property;
            source.path = record->path;
            source.file = record->file;
            source.guid = record->guid;
            source.contentHash = record->TextureHash();
            source.import = record->textureImport;
            source.channel = value.channel & 3u;
            source.invert = value.invert;
            sources.push_back(source);
        }

        bool FinishPack(std::vector<TexturePackSource> sources, bool metallicMustBeZero, TexturePack& pack);
    }

    std::string TexturePack::Description() const
    {
        if (sources.empty())
            return "(packed: nothing)";
        // What the sources' paths start with, cut back to a word's end ("T_Rock_ORM.png" and
        // "T_Rock_Height.png": "T_Rock"; only a folder: the folder); the first source's name without its
        // extension when they share nothing.
        std::string shared = sources[0].path;
        for (const TexturePackSource& source : sources)
        {
            size_t n = 0;
            while (n < shared.size() && n < source.path.size() && shared[n] == source.path[n])
                ++n;
            shared.resize(n);
        }
        if (sources.size() > 1)
        {
            const size_t cut = shared.find_last_of("/_- .");
            shared.resize(cut == std::string::npos ? 0 : cut);
        }
        const size_t slash = shared.find_last_of('/');
        if (shared.empty() || (slash != std::string::npos && slash + 1 >= shared.size()))
        {
            shared = sources[0].path;
            if (const size_t dot = shared.find_last_of('.'); dot != std::string::npos && dot > shared.find_last_of('/') + 1)
                shared.resize(dot);
        }
        while (!shared.empty() && (shared.back() == '_' || shared.back() == '-' || shared.back() == ' ' || shared.back() == '/'))
            shared.pop_back();
        // What's in it, by slot.
        std::string kinds;
        for (const TexturePackSource& source : sources)
        {
            const std::string kind = EndsWith(source.property, "RoughnessMap") ? "Roughness"
                                   : EndsWith(source.property, "MetallicMap")  ? "Metallic"
                                   : EndsWith(source.property, "HeightMap")    ? "Height"
                                   : EndsWith(source.property, "OpacityMap")   ? "Opacity"
                                                                               : source.property;
            kinds += (kinds.empty() ? "" : ", ") + kind;
        }
        return shared + " (packed: " + kinds + ")";
    }

    bool PlanTexturePack(const ShaderHeader& header, const MaterialValues& values, const TextureRecordFor& find, TexturePack& pack)
    {
        std::vector<TexturePackSource> sources;
        for (const ShaderProperty& property : header.properties)
            if (property.type == ShaderPropertyType::Texture && property.channel && !property.engine)
                AddSource(sources, property.name, ValueOf(values, property), find);
        // A uniform metallic becomes the shader's number that its map takes over (Metallic
        // ignoredWith(MetallicMap)); without one, only a zero can be dropped.
        bool mustBeZero = true;
        for (const TexturePackSource& source : sources)
            if (EndsWith(source.property, "MetallicMap"))
                for (const ShaderProperty& property : header.properties)
                    if (property.ignoredWith == source.property && property.type == ShaderPropertyType::Float)
                        mustBeZero = false;
        return FinishPack(std::move(sources), mustBeZero, pack);
    }

    std::vector<TexturePack> PlanTexturePacks(const ShaderHeader& header, const MaterialValues& values, const TextureRecordFor& find)
    {
        std::vector<TexturePack> packs;
        TexturePack pack;
        if (PlanTexturePack(header, values, find, pack))
            packs.push_back(pack);
        if (header.terrain)
            for (int layer = 0; layer < kTerrainLayers; ++layer)
            {
                // (In the order PlanTerrainLayerPack takes them: roughness, metallic, height.)
                std::vector<TexturePackSource> sources;
                for (const char* field : { "RoughnessMap", "MetallicMap", "HeightMap" })
                {
                    const std::string name = TerrainLayerProperty(layer, field);
                    const ShaderProperty* property = header.Find(name);
                    if (property && property->type == ShaderPropertyType::Texture && property->channel)
                        AddSource(sources, name, ValueOf(values, *property), find);
                }
                if (FinishPack(std::move(sources), true, pack))   // (a layer's metallic without a map: 0)
                    packs.push_back(pack);
            }
        return packs;
    }

    bool PlanTerrainLayerPack(const Json::Value& layer, const TextureRecordFor& find, TexturePack& pack)
    {
        std::vector<TexturePackSource> sources;
        static const char* kProperties[] = { "RoughnessMap", "MetallicMap", "HeightMap" };
        for (int i = 0; i < 3; ++i)
        {
            const std::string field = kTerrainLayerPackedFields[i];
            const std::optional<Guid> guid = layer.isObject() && layer[field].isString() ? Guid::Parse(layer[field].asString()) : std::nullopt;
            if (!guid)
                continue;
            const Json::Value& named = layer[field + "Channel"];
            const std::string channel = named.isString() ? named.asString() : std::string("Red");
            const uint8_t index = channel == "Green" ? 1 : channel == "Blue" ? 2 : channel == "Alpha" ? 3 : 0;
            const bool invert = layer[field + "Invert"].isBool() && layer[field + "Invert"].asBool();
            AddSource(sources, kProperties[i], MaterialValue::MakeTexture(*guid, index, invert), find);
        }
        return FinishPack(std::move(sources), true, pack);
    }

    namespace
    {
    bool FinishPack(std::vector<TexturePackSource> sources, bool metallicMustBeZero, TexturePack& pack)
    {
        pack = {};
        if (sources.empty() || sources.size() > 4)
            return false;
        pack.metallicMustBeZero = metallicMustBeZero;
        // Height in alpha (BC7 keeps alpha most apart: height's steps show as parallax banding); the
        // others red, green, blue in order.
        bool used[4] = {};
        for (TexturePackSource& source : sources)
            if (EndsWith(source.property, "HeightMap"))
            {
                source.into = 3;
                used[3] = true;
            }
        // (An opacity map there where there's no height: its edges are what shows.)
        TexturePackSource* opacity = nullptr;
        for (TexturePackSource& source : sources)
            if (!used[3] && EndsWith(source.property, "OpacityMap"))
            {
                opacity = &source;
                source.into = 3;
                used[3] = true;
            }
        for (TexturePackSource& source : sources)
        {
            if (EndsWith(source.property, "HeightMap") || &source == opacity)
                continue;
            uint8_t free = 0;
            while (free < 4 && used[free])
                ++free;
            source.into = free;
            used[free] = true;
        }
        pack.sources = std::move(sources);
        return true;
    }
    }

    TextureImage PackTextureImages(const std::vector<TexturePackImage>& inputs)
    {
        TextureImage out;
        for (const TexturePackImage& input : inputs)
            if (input.image)
            {
                out.width = std::max(out.width, input.image->width);
                out.height = std::max(out.height, input.image->height);
            }
        if (out.width <= 0 || out.height <= 0)
            return {};
        out.rgba.assign(size_t(out.width) * size_t(out.height) * 4, 255);
        for (const TexturePackImage& input : inputs)
        {
            const TextureImage* image = input.image;
            if (!image || image->width <= 0 || image->height <= 0)
                continue;
            const int channel = input.channel & 3, into = input.into & 3;
            auto at = [&](int x, int y) {
                x = std::clamp(x, 0, image->width - 1);
                y = std::clamp(y, 0, image->height - 1);
                return float(image->rgba[(size_t(y) * size_t(image->width) + size_t(x)) * 4 + size_t(channel)]);
            };
            const bool same = image->width == out.width && image->height == out.height;
            for (int y = 0; y < out.height; ++y)
                for (int x = 0; x < out.width; ++x)
                {
                    float v;
                    if (same)
                        v = at(x, y);
                    else
                    {
                        // (Smoothly stretched: the texel centres' places in the smaller picture.)
                        const float sx = (float(x) + 0.5f) * float(image->width) / float(out.width) - 0.5f;
                        const float sy = (float(y) + 0.5f) * float(image->height) / float(out.height) - 0.5f;
                        const int x0 = int(std::floor(sx)), y0 = int(std::floor(sy));
                        const float fx = sx - float(x0), fy = sy - float(y0);
                        v = (at(x0, y0) * (1.f - fx) + at(x0 + 1, y0) * fx) * (1.f - fy)
                          + (at(x0, y0 + 1) * (1.f - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
                    }
                    if (input.invert)
                        v = 255.f - v;
                    out.rgba[(size_t(y) * size_t(out.width) + size_t(x)) * 4 + size_t(into)] = uint8_t(std::clamp(v + 0.5f, 0.f, 255.f));
                }
        }
        return out;
    }

    fs::path TexturePackLayoutPath(const fs::path& packedFile)
    {
        fs::path path = packedFile;
        path.replace_extension(".json");
        return path;
    }

    std::string FormatTexturePackLayout(const TexturePackLayout& layout)
    {
        Json::Value root(Json::objectValue);
        Json::Value channels(Json::arrayValue);
        for (int channel : layout.channels)
            channels.append(channel);
        root["channels"] = channels;
        if (layout.metallic >= 0.f)
            root["metallic"] = layout.metallic;
        root["oneChannel"] = layout.oneChannel;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        return Json::writeString(builder, root);
    }

    bool ParseTexturePackLayout(const std::string& text, TexturePackLayout& layout)
    {
        layout = {};
        Json::Value root;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        std::string error;
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &error) || !root.isObject() || !root["channels"].isArray())
            return false;
        for (const Json::Value& channel : root["channels"])
            layout.channels.push_back(channel.isInt() ? std::clamp(channel.asInt(), -1, 3) : 0);
        if (root["metallic"].isNumeric())
            layout.metallic = std::clamp(root["metallic"].asFloat(), 0.f, 1.f);
        layout.oneChannel = root["oneChannel"].isBool() && root["oneChannel"].asBool();
        return true;
    }

    bool PackTextureFile(const TexturePack& pack, const fs::path& assetsFolder, const fs::path& destination, std::string& error,
        unsigned threads)
    {
        // Each texture read once (an ORM giving roughness and metallic is one read).
        std::vector<std::pair<Guid, TextureImage>> images;
        std::vector<TexturePackImage> inputs;
        for (const TexturePackSource& source : pack.sources)
        {
            auto found = std::find_if(images.begin(), images.end(), [&](const auto& image) { return image.first == source.guid; });
            if (found == images.end())
            {
                const fs::path file = source.file.empty() ? assetsFolder / FromUtf8(source.path) : source.file;
                std::vector<uint8_t> bytes;
                {
                    // (Closed at once: open, Windows won't let the file move while the pack is made.)
                    std::ifstream in(file, std::ios::binary);
                    bytes.assign(std::istreambuf_iterator<char>(in), {});
                }
                TextureImage image;
                if (bytes.empty())
                {
                    error = "couldn't read " + source.path;
                    return false;
                }
                if (!DecodeTextureImage(bytes, image, error))
                {
                    error = source.path + ": " + error;
                    return false;
                }
                ApplyTextureImport(image, source.import, TextureUse::Data);
                images.emplace_back(source.guid, std::move(image));
            }
        }
        auto imageOf = [&](const TexturePackSource& source) {
            return &std::find_if(images.begin(), images.end(), [&](const auto& i) { return i.first == source.guid; })->second;
        };
        // A metallic map that is one value everywhere (within two steps of 255: a JPG's noise) is dropped,
        // its value used instead, where the material can take it (TexturePack::metallicMustBeZero).
        TexturePackLayout layout;
        layout.channels.assign(pack.sources.size(), 0);
        std::vector<bool> dropped(pack.sources.size(), false);
        for (size_t i = 0; i < pack.sources.size(); ++i)
        {
            const TexturePackSource& source = pack.sources[i];
            if (!EndsWith(source.property, "MetallicMap") || pack.sources.size() < 2)
                continue;
            const TextureImage* image = imageOf(source);
            int low = 255, high = 0;
            double sum = 0.0;
            for (size_t p = source.channel & 3u; p < image->rgba.size(); p += 4)
            {
                const int v = source.invert ? 255 - image->rgba[p] : image->rgba[p];
                low = std::min(low, v);
                high = std::max(high, v);
                sum += v;
            }
            const size_t count = image->rgba.size() / 4;
            if (count == 0 || high - low > 2 || (pack.metallicMustBeZero && high > 2))
                continue;
            dropped[i] = true;
            layout.metallic = pack.metallicMustBeZero ? 0.f : float(sum / double(count) / 255.0);
        }
        size_t kept = 0;
        for (size_t i = 0; i < pack.sources.size(); ++i)
            kept += dropped[i] ? 0 : 1;
        // One map left: in red, alone (BC4, half the memory); else where the plan put each.
        layout.oneChannel = kept == 1;
        for (size_t i = 0; i < pack.sources.size(); ++i)
        {
            const TexturePackSource& source = pack.sources[i];
            if (dropped[i])
            {
                layout.channels[i] = -1;
                continue;
            }
            const uint8_t into = layout.oneChannel ? 0 : source.into;
            layout.channels[i] = into;
            inputs.push_back({ imageOf(source), source.channel, source.invert, into });
        }
        const TextureImage packed = PackTextureImages(inputs);
        if (packed.rgba.empty())
        {
            error = "nothing to pack";
            return false;
        }
        const std::vector<uint8_t> dds = CompressTexture(packed, TextureUse::Data, threads, kTextureSizeLambda, layout.oneChannel);
        std::error_code ec;
        fs::create_directories(destination.parent_path(), ec);
        // The layout first: a packed texture that's there always has its layout beside it.
        if (!WriteTextFile(TexturePackLayoutPath(destination), FormatTexturePackLayout(layout)))
        {
            error = "couldn't write " + ToUtf8(TexturePackLayoutPath(destination));
            return false;
        }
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
        return true;
    }
}

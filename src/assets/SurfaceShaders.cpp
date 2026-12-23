// RayEngine - the surface shaders the engine knows, their property blocks, and the generated HLSL.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/SurfaceShaders.h"
#include "project/ContentFiles.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <sstream>

namespace ray
{
    const Guid kStandardShader = *Guid::Parse("a4ee46f5419c42d494a2393cafcc37ab");
    const Guid kTransparentShader = *Guid::Parse("fbe6a6799fc343deb7c4cc9b56ef4bf9");
    const Guid kTranslucentShader = *Guid::Parse("9000e77f6cae4300b7c7070eff8531ee");
    const Guid kDecalShader = *Guid::Parse("20e367e10a434e9d8840f24b96c13824");
    const Guid kGrassShader = *Guid::Parse("4cba2b6261a549cda8925da18a82dac0");
    const Guid kWaterSimpleShader = *Guid::Parse("189144b505254b0fba61ac525ba7f238");
    const Guid kWaterRealisticShader = *Guid::Parse("0257e6da404a40329ae372a581c6c708");
    const Guid kSkyAtmosphereShader = *Guid::Parse("50552da7df9f439fa69432487c9661d1");
    const Guid kCloudsSimpleShader = *Guid::Parse("b2e3ed387a6d41aa81b42ca9577eedee");
    const Guid kWeatherShader = *Guid::Parse("93dcf5e2417449c3997ccb2dc26d1176");
    const Guid kCloudsShader = *Guid::Parse("a039c286b0e847c7824b5b5a15193282");
    const Guid kParticlesSharpShader = *Guid::Parse("ed39c4b108f04c068442388ed76e68ec");
    const Guid kParticlesSoftShader = *Guid::Parse("f35b94cb6ae041699cd1e1501c583a47");
    const Guid kParticlesSolidShader = *Guid::Parse("5b0d7c2e91a34f6e8c41d2f07a9e3b16");
    const Guid kClothShader = *Guid::Parse("c10748d2e5b94f3f9a6d1f0b3e87a254");
    const Guid kHairShader = *Guid::Parse("8d3b60c7e2f94a15b7c4d1096a5ef328");
    const Guid kHairSimpleShader = *Guid::Parse("3e9f51b7a4c84d06b2d18c7f60a5e94d");
    const Guid kSkinShader = *Guid::Parse("5c1aa2e0f6d74b1e9d3870c4be6f1927");
    const Guid kEyeShader = *Guid::Parse("e7e0b1c25d3a4c6f8b9e0a4d7c1f6235");
    const Guid kMistShader = *Guid::Parse("5e0c7d3ab1f24986a4d2f7c81b6e930d");
    const Guid kTerrainShader = *Guid::Parse("6f3b2a9c1d7e4f0a8b5c2e9d4a7f1b3c");

    Guid ComponentOwnShader(const std::string& componentType)
    {
        return componentType == "Sky" ? kSkyAtmosphereShader
            : componentType == "Clouds" ? kCloudsSimpleShader   // (2026-10-26: the flat one; the volumetric Clouds a choice)
            : componentType == "Water" ? kWaterSimpleShader
            : componentType == "ParticleEmitter" ? kParticlesSharpShader
            : componentType == "Terrain" ? kTerrainShader
            : componentType == "SurfaceEffect" ? kWeatherShader   // (rain and snow: what most scenes want one for)
                                       : Guid();
    }

    namespace
    {
        // The library's order in the Shader list (2026-10-14): Standard (number 0, what an
        // empty block runs), Transparent, Translucent; any other library shader after them, by
        // file name.
        int LibraryRank(const Guid& id)
        {
            static const Guid order[] = {
                kStandardShader,
                kTransparentShader,
                kTranslucentShader,
            };
            for (int i = 0; i < int(std::size(order)); ++i)
                if (order[i] == id)
                    return i;
            return int(std::size(order));
        }
    }

    MaterialValue DefaultValue(const ShaderProperty& property)
    {
        MaterialValue value;
        value.type = property.type;
        if (property.type != ShaderPropertyType::Texture)
            value.number = property.defaults;
        return value;
    }

    MaterialValue ValueOf(const MaterialValues& values, const ShaderProperty& property)
    {
        const auto found = values.find(property.name);
        if (found == values.end())
            return DefaultValue(property);
        auto number = [](ShaderPropertyType t) { return t == ShaderPropertyType::Float || t == ShaderPropertyType::Toggle; };
        if (found->second.type != property.type && !(number(found->second.type) && number(property.type)))
            return DefaultValue(property);   // (a same-named property of another type, from another shader)
        MaterialValue value = found->second;
        value.type = property.type;
        if (property.type == ShaderPropertyType::Float && property.hasRange)
            value.number.x = std::clamp(value.number.x, property.min, property.max);
        if (property.type == ShaderPropertyType::Toggle)
            value.number.x = value.number.x != 0.f ? 1.f : 0.f;
        return value;
    }

    namespace
    {
        // A `Name(` that starts a word (not "IsLean(" or a comment's "Lean (").
        bool DefinesFunction(const std::string& text, const std::string& name)
        {
            const std::string call = name + "(";
            for (size_t at = text.find(call); at != std::string::npos; at = text.find(call, at + 1))
                if (at == 0 || !(std::isalnum(static_cast<unsigned char>(text[at - 1])) || text[at - 1] == '_'))
                    return true;
            return false;
        }

        // `lean` and `deform` against the functions the file has: a keyword without its function
        // would break every pass's compile (the generated code calls it), so it's dropped, with a
        // warning; a function without its keyword isn't used, and the Console says so.
        void CheckMovingFunctions(const std::string& who, const std::string& text, ShaderHeader& header, std::vector<std::string>& warnings)
        {
            struct Moving { const char* function; const char* keyword; bool* flag; };
            for (const Moving& m : { Moving{ "Lean", "lean", &header.lean }, Moving{ "Deform", "deform", &header.deform } })
            {
                const bool has = DefinesFunction(text, m.function);
                if (!*m.flag && has)
                    warnings.push_back(who + ": it has a " + m.function + " function, but no `" + m.keyword + "` on its [Shader] line, so it isn't used");
                if (*m.flag && !has)
                {
                    warnings.push_back(who + ": `" + m.keyword + "` is on its [Shader] line, but it has no " + m.function + " function; it is ignored");
                    *m.flag = false;
                }
            }
        }
    }

    void SurfaceShaderLibrary::Load(const std::filesystem::path& folder, const std::string& includePrefix, std::vector<std::string>& warnings)
    {
        m_shaders.clear();
        std::vector<std::filesystem::path> files;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(folder, ec))
        {
            const std::string name = entry.path().filename().string();
            if (entry.is_regular_file(ec) && name.size() > 13 && name.substr(name.size() - 13) == ".surface.hlsl")
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.filename().string() < b.filename().string(); });
        for (const std::filesystem::path& file : files)
        {
            std::ifstream in(file, std::ios::binary);
            std::stringstream text;
            text << in.rdbuf();
            SurfaceShader shader;
            std::vector<std::string> errors;
            if (!ParseShaderHeader(text.str(), shader.header, errors))
            {
                for (const std::string& error : errors)
                    warnings.push_back(file.filename().string() + ", " + error);
                continue;
            }
            std::vector<uint32_t> words;
            if (!PropertyWords(shader.header, words))
            {
                warnings.push_back(file.filename().string() + ": its properties take more than "
                    + std::to_string(kSurfaceBlockWords - kSurfaceEngineWords) + " numbers (a color is 3); left out");
                continue;
            }
            CheckMovingFunctions(file.filename().string(), text.str(), shader.header, warnings);
            shader.include = includePrefix + file.filename().string();
            m_shaders.push_back(std::move(shader));
        }
        std::stable_sort(m_shaders.begin(), m_shaders.end(),
            [](const SurfaceShader& a, const SurfaceShader& b) { return LibraryRank(a.header.id) < LibraryRank(b.header.id); });
    }

    void SurfaceShaderLibrary::AddProjectShaders(const std::vector<ProjectShaderFile>& files, std::vector<std::string>& warnings)
    {
        std::vector<ProjectShaderFile> sorted = files;
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.asset < b.asset; });
        for (const ProjectShaderFile& file : sorted)
        {
            std::string text;
            ContentFiles::ReadText(file.file, text);   // (a built game's from its pack)
            SurfaceShader shader;
            std::vector<std::string> errors;
            if (!ParseShaderHeader(text, shader.header, errors))
            {
                for (const std::string& error : errors)
                    warnings.push_back(file.asset + ", " + error);
                continue;
            }
            std::vector<uint32_t> words;
            if (!PropertyWords(shader.header, words))
            {
                warnings.push_back(file.asset + ": its properties take more than " + std::to_string(kSurfaceBlockWords - kSurfaceEngineWords)
                    + " numbers (a colour is 3); left out");
                continue;
            }
            CheckMovingFunctions(file.asset, text, shader.header, warnings);
            shader.header.id = file.guid;
            shader.asset = file.asset;
            shader.include = file.file.generic_string();
            m_shaders.push_back(std::move(shader));
        }
    }

    std::string DuplicateShaderText(const std::string& text, const std::string& name)
    {
        return ShaderTextWithName(text, name, false);
    }

    std::string ShaderTextWithName(const std::string& text, const std::string& name, bool keepId)
    {
        std::string out;
        size_t start = 0;
        bool done = false;
        while (start < text.size())
        {
            size_t end = text.find('\n', start);
            end = end == std::string::npos ? text.size() : end + 1;
            std::string line = text.substr(start, end - start);
            start = end;
            const size_t tag = line.find("[Shader]");
            if (!done && tag != std::string::npos && line.find("//") < tag)
            {
                // Rebuild the line: the new name, no id, the rest (the model) as it was.
                std::string eol;
                while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
                {
                    eol.insert(eol.begin(), line.back());
                    line.pop_back();
                }
                std::string rest = line.substr(tag + 8);
                auto removeQuoted = [&](const std::string& key) {
                    const size_t at = rest.find(key + " \"");
                    if (at == std::string::npos)
                        return;
                    const size_t close = rest.find('"', at + key.size() + 2);
                    if (close != std::string::npos)
                        rest.erase(at, close + 1 - at);
                };
                removeQuoted("name");
                if (!keepId)
                    removeQuoted("id");
                std::string tail;
                for (size_t i = 0; i < rest.size(); ++i)
                    if (!(rest[i] == ' ' && (tail.empty() || tail.back() == ' ')))
                        tail += rest[i];
                while (!tail.empty() && tail.back() == ' ')
                    tail.pop_back();
                line = line.substr(0, tag) + "[Shader] name \"" + name + "\"" + (tail.empty() ? "" : " " + tail) + eol;
                done = true;
            }
            out += line;
        }
        return out;
    }

    int SurfaceShaderLibrary::IndexOf(const Guid& id) const
    {
        for (size_t i = 0; i < m_shaders.size(); ++i)
            if (m_shaders[i].header.id == id)
                return int(i);
        return -1;
    }

    const SurfaceShader* SurfaceShaderLibrary::Find(const Guid& id) const
    {
        const int i = IndexOf(id);
        return i >= 0 ? &m_shaders[size_t(i)] : nullptr;
    }

    int SurfaceShaderLibrary::StandardIndex() const
    {
        return IndexOf(kStandardShader);
    }

    bool PropertyWords(const ShaderHeader& header, std::vector<uint32_t>& words)
    {
        words.clear();
        uint32_t next = kSurfaceEngineWords;   // (word 0: the shader's number; word 1: the Alpha Clip)
        for (const ShaderProperty& p : header.properties)
        {
            words.push_back(next);
            next += p.type == ShaderPropertyType::Color ? 3u : 1u;
        }
        return next <= kSurfaceBlockWords;
    }

    SurfaceBlock SkyMapBlock(const ShaderHeader& header, const SurfaceBlock& block)
    {
        SurfaceBlock map = block;
        std::vector<uint32_t> words;
        if (!PropertyWords(header, words))
            return map;
        for (size_t i = 0; i < header.properties.size(); ++i)
            if (header.properties[i].detail)
                for (uint32_t w = 0; w < (header.properties[i].type == ShaderPropertyType::Color ? 3u : 1u); ++w)
                    map[words[i] + w] = 0;
        return map;
    }

    SurfaceBlock FillSurfaceBlock(int shaderIndex, const ShaderHeader& header, const MaterialValues& values,
        const std::function<int(const ShaderProperty&, const MaterialValue&)>& textureIndex)
    {
        SurfaceBlock block{};
        block[0] = uint32_t(std::max(shaderIndex, 0));
        std::vector<uint32_t> words;
        if (!PropertyWords(header, words))
            return block;
        auto put = [&](uint32_t word, float value) { std::memcpy(&block[word], &value, sizeof(float)); };
        for (size_t i = 0; i < header.properties.size(); ++i)
        {
            const ShaderProperty& p = header.properties[i];
            const MaterialValue value = ValueOf(values, p);
            const uint32_t w = words[i];
            switch (p.type)
            {
            case ShaderPropertyType::Texture:
            {
                const int index = value.texture.IsNull() || !textureIndex ? -1 : textureIndex(p, value);
                const int32_t word = p.channel ? TextureWord(index, value.channel, value.invert) : TextureWord(index);
                std::memcpy(&block[w], &word, sizeof(int32_t));
                break;
            }
            case ShaderPropertyType::Color:
                put(w, value.number.x);
                put(w + 1, value.number.y);
                put(w + 2, value.number.z);
                break;
            case ShaderPropertyType::Toggle:
                block[w] = value.number.x != 0.f ? 1u : 0u;
                break;
            case ShaderPropertyType::Float:
            default:
                put(w, value.number.x);
                break;
            }
        }
        return block;
    }

    std::vector<SurfaceBlock> PlaceSurfaceBlocks(const std::vector<std::pair<uint32_t, SurfaceBlock>>& numbered)
    {
        uint32_t count = 1;
        for (const auto& [number, block] : numbered)
            count = std::max(count, number + 1);
        std::vector<SurfaceBlock> placed(count, SurfaceBlock{});
        for (const auto& [number, block] : numbered)
            placed[number] = block;
        return placed;
    }

    bool UpdateBlockInPlace(int shaderIndex, const ShaderHeader& header, const MaterialValues& current,
        const MaterialValues& next, SurfaceBlock& block)
    {
        if (block[0] != uint32_t(std::max(shaderIndex, 0)) || MaterialEmits(header, current) != MaterialEmits(header, next))
            return false;
        std::vector<uint32_t> words;
        if (!PropertyWords(header, words))
            return false;
        // A texture, or the channel a single-value map reads, changed: the full update (which also
        // decides again what's packed, TexturePack.h). Unchanged, its word is kept as it is (a packed
        // map's points at the packed texture's channel, not the one the material names).
        for (const ShaderProperty& p : header.properties)
            if (p.type == ShaderPropertyType::Texture)
            {
                const MaterialValue a = ValueOf(current, p), b = ValueOf(next, p);
                if (a.texture != b.texture || (p.channel && (a.channel != b.channel || a.invert != b.invert)))
                    return false;
            }
        const SurfaceBlock old = block;
        block = FillSurfaceBlock(shaderIndex, header, next, [&](const ShaderProperty& p, const MaterialValue&) {
            for (size_t i = 0; i < header.properties.size(); ++i)
                if (header.properties[i].name == p.name)
                {
                    int32_t word;
                    std::memcpy(&word, &old[words[i]], sizeof(word));
                    return TextureWordIndex(word);
                }
            return -1;
        });
        for (size_t i = 0; i < header.properties.size(); ++i)
        {
            const ShaderProperty& p = header.properties[i];
            if (p.type == ShaderPropertyType::Texture)
                block[words[i]] = old[words[i]];   // (as it was: index, channel and invert)
            // A number its map takes over, while the map is set: as it was (a packed uniform metallic's
            // value stands in it, TexturePack.h; the Inspector greys the number out meanwhile).
            else if (!p.ignoredWith.empty() && p.type == ShaderPropertyType::Float)
                if (const ShaderProperty* map = header.Find(p.ignoredWith); map && !ValueOf(next, *map).texture.IsNull())
                    block[words[i]] = old[words[i]];
        }
        block[1] = old[1];   // (the Alpha Clip and Ignore Surface Effect: the material's, not properties)
        return true;
    }

    namespace
    {
        // Every property `marked` above zero (and at least one marked).
        bool AllMarkedAbove(const ShaderHeader& header, const MaterialValues& values, bool ShaderProperty::*marked)
        {
            bool any = false;
            for (const ShaderProperty& p : header.properties)
            {
                if (!(p.*marked))
                    continue;
                any = true;
                const MaterialValue value = ValueOf(values, p);
                const bool above = p.type == ShaderPropertyType::Color
                    ? (value.number.x > 0.f || value.number.y > 0.f || value.number.z > 0.f)
                    : value.number.x > 0.f;
                if (!above)
                    return false;
            }
            return any;
        }
    }

    bool ParticlesLit(const ShaderHeader& header, const MaterialValues& values)
    {
        return header.model == ShadingModel::Particles && AllMarkedAbove(header, values, &ShaderProperty::lit);
    }

    bool MaterialEmits(const ShaderHeader& header, const MaterialValues& values)
    {
        bool any = false;
        for (const ShaderProperty& p : header.properties)
        {
            if (!p.emission)
                continue;
            any = true;
            const MaterialValue value = ValueOf(values, p);
            const bool above = p.type == ShaderPropertyType::Color
                ? (value.number.x > 0.f || value.number.y > 0.f || value.number.z > 0.f)
                : value.number.x > 0.f;
            if (!above)
                return false;
        }
        return any;
    }

    namespace
    {
        std::string Number(float v)
        {
            std::ostringstream out;
            out.precision(9);
            out << v;
            std::string s = out.str();
            if (s.find_first_of(".eE") == std::string::npos)
                s += ".0";
            return s;
        }

        std::string Fallback(TextureFallback fallback)
        {
            switch (fallback)
            {
            case TextureFallback::Black: return "float4(0.0, 0.0, 0.0, 1.0)";
            case TextureFallback::FlatNormal: return "float4(0.5, 0.5, 1.0, 1.0)";
            case TextureFallback::White:
            default: return "float4(1.0, 1.0, 1.0, 1.0)";
            }
        }

        const char* ModelMacro(ShadingModel model)
        {
            switch (model)
            {
            case ShadingModel::Translucent: return "SHADING_MODEL_TRANSLUCENT";
            case ShadingModel::Cloth: return "SHADING_MODEL_CLOTH";
            case ShadingModel::Hair: return "SHADING_MODEL_HAIR";
            case ShadingModel::HairSimple: return "SHADING_MODEL_HAIR_SIMPLE";
            case ShadingModel::Skin: return "SHADING_MODEL_SKIN";
            case ShadingModel::Transparent: return "SHADING_MODEL_TRANSPARENT";
            case ShadingModel::Standard:
            default: return "SHADING_MODEL_STANDARD";
            }
        }
    }

    bool ShaderMoves(const ShaderHeader& header, const MaterialValues& values)
    {
        if (!header.animated)
            return false;
        for (const ShaderProperty& property : header.properties)
            if (property.motion && ValueOf(values, property).number.x == 0.f)
                return false;
        return true;
    }

    int MeshShaderIndex(const SurfaceShaderLibrary& library, const Guid& shader)
    {
        const int index = library.IndexOf(shader);
        // (A Decal shader's material keeps its own: Decal components read its block; a mesh with it is
        // drawn plain, RunSurfaceShader below.)
        if (index < 0 || (!IsSurfaceModel(library.Shaders()[size_t(index)].header.model)
                             && library.Shaders()[size_t(index)].header.model != ShadingModel::Decal))
            return library.StandardIndex();
        return index;
    }

    std::vector<ComputeTextureSlot> ComputeTextureSlots(const std::vector<SurfaceShader>& shaders, std::vector<std::string>* warnings)
    {
        std::vector<ComputeTextureSlot> slots;
        for (size_t i = 0; i < shaders.size(); ++i)
        {
            if (shaders[i].header.model != ShadingModel::Compute)
                continue;
            const std::vector<ComputeTexture>& textures = shaders[i].header.computeTextures;
            for (size_t t = 0; t < textures.size(); ++t)
            {
                if (textures[t].format == ComputeFormat::R32UI)
                    continue;
                bool taken = false;
                for (const ComputeTextureSlot& slot : slots)
                    taken = taken || slot.name == textures[t].name;
                if (taken)
                {
                    if (warnings)
                        warnings->push_back("Compute shader " + shaders[i].header.name + ": another Compute shader has a texture called "
                            + textures[t].name + "; ComputeTexture(" + textures[t].name + ") reads that one (give this one another name)");
                    continue;
                }
                if (slots.size() == kComputeBufferWord)
                {
                    if (warnings)
                        warnings->push_back("Compute shaders: more than " + std::to_string(kComputeBufferWord)
                            + " textures; the rest can't be read with ComputeTexture");
                    return slots;
                }
                slots.push_back({ i, t, textures[t].name });
            }
        }
        return slots;
    }

    std::vector<ComputeTextureSlot> ComputeBufferSlots(const std::vector<SurfaceShader>& shaders, std::vector<std::string>* warnings)
    {
        constexpr size_t most = kSurfaceBlockWords - kComputeBufferWord;
        std::vector<ComputeTextureSlot> slots;
        for (size_t i = 0; i < shaders.size(); ++i)
        {
            if (shaders[i].header.model != ShadingModel::Compute)
                continue;
            const std::vector<ComputeBuffer>& buffers = shaders[i].header.computeBuffers;
            for (size_t b = 0; b < buffers.size(); ++b)
            {
                if (std::any_of(slots.begin(), slots.end(), [&](const ComputeTextureSlot& slot) { return slot.name == buffers[b].name; }))
                {
                    if (warnings)
                        warnings->push_back("Compute shader " + shaders[i].header.name + ": another Compute shader has a buffer called "
                            + buffers[b].name + "; ComputeBuffer(" + buffers[b].name + ", ...) reads that one (give this one another name)");
                    continue;
                }
                if (slots.size() == most)
                {
                    if (warnings)
                        warnings->push_back("Compute shaders: more than " + std::to_string(most)
                            + " buffers; the rest can't be read with ComputeBuffer");
                    return slots;
                }
                slots.push_back({ i, b, buffers[b].name });
            }
        }
        return slots;
    }

    std::string GenerateSurfaceShaders(const std::vector<SurfaceShader>& shaders)
    {
        std::ostringstream out;
        out << "// RayEngine - GENERATED by src/assets/SurfaceShaders.cpp (GenerateSurfaceShaders) from the\n"
               "// shaders' headers: don't edit by hand. Each shader's property names, bound to the material's\n"
               "// property block (SurfaceProperties.hlsli), and the switch that runs a material's shader.\n"
               "// tests/SurfaceShaderTests.cpp checks it is up to date; RAY_UPDATE_GENERATED=1 rewrites it.\n\n"
               "#ifndef RAY_SURFACE_SHADERS_GENERATED_HLSLI\n"
               "#define RAY_SURFACE_SHADERS_GENERATED_HLSLI\n\n";
        // The Compute shaders' textures every shader can read by name (decision 0024): their words in
        // the compute block (surface/Compute.hlsli, ComputeTexture).
        {
            const std::vector<ComputeTextureSlot> slots = ComputeTextureSlots(shaders);
            if (!slots.empty())
            {
                out << "// Compute shaders' textures, for ComputeTexture(Name): each one's word in the compute block.\n";
                for (size_t s = 0; s < slots.size(); ++s)
                    out << "#define RAY_COMPUTE_TEX_" << slots[s].name << " " << s << "\n";
                out << "\n";
            }
        }
        {
            const std::vector<ComputeTextureSlot> slots = ComputeBufferSlots(shaders);
            if (!slots.empty())
            {
                out << "// And their buffers, for ComputeBuffer(Name, index): an element, of the buffer's type.\n";
                for (size_t s = 0; s < slots.size(); ++s)
                {
                    const ComputeBuffer& buffer = shaders[slots[s].shader].header.computeBuffers[slots[s].texture];
                    const uint32_t bytes = ComputeElementBytes(buffer.element);
                    const std::string type = ComputeElementName(buffer.element);
                    out << "#define RAY_COMPUTE_BUF_" << slots[s].name << "(index) " << (type.rfind("uint", 0) == 0 ? "" : type.rfind("int", 0) == 0 ? "asint" : "asfloat")
                        << "(LoadComputeBuffer(" << (kComputeBufferWord + s) << ", index, " << buffer.count << ", " << bytes << ")."
                        << std::string("xyzw").substr(0, bytes / 4) << ")\n";
                }
                out << "\n";
            }
        }
        int standard = 0;
        for (size_t i = 0; i < shaders.size(); ++i)
        {
            const SurfaceShader& shader = shaders[i];
            if (shader.header.id == kStandardShader)
                standard = int(i);
            std::vector<uint32_t> words;
            PropertyWords(shader.header, words);
            const bool sky = shader.header.model == ShadingModel::Sky;
            const bool clouds = shader.header.model == ShadingModel::Clouds;
            const bool particles = shader.header.model == ShadingModel::Particles;
            const bool post = shader.header.model == ShadingModel::Post;
            const bool effect = shader.header.model == ShadingModel::SurfaceEffect;
            const bool compute = shader.header.model == ShadingModel::Compute;
            const bool volume = shader.header.model == ShadingModel::Volume;
            out << "// ---- Shader " << i << ": " << shader.header.name << " (" << shader.include << ") ----\n";
            // (A Compute shader's kernels are each compiled alone, compute/ComputeShader.hlsl with
            // RAY_COMPUTE_SHADER=i and RAY_COMPUTE_KERNEL=k: no other pass has it.)
            if (compute)
                out << "#if defined(RAY_RUNS_COMPUTE) && RAY_COMPUTE_SHADER == " << i << "\n";
            // (A Post shader reads the picture: only the pass that has one compiles it, post/PostShader.hlsl.)
            if (post)
                out << "#if defined(RAY_RUNS_POST)\n#define Post Post_" << i << "\n";
            // (A Volume shader: the fog's pass that runs it, and the Reference's; decision 0025.)
            else if (volume)
                out << "#if defined(RAY_RUNS_VOLUMES)\n#define Volume Volume_" << i << "\n";
            else if (sky)
                out << "#define Sky Sky_" << i << "\n#define SkyDetail SkyDetail_" << i << "\n";
            else if (clouds)
                out << "#define Clouds Clouds_" << i << "\n";
            else if (particles)
                out << "#define Particle Particle_" << i << "\n";
            else if (effect)
                out << "#define SurfaceEffect SurfaceEffect_" << i << "\n";
            else if (compute)
            {
                // Its textures and buffers, in this kernel's slots (render/ComputePassRunner binds them
                // in the same order): textures u0.., buffers after them.
                const ShaderHeader& h = shader.header;
                for (size_t t = 0; t < h.computeTextures.size(); ++t)
                {
                    const ComputeTexture& texture = h.computeTextures[t];
                    const uint32_t channels = ComputeFormatChannels(texture.format);
                    const std::string scalar = texture.format == ComputeFormat::R32UI ? "uint" : "float";
                    // (Vulkan needs a storage image's format to read it; DirectX 12 ignores it, with a warning.)
                    out << "#ifdef __spirv__\n[[vk::image_format(\"" << ComputeFormatName(texture.format) << "\")]]\n#endif\nRWTexture2D<" << scalar
                        << (channels > 1 ? std::to_string(channels) : std::string()) << "> " << texture.name << " : register(u" << t << ");\n";
                }
                for (size_t b = 0; b < h.computeBuffers.size(); ++b)
                    out << "RWStructuredBuffer<" << ComputeElementName(h.computeBuffers[b].element) << "> " << h.computeBuffers[b].name
                        << " : register(u" << (h.computeTextures.size() + b) << ");\n";
            }
            else
            {
                out << "#define Surface Surface_" << i << "\n";
                out << "#define Opacity Opacity_" << i << "\n";
                out << "#define Lean Lean_" << i << "\n";
                out << "#define Deform Deform_" << i << "\n";
            }
            for (size_t p = 0; p < shader.header.properties.size(); ++p)
            {
                const ShaderProperty& property = shader.header.properties[p];
                if (property.engine)
                    continue;   // (a Terrain shader's layers: read through TerrainLayers, below)
                out << "#define " << property.name << " ";
                switch (property.type)
                {
                case ShaderPropertyType::Texture:
                    out << "MakeSurfaceTexture(SurfaceInt(" << words[p] << "), " << Fallback(property.fallback) << ")";
                    break;
                case ShaderPropertyType::Color: out << "SurfaceFloat3(" << words[p] << ")"; break;
                case ShaderPropertyType::Toggle: out << "SurfaceBool(" << words[p] << ")"; break;
                case ShaderPropertyType::Float:
                default: out << "SurfaceFloat(" << words[p] << ")"; break;
                }
                out << "\n";
            }
            // A Terrain shader's layers (surface/Terrain.hlsli): where LayerCount is in the block (the
            // terrain's width and length follow it, then the layers at a fixed stride).
            if (shader.header.terrain)
                if (const ShaderProperty* count = shader.header.Find("LayerCount"))
                {
                    const size_t countAt = size_t(count - shader.header.properties.data());
                    out << "#define TerrainLayers MakeTerrainLayers(" << words[countAt] << ")\n";
                }
            out << "#include \"" << shader.include << "\"\n";
            if (compute)
            {
                // This kernel's function and thread group (compute/ComputeShader.hlsl's main calls it).
                const ShaderHeader& h = shader.header;
                for (size_t k = 0; k < h.kernels.size(); ++k)
                {
                    uint32_t threads[3];
                    h.KernelThreads(h.kernels[k], threads);
                    out << (k == 0 ? "#if" : "#elif") << " RAY_COMPUTE_KERNEL == " << k << "\n"
                        << "#define RAY_COMPUTE_ENTRY " << h.kernels[k].name << "\n"
                        << "#define RAY_COMPUTE_THREADS " << threads[0] << ", " << threads[1] << ", " << threads[2] << "\n";
                }
                out << "#endif\n";
            }
            if (post)
                out << "#undef Post\n";
            else if (volume)
                out << "#undef Volume\n";
            else if (sky)
                out << "#undef Sky\n#undef SkyDetail\n";
            else if (clouds)
                out << "#undef Clouds\n";
            else if (particles)
                out << "#undef Particle\n";
            else if (effect)
                out << "#undef SurfaceEffect\n";
            else if (compute)
            {
            }
            else
            {
                out << "#undef Surface\n";
                out << "#undef Opacity\n";
                out << "#undef Lean\n";
                out << "#undef Deform\n";
            }
            for (const ShaderProperty& property : shader.header.properties)
                if (!property.engine)
                    out << "#undef " << property.name << "\n";
            if (shader.header.terrain)
                out << "#undef TerrainLayers\n";
            if (post || compute || volume)
                out << "#endif\n";
            out << "\n";
        }
        // Every shader's number, for passes that make an entry point per shader (ray tracing
        // pipelines: one closest-hit shader each, SURFACE_SHADER_LIST(X) expands X(0) X(1) ...).
        out << "#define SURFACE_SHADER_COUNT " << shaders.size() << "\n";
        out << "#define SURFACE_SHADER_LIST(X)";
        for (size_t i = 0; i < shaders.size(); ++i)
            out << " X(" << i << ")";
        out << "\n\n";
        // Which kinds of shader a pass runs (per-shader compiling, ShaderBuild): a project's compile
        // defines RAY_RUNS_ONLY and the kinds a pass names on its `// [Runs]` line; the other kinds'
        // functions are only declared, so a pass that runs one it didn't name fails to compile ("external
        // function used") rather than keep a shader's old version. (Only declared, not left out: every
        // pass reads SceneAccess.hlsli's functions, used or not.) A ray tracing library compiles with
        // them unresolved; its pipeline then fails to be made. A hit library (RAY_SURFACE_HIT=i) keeps
        // only shader i's cases (and Standard's, the default; its Opacity too: a hit group's candidates
        // are all its own shader's, SurfaceCandidateSolid told so): its key holds only those.
        auto caseOf = [](size_t i) {
            return "#if !defined(RAY_SURFACE_HIT) || RAY_SURFACE_HIT == " + std::to_string(i) + "\n";
        };
        out << "#if !defined(RAY_RUNS_ONLY) || defined(RAY_RUNS_SURFACES)\n"
               "#define RAY_RUNS_SURFACE_FUNCTIONS\n"
               "#endif\n"
               "#if !defined(RAY_RUNS_ONLY) || defined(RAY_RUNS_SURFACES) || defined(RAY_RUNS_CUTOUTS)\n"
               "#define RAY_RUNS_OPACITY_FUNCTION\n"
               "#endif\n\n";
        out << "#ifdef RAY_RUNS_SURFACE_FUNCTIONS\n"
               "// A shader by its number, on the material block set in s_SurfaceBlock. Given a constant\n"
               "// number, the compiler keeps only that shader.\n"
               "SurfaceOutput RunSurfaceShader(uint shader, SurfaceInput input, out uint shadingModel)\n"
               "{\n"
               "    SurfaceOutput o = DefaultSurfaceOutput(input);\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
        {
            if (int(i) == standard || !IsSurfaceModel(shaders[i].header.model))
                continue;   // (a Sky or Clouds shader on a mesh's material: Standard's defaults, below)
            out << caseOf(i)
                << "    case " << i << ":\n"
                << "        Surface_" << i << "(input, o);\n"
                << "        shadingModel = " << ModelMacro(shaders[i].header.model) << ";\n"
                << "        break;\n"
                << "#endif\n";
        }
        // A Decal shader's material on a mesh (its block is the decal shader's own, for Decal
        // components): drawn plain, the defaults. Never Standard run on that block: its numbers read
        // as texture indices are far past the texture table (the hang of 2026-10-15).
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Decal)
                out << "    case " << i << ":   // (a Decal shader: no surface of its own)\n"
                    << "        shadingModel = SHADING_MODEL_STANDARD;\n"
                    << "        break;\n";
        // (Standard in every hit library: it is also what a Sky or Clouds shader's number runs.)
        if (!shaders.empty())
            out << "    case " << standard << ":\n";
        out << "    default:   // (Standard: also for a number this build doesn't know)\n";
        if (!shaders.empty())
            out << "        Surface_" << standard << "(input, o);\n";
        out << "        shadingModel = SHADING_MODEL_STANDARD;\n"
               "        break;\n"
               "    }\n"
               "    return o;\n"
               "}\n"
               "// A Decal shader by its number (model Decal), on the material block set in s_SurfaceBlock:\n"
               "// what it puts over the surface at a point in a decal's box. It starts from `under`, the\n"
               "// surface there as it is so far, so what the shader leaves alone stays the surface's; its\n"
               "// opacity is how much of the decal there is there (0: none; an unknown number: none). Every\n"
               "// decal shader is in every pass that runs surfaces, each hit library too (they are few; a\n"
               "// surface can be under any of them).\n"
               "SurfaceOutput RunDecalShader(uint shader, SurfaceInput input, SurfaceOutput under)\n"
               "{\n"
               "    SurfaceOutput o = under;\n"
               "    o.opacity = 0.0;\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Decal)
                out << "    case " << i << ":\n"
                    << "        o.opacity = 1.0;\n"
                    << "        Surface_" << i << "(input, o);\n"
                    << "        break;\n";
        out << "    default:\n"
               "        break;\n"
               "    }\n"
               "    return o;\n"
               "}\n"
               "// The scene's Surface Effect by its shader's number (model SurfaceEffect), on the effect's block set in\n"
               "// s_SurfaceBlock: what it makes of `o`, the surface as its own shader (and any decals) left it.\n"
               "// An unknown number (none: SURFACE_EFFECT_NONE) leaves it alone. Every surface effect shader is in every\n"
               "// pass that runs surfaces, each hit library too (a surface of any shader can be under one).\n"
               "void RunSurfaceEffect(uint shader, SurfaceInput input, inout SurfaceOutput o)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::SurfaceEffect)
                out << "    case " << i << ":\n"
                    << "        SurfaceEffect_" << i << "(input, o);\n"
                    << "        break;\n";
        out << "    default:\n"
               "        break;\n"
               "    }\n"
               "}\n";
        out << "#else   // (not run by this pass: declared only, so using it fails to compile)\n"
               "SurfaceOutput RunSurfaceShader(uint shader, SurfaceInput input, out uint shadingModel);\n"
               "SurfaceOutput RunDecalShader(uint shader, SurfaceInput input, SurfaceOutput under);\n"
               "void RunSurfaceEffect(uint shader, SurfaceInput input, inout SurfaceOutput o);\n"
               "#endif\n\n"
               "#ifdef RAY_RUNS_OPACITY_FUNCTION\n"
               "// How solid a Cutout material's surface is at a point (its shader's Opacity; shaders without\n"
               "// `cutout` are solid), on the material block set in s_SurfaceBlock.\n"
               "float RunSurfaceOpacity(uint shader, SurfaceInput input)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.cutout && IsSurfaceModel(shaders[i].header.model))
                out << caseOf(i) << "    case " << i << ":\n"
                    << "        return Opacity_" << i << "(input);\n"
                    << "#endif\n";
        out << "    default:\n"
               "        return 1.0;\n"
               "    }\n"
               "}\n"
               "#else   // (not run by this pass: declared only, so using it fails to compile)\n"
               "float RunSurfaceOpacity(uint shader, SurfaceInput input);\n"
               "#endif\n\n"
               "// Whether a shader is on the Transparent model, without running it (rays passing glass ask).\n"
               "bool SurfaceShaderTransparent(uint shader)\n"
               "{\n";
        bool anyTransparent = false;
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Transparent)
            {
                out << (anyTransparent ? " || " : "    return ") << "shader == " << i << "u";
                anyTransparent = true;
            }
        out << (anyTransparent ? ";\n" : "    return false;\n")
            << "}\n\n"
               "// Whether a shader's water is the engine's simulated sea (`simulated` on its [Shader] line: light\n"
               "// leaving it upwards takes its caustics, water R6).\n"
               "bool SurfaceShaderSimulated(uint shader)\n"
               "{\n";
        bool anySimulated = false;
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.simulated && IsSurfaceModel(shaders[i].header.model))
            {
                out << (anySimulated ? " || " : "    return ") << "shader == " << i << "u";
                anySimulated = true;
            }
        out << (anySimulated ? ";\n" : "    return false;\n")
            << "}\n\n"
               "// Whether a shader is on the Skin model: only skin lets out the light that went into skin (lighting/SkinLight.hlsl).\n"
               "bool SurfaceShaderSkin(uint shader)\n"
               "{\n";
        bool anySkin = false;
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Skin)
            {
                out << (anySkin ? " || " : "    return ") << "shader == " << i << "u";
                anySkin = true;
            }
        out << (anySkin ? ";\n" : "    return false;\n")
            << "}\n\n"
               "// Whether a shader is on the Hair model: what a strand's light goes on to as hair (lighting/HairLight.hlsl).\n"
               "bool SurfaceShaderHair(uint shader)\n"
               "{\n";
        bool anyHair = false;
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Hair)
            {
                out << (anyHair ? " || " : "    return ") << "shader == " << i << "u";
                anyHair = true;
            }
        out << (anyHair ? ";\n" : "    return false;\n")
            << "}\n\n"
               "// Whether a shader has a Lean function (`lean` on its [Shader] line; Deform D1).\n"
               "bool SurfaceShaderLeans(uint shader)\n"
               "{\n";
        bool anyLean = false;
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.lean && IsSurfaceModel(shaders[i].header.model))
            {
                out << (anyLean ? " || " : "    return ") << "shader == " << i << "u";
                anyLean = true;
            }
        out << (anyLean ? ";\n" : "    return false;\n")
            << "}\n\n"
               "#ifdef RAY_RUNS_SURFACE_FUNCTIONS\n"
               "// How an object tilts (its shader's Lean), on the material block set in s_SurfaceBlock; upright\n"
               "// for a shader without one.\n"
               "float3 RunLean(uint shader, LeanInput input)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.lean && IsSurfaceModel(shaders[i].header.model))
                out << caseOf(i) << "    case " << i << ":\n"
                    << "        return Lean_" << i << "(input);\n"
                    << "#endif\n";
        out << "    default:\n"
               "        return 0.0;\n"
               "    }\n"
               "}\n"
               "#else   // (not run by this pass: declared only, so using it fails to compile)\n"
               "float3 RunLean(uint shader, LeanInput input);\n"
               "#endif\n\n"
               "// Whether a shader has a Deform function (`deform` on its [Shader] line; Deform D2).\n"
               "bool SurfaceShaderDeforms(uint shader)\n"
               "{\n";
        bool anyDeform = false;
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.deform && IsSurfaceModel(shaders[i].header.model))
            {
                out << (anyDeform ? " || " : "    return ") << "shader == " << i << "u";
                anyDeform = true;
            }
        out << (anyDeform ? ";\n" : "    return false;\n")
            << "}\n\n"
               "#ifdef RAY_RUNS_SURFACE_FUNCTIONS\n"
               "// Moves a vertex (its shader's Deform), on the material block set in s_SurfaceBlock; unmoved for\n"
               "// a shader without one.\n"
               "void RunDeform(uint shader, inout DeformVertex v, DeformInput input)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.deform && IsSurfaceModel(shaders[i].header.model))
                out << caseOf(i) << "    case " << i << ":\n"
                    << "        Deform_" << i << "(v, input);\n"
                    << "        break;\n"
                    << "#endif\n";
        out << "    default:\n"
               "        break;\n"
               "    }\n"
               "}\n\n"
               "// A material's shader at a hit: its outputs, and its shading model.\n"
               "SurfaceOutput EvaluateSurfaceShader(uint material, SurfaceInput input, out uint shadingModel)\n"
               "{\n"
               "    s_SurfaceBlock = SurfaceBlockOf(material);\n"
               "    return RunSurfaceShader(t_SurfaceProperties.Load(s_SurfaceBlock), input, shadingModel);\n"
               "}\n"
               "#else   // (not run by this pass: declared only, so using it fails to compile)\n"
               "void RunDeform(uint shader, inout DeformVertex v, DeformInput input);\n"
               "SurfaceOutput EvaluateSurfaceShader(uint material, SurfaceInput input, out uint shadingModel);\n"
               "#endif\n\n"
               "#if !defined(RAY_RUNS_ONLY) || defined(RAY_RUNS_SKY)\n"
               "// A Sky shader by its number (lights and sky K3), on the material block set in s_SurfaceBlock;\n"
               "// any other number: the engine's own sky, the atmosphere.\n"
               "float3 RunSkyShader(uint shader, SkyInput input)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Sky)
                out << "    case " << i << ":\n"
                    << "        return Sky_" << i << "(input);\n";
        out << "    default:\n"
               "        return input.atmosphere;\n"
               "    }\n"
               "}\n"
               "// A Sky shader's SkyDetail by its number (`detail` on its [Shader] line), on the Sky's block set in\n"
               "// s_SurfaceBlock: light added to the sky along one ray. Any other number: none.\n"
               "float3 RunSkyDetail(uint shader, SkyInput input)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Sky && shaders[i].header.skyDetail)
                out << "    case " << i << ":\n"
                    << "        return SkyDetail_" << i << "(input);\n";
        out << "    default:\n"
               "        return 0.0;\n"
               "    }\n"
               "}\n"
               "#else   // (not run by this pass: declared only, so using it fails to compile)\n"
               "float3 RunSkyShader(uint shader, SkyInput input);\n"
               "float3 RunSkyDetail(uint shader, SkyInput input);\n"
               "#endif\n\n"
               "#if !defined(RAY_RUNS_ONLY) || defined(RAY_RUNS_CLOUDS)\n"
               "// A Clouds shader by its number (lights and sky K4a), on the block set in s_SurfaceBlock (the\n"
               "// clouds' own, in the engine's block: sky/Clouds.hlsli); any other number: no clouds.\n"
               "void RunCloudShader(uint shader, CloudInput input, inout CloudOutput o)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Clouds)
                out << "    case " << i << ":\n"
                    << "        Clouds_" << i << "(input, o);\n"
                    << "        break;\n";
        out << "    default:\n"
               "        o.density = 0.0;\n"
               "        break;\n"
               "    }\n"
               "}\n"
               "#else   // (not run by this pass: declared only, so using it fails to compile)\n"
               "void RunCloudShader(uint shader, CloudInput input, inout CloudOutput o);\n"
               "#endif\n\n"
               "#if !defined(RAY_RUNS_ONLY) || defined(RAY_RUNS_PARTICLES)\n"
               "// A Particles shader by its number (particles P1), on the emitter's block set in s_SurfaceBlock\n"
               "// (particles/Simulate.hlsl); any other number: the defaults (surface/Particle.hlsli).\n"
               "void RunParticleShader(uint shader, ParticleInput input, inout ParticleOutput o)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Particles)
                out << "    case " << i << ":\n"
                    << "        Particle_" << i << "(input, o);\n"
                    << "        break;\n";
        out << "    default:\n"
               "        break;\n"
               "    }\n"
               "}\n"
               "#else   // (not run by this pass: declared only, so using it fails to compile)\n"
               "void RunParticleShader(uint shader, ParticleInput input, inout ParticleOutput o);\n"
               "#endif\n\n"
               "#if defined(RAY_RUNS_POST)\n"
               "// A Post shader by its number (the project's own full-screen effects), on the Post Shader\n"
               "// component's block set in s_SurfaceBlock (post/PostShader.hlsl); any other number: the picture\n"
               "// as it is. Only in the pass that has the picture.\n"
               "float3 RunPostShader(uint shader, PostInput input)\n"
               "{\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Post)
                out << "    case " << i << ":\n"
                    << "        return Post_" << i << "(input);\n";
        out << "    default:\n"
               "        return input.color;\n"
               "    }\n"
               "}\n"
               "#endif\n\n";
        out << "// The project's Volume shaders by number (decision 0025), on the settings set in s_SurfaceBlock\n"
               "// (fog/FogShader.hlsli); any other number, and a pass that runs none: `o` as it was.\n"
               "void RunVolumeShader(uint shader, VolumeInput input, inout VolumeOutput o)\n"
               "{\n"
               "#if defined(RAY_RUNS_VOLUMES)\n"
               "    switch (shader)\n"
               "    {\n";
        for (size_t i = 0; i < shaders.size(); ++i)
            if (shaders[i].header.model == ShadingModel::Volume)
                out << "    case " << i << ":\n"
                    << "        Volume_" << i << "(input, o);\n"
                    << "        break;\n";
        out << "    default:\n"
               "        break;\n"
               "    }\n"
               "#endif\n"
               "}\n\n"
               "#endif // RAY_SURFACE_SHADERS_GENERATED_HLSLI\n";
        return out.str();
    }
}

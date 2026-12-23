// RayEngine - the Import Assistant's guesses.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/ImportGuess.h"
#include "assets/SurfaceShaders.h"
#include "assets/TextureChannels.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

using namespace donut::math;

namespace ray
{
    namespace
    {
        bool Has(const std::vector<std::string>& words, std::initializer_list<const char*> any)
        {
            for (const char* w : any)
                if (std::find(words.begin(), words.end(), w) != words.end())
                    return true;
            return false;
        }

        bool HasPair(const std::vector<std::string>& words, const char* a, const char* b)
        {
            for (size_t i = 0; i + 1 < words.size(); ++i)
                if (words[i] == a && words[i + 1] == b)
                    return true;
            return false;
        }

        // Words that name a map (any of them makes a texture that map) and size words, both left out
        // of a material's key. Single letters only count as the name's last word ("T_Rock_N").
        struct MapWords
        {
            TextureMap map;
            std::initializer_list<const char*> words;
        };
        const MapWords kMapWords[] = {
            { TextureMap::Packed, { "orm", "arm", "rma", "mra", "maskmap", "occlusionroughnessmetallic", "metallicsmoothness" } },
            { TextureMap::Normal, { "normal", "normals", "nrm", "nor", "norm", "nml", "normalgl", "normaldx", "normalmap" } },
            { TextureMap::BaseColor, { "basecolor", "basecolour", "albedo", "diffuse", "diff", "color", "colour", "col", "alb", "bc" } },
            { TextureMap::Roughness, { "roughness", "rough", "rgh" } },
            { TextureMap::Smoothness, { "smoothness", "smooth", "gloss", "glossiness" } },
            { TextureMap::Metallic, { "metallic", "metalness", "metal", "mtl" } },
            { TextureMap::Occlusion, { "ao", "occlusion", "ambientocclusion", "occ" } },
            { TextureMap::Height, { "height", "displacement", "disp", "bump", "parallax", "heightmap" } },
            { TextureMap::Emission, { "emission", "emissive", "emit", "glow", "illum", "illumination", "selfillum" } },
            { TextureMap::Opacity, { "opacity", "alpha", "transparency", "cutout" } },
            { TextureMap::Specular, { "specular", "spec" } },
            { TextureMap::Translucency, { "translucency", "transmission", "subsurface", "sss", "thickness" } },
        };
        // The last word alone: short names that mean a map only at the end ("T_Rock_N", "Wall_D").
        TextureMap MapFromLastLetter(const std::string& word)
        {
            if (word == "d" || word == "a" || word == "c")
                return TextureMap::BaseColor;
            if (word == "n")
                return TextureMap::Normal;
            if (word == "r")
                return TextureMap::Roughness;
            if (word == "m")
                return TextureMap::Metallic;
            if (word == "h")
                return TextureMap::Height;
            if (word == "e")
                return TextureMap::Emission;
            return TextureMap::Unknown;
        }
        bool IsSizeWord(const std::string& w)
        {
            static const std::set<std::string> sizes = { "512", "1k", "1024", "2k", "2048", "4k", "4096", "8k", "8192", "16k", "hd", "lowres", "highres" };
            return sizes.count(w) != 0;
        }
        bool IsPrefixWord(const std::string& w) { return w == "t" || w == "tex" || w == "texture" || w == "tx"; }
        bool IsMapWord(const std::string& w)
        {
            for (const MapWords& m : kMapWords)
                for (const char* x : m.words)
                    if (w == x)
                        return true;
            return w == "map" || w == "gl" || w == "dx" || w == "mask" || w == "base" || w == "ambient";
        }

        // Lower case, letters and digits only: names compared loosely.
        std::string Loose(const std::string& s)
        {
            std::string out;
            for (unsigned char c : s)
                if (std::isalnum(c))
                    out.push_back(char(std::tolower(c)));
            return out;
        }
        // A material slot's or mesh's name, loosely, its usual prefix gone ("M_Column_01" and
        // "MI_Column_01" are both column01; "SM_Column_01" too).
        std::string LooseWithoutPrefix(const std::string& name)
        {
            static const char* prefixes[] = { "material_", "mat_", "mi_", "m_", "sm_", "mesh_", "t_" };
            std::string lower;
            for (unsigned char c : name)
                lower.push_back(char(std::tolower(c)));
            for (const char* p : prefixes)
                if (lower.rfind(p, 0) == 0)
                {
                    lower = lower.substr(std::string(p).size());
                    break;
                }
            return Loose(lower);
        }

        std::string FileStem(const std::string& path)
        {
            std::string stem = path;
            if (const size_t slash = stem.find_last_of("/\\"); slash != std::string::npos)
                stem = stem.substr(slash + 1);
            if (const size_t dot = stem.find_last_of('.'); dot != std::string::npos && dot > 0)
                stem = stem.substr(0, dot);
            return stem;
        }

        // A picture's look agrees with a map (true), disagrees (false), or can't say (nullopt-ish: -1).
        int LookAgrees(TextureMap map, const ImageLook& look)
        {
            if (!look.known)
                return -1;
            switch (map)
            {
            case TextureMap::Normal:
                return look.normalLike ? 1 : 0;
            case TextureMap::BaseColor:
            case TextureMap::Emission:
            case TextureMap::Translucency:
                return look.normalLike ? 0 : 1;
            case TextureMap::Roughness:
            case TextureMap::Smoothness:
            case TextureMap::Metallic:
            case TextureMap::Occlusion:
            case TextureMap::Height:
            case TextureMap::Opacity:
                return look.grey ? 1 : 0;
            case TextureMap::Packed:
                return look.channelsDiffer ? 1 : (look.grey ? -1 : 0);
            default:
                return -1;
            }
        }
        const char* LookWords(const ImageLook& look)
        {
            if (look.normalLike)
                return "bluish";
            if (look.grey)
                return "grey";
            if (look.channelsDiffer)
                return "channels differ";
            return "coloured";
        }
    }

    const char* ImportConfidenceName(ImportConfidence confidence)
    {
        switch (confidence)
        {
        case ImportConfidence::Sure: return "sure";
        case ImportConfidence::Guess: return "guess";
        default: return "none";
        }
    }

    const char* TextureMapName(TextureMap map)
    {
        switch (map)
        {
        case TextureMap::BaseColor: return "Base colour";
        case TextureMap::Normal: return "Normal";
        case TextureMap::Roughness: return "Roughness";
        case TextureMap::Smoothness: return "Smoothness";
        case TextureMap::Metallic: return "Metallic";
        case TextureMap::Occlusion: return "Occlusion";
        case TextureMap::Height: return "Height";
        case TextureMap::Emission: return "Emission";
        case TextureMap::Opacity: return "Opacity";
        case TextureMap::Packed: return "Packed";
        case TextureMap::Specular: return "Specular";
        case TextureMap::Translucency: return "Translucency";
        default: return "Unknown";
        }
    }

    ImageLook LookAtImage(const TextureImage& image)
    {
        ImageLook look;
        if (image.width <= 0 || image.height <= 0 || image.rgba.size() < size_t(image.width) * size_t(image.height) * 4)
            return look;
        look.known = true;
        // A grid of up to 64 x 64 samples: enough to tell a normal map from a grey one.
        const int stepsX = std::min(image.width, 64), stepsY = std::min(image.height, 64);
        double sum[4] = {}, sumSq[4] = {}, sumRG = 0.0, sumGB = 0.0, sumRB = 0.0, greyness = 0.0;
        size_t n = 0, seeThrough = 0;
        for (int sy = 0; sy < stepsY; ++sy)
            for (int sx = 0; sx < stepsX; ++sx)
            {
                const int x = sx * image.width / stepsX, y = sy * image.height / stepsY;
                const uint8_t* p = &image.rgba[(size_t(y) * size_t(image.width) + size_t(x)) * 4];
                double c[4];
                for (int k = 0; k < 4; ++k)
                {
                    c[k] = p[k] / 255.0;
                    sum[k] += c[k];
                    sumSq[k] += c[k] * c[k];
                }
                sumRG += c[0] * c[1];
                sumGB += c[1] * c[2];
                sumRB += c[0] * c[2];
                greyness += std::abs(c[0] - c[1]) + std::abs(c[1] - c[2]);
                seeThrough += p[3] < 250 ? 1 : 0;
                ++n;
            }
        double mean[4], spread[4];
        for (int k = 0; k < 4; ++k)
        {
            mean[k] = sum[k] / double(n);
            spread[k] = std::sqrt(std::max(0.0, sumSq[k] / double(n) - mean[k] * mean[k]));
        }
        const double grey = greyness / double(n);
        look.grey = grey < 0.03;
        look.normalLike = !look.grey && mean[2] > 0.7 && mean[0] > 0.3 && mean[0] < 0.7 && mean[1] > 0.3 && mean[1] < 0.7;
        // Packed: unrelated pictures in its channels. A colour picture's channels rise and fall
        // together (light and shade move them all); a packed map's don't, or one channel is flat
        // while another varies a lot (an ORM's occlusion near white, its metallic black).
        auto correlation = [&](double sumXY, int a, int b) {
            const double cov = sumXY / double(n) - mean[a] * mean[b];
            return spread[a] > 0.03 && spread[b] > 0.03 ? cov / (spread[a] * spread[b]) : 1.0;
        };
        const double lowest = std::min({ correlation(sumRG, 0, 1), correlation(sumGB, 1, 2), correlation(sumRB, 0, 2) });
        const double most = std::max({ spread[0], spread[1], spread[2] });
        const double least = std::min({ spread[0], spread[1], spread[2] });
        const bool lopsided = most > 0.08 && least < most / 6.0;
        look.channelsDiffer = !look.grey && !look.normalLike && (lowest < 0.5 || lopsided);
        look.flat = most < 0.01;
        look.most = float(most);
        for (int k = 0; k < 3; ++k)
            look.mean[k] = float(mean[k]);
        look.usesAlpha = seeThrough > n / 50;
        // (Every pixel: a cutout's few holes can fall between the samples.)
        for (size_t i = 3; i < image.rgba.size(); i += 4)
            look.lowestAlpha = std::min(look.lowestAlpha, image.rgba[i]);
        return look;
    }

    bool SpecularLooksPacked(const ImageLook& look)
    {
        if (!look.known || look.grey || look.normalLike)
            return false;
        if (look.channelsDiffer)
            return true;
        // Nearly one colour (a swatch, or a floor of one roughness with a little variation).
        const bool allOrNothing = look.mean[2] < 0.1f || look.mean[2] > 0.9f;
        return look.flat || (look.most < 0.05f && look.mean[0] > 0.5f && allOrNothing);
    }

    TextureMap MapFromName(const std::string& fileName)
    {
        const std::vector<std::string> words = TextureNameWords(fileName);
        if (words.empty())
            return TextureMap::Unknown;
        // Packed names first (a Mask Map has "mask", Metallic Smoothness two map words).
        if (HasPair(words, "mask", "map") || (Has(words, { "metallic" }) && Has(words, { "smoothness" }))
            || (HasPair(words, "occlusion", "roughness") && HasPair(words, "roughness", "metallic")))
            return TextureMap::Packed;
        if (HasPair(words, "base", "color") || HasPair(words, "base", "colour"))
            return TextureMap::BaseColor;
        if (HasPair(words, "ambient", "occlusion"))
            return TextureMap::Occlusion;
        // The last map word wins ("Rock_Color_Normal" is a normal map named after its colour's).
        for (auto w = words.rbegin(); w != words.rend(); ++w)
            for (const MapWords& m : kMapWords)
                for (const char* x : m.words)
                    if (*w == x)
                        return m.map;
        return MapFromLastLetter(words.back());
    }

    std::string MaterialKey(const std::string& fileName)
    {
        // The stem's own pieces (keeping their case and digits), dropping prefix, map and size words.
        const std::string stem = FileStem(fileName);
        std::vector<std::string> pieces;
        std::string piece;
        for (char c : stem)
        {
            if (c == '_' || c == '-' || c == ' ' || c == '.')
            {
                if (!piece.empty())
                    pieces.push_back(piece);
                piece.clear();
            }
            else
                piece.push_back(c);
        }
        if (!piece.empty())
            pieces.push_back(piece);
        std::vector<std::string> kept;
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            const std::vector<std::string> words = TextureNameWords(pieces[i]);
            bool drop = !words.empty();
            for (const std::string& w : words)
                drop = drop && (IsMapWord(w) || IsSizeWord(w) || (i == 0 && IsPrefixWord(w)));
            // A single letter at the end names a map ("T_Rock_N").
            if (i + 1 == pieces.size() && i > 0 && words.size() == 1 && MapFromLastLetter(words[0]) != TextureMap::Unknown)
                drop = true;
            // A copy's number after the map's name ("Alambic02_MaskMap 1": a file copied and renumbered),
            // not a variant's ("Rock_01", whose number comes before any map word).
            if (i + 1 == pieces.size() && i > 0 && pieces[i].size() <= 2
                && std::all_of(pieces[i].begin(), pieces[i].end(), [](unsigned char c) { return std::isdigit(c); }))
            {
                const std::vector<std::string> before = TextureNameWords(pieces[i - 1]);
                if (!before.empty() && std::all_of(before.begin(), before.end(), [](const std::string& w) { return IsMapWord(w); }))
                    drop = true;
            }
            if (!drop)
                kept.push_back(pieces[i]);
        }
        std::string key;
        for (const std::string& k : kept)
            key += (key.empty() ? "" : "_") + k;
        return key;
    }

    TextureGuess GuessTexture(const TextureInput& texture)
    {
        TextureGuess guess;
        guess.path = texture.path;
        guess.width = texture.width;
        guess.height = texture.height;
        guess.material = MaterialKey(texture.path);
        const TextureMap byName = MapFromName(texture.path);
        const ImageLook& look = texture.look;
        // A "Specular" map whose channels hold unrelated pictures isn't the old specular colour but the
        // metal-rough packed map under that name: occlusion red, roughness green, metalness blue
        // (Lumberyard's layout, and the Open Research Content Archive's scenes, Amazon Lumberyard Bistro
        // and Zero-Day, whose READMEs say so; 2026-11-29: Bistro came in without roughness).
        // (Or one flat colour whose channels aren't equal: many of Bistro's are 16 x 16 swatches, 0 188 255
        // say, a metal of roughness 0.74; an old specular colour is grey or tinted, its channels together.)
        if (byName == TextureMap::Specular && SpecularLooksPacked(look))
        {
            guess.map = TextureMap::Packed;
            guess.confidence = ImportConfidence::Guess;
            guess.why = "named Specular, but its channels differ: occlusion, roughness and metalness (the metal-rough "
                        "layout some packs name Specular)";
            return guess;
        }
        if (byName != TextureMap::Unknown)
        {
            guess.map = byName;
            const int agrees = LookAgrees(byName, look);
            if (agrees == 1)
            {
                guess.confidence = ImportConfidence::Sure;
                guess.why = std::string("by name, ") + LookWords(look);
            }
            else if (agrees == -1)
            {
                guess.confidence = ImportConfidence::Guess;
                guess.why = "by name";
            }
            else
            {
                guess.confidence = ImportConfidence::None;
                guess.why = std::string("its name says ") + TextureMapName(byName) + ", but it looks " + LookWords(look);
            }
            return guess;
        }
        // Nothing in the name: the picture alone, where it can tell.
        if (look.known && look.normalLike)
        {
            guess.map = TextureMap::Normal;
            guess.confidence = ImportConfidence::Guess;
            guess.why = "bluish, like a normal map";
        }
        else if (look.known && !look.grey && !look.channelsDiffer)
        {
            guess.map = TextureMap::BaseColor;
            guess.confidence = ImportConfidence::Guess;
            guess.why = "coloured";
        }
        else
            guess.why = look.known ? std::string("its name doesn't say, and it looks ") + LookWords(look) : "its name doesn't say";
        return guess;
    }

    MeshFacts MeasureMesh(const std::string& path, const MeshData& mesh)
    {
        MeshFacts facts;
        facts.path = path;
        facts.bounds = mesh.bounds;
        facts.triangles = mesh.TriangleCount();
        facts.vertices = mesh.VertexCount();
        for (const SlotMaterial& slot : mesh.slots)
            facts.slots.push_back(slot.name);
        // Enclosed volume: the signed volumes of the tetrahedra from the origin to each triangle.
        double volume = 0.0;
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            const float3 a = mesh.positions[mesh.indices[i]], b = mesh.positions[mesh.indices[i + 1]], c = mesh.positions[mesh.indices[i + 2]];
            volume += double(dot(a, cross(b, c))) / 6.0;
        }
        facts.volume = std::abs(volume);
        if (mesh.objects.size() > 1)
            for (const MeshData::Object& object : mesh.objects)
                facts.objects.push_back(object.name);
        facts.surfaces.resize(mesh.slots.size());
        if (!mesh.uvs.empty())
            for (const MeshPart& part : mesh.parts)
            {
                if (part.slot >= facts.surfaces.size())
                    continue;
                MeshFacts::Surface& surface = facts.surfaces[part.slot];
                for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount && i + 2 < mesh.indices.size(); i += 3)
                {
                    const uint32_t a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
                    surface.worldArea += 0.5 * double(length(cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a])));
                    const float2 u = mesh.uvs[b] - mesh.uvs[a], v = mesh.uvs[c] - mesh.uvs[a];
                    surface.uvArea += 0.5 * std::abs(double(u.x) * double(v.y) - double(u.y) * double(v.x));
                }
            }
        return facts;
    }

    bool LooksLikeSeparateObjects(const MeshData& mesh)
    {
        if (mesh.objects.size() < 2 || mesh.triangleObjects.size() != mesh.TriangleCount() || !mesh.boneWeights.empty())
            return false;
        std::vector<box3> boxes(mesh.objects.size(), box3::empty());
        for (size_t t = 0; t < mesh.triangleObjects.size(); ++t)
            for (uint32_t k = 0; k < 3; ++k)
                boxes[mesh.triangleObjects[t]] = boxes[mesh.triangleObjects[t]] | mesh.positions[mesh.indices[t * 3 + k]];
        size_t pairs = 0, overlapping = 0;
        for (size_t a = 0; a < boxes.size(); ++a)
            for (size_t b = a + 1; b < boxes.size(); ++b)
            {
                ++pairs;
                // (Touching or a sliver of overlap doesn't count: a shelf's items may graze each other.)
                const box3 both = boxes[a] & boxes[b];
                if (!both.isempty())
                {
                    const float3 d = both.diagonal(), da = boxes[a].diagonal(), db = boxes[b].diagonal();
                    const float shared = d.x * d.y * d.z, smaller = std::min(da.x * da.y * da.z, db.x * db.y * db.z);
                    if (smaller > 0.f && shared > 0.1f * smaller)
                        ++overlapping;
                }
            }
        return overlapping * 5 < pairs;   // (fewer than one pair in five overlapping)
    }

    bool PackSplitsMesh(const PackFiles& pack, const std::string& mesh)
    {
        std::set<std::string> drawn;
        for (const PackObject& o : pack.objects)
            if (o.mesh == mesh)
                drawn.insert(o.objectId);
        return drawn.size() >= 2;
    }

    std::vector<MeshFacts> MeasureObjects(const std::string& path, const MeshData& mesh)
    {
        std::vector<MeshFacts> out;
        for (uint32_t o = 0; o < mesh.objects.size(); ++o)
        {
            const MeshData object = ExtractObject(mesh, o);
            if (object.TriangleCount() == 0)
                continue;
            MeshFacts facts = MeasureMesh(path + ">" + mesh.objects[o].name, object);
            facts.origin = mesh.objects[o].origin;
            // (Only the slots it uses: the file's others aren't its.)
            MeshFacts used = facts;
            used.slots.clear();
            used.surfaces.clear();
            for (const MeshPart& part : object.parts)
                if (part.slot < facts.slots.size() && std::find(used.slots.begin(), used.slots.end(), facts.slots[part.slot]) == used.slots.end())
                {
                    used.slots.push_back(facts.slots[part.slot]);
                    used.surfaces.push_back(part.slot < facts.surfaces.size() ? facts.surfaces[part.slot] : MeshFacts::Surface{});
                }
            out.push_back(std::move(used));
        }
        return out;
    }

    uint64_t MeshMemoryEstimate(const MeshFacts& mesh)
    {
        // Each vertex: position, normal, UV and tangent (48 bytes); each triangle: three indices and
        // about 64 bytes of ray tracing structure.
        return uint64_t(mesh.vertices) * 48u + uint64_t(mesh.triangles) * (12u + 64u);
    }

    bool MeshIsHeavy(const MeshFacts& mesh)
    {
        return mesh.triangles > 1000000u || MeshMemoryEstimate(mesh) > 100ull * 1024ull * 1024ull;
    }

    const char* ColliderGuessName(ColliderGuess collider)
    {
        switch (collider)
        {
        case ColliderGuess::Box: return "Box";
        case ColliderGuess::Convex: return "Convex";
        case ColliderGuess::Mesh: return "Mesh";
        default: return "None";
        }
    }

    ColliderGuess GuessCollider(const MeshFacts& mesh, ImportConfidence& confidence, std::string& why)
    {
        if (mesh.bounds.isempty())
        {
            confidence = ImportConfidence::None;
            why = "no triangles";
            return ColliderGuess::None;
        }
        const float3 size = mesh.bounds.diagonal();
        const double boxVolume = double(size.x) * double(size.y) * double(size.z);
        const float largest = std::max({ size.x, size.y, size.z });
        const double fill = boxVolume > 1e-9 ? mesh.volume / boxVolume : 0.0;
        confidence = ImportConfidence::Guess;
        if (mesh.triangles <= 12 && fill > 0.95)
        {
            confidence = ImportConfidence::Sure;
            why = "a box";
            return ColliderGuess::Box;
        }
        if (largest > 4.f)
        {
            why = "big: over 4 m";
            return ColliderGuess::Mesh;
        }
        if (fill <= 0.0 || fill > 1.05)
        {
            why = "open shape: its volume can't be told";
            return ColliderGuess::Convex;
        }
        if (fill >= 0.8)
        {
            why = "fills its box";
            return ColliderGuess::Box;
        }
        if (fill < 0.4)
        {
            why = "hollow: fills under half its box";
            return ColliderGuess::Mesh;
        }
        why = "rounded";
        return ColliderGuess::Convex;
    }

    namespace
    {
        // A colour as the pack's material stores it (gamma-encoded) -> linear, as materials here hold it.
        float ToLinear(float c)
        {
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }

        // One of the pack's material files -> a material here. Its texture keys are read in the order
        // of the shader it was most likely made for (the newer keys first: a pack re-saved for another
        // pipeline keeps the older keys alongside, usually pointing at the same files).
        MaterialGuess FromPackMaterial(const PackMaterial& pm, const std::vector<TextureInput>& textures, std::vector<UnusedTexture>& unused,
            std::set<std::string>& used)
        {
            MaterialGuess m;
            m.source = pm.path;
            m.key = pm.name;
            m.name = pm.name;   // (prefixes are the user's choice, put on when made)
            m.shader = kStandardShader;
            m.shaderConfidence = ImportConfidence::Sure;
            m.shaderWhy = "the pack's material";
            auto texture = [&](std::initializer_list<const char*> keys) -> std::string {
                for (const char* key : keys)
                    for (const auto& [k, path] : pm.textures)
                        if (k == key)
                            return path;
                return {};
            };
            auto number = [&](std::initializer_list<const char*> keys, float fallback) {
                for (const char* key : keys)
                    if (const auto found = pm.floats.find(key); found != pm.floats.end())
                        return found->second;
                return fallback;
            };
            std::string why = "the pack's material";
            auto add = [&](const char* property, const std::string& path, uint8_t channel, bool invert) {
                if (path.empty())
                    return;
                m.slots.push_back({ property, path, channel, invert, ImportConfidence::Sure, why });
                used.insert(path);
            };
            if (pm.fromModel)
            {
                why = "the mesh file's own material";
                m.shaderWhy = why;
            }
            const std::string base = texture({ "BaseColor", "_BaseColorMap", "_BaseMap", "_MainTex", "_Albedo", "_AlbedoMap" });
            add("BaseColorMap", base, 0, false);
            add("NormalMap", texture({ "Normal", "_NormalMap", "_BumpMap" }), 0, false);
            // A mesh file's maps (keys as SlotMaterial::textures names them). A combined metal-rough map:
            // roughness green, metalness blue (glTF's layout). A specular map whose channels differ (or a flat
            // swatch whose do) is that same layout under an old name, occlusion red (the Open Research Content
            // Archive's scenes, whose READMEs say so); a real specular colour, an older workflow, isn't read.
            if (const std::string mr = texture({ "MetallicRoughness" }); !mr.empty())
            {
                add("RoughnessMap", mr, 1, false);
                add("MetallicMap", mr, 2, false);
            }
            if (const std::string spec = texture({ "Specular" }); !spec.empty())
            {
                bool packed = false;
                for (const TextureInput& t : textures)
                    if (t.path == spec)
                        packed = SpecularLooksPacked(t.look);
                bool filled = false;
                for (const SlotGuess& slot : m.slots)
                    filled = filled || slot.property == std::string("RoughnessMap");
                if (packed && !filled)
                {
                    m.slots.push_back({ "RoughnessMap", spec, 1, false, ImportConfidence::Guess,
                        "the mesh file's specular map, but its channels differ: occlusion, roughness and metalness" });
                    m.slots.push_back({ "MetallicMap", spec, 2, false, ImportConfidence::Guess,
                        "the mesh file's specular map, but its channels differ: occlusion, roughness and metalness" });
                    used.insert(spec);
                }
                else if (!packed)
                    unused.push_back({ spec, "specular colour of " + m.name + ": an older workflow, not read", false });
            }
            if (pm.fromModel)
            {
                bool filled = false;
                for (const SlotGuess& slot : m.slots)
                    filled = filled || slot.property == std::string("RoughnessMap");
                if (!filled)
                    add("RoughnessMap", texture({ "Roughness" }), 0, false);
                filled = false;
                for (const SlotGuess& slot : m.slots)
                    filled = filled || slot.property == std::string("MetallicMap");
                if (!filled)
                    add("MetallicMap", texture({ "Metalness" }), 0, false);
                if (const std::string opacity = texture({ "Opacity" }); !opacity.empty() && opacity != base)
                {
                    add("OpacityMap", opacity, 0, false);   // (SettleOpacity: its channel, and Cutout)
                }
            }
            // Metallic and smoothness: a Mask Map (metallic red, occlusion green, detail mask blue,
            // smoothness alpha), a metallic-smoothness map (metallic red, smoothness alpha), or single maps.
            if (const std::string mask = texture({ "_MaskMap" }); !mask.empty())
            {
                add("MetallicMap", mask, 0, false);
                add("RoughnessMap", mask, 3, true);
            }
            else if (const std::string ms = texture({ "_MetallicGlossMap", "_MetallicMapGlossA" }); !ms.empty())
            {
                add("MetallicMap", ms, 0, false);
                add("RoughnessMap", ms, 3, true);
            }
            else
            {
                add("MetallicMap", texture({ "_MetallicMap", "_MetallicTexture" }), 0, false);
                if (const std::string rough = texture({ "_RoughnessMap" }); !rough.empty())
                    add("RoughnessMap", rough, 0, false);
                else if (const std::string gloss = texture({ "_GlossinessMap", "_SmoothnessMap" }); !gloss.empty())
                    add("RoughnessMap", gloss, 0, true);
                else if (number({ "_SmoothnessTextureChannel" }, 0.f) == 1.f && !base.empty())
                    add("RoughnessMap", base, 3, true);   // smoothness in the base colour's alpha
            }
            add("HeightMap", texture({ "_HeightMap", "_ParallaxMap" }), 0, false);
            if (const std::string emission = texture({ "Emission", "_EmissiveColorMap", "_EmissionMap" }); !emission.empty())
            {
                add("EmissionMap", emission, 0, false);
                m.emission = true;
            }
            // The rest: noted, not used.
            static const std::set<std::string> read = { "BaseColor", "Normal", "MetallicRoughness", "Specular", "Roughness",
                "Metalness", "Emission", "Opacity", "_BaseColorMap", "_BaseMap", "_MainTex", "_Albedo", "_AlbedoMap",
                "_NormalMap", "_BumpMap", "_MaskMap", "_MetallicGlossMap", "_MetallicMapGlossA", "_MetallicMap",
                "_MetallicTexture", "_RoughnessMap", "_GlossinessMap", "_SmoothnessMap", "_HeightMap", "_ParallaxMap",
                "_EmissiveColorMap", "_EmissionMap" };
            for (const auto& [key, path] : pm.textures)
            {
                if (read.count(key) || used.count(path))
                    continue;
                if (key == "_OcclusionMap")
                    unused.push_back({ path, "occlusion: the path tracer works it out itself", false });
                else if (key.find("Detail") != std::string::npos)
                    unused.push_back({ path, "a detail map (" + m.name + "): not read yet", true });
                else
                    unused.push_back({ path, key.substr(1) + " of " + m.name + ": not read", true });
            }

            // Numbers: those a map doesn't replace.
            auto has = [&](const char* property) {
                for (const SlotGuess& s : m.slots)
                    if (s.property == property)
                        return true;
                return false;
            };
            for (const char* key : { "_BaseColor", "_Color" })
                if (const auto found = pm.colors.find(key); found != pm.colors.end())
                {
                    const float4 c = found->second;
                    if (std::abs(c.x - 1.f) > 0.01f || std::abs(c.y - 1.f) > 0.01f || std::abs(c.z - 1.f) > 0.01f)
                        m.values["BaseColor"] = MaterialValue::MakeColor(float3(ToLinear(c.x), ToLinear(c.y), ToLinear(c.z)));
                    break;
                }
            if (!has("MetallicMap"))
                m.values["Metallic"] = MaterialValue::MakeFloat(std::clamp(number({ "_Metallic" }, 0.f), 0.f, 1.f));
            if (!has("RoughnessMap"))
                m.values["Roughness"] = MaterialValue::MakeFloat(std::clamp(1.f - number({ "_Smoothness", "_Glossiness" }, 0.5f), 0.f, 1.f));
            if (const float scale = number({ "_NormalScale", "_BumpScale" }, 1.f); has("NormalMap") && std::abs(scale - 1.f) > 0.01f)
                m.values["NormalStrength"] = MaterialValue::MakeFloat(std::clamp(scale, 0.f, 4.f));

            // How light passes: transparent (surface type 1, or a fade or transparent mode), or cut out.
            if (number({ "_SurfaceType" }, 0.f) == 1.f || number({ "_Mode" }, 0.f) >= 2.f)
            {
                m.shader = kTransparentShader;
                m.shaderConfidence = ImportConfidence::Guess;
                m.shaderWhy = "the pack's material is see-through";
            }
            else if (PackMaterialAsksCutout(pm))
            {
                const float clip = std::clamp(number({ "_AlphaCutoff", "_Cutoff" }, 0.5f), 0.f, 1.f);
                // Only when its picture has pixels the clip removes (2026-11-20: an opaque horse skull
                // came in as Cutout; packs leave clipping on, harmless there, and a cut-out surface costs more).
                bool clears = !pm.fromModel;   // (a mesh file's own: only on a picture seen to have clear pixels)
                for (const TextureInput& t : textures)
                    if (t.path == base && t.look.known)
                        clears = float(t.look.lowestAlpha) / 255.f < clip;
                if (clears)
                {
                    m.cutout = true;
                    m.alphaClip = clip;
                }
                else if (!pm.fromModel)
                    m.shaderWhy = "the pack's material: its clipping is on, but its base colour has nothing see-through, so opaque";
            }
            return m;
        }
    }

    namespace
    {
        // A pack material whose file names a texture the pack no longer has (deleted, or saved again
        // under a new id, "Door_MaskMap 1.png"): the missing maps taken from textures named for the same
        // material, as a guess. Only maps the material has none of.
        void FillMissingByName(MaterialGuess& m, const PackMaterial& pm, const std::vector<TextureGuess>& textures, std::set<std::string>& used)
        {
            auto has = [&](const char* property) {
                return std::any_of(m.slots.begin(), m.slots.end(), [&](const SlotGuess& s) { return s.property == property; });
            };
            // Named for the material, or like its base colour texture (packs misspell one or the other).
            std::set<std::string> keys = { Loose(MaterialKey(pm.name)) };
            for (const SlotGuess& s : m.slots)
                if (s.property == "BaseColorMap")
                    keys.insert(Loose(MaterialKey(s.texture)));
            const std::string why = "the pack's material names a texture that's missing; this one has its name";
            auto add = [&](const char* property, const TextureGuess& t, uint8_t channel, bool invert) {
                if (has(property))
                    return;
                m.slots.push_back({ property, t.path, channel, invert, ImportConfidence::Guess, why });
                used.insert(t.path);
            };
            for (const TextureGuess& t : textures)
            {
                if (t.duplicate || !keys.count(Loose(t.material)))
                    continue;
                switch (t.map)
                {
                case TextureMap::BaseColor: add("BaseColorMap", t, 0, false); break;
                case TextureMap::Normal: add("NormalMap", t, 0, false); break;
                case TextureMap::Roughness: add("RoughnessMap", t, 0, false); break;
                case TextureMap::Smoothness: add("RoughnessMap", t, 0, true); break;
                case TextureMap::Metallic: add("MetallicMap", t, 0, false); break;
                case TextureMap::Height: add("HeightMap", t, 0, false); break;
                case TextureMap::Emission:
                    if (!has("EmissionMap"))
                        m.emission = true;
                    add("EmissionMap", t, 0, false);
                    break;
                case TextureMap::Packed:
                {
                    const std::vector<std::string> words = TextureNameWords(t.path);
                    if (Has(words, { "specular", "spec" }))
                    {
                        // (A packed map named Specular: GuessTexture. Roughness green, metalness blue.)
                        add("RoughnessMap", t, 1, false);
                        add("MetallicMap", t, 2, false);
                    }
                    else if (Has(words, { "orm", "arm" }))
                        for (const ChannelPick& pick : ChannelPicksForTexture(t.path, kRoughnessMapProperty))
                            add(pick.property.c_str(), t, pick.channel, pick.invert);
                    else
                    {
                        // A Mask Map or a metallic-smoothness map: metallic red, smoothness alpha.
                        add("MetallicMap", t, 0, false);
                        add("RoughnessMap", t, 3, true);
                    }
                    break;
                }
                default: break;
                }
            }
            // A map found stands in for the number the material had.
            if (has("MetallicMap"))
                m.values.erase("Metallic");
            if (has("RoughnessMap"))
                m.values.erase("Roughness");
        }
    }

    namespace
    {
        // A material's Opacity Map, once its shader is known: which channel holds it, and Cutout, which it does nothing without. Left
        // out where it's solid all over (exporters write one for every material), and for glass, whose alpha is how clear it is.
        void SettleOpacity(MaterialGuess& m, const std::vector<TextureInput>& textures, std::vector<UnusedTexture>& unused)
        {
            const auto slot = std::find_if(m.slots.begin(), m.slots.end(), [](const SlotGuess& s) { return s.property == "OpacityMap"; });
            if (slot == m.slots.end())
                return;
            ImageLook look;
            for (const TextureInput& t : textures)
                if (t.path == slot->texture)
                    look = t.look;
            const bool solid = look.known && !look.usesAlpha && look.flat && look.mean[0] > 0.98f;
            if (solid || m.shader == kTransparentShader)
            {
                unused.push_back({ slot->texture, solid ? "opacity of " + m.name + ": solid all over" : "opacity of " + m.name + ": glass has none; kept", !solid });
                m.slots.erase(slot);
                return;
            }
            slot->channel = look.usesAlpha ? 3 : 0;   // (a picture with a shape in its own alpha is read there)
            m.cutout = true;
        }
    }

    ImportGuesses GuessImport(const std::vector<TextureInput>& textures, const std::vector<MeshFacts>& meshes, const PackFiles& pack)
    {
        ImportGuesses out;
        for (const TextureInput& t : textures)
            out.textures.push_back(GuessTexture(t));

        // The same map of the same material at several sizes: the largest kept, the rest duplicates.
        std::map<std::pair<std::string, int>, size_t> largest;
        for (size_t i = 0; i < out.textures.size(); ++i)
        {
            const TextureGuess& t = out.textures[i];
            if (t.map == TextureMap::Unknown || t.material.empty())
                continue;
            const auto key = std::make_pair(Loose(t.material), int(t.map));
            const auto found = largest.find(key);
            if (found == largest.end())
                largest[key] = i;
            else
            {
                TextureGuess& other = out.textures[found->second];
                if (int64_t(t.width) * t.height > int64_t(other.width) * other.height)
                {
                    other.duplicate = true;
                    found->second = i;
                }
                else
                    out.textures[i].duplicate = true;
            }
        }

        // Materials: the pack's own, when it has material files. Textures none of them uses are offered
        // to Tidy (unticked: a texture for particles, a baked lightmap, a spare).
        std::map<std::string, std::string> keyOfPackMaterial;   // .mat path -> key
        std::set<std::string> modelMaterials;                   // keys of mesh files' own materials
        if (!pack.materials.empty())
        {
            std::set<std::string> used, keys;
            for (const PackMaterial& pm : pack.materials)
            {
                MaterialGuess m = FromPackMaterial(pm, textures, out.unused, used);
                if (!pm.missing.empty())
                    FillMissingByName(m, pm, out.textures, used);
                // Two files with one name ("Trunk01_d" and its copy): the second gets a number.
                for (int n = 2; keys.count(Loose(m.key)); ++n)
                {
                    m.key = pm.name + " " + std::to_string(n);
                    m.name = pm.name + " " + std::to_string(n);
                }
                keys.insert(Loose(m.key));
                keyOfPackMaterial[pm.path] = m.key;
                if (pm.fromModel)
                    modelMaterials.insert(m.key);
                out.materials.push_back(std::move(m));
            }
            // A pack material pointing at a shared texture ("WoodRough03" at Wood01.png) while one named
            // for it sits unused (WoodRough03.png): its own taken instead, as a guess (2026-11-19:
            // the shared one looked wrong). Its tint was for the other one, so it goes.
            const std::set<std::string> usedByPack = used;
            for (MaterialGuess& m : out.materials)
            {
                if (m.source.empty())
                    continue;
                const std::string own = Loose(MaterialKey(m.key));
                for (SlotGuess& slot : m.slots)
                {
                    if (slot.property != "BaseColorMap" && slot.property != "NormalMap")
                        continue;
                    if (Loose(MaterialKey(slot.texture)) == own)
                        continue;
                    const bool base = slot.property == "BaseColorMap";
                    const TextureGuess* found = nullptr;
                    int count = 0;
                    for (const TextureGuess& t : out.textures)
                        if (!t.duplicate && !usedByPack.count(t.path) && Loose(t.material) == own
                            && (base ? (t.map == TextureMap::BaseColor || t.map == TextureMap::Unknown) : t.map == TextureMap::Normal))
                        {
                            found = &t;
                            ++count;
                        }
                    if (count != 1)
                        continue;
                    slot.why = "named for this material and otherwise unused (the pack's file says " + slot.texture.substr(slot.texture.find_last_of('/') + 1) + ")";
                    slot.texture = found->path;
                    slot.confidence = ImportConfidence::Guess;
                    used.insert(found->path);
                    if (base)
                        m.values.erase("BaseColor");
                }
            }
            for (const TextureGuess& t : out.textures)
                if (!used.count(t.path) && std::none_of(out.unused.begin(), out.unused.end(), [&](const UnusedTexture& u) { return u.path == t.path; }))
                    out.unused.push_back({ t.path, t.duplicate ? "another size of a texture already used" : "no material in the pack uses it", false });
        }
        // Otherwise one per name key, in the order their textures came.
        std::map<std::string, size_t> materialOf;
        for (const TextureGuess& t : (pack.materials.empty() ? out.textures : std::vector<TextureGuess>()))
        {
            if (t.duplicate)
            {
                out.unused.push_back({ t.path, "another size of a texture already used", false });
                continue;
            }
            switch (t.map)
            {
            case TextureMap::Unknown:
                out.unused.push_back({ t.path, t.why, false });
                continue;
            case TextureMap::Occlusion:
                out.unused.push_back({ t.path, "occlusion: the path tracer works it out itself", false });
                continue;
            case TextureMap::Specular:
                out.unused.push_back({ t.path, "specular: an older workflow, not read", false });
                continue;
            default:
                break;
            }
            const std::string key = t.material.empty() ? FileStem(t.path) : t.material;
            const std::string loose = Loose(key);
            if (!materialOf.count(loose))
            {
                materialOf[loose] = out.materials.size();
                MaterialGuess m;
                m.key = key;
                m.name = key;
                m.shader = kStandardShader;
                m.shaderConfidence = ImportConfidence::Sure;
                m.shaderWhy = "the usual surface";
                out.materials.push_back(m);
            }
            MaterialGuess& m = out.materials[materialOf[loose]];
            auto add = [&](const char* property, uint8_t channel, bool invert) {
                for (const SlotGuess& s : m.slots)
                    if (s.property == property)
                    {
                        out.unused.push_back({ t.path, std::string("a second ") + TextureMapName(t.map) + " map for " + m.name, true });
                        return;
                    }
                m.slots.push_back({ property, t.path, channel, invert, t.confidence, t.why });
            };
            switch (t.map)
            {
            case TextureMap::BaseColor: add("BaseColorMap", 0, false); break;
            case TextureMap::Normal: add("NormalMap", 0, false); break;
            case TextureMap::Roughness: add("RoughnessMap", 0, false); break;
            case TextureMap::Smoothness: add("RoughnessMap", 0, true); break;
            case TextureMap::Metallic: add("MetallicMap", 0, false); break;
            case TextureMap::Height: add("HeightMap", 0, false); break;
            case TextureMap::Emission:
                add("EmissionMap", 0, false);
                m.emission = true;
                break;
            case TextureMap::Translucency: add("TranslucencyMap", 0, false); break;
            case TextureMap::Packed:
            {
                const std::vector<std::string> words = TextureNameWords(t.path);
                if (Has(words, { "specular", "spec" }))
                {
                    // (A packed map named Specular: GuessTexture. Roughness green, metalness blue.)
                    add("RoughnessMap", 1, false);
                    add("MetallicMap", 2, false);
                }
                else if (Has(words, { "metallic" }) && Has(words, { "smoothness" }) && !Has(words, { "orm", "arm" }))
                {
                    // Metallic Smoothness: metallic in red, smoothness in alpha.
                    add("MetallicMap", 0, false);
                    add("RoughnessMap", 3, true);
                }
                else
                    for (const ChannelPick& pick : ChannelPicksForTexture(t.path, kRoughnessMapProperty))
                        add(pick.property.c_str(), pick.channel, pick.invert);
                break;
            }
            case TextureMap::Opacity:
                add("OpacityMap", 0, false);   // (SettleOpacity: its channel, and Cutout)
                break;
            default: break;
            }
        }

        // Shaders: Standard unless the name says glass or plants.
        for (MaterialGuess& m : out.materials)
        {
            // (A mesh file's own material says nothing of how light passes: its name decides, as without one.)
            const bool fromModel = modelMaterials.count(m.key) > 0;
            if (!m.source.empty() && !fromModel && (m.shader != kStandardShader || !m.cutout))
                continue;   // the pack's material says how light passes; a cut-out leaf may still be a plant
            const std::vector<std::string> words = TextureNameWords(m.key);
            bool alpha = false;
            for (const TextureGuess& t : out.textures)
                if (!t.duplicate && Loose(t.material) == Loose(m.key) && (t.map == TextureMap::Opacity || t.map == TextureMap::Translucency))
                    alpha = true;
            // (Not a cut-out one: holes mean a label or a leaf, not glass. the author's pack: "BottleSticker01",
            // cut out, was made Transparent, which has no cutout.)
            // (A mesh file's material names its part, not its prop: "ToffeeJar_Label", "LiquorBottle_Caps" aren't
            // glass, so only words for the stuff itself.)
            const bool glass = fromModel ? Has(words, { "glass", "window", "windows", "crystal", "lens" })
                                         : Has(words, { "glass", "window", "windows", "crystal", "ice", "bottle", "jar", "lens" });
            if ((!m.cutout || fromModel) && glass)
            {
                m.cutout = false;   // (a mesh file's glass: its alpha is how clear, not holes)
                m.shader = kTransparentShader;
                m.shaderConfidence = ImportConfidence::Guess;
                m.shaderWhy = "its name says glass";
            }
            else if ((alpha || m.cutout) && Has(words, { "hair", "hairs", "haircards", "eyelash", "eyelashes", "lash", "lashes", "eyebrow", "eyebrows", "brow", "brows", "beard", "moustache", "mustache", "fur" }))
            {
                m.shader = kHairSimpleShader;
                m.shaderConfidence = ImportConfidence::Guess;
                m.shaderWhy = "its name says hair, and it's cut out: hair cards";
            }
            else if (Has(words, { "leaf", "leaves", "foliage", "plant", "plants", "fern", "bush", "grass", "flower", "flowers", "ivy", "vine" }) || alpha)
            {
                m.shader = kTranslucentShader;
                m.shaderConfidence = ImportConfidence::Guess;
                m.shaderWhy = alpha ? "it has an opacity or translucency map" : "its name says a plant";
            }
        }

        for (MaterialGuess& m : out.materials)
            SettleOpacity(m, textures, out.unused);

        // What the pack's prefabs say about each mesh's slots, in slot order. A file holding several
        // meshes has a list per mesh in no known order: the order that gives each slot name one material
        // is taken (sure when only one does).
        struct Lined { std::vector<std::string> materials; ImportConfidence confidence = ImportConfidence::None; std::string why; };
        std::map<std::string, Lined> linedOf;
        for (const MeshFacts& mesh : meshes)
            for (const PackMeshSlots& used : pack.meshes)
            {
                if (used.mesh != mesh.path || used.prefab.empty())
                    continue;
                Lined lined;
                lined.materials = used.materials;
                const std::string from = "the pack's prefab " + FileStem(used.prefab);
                const bool fits = used.materials.size() == mesh.slots.size();
                if (used.parts.size() > 1 && used.parts.size() <= 6)
                {
                    std::vector<size_t> order(used.parts.size());
                    for (size_t i = 0; i < order.size(); ++i)
                        order[i] = i;
                    int consistent = 0;
                    do
                    {
                        std::vector<std::string> list;
                        for (size_t i : order)
                            list.insert(list.end(), used.parts[i].begin(), used.parts[i].end());
                        if (list.size() != mesh.slots.size())
                            continue;
                        std::map<std::string, std::string> byName;
                        bool ok = true;
                        for (size_t k = 0; k < list.size() && ok; ++k)
                            ok = byName.emplace(mesh.slots[k], list[k]).first->second == list[k];
                        if (ok && consistent++ == 0)
                            lined.materials = list;
                    } while (std::next_permutation(order.begin(), order.end()));
                    lined.confidence = consistent == 1 ? ImportConfidence::Sure : ImportConfidence::Guess;
                    lined.why = from + (consistent == 1 ? " (its meshes lined up by slot name)" : " (its slots may not line up)");
                }
                else
                {
                    // Sure when it fits the slots and each slot name always gets one material.
                    std::map<std::string, std::string> byName;
                    bool consistent = true;
                    for (size_t k = 0; k < used.materials.size() && k < mesh.slots.size() && consistent; ++k)
                        consistent = byName.emplace(mesh.slots[k], used.materials[k]).first->second == used.materials[k];
                    const bool sure = fits && consistent;
                    lined.confidence = sure ? ImportConfidence::Sure : ImportConfidence::Guess;
                    lined.why = from + (sure ? "" : " (its slots may not line up)");
                }
                linedOf[mesh.path] = std::move(lined);
                break;
            }
        auto lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        };
        // An object of a split file: the pack's prefab drawing it (by its name in the file's sidecar, or, when
        // the sidecar doesn't list them, a prefab named as the object), its list in the object's slot order.
        for (const MeshFacts& mesh : meshes)
        {
            const size_t at = mesh.path.rfind('>');
            if (at == std::string::npos || linedOf.count(mesh.path))
                continue;
            const std::string file = mesh.path.substr(0, at), name = mesh.path.substr(at + 1);
            for (const PackObject& o : pack.objects)
            {
                if (o.mesh != file || !(o.object == name || (o.object.empty() && lower(FileStem(o.prefab)) == lower(name))))
                    continue;
                Lined lined;
                lined.materials = o.materials;
                lined.confidence = o.materials.size() == mesh.slots.size() ? ImportConfidence::Sure : ImportConfidence::Guess;
                lined.why = "the pack's prefab " + FileStem(o.prefab);
                linedOf[mesh.path] = std::move(lined);
                break;
            }
        }
        // A slot name the pack's prefabs always fill with the same material (a modelling program's
        // "Material #27" often means one material across a pack's files): a hint for meshes no prefab uses.
        std::map<std::string, std::set<std::string>> materialsOfSlotName;
        for (const MeshFacts& mesh : meshes)
            if (const auto found = linedOf.find(mesh.path); found != linedOf.end() && found->second.confidence == ImportConfidence::Sure)
                for (size_t k = 0; k < mesh.slots.size() && k < found->second.materials.size(); ++k)
                    if (!found->second.materials[k].empty())
                        materialsOfSlotName[mesh.slots[k]].insert(found->second.materials[k]);

        // Prefabs: one per mesh (a file of separate objects: one per object, the file none).
        for (const MeshFacts& mesh : meshes)
        {
            if (mesh.split)
                continue;
            PrefabGuess p;
            p.mesh = mesh.path;
            const size_t object = mesh.path.rfind('>');
            std::string stem = object == std::string::npos ? FileStem(mesh.path) : mesh.path.substr(object + 1);
            for (const char* prefix : { "SM_", "sm_", "S_", "Mesh_", "mesh_" })
                if (stem.rfind(prefix, 0) == 0)
                {
                    stem = stem.substr(std::string(prefix).size());
                    break;
                }
            p.name = stem;
            p.memory = MeshMemoryEstimate(mesh);
            p.heavy = MeshIsHeavy(mesh);
            p.collider = GuessCollider(mesh, p.colliderConfidence, p.colliderWhy);
            const std::string meshLoose = LooseWithoutPrefix(FileStem(mesh.path));
            std::vector<std::string> slots = mesh.slots;
            if (slots.empty())
                slots.push_back("");
            // What the pack's own files say about this mesh: a prefab's slots in order, or the mesh's
            // sidecar's remaps by slot name.
            const Lined* inPrefab = linedOf.count(mesh.path) ? &linedOf.at(mesh.path) : nullptr;
            const PackMeshSlots* remapped = nullptr;
            const std::string meshFile = mesh.path.substr(0, mesh.path.rfind('>'));   // (an object of a split file: the file's)
            for (const PackMeshSlots& used : pack.meshes)
                if ((used.mesh == mesh.path || used.mesh == meshFile) && !used.bySlotName.empty() && !remapped)
                    remapped = &used;
            for (size_t k = 0; k < slots.size(); ++k)
            {
                const std::string& slot = slots[k];
                SlotMaterialGuess s;
                s.slot = slot;
                const std::string slotLoose = LooseWithoutPrefix(slot);
                // 0. The pack's own files: what the object's prefab draws it with first, when its list fits the
                // slots (the pack's maker chose a material per object; a file whose objects share one slot name,
                // as the author's desk's "Material 001" did, has one name-wide remap for all of them, 2026-11-21); then
                // the mesh's remaps by slot name; then a prefab's list that may not fit.
                if (inPrefab && inPrefab->confidence == ImportConfidence::Sure && k < inPrefab->materials.size()
                    && keyOfPackMaterial.count(inPrefab->materials[k]))
                {
                    s.material = keyOfPackMaterial[inPrefab->materials[k]];
                    s.confidence = ImportConfidence::Sure;
                    s.why = inPrefab->why;
                }
                if (remapped && s.material.empty())
                    if (const auto found = remapped->bySlotName.find(slot); found != remapped->bySlotName.end() && keyOfPackMaterial.count(found->second))
                    {
                        s.material = keyOfPackMaterial[found->second];
                        s.confidence = ImportConfidence::Sure;
                        s.why = modelMaterials.count(s.material) ? "the mesh file's own material" : "the mesh's own settings in the pack";
                    }
                if (s.material.empty() && inPrefab && k < inPrefab->materials.size() && keyOfPackMaterial.count(inPrefab->materials[k]))
                {
                    s.material = keyOfPackMaterial[inPrefab->materials[k]];
                    s.confidence = inPrefab->confidence;
                    s.why = inPrefab->why;
                }
                // 1. The slot's name, the same as a material's key.
                for (const MaterialGuess& m : out.materials)
                    if (s.material.empty() && !slotLoose.empty() && slotLoose == Loose(m.key))
                    {
                        s.material = m.key;
                        s.confidence = ImportConfidence::Sure;
                        s.why = "the slot's name";
                    }
                // 2. One contains the other, if only one material does.
                if (s.material.empty() && !slotLoose.empty())
                {
                    std::vector<const MaterialGuess*> found;
                    for (const MaterialGuess& m : out.materials)
                    {
                        const std::string key = Loose(m.key);
                        if (!key.empty() && (slotLoose.find(key) != std::string::npos || key.find(slotLoose) != std::string::npos))
                            found.push_back(&m);
                    }
                    if (found.size() == 1)
                    {
                        s.material = found[0]->key;
                        s.confidence = ImportConfidence::Guess;
                        s.why = "close to the slot's name";
                    }
                }
                // 2b. The same slot name, always the same material in the pack's prefabs.
                if (s.material.empty())
                    if (const auto found = materialsOfSlotName.find(slot); found != materialsOfSlotName.end() && found->second.size() == 1
                        && keyOfPackMaterial.count(*found->second.begin()))
                    {
                        s.material = keyOfPackMaterial[*found->second.begin()];
                        s.confidence = ImportConfidence::Guess;
                        s.why = "this slot name means it everywhere else in the pack";
                    }
                // 3. The mesh's own name.
                if (s.material.empty())
                    for (const MaterialGuess& m : out.materials)
                        if (!meshLoose.empty() && meshLoose == Loose(m.key))
                        {
                            s.material = m.key;
                            s.confidence = ImportConfidence::Guess;
                            s.why = "the mesh's name";
                        }
                // 4. The pack's only material.
                if (s.material.empty() && out.materials.size() == 1)
                {
                    s.material = out.materials[0].key;
                    s.confidence = ImportConfidence::Guess;
                    s.why = "the pack's only material";
                }
                if (s.material.empty())
                    s.why = "no material matches";
                p.materials.push_back(s);
            }
            out.prefabs.push_back(p);
        }

        // Every material is made, a prefab's or not (a variant no mesh uses, a material pack: the author,
        // 2026-11-19); untick one to leave it out.
        return out;
    }
}

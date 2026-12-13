// RayEngine - how big a pack's textures need to be.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/TextureSizing.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace ray
{
    double TexelDensity(int width, int height, const MeshFacts::Surface& surface)
    {
        if (width <= 0 || height <= 0 || surface.worldArea <= 1e-9 || surface.uvArea <= 1e-12)
            return 0.0;
        // Texels on the surface (its UV area of the whole texture's) over its square metres, as a side.
        return std::sqrt(double(width) * double(height) * surface.uvArea / surface.worldArea);
    }

    uint32_t SuggestedTextureSize(uint32_t current, double density, double target, uint32_t smallest)
    {
        if (current == 0 || density <= 0.0 || target <= 0.0)
            return current;
        const double needed = double(current) * target / density;
        uint32_t size = 1;
        while (size < current && double(size) < needed)
            size *= 2;
        size = std::max(size, std::min(smallest, current));
        return std::min(size, current);
    }

    std::vector<TextureSizing> PlanTextureSizes(const std::vector<TextureInput>& textures, const std::vector<MaterialGuess>& materials,
        const std::vector<PrefabGuess>& prefabs, const std::vector<MeshFacts>& meshes, double target)
    {
        std::map<std::string, const TextureInput*> inputOf;
        for (const TextureInput& t : textures)
            inputOf[t.path] = &t;
        std::map<std::string, const MeshFacts*> meshOf;
        for (const MeshFacts& m : meshes)
            meshOf[m.path] = &m;
        std::map<std::string, const MaterialGuess*> materialOf;
        for (const MaterialGuess& m : materials)
            materialOf[m.key] = &m;

        std::map<std::string, TextureSizing> sizing;
        auto entry = [&](const std::string& path) -> TextureSizing& {
            TextureSizing& s = sizing[path];
            if (s.path.empty())
            {
                s.path = path;
                if (const auto input = inputOf.find(path); input != inputOf.end())
                    s.width = input->second->width, s.height = input->second->height;
            }
            return s;
        };
        for (const MaterialGuess& m : materials)
            if (m.make)
                for (const SlotGuess& slot : m.slots)
                    entry(slot.texture);
        // Each prefab's slots: the material there, its textures, measured on that slot's triangles.
        for (const PrefabGuess& p : prefabs)
        {
            const auto mesh = meshOf.find(p.mesh);
            if (mesh == meshOf.end())
                continue;
            const MeshFacts& facts = *mesh->second;
            for (const SlotMaterialGuess& slot : p.materials)
            {
                const auto material = materialOf.find(slot.material);
                if (material == materialOf.end())
                    continue;
                for (size_t i = 0; i < facts.slots.size() && i < facts.surfaces.size(); ++i)
                {
                    if (facts.slots[i] != slot.slot)
                        continue;
                    for (const SlotGuess& texture : material->second->slots)
                    {
                        TextureSizing& s = entry(texture.texture);
                        // The lowest wins: shrinking lowers it on every mesh at once, so the one where it's
                        // stretched most says how far it can go.
                        const double density = TexelDensity(s.width, s.height, facts.surfaces[i]);
                        if (density > 0.0 && (s.density == 0.0 || density < s.density))
                        {
                            s.density = density;
                            s.mesh = p.mesh;
                        }
                    }
                }
            }
        }
        std::vector<TextureSizing> out;
        for (auto& [path, s] : sizing)
        {
            const uint32_t side = uint32_t(std::max(s.width, s.height));
            s.suggested = SuggestedTextureSize(side, s.density, target);
            out.push_back(s);
        }
        std::stable_sort(out.begin(), out.end(), [](const TextureSizing& a, const TextureSizing& b) {
            return std::max(a.width, a.height) > std::max(b.width, b.height);
        });
        return out;
    }
}

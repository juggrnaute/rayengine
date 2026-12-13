// RayEngine - the viewer's terrain grass (terrain T7, decision 0009): each Terrain's grass field
// kept up to date with its fields, its ground and the camera, and the clumps it shows put into a
// pool of plain entities that the GPU scene draws like any other.
// Copyright (c) 2026 RayEngine contributors.

#include "Viewer.h"

#include <donut/core/log.h>

#include <algorithm>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr double kGrassBudgetMs = 3.0;      // tiles made per frame at most (nearest first)
        constexpr double kGrassRebuildEvery = 0.1;  // seconds between remakes while a rule is dragged, at least
    }

    uint64_t Viewer::GrassKindsKey(const Terrain& terrain, const TerrainOnGpu& gpu, bool trees)
    {
        // Its grass (or trees) list as written, and its layers' ids in order (a Layer rule reads by id).
        Json::StreamWriterBuilder writer;
        writer["indentation"] = "";
        std::string text = Json::writeString(writer, trees ? terrain.trees : terrain.grass);
        if (gpu.rules)
            for (const std::string& id : gpu.rules->layerIds)
                text += "|" + id;
        return std::hash<std::string>()(text) | 1ull;
    }

    void Viewer::RebuildGrassKinds(flecs::entity_t owner, GrassOnGpu& grass, const Terrain& terrain, const TerrainOnGpu& gpu,
        const TerrainTileSet& set, bool layersOnly)
    {
        const flecs::entity entity(m_world.World(), owner);
        const Name* named = entity.try_get<Name>();
        const std::string name = named && !named->value.empty() ? named->value : std::string("Terrain");

        // How much of a layer shows (decision 0009): its weight, with the layers above it taken off.
        // Kept in the same image while its id stays, so the types' rules can keep pointing at it.
        auto shown = [&](size_t index, HeightImage& image) {
            const int size = gpu.rules ? gpu.rules->resolution : 0;
            const size_t count = size_t(size) * size_t(size);
            image.width = image.height = size;
            image.values.assign(count, 1.f);
            auto weight = [&](size_t layer) -> const std::vector<uint8_t>* {
                return layer < gpu.shown.size() && !gpu.shown[layer].empty() && gpu.shown[layer][0].size() == count ? &gpu.shown[layer][0] : nullptr;
            };
            if (index > 0)
            {
                const std::vector<uint8_t>* own = weight(index);
                for (size_t t = 0; t < count; ++t)
                    image.values[t] = own ? float((*own)[t]) / 255.f : 0.f;
            }
            for (size_t above = index + 1; gpu.rules && above < gpu.rules->layers.size(); ++above)
                if (const std::vector<uint8_t>* cover = weight(above))
                    for (size_t t = 0; t < count; ++t)
                        image.values[t] *= 1.f - float((*cover)[t]) / 255.f;
        };
        if (layersOnly)
        {
            // Only the layers moved (painted, re-ruled): the images the rules read made again in place;
            // the tiles where they moved are made again (TerrainOnGpu::grassLayers).
            for (auto& [id, image] : grass.layers)
            {
                const auto at = gpu.rules ? std::find(gpu.rules->layerIds.begin(), gpu.rules->layerIds.end(), id) : std::vector<std::string>::const_iterator();
                if (gpu.rules && at != gpu.rules->layerIds.end())
                    shown(size_t(at - gpu.rules->layerIds.begin()), *image);
            }
            grass.weightsVersion = gpu.weightsVersion;
            return;
        }
        std::map<std::string, std::shared_ptr<HeightImage>> layers;
        grass.readsLayers = false;
        auto layer = [&](const std::string& id) -> const HeightImage* {
            grass.readsLayers = true;
            if (!gpu.rules)
                return nullptr;
            const auto at = std::find(gpu.rules->layerIds.begin(), gpu.rules->layerIds.end(), id);
            if (at == gpu.rules->layerIds.end())
                return nullptr;   // (gone: shows nowhere)
            std::shared_ptr<HeightImage>& image = layers[id];
            if (!image)
            {
                const auto kept = grass.layers.find(id);
                image = kept != grass.layers.end() ? kept->second : std::make_shared<HeightImage>();
                shown(size_t(at - gpu.rules->layerIds.begin()), *image);
            }
            return image.get();
        };

        ProjectContent project(*m_project, *m_assets);
        project.SetScenePath(m_openScene);
        std::vector<std::shared_ptr<const HeightImage>> images;
        std::vector<GrassKind> kinds = project.TerrainGrassKinds(grass.trees ? terrain.trees : terrain.grass,
            grass.trees ? "tree" : "grass", name, layer, images);
        std::string said;
        for (const std::string& warning : project.warnings)
            said += warning + "\n";
        std::string& before = m_grassWarnings[uint64_t(owner) * 2u + (grass.trees ? 1u : 0u)];
        if (said != before)
        {
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            before = said;
        }
        // (A type with no meshes to place grows nothing: its clumps would only cost time.)
        for (size_t k = 0; k < kinds.size(); ++k)
            if (k >= grass.parts.size() || grass.parts[k].empty())
                kinds[k].density = 0.f;

        grass.reach = 0.f;
        for (const GrassKind& kind : kinds)
            grass.reach = std::max(grass.reach, RuleReach(kind.rule));
        std::vector<GrassChange> changes;
        grass.field.Set(std::move(kinds), set.shape, &set.heights, changes);
        grass.pendingLayers = {};   // (every tile is made again)
        grass.images = std::move(images);
        grass.layers = std::move(layers);
        grass.kindsKey = GrassKindsKey(terrain, gpu, grass.trees);
        grass.weightsVersion = gpu.weightsVersion;
        if (!changes.empty())
            if (const WorldTransform* transform = entity.try_get<WorldTransform>())
                ApplyGrassChanges(owner, grass, transform->value.m_translation, changes);
    }

    void Viewer::ApplyGrassChanges(flecs::entity_t owner, GrassOnGpu& grass, const float3& corner, const std::vector<GrassChange>& changes)
    {
        // Enough entities for every slot each type has used, with room to spare when the pool grows
        // (GrassPoolGrowTo), so travelling doesn't add more every few updates: each growth rebuilds
        // the GPU scene's list.
        for (size_t k = 0; k < grass.parts.size() && k < grass.pool.size(); ++k)
        {
            const size_t parts = grass.parts[k].size();
            if (parts == 0)
                continue;
            const size_t slots = grass.field.SlotCount(uint32_t(k));
            std::vector<flecs::entity_t>& pool = grass.pool[k];
            if (pool.size() >= slots * parts)
                continue;
            // A type switched off never grows: its tiles are made again over a few seconds, holding
            // their old slots till then, and growing for them only for ShrinkGrass to remove them
            // rebuilt the GPU scene's list every frame (45 ms; 2026-11-19).
            if (const GrassKind* kind = grass.field.Kind(uint32_t(k)); kind && kind->density <= 0.f)
                continue;
            const size_t want = GrassPoolGrowTo(slots, pool.size() / parts) * parts;
            Transform hidden;
            hidden.position = corner;
            hidden.scale = float3(0.f);
            while (pool.size() < want)
            {
                flecs::entity entity = m_world.CreateEntity("Grass", hidden);
                entity.add<EngineMade>();   // (not the scene's: a project's code doesn't see it)
                if (m_stageDocument)
                    entity.add<Stage>();
                m_world.SetMesh(entity, grass.parts[k][pool.size() % parts].mesh);
                m_tileOwners[entity.id()] = owner;   // (a click on grass selects its Terrain)
                m_placements.push_back(entity.id());
                pool.push_back(entity.id());
            }
        }
        for (const GrassChange& change : changes)
        {
            if (change.kind >= grass.parts.size())
                continue;
            const std::vector<GrassOnGpu::Part>& parts = grass.parts[change.kind];
            const std::vector<flecs::entity_t>& pool = grass.pool[change.kind];
            for (size_t p = 0; p < parts.size(); ++p)
            {
                const size_t index = size_t(change.slot) * parts.size() + p;
                if (index >= pool.size())
                    continue;
                Transform transform;
                if (change.show)
                {
                    // The clump's place, size and turn, with the part where the prefab has it.
                    const GrassClump& clump = change.clump;
                    const Transform& local = parts[p].local;
                    // (Far clumps widen, never grow taller: GrassReach.)
                    const float3 size = clump.scale * float3(clump.widen, 1.f, clump.widen);
                    transform.position = corner + clump.position + applyQuat(clump.rotation, size * local.position);
                    transform.rotation = clump.rotation * local.rotation;
                    transform.scale = size * local.scale;
                }
                else
                {
                    transform.position = corner;
                    transform.scale = float3(0.f);   // (hidden: rays never meet it)
                }
                // (Jumps, not motion: a clump coming or going isn't moving.) Straight into the GPU
                // scene's list, not through the entity's Transform: a fifth of the cost or less
                // (DirectPlacements; 15,000 at once cost 12 ms the other way).
                if (m_gpuScene)
                    m_gpuScene->PlaceDirect(pool[index], ToAffine(transform));
                else
                    m_world.SetTransform(flecs::entity(m_world.World(), pool[index]), transform, true);
            }
        }
    }

    void Viewer::ShrinkGrass(flecs::entity_t owner, GrassOnGpu& grass, const float3& corner, std::chrono::steady_clock::time_point now,
        std::vector<GrassChange>& changes)
    {
        // A pool much bigger than what shows (back from a long Detail Distance, or out of the grass)
        // for a couple of seconds: the clumps packed into its lowest slots and the rest of its
        // entities removed. One rebuild of the GPU scene's list, instead of every frame building the
        // TLAS over hidden clumps.
        constexpr double kSettle = 2.0;
        for (uint32_t k = 0; k < grass.pool.size() && k < grass.parts.size(); ++k)
        {
            const size_t parts = grass.parts[k].size();
            if (parts == 0)
                continue;
            const size_t kept = grass.pool[k].size() / parts, shown = grass.field.ShownCount(k);
            if (k >= grass.oversized.size())
                grass.oversized.resize(k + 1);
            // A type switched off (or with nothing to grow) gives up its whole pool at once: hidden
            // clumps still cost every frame (their mesh's copies keep bending, they lean, the TLAS
            // holds them; 2026-11-19: "trees/grass need to be totally removed from the
            // component for their costs to go away").
            const GrassKind* kind = grass.field.Kind(k);
            const bool off = kind && kind->density <= 0.f;
            if (kept == 0 || (!off && !GrassPoolTooBig(kept, shown)))
            {
                grass.oversized[k] = {};
                continue;
            }
            if (grass.oversized[k] == std::chrono::steady_clock::time_point())
                grass.oversized[k] = now;
            if (!GrassPoolMayShrink(off, std::chrono::duration<double>(now - grass.oversized[k]).count(),
                    std::chrono::duration<double>(now - grass.stillSince).count(), kSettle))
                continue;
            grass.oversized[k] = {};
            changes.clear();
            grass.field.Shrink(k, changes);
            ApplyGrassChanges(owner, grass, corner, changes);
            // Room for a few more (a step forward): a tenth over, then the rest go.
            const size_t keep = off ? 0 : GrassPoolKeep(grass.field.SlotCount(k)) * parts;
            std::vector<flecs::entity_t>& pool = grass.pool[k];
            if (pool.size() <= keep)
                continue;
            std::unordered_set<flecs::entity_t> gone(pool.begin() + std::ptrdiff_t(keep), pool.end());
            for (flecs::entity_t id : gone)
            {
                m_world.DestroyEntity(flecs::entity(m_world.World(), id));   // (the GPU scene rebuilds its list)
                m_tileOwners.erase(id);
            }
            pool.resize(keep);
            m_placements.erase(std::remove_if(m_placements.begin(), m_placements.end(),
                [&](flecs::entity_t id) { return gone.count(id) != 0; }), m_placements.end());
        }
    }

    const GrassKind* Viewer::TerrainTreeKind(flecs::entity_t terrain, const std::string& id) const
    {
        const auto trees = m_trees.find(terrain);
        if (trees == m_trees.end())
            return nullptr;
        for (uint32_t k = 0; k < trees->second.field.KindCount(); ++k)
            if (const GrassKind* kind = trees->second.field.Kind(k); kind && kind->id == id)
                return kind;
        return nullptr;
    }

    void Viewer::UpdateGrass()
    {
        m_stats.grassClumps = 0;
        m_stats.grassEntities = 0;
        m_stats.trees = 0;
        m_stats.treeEntities = 0;
        m_grassMaking = false;
        if ((m_grass.empty() && m_trees.empty()) || m_refresh != Refresh::None || !m_project || !m_assets)
            return;
        const auto now = std::chrono::steady_clock::now();
        for (auto& [owner, gpu] : m_terrainsOnGpu)
        {
            const auto grass = m_grass.find(owner);
            const auto trees = m_trees.find(owner);
            if (grass == m_grass.end() && trees == m_trees.end())
                continue;
            const flecs::entity entity(m_world.World(), owner);
            const Terrain* terrain = entity.is_alive() ? entity.try_get<Terrain>() : nullptr;
            const WorldTransform* transform = entity.is_alive() ? entity.try_get<WorldTransform>() : nullptr;
            const TerrainTileSet* set = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data);
            if (!terrain || !transform || !set)
                continue;
            // Where the ground and the layers changed since last frame: for its grass and its trees alike.
            const TerrainOnGpu::Area ground = gpu.grassGround, layers = gpu.grassLayers;
            gpu.grassGround = {};
            gpu.grassLayers = {};
            const float3 corner = transform->value.m_translation;
            if (grass != m_grass.end())
                UpdateScatter(owner, grass->second, *terrain, gpu, *set, corner, ground, layers, now);
            if (trees != m_trees.end())
                UpdateScatter(owner, trees->second, *terrain, gpu, *set, corner, ground, layers, now);
        }
    }

    void Viewer::UpdateScatter(flecs::entity_t owner, GrassOnGpu& grass, const Terrain& terrain, TerrainOnGpu& onGpu,
        const TerrainTileSet& set, const float3& corner, const TerrainOnGpu::Area& ground, const TerrainOnGpu::Area& layers,
        std::chrono::steady_clock::time_point now)
    {
        std::vector<GrassChange> changes;
        const flecs::entity entity(m_world.World(), owner);
        const bool drawn = terrain.enabled && terrain.present && m_world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity);
        if (!drawn)
        {
            grass.field.Clear(changes);
            ApplyGrassChanges(owner, grass, corner, changes);
            return;
        }

        // Its types or rules changed (the Inspector, undo), or the layers a Layer rule reads were
        // painted or re-ruled: made again, at most so often while a drag goes on.
        const bool kindsChanged = GrassKindsKey(terrain, onGpu, grass.trees) != grass.kindsKey;
        const bool layersChanged = grass.readsLayers && onGpu.weightsVersion != grass.weightsVersion;
        bool touched = false;   // (something besides the camera changed it this frame: GrassStreamsNow)
        if ((kindsChanged || layersChanged) && std::chrono::duration<double>(now - grass.rebuilt).count() >= grass.wait)
        {
            touched = true;
            const auto started = std::chrono::steady_clock::now();
            RebuildGrassKinds(owner, grass, terrain, onGpu, set, !kindsChanged);
            const auto done = std::chrono::steady_clock::now();
            grass.rebuilt = done;
            grass.wait = std::max(kGrassRebuildEvery, 2.0 * std::chrono::duration<double>(done - started).count());
        }
        else if (grass.field.Heights() != &set.heights)
            grass.field.SetHeights(&set.heights);   // (its own data now, or new height steps)
        // Where the ground moved (a brush), as far as its rules read around: those tiles made again.
        // Where the layers moved, once its Layer images show the change (they're remade at most so
        // often while painting): kept until then.
        touched = touched || !ground.Empty();
        if (!ground.Empty())
            grass.field.Invalidate(ground.x0 - grass.reach, ground.z0 - grass.reach, ground.x1 + grass.reach, ground.z1 + grass.reach);
        if (!layers.Empty() && grass.readsLayers)
            grass.pendingLayers.Add(layers.x0, layers.z0, layers.x1, layers.z1);
        if (!grass.pendingLayers.Empty() && grass.weightsVersion == onGpu.weightsVersion)
        {
            grass.field.Invalidate(grass.pendingLayers.x0, grass.pendingLayers.z0, grass.pendingLayers.x1, grass.pendingLayers.z1);
            grass.pendingLayers = {};
            touched = true;
        }

        // Each tree type's hand edits (T6c), where the terrain's edits hold them now; the tiles they
        // changed were marked above.
        if (grass.trees)
        {
            const TerrainEdits* edits = onGpu.data.empty() ? nullptr : Terrains().Find(onGpu.data);
            for (uint32_t k = 0; k < grass.field.KindCount(); ++k)
            {
                const TerrainTreeEdits* treeEdits = nullptr;
                if (edits && !grass.field.Kind(k)->id.empty())
                    if (const auto found = edits->trees.find(grass.field.Kind(k)->id); found != edits->trees.end())
                        treeEdits = &found->second;
                grass.field.SetTreeEdits(k, treeEdits);
            }
        }
        // Each grass type's painting (T7b), where the terrain's edits hold it now (made by its first
        // stroke, moved by copy on write); the tiles it changed were marked above.
        if (!grass.trees)
        {
            const TerrainEdits* edits = onGpu.data.empty() ? nullptr : Terrains().Find(onGpu.data);
            for (uint32_t k = 0; k < grass.field.KindCount(); ++k)
            {
                const TerrainLayerPaint* paint = nullptr;
                if (edits && !grass.field.Kind(k)->id.empty())
                    if (const auto found = edits->paint.find(GrassPaintKey(grass.field.Kind(k)->id)); found != edits->paint.end())
                        paint = &found->second;
                grass.field.SetPaint(k, paint);
            }
        }

        // Grass grows to the Detail Distance, thinning; trees stand everywhere, all of them (shadows
        // and outlines at any distance: the terrain plan).
        GrassReach reach;
        if (grass.trees)
            reach.distance = 1.0e7f;
        else
        {
            reach.distance = terrain.detailDistance;
            reach.thinFrom = terrain.grassThinFrom;
            reach.maxWiden = terrain.grassMaxWiden;
        }
        const float3 camera = DetailPosition();
        if (GrassStreamsNow(length(camera - grass.streamedAt), std::chrono::duration<double>(now - grass.streamedWhen).count(),
                touched, grass.making, !m_grassInSteps))
        {
            grass.making = grass.field.Update(camera - corner, reach, kGrassBudgetMs, changes);
            if (!changes.empty())
                ApplyGrassChanges(owner, grass, corner, changes);
            changes.clear();
            grass.streamedAt = camera;
            grass.streamedWhen = now;
        }
        if (grass.making)
            m_grassMaking = true;   // (tiles still to make: a scene just opened waits for them, Settling)
        if (length(camera - grass.stillAt) > 1.f)
        {
            grass.stillAt = camera;   // (moving: no shrinking till it's stood still a while)
            grass.stillSince = now;
        }
        ShrinkGrass(owner, grass, corner, now, changes);   // (applies its own changes)
        if (grass.field.Full() && !std::exchange(grass.saidFull, true))
        {
            const Name* named = entity.try_get<Name>();
            log::warning("Terrain %s: %s keeps %zu, its most; the farthest aren't placed (lower the %s).", grass.trees ? "trees" : "grass",
                named && !named->value.empty() ? named->value.c_str() : "Terrain", kGrassMaxStored,
                grass.trees ? "trees' Spacing" : "Density or the Detail Distance");
        }
        size_t entities = 0;
        for (const std::vector<flecs::entity_t>& pool : grass.pool)
            entities += pool.size();
        (grass.trees ? m_stats.trees : m_stats.grassClumps) += grass.field.ShownCount();
        (grass.trees ? m_stats.treeEntities : m_stats.grassEntities) += entities;
    }
}

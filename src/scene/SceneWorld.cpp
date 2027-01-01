// RayEngine - the scene world.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SoundComponents.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace donut::math;

namespace ray
{
    affine3 ToAffine(const Transform& t)
    {
        // Row vectors: scale first, then rotate, then move (the same order as glTF and Donut).
        return scaling(t.scale) * t.rotation.toAffine() * translation(t.position);
    }

    quat RotationFromEulerDegrees(const float3& degrees)
    {
        const float3 r = radians(degrees);
        const quat x = rotationQuat(float3(1.f, 0.f, 0.f), r.x);
        const quat y = rotationQuat(float3(0.f, 1.f, 0.f), r.y);
        const quat z = rotationQuat(float3(0.f, 0.f, 1.f), r.z);
        return y * x * z;   // Z first, then X, then Y
    }

    static float WrapNear(float angle, float hint)
    {
        return angle + 360.f * std::round((hint - angle) / 360.f);
    }

    float3 EulerDegreesFromRotation(const float3x3& r, const float3& hint)
    {
        // RotationFromEulerDegrees turns by Z, then X, then Y. Read back from the matrix (row
        // vectors: element [i][j] is row i, column j).
        float3 e;
        const float sinX = std::clamp(-r.row2.y, -1.f, 1.f);
        e.x = std::asin(sinX);
        if (std::abs(sinX) < 0.99999f)
        {
            e.y = std::atan2(r.row2.x, r.row2.z);
            e.z = std::atan2(r.row0.y, r.row1.y);
        }
        else
        {
            // Looking straight up or down: Y and Z turn about the same axis; put it all in Y.
            e.y = std::atan2(-r.row0.z, r.row0.x);
            e.z = 0.f;
        }
        e = degrees(e);

        // The same rotation has a second set of angles, and each angle repeats every 360 degrees:
        // take whichever is nearest to what the instance had, as Unity does.
        const float3 candidates[2] = { e, float3(180.f - e.x, e.y + 180.f, e.z + 180.f) };
        float3 best = e;
        float bestDistance = INFINITY;
        for (float3 c : candidates)
        {
            c = float3(WrapNear(c.x, hint.x), WrapNear(c.y, hint.y), WrapNear(c.z, hint.z));
            const float distance = std::abs(c.x - hint.x) + std::abs(c.y - hint.y) + std::abs(c.z - hint.z);
            if (distance < bestDistance)
            {
                best = c;
                bestDistance = distance;
            }
        }
        return best;
    }

    void DecomposeTransform(const affine3& t, const float3& hintDegrees, float3& position, float3& rotationDegrees, float3& scale)
    {
        position = t.m_translation;
        scale = float3(length(t.m_linear.row0), length(t.m_linear.row1), length(t.m_linear.row2));
        float3x3 rotation = t.m_linear;
        rotation.row0 = scale.x > 1e-12f ? rotation.row0 / scale.x : float3(1.f, 0.f, 0.f);
        rotation.row1 = scale.y > 1e-12f ? rotation.row1 / scale.y : float3(0.f, 1.f, 0.f);
        rotation.row2 = scale.z > 1e-12f ? rotation.row2 / scale.z : float3(0.f, 0.f, 1.f);
        // A mirrored transform (negative determinant): one negative scale keeps it a rotation.
        if (dot(cross(rotation.row0, rotation.row1), rotation.row2) < 0.f)
        {
            scale.x = -scale.x;
            rotation.row0 = -rotation.row0;
        }
        rotationDegrees = EulerDegreesFromRotation(rotation, hintDegrees);
    }

    SceneWorld::SceneWorld()
    {
        // Components an instance takes from its prefab live: edit the prefab and every instance
        // sees the change, unless it set its own value (docs/spec/01, tests/FlecsPrefabTests).
        m_world.component<Name>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Transform>();
        m_world.component<WorldTransform>();
        m_world.component<StaticMesh>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<MeshAsset>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<MaterialSlots>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<HeightFog>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Volume>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<CameraPath>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<CameraKey>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<DirectionalLight>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<PointLight>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<SpotLight>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Sky>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Clouds>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Exposure>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ToneMapping>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Bloom>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<PostShader>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ComputePass>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<SurfaceEffect>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<SoundSource>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<SoundListener>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<WhiteBalance>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ColourAdjustments>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ChannelMixer>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<LiftGammaGain>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ShadowsMidtonesHighlights>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<SplitToning>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ColourLookup>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Vignette>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ChromaticAberration>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<FilmGrain>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<LensDistortion>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<DepthOfField>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<AspectRatio>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<HeatHaze>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<LensFlare>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Wind>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Water>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Terrain>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Collider>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Rigidbody>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Character>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<NavAgent>().add(flecs::OnInstantiate, flecs::Inherit);   // navigation N3
        m_world.component<GameCamera>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Animator>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<BlendShapes>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ShapeWeights>().add(flecs::OnInstantiate, flecs::DontInherit);
        m_world.component<SkinPose>().add(flecs::OnInstantiate, flecs::DontInherit);   // (each instance its own pose)
        m_world.component<AnimatorPlayback>().add(flecs::OnInstantiate, flecs::DontInherit);
        m_world.component<Socket>().add(flecs::OnInstantiate, flecs::Inherit);
        // Game UI's (U1). Missing at first: instances owned copies, and the first override on any of
        // them (a drag in the UI view) dropped the rest as if removed (2026-11-09).
        m_world.component<Screen>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<UiRect>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Panel>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<UiImage>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Label>().add(flecs::OnInstantiate, flecs::Inherit);   // (forgotten in U2 at first: the same bug, 2026-11-12)
        m_world.component<Button>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Toggle>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<Slider>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ProgressBar>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ScrollView>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<UiList>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<UiFollow>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<UiTextField>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<ListRow>().add(flecs::OnInstantiate, flecs::Inherit);
        m_world.component<BoneAttachment>().add(flecs::OnInstantiate, flecs::DontInherit);
        m_world.component<PrefabInfo>().add(flecs::OnInstantiate, flecs::DontInherit);
        m_world.component<InstanceInfo>();
        m_world.component<InstanceDetails>();
        m_world.component<PartOf>();
        m_world.component<Parts>();
        m_world.component<Stage>();
        m_world.component<PrefabMissing>();
        m_world.component<Inactive>();
        m_world.component<SceneParent>();
    }

    flecs::entity SceneWorld::CreateEntity(const std::string& name, const Transform& transform, flecs::entity parent)
    {
        flecs::entity entity = parent
            ? m_world.entity(flecs::Parent{ parent }, nullptr)
            : m_world.entity();
        if (parent)
            parent.add<SceneParent>();
        entity.set<Name>({ name });
        entity.set<Transform>(transform);
        entity.set<WorldTransform>({});
        m_dirty.push_back(entity.id());
        MarkRenderDirty();
        return entity;
    }

    flecs::entity SceneWorld::CreateInstance(flecs::entity prefab, const Transform& transform)
    {
        flecs::entity entity = m_world.entity();
        if (prefab)
            entity.is_a(prefab);
        entity.set<Transform>(transform);
        entity.set<WorldTransform>({});
        m_dirty.push_back(entity.id());
        MarkRenderDirty();
        return entity;
    }

    flecs::entity SceneWorld::CreatePart(flecs::entity node, flecs::entity parent, flecs::entity_t owner, const Transform& transform)
    {
        flecs::entity entity = m_world.entity();
        entity.is_a(node);
        entity.set<Transform>(transform);
        entity.set<WorldTransform>({});
        entity.set<PartOf>({ owner, parent.id() });
        flecs::entity(m_world, owner).ensure<Parts>().list.push_back(entity.id());
        m_dirty.push_back(entity.id());
        MarkRenderDirty();
        return entity;
    }

    void SceneWorld::SetPartParent(flecs::entity part, flecs::entity parent)
    {
        PartOf& link = part.get_mut<PartOf>();
        if (link.parent == parent.id())
            return;
        link.parent = parent.id();
        m_dirty.push_back(part.id());
        ++m_renderVersion;
    }

    void SceneWorld::SetPartOrder(flecs::entity owner, std::vector<flecs::entity_t> parts)
    {
        if (parts.empty())
        {
            if (owner.has<Parts>())
                owner.remove<Parts>();
            return;
        }
        owner.ensure<Parts>().list = std::move(parts);
    }

    flecs::entity SceneWorld::ParentOf(flecs::entity entity)
    {
        if (const PartOf* part = entity.try_get<PartOf>())
            return flecs::entity(entity.world(), part->parent);
        const flecs::Parent* parent = entity.try_get<flecs::Parent>();
        return parent && parent->value ? flecs::entity(entity.world(), parent->value) : flecs::entity();
    }

    void SceneWorld::SetParent(flecs::entity entity, flecs::entity parent)
    {
        const flecs::Parent* current = entity.try_get<flecs::Parent>();
        const flecs::entity_t now = current ? current->value : 0;
        if (now == (parent ? parent.id() : 0))
            return;
        if (parent)
        {
            entity.set<flecs::Parent>({ parent });
            parent.add<SceneParent>();
        }
        else
            entity.remove<flecs::Parent>();
        m_dirty.push_back(entity.id());
        ++m_renderVersion;   // it moves in the world (the GPU scene updates the moved ones)
    }

    bool SceneWorld::ActiveInHierarchy(flecs::entity entity)
    {
        for (flecs::entity e = entity; e; e = ParentOf(e))
            if (e.has<Inactive>())
                return false;
        return true;
    }

    void SceneWorld::DestroyEntity(flecs::entity entity)
    {
        // Everything under it, deepest last in the list, destroyed from the end: flecs would delete
        // the entities parented with its Parent by itself, but not parts (see PartOf).
        std::vector<flecs::entity> all = { entity };
        for (size_t i = 0; i < all.size(); ++i)
            ForEachChild(all[i], [&](flecs::entity child) { all.push_back(child); });
        // A part leaving an instance that stays (a prefab lost a child) is taken off its list.
        if (const PartOf* part = entity.try_get<PartOf>())
        {
            flecs::entity owner(m_world, part->owner);
            if (Parts* parts = owner.is_alive() ? owner.try_get_mut<Parts>() : nullptr)
            {
                std::unordered_set<flecs::entity_t> gone;
                for (flecs::entity e : all)
                    gone.insert(e.id());
                std::erase_if(parts->list, [&](flecs::entity_t id) { return gone.count(id) != 0; });
                if (parts->list.empty())
                    owner.remove<Parts>();
            }
        }
        for (auto it = all.rbegin(); it != all.rend(); ++it)
        {
            ;   // (a dead entity left in m_dirty is skipped: its ID, with its generation, is never alive again)
            if (it->is_alive())
                it->destruct();
        }
        MarkRenderDirty();
    }

    void SceneWorld::SetTransform(flecs::entity entity, const Transform& transform, bool teleport)
    {
        entity.set<Transform>(transform);
        if (teleport)
            entity.add<Teleported>();
        m_dirty.push_back(entity.id());
        ++m_renderVersion;   // moved, not added or removed: the GPU scene updates just this one
    }

    void SceneWorld::SetMesh(flecs::entity entity, uint32_t mesh)
    {
        entity.set<StaticMesh>({ mesh });
        MarkRenderDirty();
    }

    void SceneWorld::Clear()
    {
        // Every scene entity and every prefab (and its parts) the documents made. Found by queries that
        // match prefabs and disabled entities too: delete_with leaves prefab entities alone, so each
        // reopened scene kept the last one's prefabs (twice the storage after one reopen).
        std::vector<flecs::entity_t> doomed;
        const auto collect = [&](flecs::iter& it) {
            while (it.next())
                for (const auto i : it)
                    doomed.push_back(it.entity(i).id());
        };
        const ecs_flags32_t everything = EcsQueryMatchPrefab | EcsQueryMatchDisabled;
        m_world.query_builder<>().with<Transform>().query_flags(everything).build().run(collect);
        m_world.query_builder<>().with<PrefabInfo>().query_flags(everything).build().run(collect);
        m_world.defer_begin();
        for (const flecs::entity_t id : doomed)
            if (const flecs::entity entity(m_world, id); entity.is_alive())
                entity.destruct();
        m_world.defer_end();
        m_dirty.clear();
        m_moved.clear();
        MarkRenderDirty();
    }

    void SceneWorld::UpdateTransforms()
    {
        if (m_dirty.empty())
            return;

        // Only the topmost changed entities need visiting: resolving one also resolves everything
        // below it, so an entity whose ancestor is also dirty is skipped.
        // Sorted, so an entity listed twice is visited once and ancestors are found by search
        // (a sorted list: 100,000 moved per frame of a drag cost a third less than a hash set).
        std::sort(m_dirty.begin(), m_dirty.end());
        m_dirty.erase(std::unique(m_dirty.begin(), m_dirty.end()), m_dirty.end());
        std::vector<flecs::entity> roots;
        roots.reserve(m_dirty.size());
        for (flecs::entity_t id : m_dirty)
        {
            flecs::entity entity(m_world, id);
            if (!entity.is_alive())
                continue;
            bool ancestorDirty = false;
            for (flecs::entity p = ParentOf(entity); p; p = ParentOf(p))
                if (std::binary_search(m_dirty.begin(), m_dirty.end(), p.id()))
                {
                    ancestorDirty = true;
                    break;
                }
            if (!ancestorDirty)
                roots.push_back(entity);
        }
        // Emptied, and its memory given back when it was big (loading lists every entity, some
        // several times: kept, that was 70 bytes per wall of the 100,000-wall test).
        if (m_dirty.capacity() > 65536)
            std::vector<flecs::entity_t>().swap(m_dirty);
        else
            m_dirty.clear();

        for (flecs::entity root : roots)
        {
            affine3 parentWorld = affine3::identity();
            if (const flecs::entity p = ParentOf(root))
                if (const WorldTransform* pw = p.try_get<WorldTransform>())
                    parentWorld = pw->value;
            Resolve(root, parentWorld);
        }
    }

    void SceneWorld::SetAttachment(flecs::entity entity, const affine3* boneToParent)
    {
        const BoneAttachment* now = entity.try_get<BoneAttachment>();
        if (!boneToParent)
        {
            if (!now)
                return;
            entity.remove<BoneAttachment>();
        }
        else
        {
            if (now && all(now->value.m_linear.row0 == boneToParent->m_linear.row0) && all(now->value.m_linear.row1 == boneToParent->m_linear.row1)
                && all(now->value.m_linear.row2 == boneToParent->m_linear.row2) && all(now->value.m_translation == boneToParent->m_translation))
                return;
            entity.set<BoneAttachment>({ *boneToParent });
        }
        MarkMoved(entity);
    }

    void SceneWorld::Resolve(flecs::entity entity, const affine3& parentWorld)
    {
        const Transform* local = entity.try_get<Transform>();
        WorldTransform* world = entity.try_get_mut<WorldTransform>();
        affine3 value = parentWorld;
        if (local && world)
        {
            // (A socket, animation A4: its bone between it and its parent.)
            const BoneAttachment* bone = entity.try_get<BoneAttachment>();
            value = bone ? ToAffine(*local) * bone->value * parentWorld : ToAffine(*local) * parentWorld;
            world->value = value;
            m_moved.push_back(entity.id());
        }
        ForEachChild(entity, [&](flecs::entity child) { Resolve(child, value); });
    }

    uint32_t SceneWorld::EntityCount() const
    {
        return uint32_t(m_world.count<Transform>());
    }

    uint32_t SceneWorld::TableCount() const
    {
        return uint32_t(Tables().size());
    }

    std::vector<SceneWorld::TableInfo> SceneWorld::Tables() const
    {
        std::vector<TableInfo> tables;
        auto add = [&](flecs::iter& it) {
            while (it.next())
            {
                TableInfo info{ it.table().str().c_str(), uint32_t(it.count()) };
                const ecs_type_t* type = ecs_table_get_type(it.table());
                for (int32_t i = 0; i < type->count; ++i)
                    if (const ecs_type_info_t* component = ecs_get_type_info(m_world.c_ptr(), type->array[i]))
                        info.bytesPerEntity += uint32_t(component->size);
                tables.push_back(std::move(info));
            }
        };
        // Scene entities (all have a Transform), then prefabs, which queries skip unless asked.
        m_world.query_builder<>().with<Transform>().build().run(add);
        m_world.query_builder<>().with<PrefabInfo>().with(flecs::Prefab).build().run(add);
        std::sort(tables.begin(), tables.end(), [](const TableInfo& a, const TableInfo& b) { return a.entities > b.entities; });
        return tables;
    }
}

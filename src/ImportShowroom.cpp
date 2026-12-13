// RayEngine - the Import Assistant's showroom (see ImportShowroom.h).
// Copyright (c) 2026 RayEngine contributors.

#include "ImportShowroom.h"
#include "ProjectContent.h"
#include "assets/StarterCube.h"
#include "scene/StarterObjects.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    Showroom BuildShowroom(const std::vector<ShowroomPrefab>& prefabs, const std::vector<ShowroomSphere>& spheres, const Guid& floorMaterial)
    {
        Showroom room;
        const float gap = 0.6f;

        // Rows about as wide as the whole lot would be deep: a square-ish block, not a line a hundred
        // props long.
        float area = 0.f;
        for (const ShowroomPrefab& p : prefabs)
        {
            const float3 size = p.bounds.isempty() ? float3(1.f) : p.bounds.diagonal();
            area += (std::max(size.x, 0.3f) + gap) * (std::max(size.z, 0.3f) + gap);
        }
        const float rowWidth = std::max(8.f, std::sqrt(area) * 1.2f);

        std::vector<InstanceData> placed;
        float x = 0.f, z = 0.f, rowDepth = 0.f;
        auto newRow = [&] {
            if (x > 0.f)
            {
                z += rowDepth + 2.f * gap;
                x = 0.f;
                rowDepth = 0.f;
            }
        };
        // The materials first, each on a sphere (the engine's: 1 m, its pivot at its centre): in the front
        // rows, nearest a camera looking along +Z, so no prefab stands between it and a framed sphere
        // (2026-11-20: the camera ended up behind or inside a prefab). Then the prefabs.
        // Sorted under Empties, as anyone would sort a scene (2026-11-22: "an organizing Empty called
        // Materials and one called Prefabs"; the Hierarchy stays the ordinary one): the spheres under Materials,
        // the prefabs under Prefabs, a file split into several under an Empty of its own there.
        std::vector<InstanceData> empties;
        auto empty = [&](const std::string& name, const std::string& parent) {
            InstanceData group;
            group.id = NewEntityId();
            group.prefab = BuiltinPrefabGuid(kGroupPrefab);
            group.name = name;
            group.parent = parent;
            empties.push_back(group);
            return group.id;
        };
        const std::string materialsGroup = spheres.empty() ? std::string() : empty("Materials", "");
        const std::string prefabsGroup = prefabs.empty() ? std::string() : empty("Prefabs", "");
        std::map<std::string, std::string> fileGroups;
        for (const ShowroomSphere& each : spheres)
        {
            const Guid& material = each.material;
            if (x > 0.f && x + 1.f > rowWidth)
                newRow();
            InstanceData sphere = PlainObjectFrom(MaterialPreviewObject(material));
            if (!each.name.empty())
                sphere.name = each.name;
            sphere.parent = materialsGroup;
            sphere.position = float3(x + 0.5f, 0.5f, z + 0.5f);
            room.instanceOfMaterial[material.ToString()] = sphere.id;
            room.contents = room.contents | box3(float3(x, 0.f, z), float3(x + 1.f, 1.f, z + 1.f));
            placed.push_back(sphere);
            x += 1.f + gap;
            rowDepth = std::max(rowDepth, 1.f);
        }

        newRow();
        // Shortest first: the rows rise away from the camera, so a framed prefab is seen over the ones in
        // front of it rather than hidden behind a tall one.
        std::vector<ShowroomPrefab> byHeight = prefabs;
        std::stable_sort(byHeight.begin(), byHeight.end(), [](const ShowroomPrefab& a, const ShowroomPrefab& b) {
            auto height = [](const ShowroomPrefab& p) { return p.bounds.isempty() ? 1.f : p.bounds.diagonal().y; };
            return height(a) < height(b);
        });
        for (const ShowroomPrefab& p : byHeight)
        {
            const box3 bounds = p.bounds.isempty() ? box3(float3(-0.5f, 0.f, -0.5f), float3(0.5f, 1.f, 0.5f)) : p.bounds;
            const float3 size = max(bounds.diagonal(), float3(0.3f));
            if (x > 0.f && x + size.x > rowWidth)
                newRow();
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = p.prefab;
            instance.prefabPath = p.path;
            if (p.group.empty())
                instance.parent = prefabsGroup;
            else if (const auto found = fileGroups.find(p.group); found != fileGroups.end())
                instance.parent = found->second;
            else
                instance.parent = fileGroups[p.group] = empty(p.group, prefabsGroup);
            // Its bounds' corner at (x, 0, z): standing on the floor, in its slot of the row.
            instance.position = float3(x - bounds.m_mins.x, -bounds.m_mins.y, z - bounds.m_mins.z);
            room.instanceOfPrefab[p.prefab.ToString()] = instance.id;
            room.contents = room.contents | box3(float3(x, 0.f, z), float3(x + size.x, size.y, z + size.z));
            placed.push_back(instance);
            x += size.x + gap;
            rowDepth = std::max(rowDepth, size.z);
        }
        // Centred on the origin, on a floor a little bigger than it all.
        const float3 centre = room.contents.isempty() ? float3(0.f) : room.contents.center();
        const float3 shift(-centre.x, 0.f, -centre.z);
        for (InstanceData& instance : placed)
            instance.position += shift;
        if (!room.contents.isempty())
            room.contents = box3(room.contents.m_mins + shift, room.contents.m_maxs + shift);
        const float3 extent = room.contents.isempty() ? float3(10.f) : room.contents.diagonal();

        // Clear air: the fog's 200 m haze hid what's being looked at (2026-11-20: "set fog attenuation
        // distance to like 1000 for this importer scene, the current one is distracting").
        PrefabFileData atmosphere = AtmosphereObject();
        for (ComponentData& c : atmosphere.entities.front().components)
            if (c.Type() == "HeightFog")
                c.fields["attenuationDistance"] = 1000.0;
        room.scene.instances.push_back(PlainObjectFrom(atmosphere));
        room.scene.instances.push_back(PlainObjectFrom(PostProcessingObject()));
        InstanceData sun = PlainObject("Sun", "DirectionalLight");
        sun.position = float3(0.f, 3.f, 0.f);
        sun.rotation = float3(50.f, 160.f, 0.f);   // (high: a showroom wants light on everything, not a sunset)
        room.scene.instances.push_back(sun);
        InstanceData floor = PlainObjectFrom(PlaneObject(floorMaterial));
        floor.name = "Floor";
        floor.scale = float3(std::max(1.f, (extent.x + 6.f) / kPlaneSize), 1.f, std::max(1.f, (extent.z + 6.f) / kPlaneSize));
        room.scene.instances.push_back(floor);
        room.scene.instances.insert(room.scene.instances.end(), empties.begin(), empties.end());
        room.scene.instances.insert(room.scene.instances.end(), placed.begin(), placed.end());
        return room;
    }
}

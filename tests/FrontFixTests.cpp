// RayEngine - decision 0017 (objects face +Z): a project from before has its cameras and lights
// turned once, wherever their turn is written, so they look and shine where they did.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "scene/Components.h"
#include "scene/FrontFix.h"

#include <cmath>
#include <map>

using namespace ray;
using namespace donut::math;

namespace
{
    bool Near(const float3& a, const float3& b) { return length(a - b) < 1e-4f; }

    float3 Read(const Json::Value& v)
    {
        return float3(v[0].asFloat(), v[1].asFloat(), v[2].asFloat());
    }

    PrefabEntityData Entity(const std::string& id, const std::string& name, const std::string& parent, const std::string& component = "",
        float3 rotation = float3(0.f))
    {
        PrefabEntityData e;
        e.id = id;
        e.name = name;
        e.parent = parent;
        e.rotation = rotation;
        if (!component.empty())
        {
            ComponentData c;
            c.id = component + "#ab12";
            e.components.push_back(c);
        }
        return e;
    }
}

TEST_CASE("Front +Z: turning half round keeps what faced -Z facing the same way along +Z, its up the same")
{
    CHECK(Near(TurnHalfRoundDegrees(float3(-1.5f, 160.f, 0.f)), float3(1.5f, -20.f, 0.f)));
    CHECK(Near(TurnHalfRoundDegrees(float3(0.f, 0.f, 0.f)), float3(0.f, 180.f, 0.f)));
    for (const float3 degrees : { float3(-40.f, 0.f, 0.f), float3(35.f, 160.f, 12.f), float3(-80.f, -95.f, -30.f), float3(10.f, 200.f, 170.f) })
    {
        const quat before = RotationFromEulerDegrees(degrees);
        const quat after = RotationFromEulerDegrees(TurnHalfRoundDegrees(degrees));
        INFO(degrees.x << " " << degrees.y << " " << degrees.z);
        CHECK(Near(applyQuat(after, float3(0.f, 0.f, 1.f)), applyQuat(before, float3(0.f, 0.f, -1.f))));
        CHECK(Near(applyQuat(after, float3(0.f, 1.f, 0.f)), applyQuat(before, float3(0.f, 1.f, 0.f))));
        CHECK(std::abs(TurnHalfRoundDegrees(degrees).y) <= 180.f);
    }
    CHECK(FacesForward("Camera"));
    CHECK(FacesForward("DirectionalLight"));
    CHECK(FacesForward("SpotLight"));
    CHECK_FALSE(FacesForward("PointLight"));
}

TEST_CASE("Front +Z: cameras and lights are turned where their turn is written; nothing else is")
{
    // Player.prefab: a root with a Character, a Head with a Camera, a Body (a mesh), a Hand.
    const Guid player = Guid::Generate(), sun = Guid::Generate(), rock = Guid::Generate(), rig = Guid::Generate();
    std::map<Guid, PrefabFileData> prefabs;
    PrefabFileData& p = prefabs[player];
    p.entities = { Entity("00000001", "Player", "", "Character"), Entity("00000002", "Head", "00000001", "Camera", float3(-10.f, 0.f, 0.f)),
        Entity("00000003", "Body", "00000001", "StaticMesh", float3(0.f, 90.f, 0.f)), Entity("00000004", "Hand", "00000001", "", float3(5.f, 0.f, 0.f)) };
    // Sun.prefab: a Directional Light on its root.
    prefabs[sun].entities = { Entity("00000011", "Sun", "", "DirectionalLight") };
    // Rock.prefab: a mesh.
    prefabs[rock].entities = { Entity("00000021", "Rock", "", "StaticMesh") };
    // Rig.prefab: a Player nested inside (its own placement turned), the nested Head's turn overridden.
    {
        PrefabFileData& r = prefabs[rig];
        r.entities = { Entity("00000031", "Rig", "") };
        PrefabEntityData nested = Entity("00000032", "", "00000031", "", float3(0.f, 30.f, 0.f));
        nested.prefab = player;
        nested.edits.overrides["00000002"]["rotation"] = Json::Value(Json::arrayValue);
        for (float v : { -20.f, 0.f, 0.f })
            nested.edits.overrides["00000002"]["rotation"].append(v);
        r.entities.push_back(nested);
        PrefabEntityData nestedSun = Entity("00000033", "", "00000031", "", float3(-50.f, 10.f, 0.f));
        nestedSun.prefab = sun;
        r.entities.push_back(nestedSun);
    }
    const PrefabFileData original = prefabs[rig];
    const PrefabLookup lookup = [&](const Guid& guid) -> const PrefabFileData* {
        const auto found = prefabs.find(guid);
        return found != prefabs.end() ? &found->second : nullptr;
    };

    // The prefabs: the Head (a Camera of its own) turned, the Body and the Hand not, the root's no turn.
    std::vector<std::string> turned;
    PrefabFileData playerFile = prefabs[player];
    CHECK(TurnPrefabToFrontPlusZ(playerFile, lookup, turned));
    CHECK(Near(playerFile.entities[1].rotation, float3(10.f, 180.f, 0.f)));
    CHECK(Near(playerFile.entities[2].rotation, float3(0.f, 90.f, 0.f)));
    CHECK(Near(playerFile.entities[3].rotation, float3(5.f, 0.f, 0.f)));
    REQUIRE(turned.size() == 1);
    CHECK(turned[0] == "Head");
    // The rig: the nested Player's own placement stays (its root has no Camera), its Head's override
    // is turned; the nested Sun's placement is turned (its root shines).
    turned.clear();
    PrefabFileData rigFile = prefabs[rig];
    CHECK(TurnPrefabToFrontPlusZ(rigFile, lookup, turned));
    CHECK(Near(rigFile.entities[1].rotation, float3(0.f, 30.f, 0.f)));
    CHECK(Near(Read(rigFile.entities[1].edits.overrides["00000002"]["rotation"]), float3(20.f, 180.f, 0.f)));
    CHECK(Near(rigFile.entities[2].rotation, float3(50.f, -170.f, 0.f)));
    CHECK(turned.size() == 2);
    PrefabFileData rockFile = prefabs[rock];
    CHECK_FALSE(TurnPrefabToFrontPlusZ(rockFile, lookup, turned));

    // A scene: a Sun placed (turned), a rock (not), a Camera made with Create > Camera (an Empty with
    // it added: turned), a Player whose Hand was given a Spot Light here (the Hand's turn, from the
    // prefab, written turned as an override) and whose Head's turn this scene overrides (turned).
    SceneFileData scene;
    InstanceData sunLine;
    sunLine.id = "aaaaaaaa";
    sunLine.prefab = sun;
    sunLine.rotation = float3(-1.5f, 160.f, 0.f);
    InstanceData rockLine;
    rockLine.id = "bbbbbbbb";
    rockLine.prefab = rock;
    rockLine.rotation = float3(0.f, 45.f, 0.f);
    InstanceData cameraLine;
    cameraLine.id = "cccccccc";
    cameraLine.prefab = BuiltinPrefabGuid(kGroupPrefab);
    cameraLine.name = "Camera";
    cameraLine.rotation = float3(-30.f, 0.f, 0.f);
    cameraLine.added["00000000"]["Camera#c4m3"] = Json::Value(Json::objectValue);
    InstanceData playerLine;
    playerLine.id = "dddddddd";
    playerLine.prefab = player;
    playerLine.rotation = float3(0.f, 90.f, 0.f);
    playerLine.added["00000004"]["SpotLight#5p07"] = Json::Value(Json::objectValue);
    for (float v : { 0.f, 0.f, 0.f })
        playerLine.overrides["00000002"]["rotation"].append(v);
    scene.instances = { sunLine, rockLine, cameraLine, playerLine };
    turned.clear();
    CHECK(TurnSceneToFrontPlusZ(scene, lookup, turned));
    CHECK(Near(scene.instances[0].rotation, float3(1.5f, -20.f, 0.f)));
    CHECK(Near(scene.instances[1].rotation, float3(0.f, 45.f, 0.f)));
    CHECK(Near(scene.instances[2].rotation, float3(30.f, 180.f, 0.f)));
    CHECK(Near(scene.instances[3].rotation, float3(0.f, 90.f, 0.f)));   // (the player's root: no camera)
    CHECK(Near(Read(scene.instances[3].overrides["00000002"]["rotation"]), float3(0.f, 180.f, 0.f)));
    CHECK(Near(Read(scene.instances[3].overrides["00000004"]["rotation"]), float3(-5.f, 180.f, 0.f)));
    CHECK(turned.size() == 4);
    CHECK(prefabs[rig].entities.size() == original.entities.size());   // (judged from the files as read)
}

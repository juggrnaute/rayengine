// RayEngine - the MCP server's tools that read (agents plan A2): the open scene, an object's
// components, the selection, the assets, the components' reference, the Console, the Stats, whether
// it's playing, and a picture of the Scene view. What they read is handed in (McpContext), so they
// run without the editor in the tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "agents/McpServer.h"
#include "editor/ConsoleLog.h"
#include "project/Guid.h"
#include "scene/ComponentReflection.h"

#include <functional>
#include <string>
#include <vector>

namespace ray
{
    class SceneDocument;
    class AssetDatabase;
    struct EngineStats;

    // An animation clip as agents see it (animation A2): named "<file>#<clip>" in fields.
    struct ClipInfo
    {
        Guid guid;
        std::string name;
        std::string path;       // its mesh file, Assets-relative
        float seconds = 0.f;
    };
    using ClipList = std::function<std::vector<ClipInfo>()>;
    // A Clip field's value as agents give it ("Characters/Run.fbx#Run", "Characters/Run.fbx" for the
    // file's first clip, or a GUID) as the GUID files hold; false with `error` if no clip fits.
    bool ResolveClipValue(const ClipList& clips, const std::string& text, std::string& guid, std::string& error);

    struct McpContext
    {
        // Each may be null (no scene open, no project): the tools then say so.
        std::function<SceneDocument*()> document;
        std::function<std::string()> scenePath;             // "Scenes/Forest.scene" ("" none)
        std::function<bool()> sceneUnsaved;
        std::function<const AssetDatabase*()> assets;
        std::function<std::vector<std::string>()> selection;   // scene addresses, as the Hierarchy selects
        std::function<std::vector<ConsoleLog::Message>()> console;
        std::function<const EngineStats*()> stats;
        std::function<double()> frameMs;
        std::function<bool()> playing;
        std::function<Json::Value()> playExtras;            // while playing: physics numbers, and so on
        std::function<Json::Value()> code;                  // the project's code: loaded, components, systems
        // The Scene view as a JPEG no wider than `maxWidth` (false with `error` when there's none).
        std::function<bool(int maxWidth, std::vector<unsigned char>& jpeg, int& width, int& height, std::string& error)> capture;
        // The Inspector's slot names and shader settings (InspectInstance's helpers).
        MeshSlotNames meshSlots;
        ShaderFieldSpecs shaderFields;
        ClipList clips;                                     // every clip of the project's mesh files
        std::function<bool(const Guid& mesh)> meshSkinned;  // whether a mesh is skinned (Static Mesh's Animated shown)
        // The Scene view's own camera (the editor's, not a Camera object): where it is and which way it
        // looks; put somewhere looking at a point; or put so the objects `ids` fill the view (none: the
        // whole scene), as the F key does. False with `why` when it can't (playing: the view is the game's).
        std::function<bool(donut::math::float3& position, donut::math::float3& forward, std::string& why)> view;
        std::function<bool(const donut::math::float3& position, const donut::math::float3& lookAt, std::string& why)> setView;
        std::function<bool(const std::vector<std::string>& ids, std::string& why)> frame;
    };

    // Adds the reading tools to `server`.
    void AddSceneTools(McpServer& server, McpContext context);

    // What the server tells an agent when it connects: what the engine is and how the scene is
    // named (objects by their scene address), in a few lines.
    std::string McpInstructions();
}

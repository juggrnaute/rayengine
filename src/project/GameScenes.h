// RayEngine - the game's scenes, by name (game builds GB1, docs/plans/game-build.md): which scene
// `ray::Scene::Load("Cave")` means, and what File > Build Settings lists. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"

#include <string>
#include <string_view>
#include <vector>

namespace ray
{
    struct SceneFile
    {
        Guid guid;
        std::string path;   // relative to Assets/, '/' separators
    };

    // A scene's name: its file's name without ".scene" ("Levels/Cave.scene" is "Cave").
    std::string SceneNameOf(std::string_view path);

    // The scene `name` names, among the game's scenes (`listed`, by GUID, from Project.json) or, with
    // none listed, among all the project's (`all`): its name ("Cave"), or its path in Assets with or
    // without ".scene" ("Levels/Cave"); capitals don't matter. Two with the same name: the first
    // listed. Empty if there's none, with `error` saying why.
    std::string FindGameScene(std::string_view name, const std::vector<Guid>& listed, const std::vector<SceneFile>& all, std::string& error);

    // The scene the game opens on: the first listed that's in the project (empty if none is).
    std::string FirstGameScene(const std::vector<Guid>& listed, const std::vector<SceneFile>& all);

    // The same for a scene's GUID (a ray::SceneRef field).
    std::string FindGameSceneById(const Guid& scene, const std::vector<Guid>& listed, const std::vector<SceneFile>& all, std::string& error);

    // Names two or more of the listed scenes share (only the first of them can be loaded by name).
    std::vector<std::string> SharedSceneNames(const std::vector<Guid>& listed, const std::vector<SceneFile>& all);
}

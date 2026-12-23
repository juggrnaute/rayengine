// RayEngine - ready-made objects with their code (docs/plans/ui.md, U4d): Hierarchy > Create > Recipes >
// HUD, Pause Menu, First Person Player and Third Person Player. Each is a guide recipe
// (docs/code.md) done for you: its code written into the project's Assets/Code folder when it isn't there,
// and the objects the recipe says to set up made in the scene (plain Empties, no prefab), with every
// field the recipe says to drag in already filled. The code here is the guide's, line for line (a test
// checks), so the two can't drift. No GPU: tested on its own.
#pragma once

#include "scene/SceneFiles.h"

#include <string>
#include <vector>

namespace ray
{
    struct CodeTemplateFile
    {
        const char* name;   // "PauseMenu.cpp", in Assets/Code
        const char* code;   // the guide's recipe, as is
    };

    struct CodeTemplate
    {
        const char* group;         // "UI" or "Player": Create > Recipes puts a line between groups
        const char* name;          // its item, and its root object's name: "Pause Menu"
        const char* recipe;        // the guide's recipe it is (docs/code.md's heading)
        const char* tooltip;
        std::vector<CodeTemplateFile> files;
        std::vector<std::string> needs;   // the components its code makes (all known: the code is in)
        PrefabFileData (*build)();        // its objects (described as a prefab file would be: CreateObjectsCommand)
        bool inFrontOfView = false;       // placed where the Scene view looks (else at the origin: a UI)
        const char* cameraObject = nullptr;   // its object of this name (a camera at the top) left out if the scene has one
        // An object field filled in from the scene when placed: `field` of its component `component`
        // gets the scene's first object with a `has` component (the Weather's Atmosphere: the object
        // with the Clouds). Left empty when the scene has none (dragged in by hand).
        struct SceneField
        {
            const char* component = nullptr;
            const char* field = nullptr;
            const char* has = nullptr;
        };
        SceneField sceneField;
    };

    // The ready-made objects, in Create > Recipes' order.
    const std::vector<CodeTemplate>& CodeTemplates();
}

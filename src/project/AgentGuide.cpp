// RayEngine - AGENTS.md in a project.
// Copyright (c) 2026 RayEngine contributors.

#include "project/AgentGuide.h"

#include "project/AssetMeta.h"

#include <fstream>
#include <sstream>

namespace ray
{
    namespace
    {
        const char* kGuide = R"(# Working on this project

This is a game project for RayEngine, a path-tracing game engine built on components and systems
(an ECS). These notes are for a coding agent (and anyone new): read them before changing anything.
The last section, "This machine", is rewritten by the editor whenever it opens the project; the rest
is yours to add to.

## The project

- `Assets/`: the game's content: meshes, materials, textures, prefabs (`.prefab`), scenes
  (`.scene`). Each asset has a `.meta` file beside it holding its ID: move or rename assets in the
  editor's Explorer, never by hand, or the ID is lost.
- The game's C++ code is in `Assets/` too, in any folder: every `.cpp` and `.h` there is built into one
  library. (An empty project has none: make the first `.cpp` where it suits, `Assets/Code/` say. The
  editor writes its `.meta` file.)
- `Cache/`: made by the editor (builds, imported meshes). Never edit it; never commit it.
- `UserSettings/`: this machine's editor layout. Not shared.

## Read first

The paths are in "This machine", below.

1. `docs/code.md` in the engine's folder: how a project's code works, with recipes (a first-person
   player, pickups, physics). Start here.
2. `include/rayengine/` in the engine's folder: the headers, the exact API. Every declaration has a
   comment saying what it does. `RayEngine.h` includes them all.
3. `docs/reference.html` in the engine's folder, its **Components** part: every component the
   engine has (Collider, Rigidbody, Character, Camera, lights, Water, Terrain...) with each field's
   name in files, default and range.
4. `docs/assets.md` in the engine's folder: the prefab and scene files, if you need to edit them.

## The rules for code

- **Components are plain data**: a struct of `float`, `int`, `bool`, `ray::Color`, `ray::Vec3`,
  `ray::PrefabRef`, `ray::SceneRef`, `ray::ClipRef` (an animation clip), `ray::SoundRef` (a sound: `ray::Sound::Play`) and `ray::Text` (a short text) fields, listed in
  `RAY_COMPONENT(Type, field, ...)` right after the struct. No `std::string`, `std::vector` or
  pointers in a component. Fields not listed are kept but not saved.
- **Scenes and singletons**: `ray::Scene::Load("Cave")` (or a `ray::SceneRef`) goes to another of the
  game's scenes (File > Build Settings). A singleton (a game manager) is an always-loaded prefab
  (File > Build Settings > Always Loaded), never placed in a scene; data on no object is
  `ray::Game::Get<Type>()`. Both live through scene loads until Stop.
- **Systems do the work**: `RAY_SYSTEM(Name, ray::Phase::Gameplay, (ray::Transform& t, const Type& c))`
  runs every frame while playing, once per object with those components. Phases, in order: `Input`,
  `Gameplay`, then physics, then `AfterGameplay`. Take what a system changes by `&`, what it reads
  by `const&`, and `ray::Object self` only to reach the object itself (its name, other components,
  destroying it). The engine's own components are components too: `ray::Rigidbody&`,
  `ray::Character&`, `ray::PointLight&` as parameters, or `self.Get<ray::PointLight>()`; their fields
  are the Inspector's settings (changed while playing; Stop puts them back), and some have calls
  (`AddForce`, `Move`, `Play`). `ray::Find<ray::Vignette>()` finds the scene's post effects, fog or sky.
- **Keep objects, not pointers**: a pointer from `Get` or `Find` is good for its frame only. Keep a
  `ray::Object` (found once with `ray::Scene::First<Type>()` or `ray::Object::Find("Name")`), or a
  `ray::Ref<Type>` field (not in `RAY_COMPONENT`), which looks its component up on each use.
- **Multiply speeds by `ray::Time::Delta()`**; never by it for mouse movement (already per frame).
- **Physics**: a Collider makes an object solid; add a Rigidbody to make it move. A **Character**
  walks (`character.Move(velocity)` on a `ray::Character&` parameter, every frame) but doesn't fall by itself: add falling
  speed while `IsGrounded()` is false. The game looks through the switched-on **Camera**.
- **Particles**: a **Particle Emitter** component (its Shader: Particles Sharp, Soft or Solid, and its
  settings in the Inspector, or presets) gives them off; `self.GetInChildren<ray::ParticleEmitter>()`
  (its own, else the first below it) gives `Play`, `Stop` (the living ones live on; `Stop(true)` clears
  them), `Burst(count)` (now; `Burst()` its Burst setting's: an explosion with Rate 0), and its
  settings as fields (`rate`, `lifetime`).
- **Animation**: an **Animator** component plays clips on the skinned meshes under it;
  `self.GetInChildren<ray::Animator>()` (its own, else the first below it) gives `Play`, `CrossFade` and `Blend` (by a
  value: idle, walk and run by speed), all fine to call every frame; `Layer(1)` with `SetMask` (body
  parts or a bone) and `SetWeight` plays over the base on some bones (waving while running);
  `Fired("Footstep")` says whether a clip's event (set on the clip in its file's Inspector) passed;
  `RootMotion()` is the clip's own travel (the Animator's Root Motion: Move the Object or Report Only).
  The guide has a first-person and a third-person player to start from. Clips by name as the mesh
  Inspector lists them, `"<file>#<clip>"`, or a `ray::ClipRef` field. The guide's recipe "Animate a
  character by how it moves" is the starting point. A clip made for another human figure plays on
  any humanoid (its body parts matched by bone names, fixed in the mesh file's Inspector, Humanoid).
- **A component name must not be one of the engine's** (the build says so if it is). If more than one
  file uses a component, put it in a header.
- Objects face **+Z** (`Vec3::Forward()`, a Camera's view, a light's beam, an imported model's front);
  their right is **-X** (`Vec3::Right()`); a positive X tilt turns the front down.
- Don't name other game engines in anything the project shows (UI text, log messages).

## Checking your work

- **Build the code yourself** with the command in "This machine": it builds exactly as the editor
  does (in a folder of its own, so an open editor isn't disturbed), prints the compiler's errors with
  their file and line, and lists the components and systems it found. Exit code 0: built and
  loads; 1: errors; 2: no code. Fix every error and warning it prints.
- **The editor rebuilds on its own** a moment after a code file is saved, and loads the new
  code. Ask the user to press Play to try it; they see the result, and the Console shows the code's
  `ray::Log` messages.

## Setting up the scene

Adding components to objects, placing prefabs and tuning fields is done in the editor. If the user
has let agents connect (Help > Connect an Agent) and you have the editor's tools (`get_scene`,
`place_prefab`, `add_component`, `set_field`, `play`, `capture_scene_view` and the rest), use them:
each change is an undo step the user can take back. Otherwise ask the user to do it in the
Inspector, saying exactly what: "select Player, Add Component > First Person, set Walk Speed to 5".
Editing `.prefab` and `.scene` files by hand is possible (the
editor picks up the change; `docs/assets.md` describes them), but only when the user agrees, and never
while those files have unsaved changes in the editor.
)";

        std::string MachineSection(const std::filesystem::path& projectFolder, const std::filesystem::path& engineFolder,
            const std::filesystem::path& engineProgram)
        {
            std::string s = std::string(kAgentGuideMachineHeading) + "\n\n";
            s += "Written by the editor when it opened this project; every path here is this machine's.\n\n";
            s += "- The engine's folder: `" + ToUtf8(engineFolder) + "`\n";
            // (A packaged engine: every guide is a part of the one page, and the headers are in source/.)
            std::error_code ec;
            const std::filesystem::path packaged = engineFolder / "source" / "include" / "rayengine";
            const bool package = std::filesystem::exists(packaged, ec);
            s += "- Its docs: `" + ToUtf8(engineFolder / "docs") + "` ("
                + (package ? "`reference.html`: `code.md` and `assets.md` are parts of it" : "`code.md`, `reference.html`, `assets.md`") + ")\n";
            s += "- Its headers: `" + ToUtf8(package ? packaged : engineFolder / "include" / "rayengine") + "`\n";
            s += "- Build this project's code:\n\n```\n\"" + ToUtf8(engineProgram) + "\" --build-code --project \"" + ToUtf8(projectFolder) + "\"\n```\n\n"
                 "(In PowerShell, put `& ` before the quoted program.)\n";
            return s;
        }
    }

    std::string AgentGuideText(const std::filesystem::path& projectFolder, const std::filesystem::path& engineFolder,
        const std::filesystem::path& engineProgram)
    {
        return std::string(kGuide) + "\n" + MachineSection(projectFolder, engineFolder, engineProgram);
    }

    bool WriteAgentGuide(const std::filesystem::path& projectFolder, const std::filesystem::path& engineFolder,
        const std::filesystem::path& engineProgram, bool create, std::string& error)
    {
        const std::filesystem::path path = projectFolder / kAgentGuideFile;
        std::error_code ec;
        std::string text;
        if (std::filesystem::exists(path, ec))
        {
            std::ifstream in(path, std::ios::binary);
            std::stringstream read;
            read << in.rdbuf();
            const std::string old = read.str();
            // The user's part kept; the machine's section (to the end) made again.
            const size_t at = old.find(std::string("\n") + kAgentGuideMachineHeading);
            if (at == std::string::npos)
                return true;   // (a guide of the user's own, without the editor's section: left as it is)
            const std::string kept = at == std::string::npos ? old + (old.empty() || old.back() == '\n' ? "" : "\n") : old.substr(0, at + 1);
            text = kept + (at == std::string::npos ? "\n" : "") + MachineSection(projectFolder, engineFolder, engineProgram);
            if (text == old)
                return true;
        }
        else if (!create)
            return true;
        else
            text = AgentGuideText(projectFolder, engineFolder, engineProgram);
        if (!WriteTextFile(path, text))
        {
            error = "couldn't write " + ToUtf8(path);
            return false;
        }
        return true;
    }
}

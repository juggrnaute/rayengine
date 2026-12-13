// RayEngine - the MCP server's tools that change the scene (agents plan A3): place a prefab, create
// an object, delete, move, set a field, add or remove a component, rename, switch on or off,
// select; and Play, Stop, build the code, ask to save; and files (A4): a prefab from an object, a
// new material, deleting assets (which asks the user). Every change is one of the editor's own
// commands, so it's one undo step, named for the agent ("Agent: Place Coin"); scene edits wait while
// playing, as the user's do; saving asks the user first (2026-10-20). What they act on is
// handed in (EditContext), so they run without the editor in the tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "agents/McpServer.h"
#include "agents/SceneTools.h"
#include "assets/MaterialAsset.h"
#include "editor/Commands.h"

#include <functional>
#include <memory>
#include <string>

namespace ray
{
    class AssetDatabase;
    class EditorScene;

    // An agent's change: the editor's command, named "Agent: ..." in Edit > Undo.
    class AgentCommand : public Command
    {
    public:
        explicit AgentCommand(std::unique_ptr<Command> inner) : m_inner(std::move(inner)) {}
        std::string Name() const override { return "Agent: " + m_inner->Name(); }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override { return m_inner->Do(scene); }
        void Undo(EditorScene& scene) override { m_inner->Undo(scene); }
        bool ChangesScene() const override { return m_inner->ChangesScene(); }
        [[nodiscard]] Command& Inner() { return *m_inner; }

    private:
        std::unique_ptr<Command> m_inner;
    };

    struct EditContext
    {
        std::function<EditorScene*()> scene;                     // null: no scene open
        std::function<const AssetDatabase*()> assets;
        ClipList clips;                                          // animation clips ("<file>#<clip>" in set_field)
        // Why scene edits can't happen now ("" when they can): playing, prefab mode.
        std::function<std::string()> editBlocked;
        // Runs a command as the user's edits run (undo history); true if it changed something.
        std::function<bool(std::unique_ptr<Command>)> execute;
        std::function<bool()> playing;
        std::function<bool(bool play, std::string& why)> setPlaying;   // Play (true) or Stop; false with why
        std::function<bool(std::string& why)> buildCode;
        // Asks the user to save the scene (a prompt in the editor); false with why if it can't ask.
        std::function<bool(std::string& why)> requestSave;

        // Files (A4). Makes a prefab from the object `id` in `folder` (as dragging it onto the
        // Explorer does; the object becomes an instance of it, one undo step); `variant`: for an
        // instance of a prefab, a variant of it rather than an original copy. The new path, or
        // false with why.
        std::function<bool(const std::string& id, const std::string& folder, bool variant, std::string& path, std::string& why)>
            createPrefab;
        // A new material file `name`.material in `folder` (numbered when taken) with `material`'s values.
        std::function<bool(const std::string& folder, const std::string& name, const MaterialAsset& material, std::string& path,
            std::string& why)>
            createMaterial;
        // Asks the user to delete these assets (the editor's Delete prompt); false with why if it can't ask.
        std::function<bool(const std::vector<std::string>& paths, std::string& why)> requestDelete;
    };

    // A folder under Assets/ an agent named, made tidy ("Prefabs/Coins", forward slashes, no leading
    // or trailing slash); false (and why) if it leaves Assets/ ("..", a drive, an absolute path).
    bool AgentAssetPath(const std::string& path, std::string& tidy, std::string& why);

    // Adds the changing tools to `server`.
    void AddEditTools(McpServer& server, EditContext context);
}

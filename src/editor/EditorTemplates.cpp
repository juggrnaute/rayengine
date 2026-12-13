// RayEngine - the editor's ready-made objects with their code (U4d, docs/plans/ui.md): Create > Recipes >
// HUD, Pause Menu, First Person Player and Third Person Player. Each does a guide
// recipe's steps for you (2026-11-13: "doing the steps the human would do (described in the
// recipe)"): its code into Code/ if it isn't there, a wait while it builds, then the recipe's objects made in
// the scene, plain Empties with their components, every field it drags in filled. The recipes themselves: editor/CodeTemplates.

#include "editor/Editor.h"
#include "editor/CodeTemplates.h"
#include "editor/PlacementEdits.h"
#include "Viewer.h"
#include "scene/ValueComponents.h"

#include <donut/core/log.h>
#include <imgui.h>

#include <fstream>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        // How many of its components the project's loaded code makes.
        size_t KnownTypes(const CodeTemplate& recipe)
        {
            size_t known = 0;
            for (const std::string& type : recipe.needs)
                if (const ValueType* found = FindValueType(type); found && found->fromProjectCode)
                    ++known;
            return known;
        }
    }

    void Editor::DrawCodeTemplateItems()
    {
        // Create > Recipes: kept apart from Create's plain objects, as these write code into the
        // project too (2026-11-13: "because these are gameplay code - maybe we group them by
        // "Recipes?" submenu in Create").
        if (!ImGui::BeginMenu("Recipes"))
            return;
        const std::vector<CodeTemplate>& recipes = CodeTemplates();
        for (size_t i = 0; i < recipes.size(); ++i)
        {
            if (i > 0 && std::string(recipes[i].group) != recipes[i - 1].group)
                ImGui::Separator();
            const bool waiting = m_templateWaiting == i;
            if (ImGui::MenuItem(recipes[i].name, nullptr, false, !waiting))
                CreateFromCodeTemplate(i);
            ImGui::SetItemTooltip("%s", waiting ? "Its code is building: placed once it's built." : recipes[i].tooltip);
        }
        ImGui::EndMenu();
    }

    void Editor::CreateFromCodeTemplate(size_t index)
    {
        const CodeTemplate& recipe = CodeTemplates()[index];
        if (!m_scene || RefuseWhilePlaying("Can't create objects"))
            return;
        if (InPrefabMode())
        {
            log::warning("%s goes in a scene: leave the prefab first (the arrow at the Hierarchy's top).", recipe.name);
            return;
        }
        if (m_templateWaiting != SIZE_MAX)
        {
            log::warning("%s's code is still building: one at a time.", CodeTemplates()[m_templateWaiting].name);
            return;
        }
        // Its code in already (loaded, every component known): placed now.
        const size_t known = KnownTypes(recipe);
        if (known == recipe.needs.size())
        {
            PlaceCodeTemplate(index);
            return;
        }
        // Some of it, not all: the project has code of its own with those names (writing the recipe's
        // as well would define them twice, and the build would fail).
        if (known > 0)
        {
            log::error("%s: the project's code has some of its components already (%s, ...) but not all. Add the rest by hand, "
                       "from the guide's \"%s\" (Help > Documentation).",
                recipe.name, recipe.needs.front().c_str(), recipe.recipe);
            return;
        }
        // Write its files (not over one there already: it's yours), then build.
        const std::filesystem::path code = m_viewer.ProjectFolder() / "Code";
        const bool newFolder = !m_viewer.HasCode();
        std::error_code ec;
        std::filesystem::create_directories(code, ec);
        for (const CodeTemplateFile& file : recipe.files)
        {
            const std::filesystem::path path = code / file.name;
            if (std::filesystem::exists(path, ec))
            {
                log::info("%s: Code/%s is there already, kept as it is.", recipe.name, file.name);
                continue;
            }
            std::ofstream out(path, std::ios::binary);
            out << file.code;
            if (!out)
            {
                log::error("%s: couldn't write Code/%s.", recipe.name, file.name);
                return;
            }
            log::info("%s: wrote Code/%s (the guide's \"%s\").", recipe.name, file.name, recipe.recipe);
        }
        if (newFolder)
        {
            // (The Code folder's CMake file and its example, Spin.cpp, beside them; then built.)
            std::string error;
            if (!m_viewer.CreateCodeFolder(error))
            {
                log::error("%s: couldn't make the Code folder: %s.", recipe.name, error.c_str());
                return;
            }
        }
        else if (!m_viewer.CodeBuilding())
            m_viewer.BuildCode();   // (else the watcher builds again after the build that's running)
        log::info("%s: building its code; placed once it's built.", recipe.name);
        m_templateWaiting = index;
        m_templateSawBuild = m_viewer.CodeBuilding();
    }

    void Editor::UpdateCodeTemplate()
    {
        if (m_templateWaiting == SIZE_MAX)
            return;
        const CodeTemplate& recipe = CodeTemplates()[m_templateWaiting];
        if (!m_scene || InPrefabMode())
        {
            m_templateWaiting = SIZE_MAX;   // (the scene closed or changed: not placed)
            return;
        }
        if (KnownTypes(recipe) == recipe.needs.size())
        {
            if (m_playing)
                return;   // (after Stop)
            const size_t index = m_templateWaiting;
            m_templateWaiting = SIZE_MAX;
            PlaceCodeTemplate(index);
            return;
        }
        if (m_viewer.CodeBuilding())
        {
            m_templateSawBuild = true;
            return;
        }
        // A build ran and ended without the components: it failed (its errors are in the Console).
        if (m_templateSawBuild && m_viewer.CodeBroken())
        {
            log::error("%s: its code didn't build (the errors are above). Fix them and save, then Create it again.", recipe.name);
            m_templateWaiting = SIZE_MAX;
        }
    }

    bool Editor::PlaceCodeTemplate(size_t index)
    {
        const CodeTemplate& recipe = CodeTemplates()[index];
        SceneDocument& document = m_scene->Document();
        // Its objects, as plain Empties in the scene (not a prefab: 2026-11-13, "reduces clutter
        // and allows the dev to turn them into prefabs later if desired").
        PrefabFileData objects = recipe.build();
        // Its camera, an object of its own at the top (the third-person player's), not made again when
        // the scene has one by that name.
        if (recipe.cameraObject)
        {
            bool found = false;
            m_viewer.World().World().each([&](flecs::entity entity, const Name& name) {
                if (!found && name.value == recipe.cameraObject && m_viewer.World().InCurrentStage(entity))
                    found = true;
            });
            if (found)
                std::erase_if(objects.entities, [&](const PrefabEntityData& e) { return e.name == recipe.cameraObject; });
        }
        // A field of its own that is one of the scene's objects (the Weather's Atmosphere): the first
        // scene object with that component (the lowest id, so the same one each time), by its address.
        if (recipe.sceneField.component)
            if (const ValueType* has = FindValueType(recipe.sceneField.has))
            {
                flecs::entity found;
                const flecs::entity_t hasId = EngineComponentId(m_viewer.World().World(), *has);
                for (const flecs::entity line : document.InstancesInOrder())
                    if (!found && hasId && line.has(hasId))
                        found = line;
                if (found)
                    for (PrefabEntityData& entity : objects.entities)
                        for (ComponentData& component : entity.components)
                            if (component.Type() == recipe.sceneField.component)
                                component.fields[recipe.sceneField.field] = document.AddressOf(found);
                else
                    log::info("%s: the scene has no object with %s; drag yours into its %s.", recipe.name, has->label,
                        recipe.sceneField.field);
            }
        // Where the view looks (a player), or at the origin (a UI: where it is doesn't matter).
        SceneDocument::Placement placement;
        if (recipe.inFrontOfView)
        {
            float3 origin, direction;
            m_viewer.ViewportRay(float2(0.5f, 0.5f), origin, direction);
            placement.position = DropPoint(origin, direction, false, 0.f);
        }
        auto command = std::make_unique<CreateObjectsCommand>(BuiltinPrefabGuid(kGroupPrefab), std::move(objects),
            UniqueInstanceName(document, recipe.name), "", placement);
        const CreateObjectsCommand* created = command.get();
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() == before)
        {
            log::error("%s: couldn't make its objects.", recipe.name);
            return false;
        }
        m_scrollHierarchyToActive = true;
        RevealInHierarchy(created->PlacedId());
        log::info("%s: made. %s", recipe.name, recipe.tooltip);
        return true;
    }
}

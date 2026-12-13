// RayEngine - the editor's MCP server (docs/plans/agents.md, A2 to A4): switched on per project in
// Help > Connect an Agent (off until then: 2026-10-20, "especially for users who do not want
// AI"), listening on this machine only, its tools reading what the panels show and changing the
// scene through the editor's commands. The window lists what agents did and can stop them; the Scene
// toolbar's Agent button shows one is connected.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "agents/EditTools.h"
#include "agents/McpBridge.h"
#include "agents/SceneTools.h"
#include "editor/EditorScene.h"
#include "editor/EditorTheme.h"
#include "play/GameRuntime.h"
#include "project/AssetMeta.h"

#include <donut/app/ApplicationBase.h>
#include <donut/core/log.h>
#include <imgui_internal.h>   // MarkIniSettingsDirty

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace donut;

namespace ray
{
    void Editor::StartAgentServer()
    {
        if (!m_mcp)
        {
            m_mcp = std::make_unique<McpServer>();
            m_mcp->SetInstructions(McpInstructions());
            McpContext context;
            context.document = [this]() -> SceneDocument* { return m_scene ? &m_scene->Document() : nullptr; };
            context.scenePath = [this] { return m_viewer.OpenScenePath(); };
            context.sceneUnsaved = [this] { return SceneUnsaved(); };
            context.assets = [this] { return m_viewer.Assets(); };
            context.selection = [this] { return m_scene ? m_scene->Selection() : std::vector<std::string>(); };
            context.console = [this] { return m_console.Snapshot(); };
            context.stats = [this] { return &m_viewer.Stats(); };
            context.frameMs = [this] { return m_viewer.GetProfiler().Frame().smoothed; };
            context.playing = [this] { return m_playing; };
            context.playExtras = [this] {
                Json::Value play(Json::objectValue);
                if (const GameRuntime* runtime = m_viewer.Runtime(); runtime && runtime->Playing())
                {
                    const PhysicsWorld::Stats& physics = runtime->Physics().LastStats();
                    play["physicsMs"] = physics.milliseconds;
                    play["bodies"] = physics.bodies;
                    play["moving"] = physics.moving;
                    play["characters"] = physics.characters;
                    for (const std::string& stopped : runtime->StoppedSystems())
                        play["stoppedSystems"].append(stopped);
                }
                return play;
            };
            context.code = [this] {
                Json::Value code(Json::objectValue);
                const GameCode* loaded = m_viewer.Code();
                code["hasCode"] = m_viewer.HasCode();
                code["building"] = m_viewer.CodeBuilding();
                code["loaded"] = loaded && loaded->Loaded();
                if (loaded && loaded->Loaded())
                {
                    code["components"] = Json::Value(Json::arrayValue);
                    for (const std::string& name : loaded->Components())
                        code["components"].append(name);
                    code["systems"] = Json::Value(Json::arrayValue);
                    for (const GameCode::System& system : loaded->Systems())
                        code["systems"].append(system.name);
                }
                return code;
            };
            context.capture = [this](int maxWidth, std::vector<unsigned char>& jpeg, int& width, int& height, std::string& error) {
                return m_viewer.CaptureSceneView(maxWidth, jpeg, width, height, error);
            };
            context.meshSlots = [this](const Guid& mesh) { return m_viewer.MeshSlotNames(mesh); };
            context.shaderFields = [this](const std::string& type, const Guid& shader) { return m_viewer.ShaderSettingsOf(type, shader); };
            const ClipList clips = [this] {
                std::vector<ClipInfo> list;
                for (const ProjectContent::ClipChoice& choice : m_viewer.ClipChoices())
                    list.push_back({ choice.guid, choice.name, choice.path, choice.seconds });
                return list;
            };
            context.clips = clips;
            context.meshSkinned = [this](const Guid& mesh) { return m_viewer.MeshSkinned(mesh); };
            // The Scene view's own camera (get_view, set_view, frame_objects): not while playing, when the
            // view is the game's camera.
            context.view = [this](donut::math::float3& position, donut::math::float3& forward, std::string&) {
                position = m_viewer.Camera().Position();
                forward = m_viewer.Camera().Forward();
                return true;
            };
            context.setView = [this](const donut::math::float3& position, const donut::math::float3& lookAt, std::string& why) {
                if (m_playing)
                {
                    why = "The game is playing: the view is the game's camera (play with play=false stops it).";
                    return false;
                }
                m_viewer.Camera().LookAt(position, lookAt);
                return true;
            };
            context.frame = [this](const std::vector<std::string>& ids, std::string& why) {
                if (m_playing)
                {
                    why = "The game is playing: the view is the game's camera (play with play=false stops it).";
                    return false;
                }
                if (!m_scene)
                {
                    why = "No scene is open.";
                    return false;
                }
                for (const std::string& id : ids)
                    if (!m_scene->Document().Find(id))
                    {
                        why = "No object with the id \"" + id + "\" (get_scene lists them).";
                        return false;
                    }
                FrameObjects(ids);
                return true;
            };
            AddSceneTools(*m_mcp, std::move(context));

            // Changing the scene (A3): the editor's commands, as the user's edits.
            EditContext edit;
            edit.scene = [this]() -> EditorScene* { return m_scene.get(); };
            edit.assets = [this] { return m_viewer.Assets(); };
            edit.clips = clips;
            edit.editBlocked = [this]() -> std::string {
                if (m_playing)
                    return "The game is playing: scene edits wait for Stop (play with play=false).";
                if (InPrefabMode())
                    return "The editor is editing a prefab (prefab mode): agents change scenes only, for now. Ask the user to "
                           "go back to the scene.";
                return {};
            };
            edit.execute = [this](std::unique_ptr<Command> command) {
                return m_scene && !m_playing && m_history.Execute(std::move(command), *m_scene);
            };
            edit.playing = [this] { return m_playing; };
            edit.setPlaying = [this](bool play, std::string& why) {
                if (play == m_playing)
                    return true;
                if (play && !CanPlay())
                {
                    why = InPrefabMode() ? "The editor is in prefab mode: no scene to play." : "No scene is open.";
                    return false;
                }
                play ? StartPlay() : StopPlay();
                if (m_playing != play)
                    why = "The editor couldn't (a drag in progress?): try again in a moment.";
                return m_playing == play;
            };
            edit.buildCode = [this](std::string& why) {
                if (!m_viewer.HasCode())
                {
                    why = "The project has no code (no Code/CMakeLists.txt).";
                    return false;
                }
                m_viewer.BuildCode();
                return true;
            };
            edit.requestSave = [this](std::string& why) {
                if (!m_scene || InPrefabMode())
                {
                    why = "There's no scene to save (prefab mode, or none open).";
                    return false;
                }
                if (!SceneUnsaved())
                {
                    why = "The scene has no unsaved changes.";
                    return false;
                }
                m_agentAsksToSave = true;
                return true;
            };
            edit.createPrefab = [this](const std::string& id, const std::string& folder, bool variant, std::string& path, std::string& why) {
                const std::vector<std::string> made =
                    CreatePrefabsFromInstances({ id }, folder, variant ? NewPrefabKind::Variant : NewPrefabKind::Original, true);
                if (made.empty())
                {
                    why = "Couldn't make the prefab (a part of an instance can't be one on its own; get_console says why).";
                    return false;
                }
                path = made.front();
                return true;
            };
            edit.createMaterial = [this](const std::string& folder, const std::string& name, const MaterialAsset& material, std::string& path,
                                      std::string& why) {
                path = m_viewer.CreateMaterial(folder, name, material);
                if (path.empty())
                    why = "Couldn't write the material (get_console says why).";
                else
                    m_touchedAssets.push_back(path);
                return !path.empty();
            };
            edit.requestDelete = [this](const std::vector<std::string>& paths, std::string& why) {
                if (!m_deletePaths.empty())
                {
                    why = "The editor is already asking the user about deleting something: try again after they answer.";
                    return false;
                }
                const std::string& open = m_viewer.OpenScenePath();
                for (const std::string& path : paths)
                {
                    std::error_code ec;
                    if (!std::filesystem::exists(m_viewer.AssetsFolder() / FromUtf8(path), ec))
                    {
                        why = "No asset at \"" + path + "\" (list_assets lists them).";
                        return false;
                    }
                    if (!open.empty() && (open == path || open.compare(0, path.size() + 1, path + "/") == 0))
                    {
                        why = path + " is (or holds) the open scene: it can't be deleted while it's open.";
                        return false;
                    }
                }
                RequestDeleteAssets(paths, true);
                return true;
            };
            AddEditTools(*m_mcp, std::move(edit));
            m_mcp->AddStepsTool();   // (last: it runs the others)
            // A picture waits for frames drawn since it was asked for (alone, or reached as a step of
            // do_steps: the steps before it are in them, and the denoiser has had them to settle on); not
            // longer than a second, nor at all when minimized (nothing is drawn then: the last picture).
            m_mcp->SetWait("capture_scene_view", [this](bool first) {
                m_viewer.DrawUnfocusedFor(kAgentDrawSeconds);
                const double now = McpServer::Now();
                if (first)
                {
                    m_pictureAskedAt = now;
                    m_pictureAskedFrame = m_viewer.FramesDrawn();
                }
                const bool minimized = glfwGetWindowAttrib(GetDeviceManager()->GetWindow(), GLFW_ICONIFIED) != 0;
                return minimized || m_viewer.FramesDrawn() >= m_pictureAskedFrame + kAgentPictureFrames || now - m_pictureAskedAt >= 1.0;
            });
            m_mcpHttp = std::make_unique<McpHttp>(*m_mcp);
        }
        std::string error;
        if (!m_mcpHttp->Start(m_prefs.agentPort, error))
        {
            m_mcpFailed = true;
            log::error("Agents can't connect: %s. Help > Connect an Agent to choose another port.", error.c_str());
            return;
        }
        m_mcpFailed = false;
        log::info("Agents can connect to this project at %s (Help > Connect an Agent).", m_mcpHttp->Url().c_str());
    }

    void Editor::UpdateAgents()
    {
        const bool wanted = m_prefs.agents && !m_viewer.ProjectFolder().empty();
        const bool running = m_mcpHttp && m_mcpHttp->Running();
        if (wanted && !running && !m_mcpFailed)
            StartAgentServer();
        else if (wanted && running && m_mcpHttp->Port() != m_prefs.agentPort)
        {
            m_mcpHttp->Stop();   // (another port chosen: listened on again next frame)
            m_mcpFailed = false;
        }
        else if (!wanted && running)
        {
            m_mcpHttp->Stop();
            log::info("Agents can no longer connect to this project.");
        }
        if (!m_mcpHttp || !m_mcpHttp->Running())
            return;
        m_mcp->SetChangesAllowed(!m_prefs.agentsLookOnly,
            "The user lets agents only look for now (Help > Connect an Agent): reading works, changes don't. Don't make the change "
            "another way (writing the project's files): say what you would do and ask the user to allow changes.");
        // An agent's call: the editor draws for a few seconds even behind another window (the user is
        // often in the agent's app, approving its calls), so its pictures show the scene as it is.
        const uint64_t callsBefore = m_mcp->Calls();
        m_mcpHttp->Pump();
        if (m_mcp->Calls() != callsBefore)
            m_viewer.DrawUnfocusedFor(kAgentDrawSeconds);
        if (m_mcp->Connections() != m_mcpConnectionsSeen)
        {
            m_mcpConnectionsSeen = m_mcp->Connections();
            log::info("An agent connected: %s.", m_mcp->LastClient().c_str());
        }
    }

    void Editor::DrawAgentSavePrompt()
    {
        // Saving writes the file: the user decides (2026-10-20).
        if (!m_agentAsksToSave)
            return;
        if (!m_scene || InPrefabMode() || m_playing)
        {
            m_agentAsksToSave = false;
            return;
        }
        if (!ImGui::IsPopupOpen("Save the scene?"))
            ImGui::OpenPopup("Save the scene?");
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::BeginPopupModal("Save the scene?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::Text("An agent asks to save %s.", m_viewer.OpenScenePath().c_str());
            ImGui::TextDisabled("Its changes are in Edit > Undo (named \"Agent: ...\") either way.");
            ImGui::Spacing();
            if (ImGui::Button("Save"))
            {
                Save();
                log::info("Saved the scene, as an agent asked.");
                m_agentAsksToSave = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Don't Save"))
            {
                log::info("Didn't save the scene an agent asked to save.");
                m_agentAsksToSave = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    namespace
    {
        // "12 s ago", "3 min ago".
        std::string Ago(double seconds)
        {
            char text[32];
            if (seconds < 60.0)
                std::snprintf(text, sizeof(text), "%d s ago", int(std::max(0.0, seconds)));
            else if (seconds < 3600.0)
                std::snprintf(text, sizeof(text), "%d min ago", int(seconds / 60.0));
            else
                std::snprintf(text, sizeof(text), "%d h ago", int(seconds / 3600.0));
            return text;
        }
    }

    void Editor::DrawAgentIndicator(float width)
    {
        // Lit for a moment after each call, so the user sees an agent at work (agents A4).
        const std::deque<McpActivity>& activity = m_mcp->Activity();
        const double now = McpServer::Now();
        const bool busy = !activity.empty() && now - activity.back().seconds < 2.0;
        if (busy)
            ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
        if (ImGui::Button("Agent", ImVec2(width, 0.f)))
            m_showConnectAgent = true;
        if (busy)
            ImGui::PopStyleColor();
        if (ImGui::BeginItemTooltip())
        {
            ImGui::Text("An agent is connected: %s.", m_mcp->LastClient().c_str());
            if (!activity.empty())
                ImGui::Text("Last: %s, %s.", activity.back().tool.c_str(), Ago(now - activity.back().seconds).c_str());
            if (m_prefs.agentsLookOnly)
                ImGui::TextUnformatted("It may only look (no changes).");
            ImGui::TextDisabled("Click to see what it did, or to stop it.");
            ImGui::EndTooltip();
        }
    }

    void Editor::DrawConnectAgent()
    {
        if (!m_showConnectAgent)
            return;
        // Sized to what it shows (2026-10-20: the copy line was cut off below), at a fixed
        // width so the wrapped text doesn't feed back into it.
        const float width = 600.f * m_scale;
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::Begin("Connect an Agent", &m_showConnectAgent,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::End();
            return;
        }
        const float wrap = ImGui::GetCursorPosX() + width;
        ImGui::PushTextWrapPos(wrap);
        ImGui::TextUnformatted("An AI agent that speaks MCP (the Model Context Protocol) can connect to the editor and work on this "
                               "project's open scene: read its objects and components, the assets, the Console and a picture of the "
                               "Scene view; place, change and delete objects; make prefabs and materials; press Play. Only programs on "
                               "this computer can connect. It's off until you switch it on, for this project on this computer.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        bool on = m_prefs.agents;
        if (ImGui::Checkbox("Let agents connect to this project", &on))
        {
            m_prefs.agents = on;
            m_mcpFailed = false;
            ImGui::MarkIniSettingsDirty();   // remembered with the layout
        }
        bool lookOnly = m_prefs.agentsLookOnly;
        if (ImGui::Checkbox("Only let them look", &lookOnly))
        {
            m_prefs.agentsLookOnly = lookOnly;
            ImGui::MarkIniSettingsDirty();
        }
        ImGui::SetItemTooltip("Agents can read the scene, the assets and the Console and take pictures, but every change (placing, "
                              "editing, Play, building, files) is refused with a note saying you allow only looking.");
        if (m_mcpPortText[0] == 0)
            std::snprintf(m_mcpPortText, sizeof(m_mcpPortText), "%d", m_prefs.agentPort);
        ImGui::SetNextItemWidth(90.f * m_scale);
        if (ImGui::InputText("Port", m_mcpPortText, sizeof(m_mcpPortText), ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue)
            || ImGui::IsItemDeactivatedAfterEdit())
        {
            const int port = std::atoi(m_mcpPortText);
            if (port > 1023 && port < 65536 && port != m_prefs.agentPort)
            {
                m_prefs.agentPort = port;
                m_mcpFailed = false;
                ImGui::MarkIniSettingsDirty();
            }
            std::snprintf(m_mcpPortText, sizeof(m_mcpPortText), "%d", m_prefs.agentPort);
        }
        ImGui::SetItemTooltip("Where the editor listens (1024 to 65535). Change it if another program uses it.");

        ImGui::Spacing();
        const bool running = m_mcpHttp && m_mcpHttp->Running();
        if (running)
        {
            ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.f), "Listening at %s", m_mcpHttp->Url().c_str());
            if (m_mcp->Connections() > 0)
                ImGui::TextDisabled("Last agent: %s, %llu tool calls so far", m_mcp->LastClient().c_str(),
                    static_cast<unsigned long long>(m_mcp->Calls()));
            else
                ImGui::TextDisabled("No agent has connected yet.");
            ImGui::Spacing();
            ImGui::TextUnformatted("To connect Claude Code, run this once in a terminal:");
            const std::string command = "claude mcp add --transport http rayengine " + m_mcpHttp->Url();
            const float copyWidth = ImGui::CalcTextSize("Copy").x + ImGui::GetStyle().FramePadding.x * 2.f;
            ImGui::SetNextItemWidth(width - copyWidth - ImGui::GetStyle().ItemSpacing.x);
            std::string shown = command;
            ImGui::InputText("##command", shown.data(), shown.size() + 1, ImGuiInputTextFlags_ReadOnly);
            ImGui::SameLine();
            if (ImGui::Button("Copy"))
                ImGui::SetClipboardText(command.c_str());

            // The Claude desktop app (2026-11-23): it starts its tools as programs it talks to over their input and
            // output, so it starts this editor as the bridge (--mcp-bridge), which passes each message on to the address above.
            ImGui::Spacing();
            ImGui::TextUnformatted("To connect the Claude desktop app:");
#ifdef _WIN32
            const std::string program = (donut::app::GetDirectoryWithExecutable() / "RayEngine.exe").string();
#else
            const std::string program = (donut::app::GetDirectoryWithExecutable() / "RayEngine").string();
#endif
            const std::string config = DesktopAppConfigPath();
            if (!config.empty() && ImGui::Button("Add to the Claude Desktop App"))
            {
                std::string text;
                std::error_code ec;
                if (std::filesystem::exists(config, ec))
                {
                    std::ifstream file(config, std::ios::binary);
                    text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
                }
                std::string error;
                if (!AddToDesktopAppConfig(text, program, m_prefs.agentPort, error))
                    m_desktopAppNote = "Not added: " + error;
                else
                {
                    std::filesystem::create_directories(std::filesystem::path(config).parent_path(), ec);
                    std::ofstream file(config, std::ios::binary | std::ios::trunc);
                    file << text;
                    m_desktopAppNote = file ? "Added. Quit the desktop app fully (from its tray icon too) and start it again: RayEngine "
                                              "shows in its tools while this box is ticked."
                                            : "Not added: " + config + " couldn't be written.";
                }
                log::info("Help > Connect an Agent: %s", m_desktopAppNote.c_str());
            }
            if (!config.empty())
                ImGui::SetItemTooltip("Adds RayEngine to the desktop app's tools, in its config file (%s); everything else in it is "
                                      "kept. The desktop app then starts this editor's program as a bridge to the editor you have "
                                      "open. Add it again if you move the engine or change the Port.",
                    config.c_str());
            if (!m_desktopAppNote.empty())
            {
                ImGui::PushTextWrapPos(wrap);
                ImGui::TextDisabled("%s", m_desktopAppNote.c_str());
                ImGui::PopTextWrapPos();
            }
            // (2026-11-26: where to see that it worked.)
            ImGui::PushTextWrapPos(wrap);
            ImGui::TextDisabled("To check it's working: in the desktop app, Settings > Desktop app > Extensions > Manage should "
                                "list rayengine as running. If it says it failed, this editor wasn't open with this box ticked "
                                "when the app started: open the project here, then restart the app.");
            ImGui::PopTextWrapPos();
            ImGui::PushTextWrapPos(wrap);
            ImGui::TextDisabled("%s", config.empty() ? "Add this to \"mcpServers\" in its config file:"
                                                     : "Or add this to \"mcpServers\" in its config file yourself:");
            ImGui::PopTextWrapPos();
            const std::string entry = DesktopAppEntry(program, m_prefs.agentPort);
            ImGui::SetNextItemWidth(width - copyWidth - ImGui::GetStyle().ItemSpacing.x);
            std::string entryShown = entry;
            ImGui::InputText("##desktopEntry", entryShown.data(), entryShown.size() + 1, ImGuiInputTextFlags_ReadOnly);
            ImGui::SameLine();
            if (ImGui::Button("Copy##desktop"))
                ImGui::SetClipboardText(entry.c_str());

            ImGui::Spacing();
            ImGui::PushTextWrapPos(wrap);
            ImGui::TextDisabled("Other agents: add an MCP server of the HTTP kind at the address above. A connected agent can read "
                                "the scene and change it: each change is an undo step named \"Agent: ...\" (Edit > Undo), scene "
                                "edits wait while playing, and saving and deleting assets ask you first.");
            ImGui::PopTextWrapPos();

            // What agents did, newest first (agents A4).
            const std::deque<McpActivity>& activity = m_mcp->Activity();
            if (!activity.empty())
            {
                ImGui::Spacing();
                ImGui::SeparatorText("What agents did");
                const double now = McpServer::Now();
                const ImVec2 listSize(width, ImGui::GetTextLineHeightWithSpacing() * 8.f + ImGui::GetStyle().WindowPadding.y);
                if (ImGui::BeginChild("##agentActivity", listSize, ImGuiChildFlags_Borders))
                {
                    for (auto it = activity.rbegin(); it != activity.rend(); ++it)
                    {
                        ImGui::TextDisabled("%-10s", Ago(now - it->seconds).c_str());
                        ImGui::SameLine();
                        const ImVec4 colour = !it->ok ? ImVec4(0.95f, 0.45f, 0.4f, 1.f)
                            : it->changes            ? ImGui::ColorConvertU32ToFloat4(kEditorAccent)
                                                     : ImGui::GetStyleColorVec4(ImGuiCol_Text);
                        ImGui::TextColored(colour, "%s", it->tool.c_str());
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s", it->ok ? it->arguments.c_str() : it->error.c_str());
                        if (ImGui::IsItemHovered() && (!it->arguments.empty() || !it->error.empty()))
                            ImGui::SetTooltip("%s%s%s", it->arguments.c_str(), it->error.empty() ? "" : "\n", it->error.c_str());
                    }
                }
                ImGui::EndChild();
                ImGui::TextDisabled("Coloured: changes; red: refused (hover for why).");
            }
            ImGui::Spacing();
            if (ImGui::Button("Stop Agents"))
            {
                m_prefs.agents = false;   // listening stops next frame; the Console says so
                ImGui::MarkIniSettingsDirty();
            }
            ImGui::SetItemTooltip("Stops listening at once: no agent can ask anything until you tick the box again.");
        }
        else if (m_prefs.agents && m_mcpFailed)
        {
            ImGui::PushTextWrapPos(wrap);
            ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.4f, 1.f), "Couldn't listen on port %d: another program uses it. Choose another.",
                m_prefs.agentPort);
            ImGui::PopTextWrapPos();
        }
        else
            ImGui::TextDisabled("Off: agents can't connect.");
        ImGui::Dummy(ImVec2(width, 0.f));   // (keeps the width when little is shown)
        ImGui::End();
    }
}

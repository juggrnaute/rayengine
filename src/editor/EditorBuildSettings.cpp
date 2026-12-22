// RayEngine - File > Build Settings (game builds GB1, docs/plans/game-build.md): the game's scenes, in
// order, the first the one the game opens on (what ray::Scene::Load can load), and the always-loaded
// prefabs, the game's singletons. Written to the project's Project.json at once (project settings,
// not the scene: no undo). Then the game's name and icon, and building it (GB4: File > Build Game,
// `RayEngine --build-game` run in the background; src/GameBuild.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/DenoiserPlugin.h"
#include "ProgramFolder.h"
#include "editor/Editor.h"

#include "EngineLaunch.h"
#include "GameBuild.h"
#include "Viewer.h"
#include "editor/FolderDialog.h"
#include "editor/GraphicsHelp.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"
#include "project/GameScenes.h"

#include <donut/app/ApplicationBase.h>
#include <donut/core/log.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>

namespace ray
{
    namespace
    {
        struct ListedAsset
        {
            Guid guid;
            std::string path;
        };

        // A list of assets: number, name and path, Up, Down, Remove; assets of `type` dropped from the
        // Explorer join its end. Returns true if it changed `list`.
        bool AssetList(const char* id, std::vector<Guid>& list, const std::vector<ListedAsset>& files, AssetType type,
            const char* emptyText, const char* firstNote, float height, float scale)
        {
            auto fileOf = [&](const Guid& guid) -> const ListedAsset* {
                const auto found = std::find_if(files.begin(), files.end(), [&](const ListedAsset& f) { return f.guid == guid; });
                return found == files.end() ? nullptr : &*found;
            };
            bool changed = false;
            ImGui::PushID(id);
            if (ImGui::BeginChild("##list", ImVec2(0.f, height), ImGuiChildFlags_Borders))
            {
                if (list.empty())
                {
                    ImGui::PushTextWrapPos(0.f);
                    ImGui::TextDisabled("%s", emptyText);
                    ImGui::PopTextWrapPos();
                }
                int moveFrom = -1, moveTo = -1, remove = -1;
                if (!list.empty() && ImGui::BeginTable("##rows", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
                {
                    ImGui::TableSetupColumn("index", ImGuiTableColumnFlags_WidthFixed, 28.f * scale);
                    ImGui::TableSetupColumn("asset", ImGuiTableColumnFlags_WidthStretch);
                    // (Wide enough for the three buttons in any font size: a fixed width cut Remove off.)
                    const ImGuiStyle& style = ImGui::GetStyle();
                    const float buttons = ImGui::CalcTextSize("Up").x + ImGui::CalcTextSize("Down").x + ImGui::CalcTextSize("Remove").x
                        + style.FramePadding.x * 6.f + style.ItemSpacing.x * 2.f + 4.f * scale;
                    ImGui::TableSetupColumn("buttons", ImGuiTableColumnFlags_WidthFixed, buttons);
                    for (int i = 0; i < int(list.size()); ++i)
                    {
                        ImGui::PushID(i);
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::AlignTextToFramePadding();
                        ImGui::Text("%d", i);
                        ImGui::TableNextColumn();
                        if (const ListedAsset* file = fileOf(list[size_t(i)]))
                        {
                            const size_t slash = file->path.find_last_of('/');
                            std::string name = slash == std::string::npos ? file->path : file->path.substr(slash + 1);
                            if (const size_t dot = name.find('.'); dot != std::string::npos)
                                name.resize(dot);
                            ImGui::TextUnformatted(name.c_str());
                            ImGui::SameLine();
                            ImGui::TextDisabled("%s%s", file->path.c_str(), i == 0 && firstNote ? firstNote : "");
                        }
                        else
                            ImGui::TextColored(ImVec4(1.f, 0.45f, 0.4f, 1.f), "Missing (deleted?) %s", list[size_t(i)].ToString().c_str());
                        ImGui::TableNextColumn();
                        ImGui::BeginDisabled(i == 0);
                        if (ImGui::SmallButton("Up"))
                        {
                            moveFrom = i;
                            moveTo = i - 1;
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::BeginDisabled(i + 1 == int(list.size()));
                        if (ImGui::SmallButton("Down"))
                        {
                            moveFrom = i;
                            moveTo = i + 1;
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Remove"))
                            remove = i;
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
                if (moveFrom >= 0)
                {
                    std::swap(list[size_t(moveFrom)], list[size_t(moveTo)]);
                    changed = true;
                }
                if (remove >= 0)
                {
                    list.erase(list.begin() + remove);
                    changed = true;
                }
            }
            ImGui::EndChild();
            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
                {
                    const std::string path(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                    const auto found = std::find_if(files.begin(), files.end(), [&](const ListedAsset& f) { return f.path == path; });
                    if (found != files.end() && AssetTypeFromPath(path) == type
                        && std::find(list.begin(), list.end(), found->guid) == list.end())
                    {
                        list.push_back(found->guid);
                        changed = true;
                    }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::PopID();
            return changed;
        }

        void CopyText(char* buffer, size_t size, const std::string& text)
        {
            const size_t count = std::min(size - 1, text.size());
            std::memcpy(buffer, text.data(), count);
            buffer[count] = 0;
        }

        // Where the game was last built (personal: another machine's folders differ).
        std::filesystem::path GameBuildFile(const std::filesystem::path& project)
        {
            return project / "UserSettings" / "GameBuild.txt";
        }
    }

    void Editor::DrawBuildSettings()
    {
        if (!m_showBuildSettings)
            return;
        const float width = 680.f * m_scale;
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(width, 560.f * m_scale), ImGuiCond_Appearing);   // (tall enough for the Audio tab)
        ImGui::SetNextWindowSizeConstraints(ImVec2(520.f * m_scale, 0.f), ImVec2(FLT_MAX, FLT_MAX));
        if (!ImGui::Begin("Build Settings", &m_showBuildSettings, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking))
        {
            ImGui::End();
            return;
        }

        // Tabs (2026-11-19): Build (the game's name and icon, and building it), Scenes, Always
        // Loaded, Graphics, Audio.
        LoadGameBuildSettings();
        const float labelWidth = 70.f * m_scale;
        if (ImGui::BeginTabBar("buildTabs"))
        {
            if (ImGui::BeginTabItem("Build"))
            {
                DrawGameIdentity(labelWidth);
                DrawGameBuild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Scenes"))
            {
                DrawGameScenes();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Always Loaded"))
            {
                DrawAlwaysLoaded();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Graphics"))
            {
                DrawGraphicsDefaults(labelWidth);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Audio"))
            {
                DrawAudioSettings(labelWidth);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::End();
    }

    void Editor::DrawGameScenes()
    {
        // ---- The game's scenes ----
        std::vector<Guid> scenes = m_viewer.GameScenes();
        const std::vector<SceneFile> sceneFiles = m_viewer.ProjectScenes();
        std::vector<ListedAsset> sceneAssets;
        for (const SceneFile& file : sceneFiles)
            sceneAssets.push_back({ file.guid, file.path });
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted("The game's scenes, in order: it opens on the first. Code loads the others with "
                               "ray::Scene::Load(\"Cave\") or a scene field. Drag scenes here from the Explorer.");
        ImGui::PopTextWrapPos();
        bool scenesChanged = AssetList("scenes", scenes, sceneAssets, AssetType::Scene,
            "No scenes yet. Until there are, playing in the editor can load any scene in the project.", "  (opens first)",
            170.f * m_scale, m_scale);
        const std::string& open = m_viewer.OpenScenePath();
        const SceneFile* openFile = nullptr;
        for (const SceneFile& file : sceneFiles)
            if (file.path == open)
                openFile = &file;
        ImGui::BeginDisabled(!openFile || m_viewer.PlayingAnotherScene()
            || std::find(scenes.begin(), scenes.end(), openFile ? openFile->guid : Guid()) != scenes.end());
        if (ImGui::Button("Add Open Scene") && openFile)
        {
            scenes.push_back(openFile->guid);
            scenesChanged = true;
        }
        ImGui::EndDisabled();
        ImGui::PushTextWrapPos(0.f);
        for (const std::string& name : SharedSceneNames(scenes, sceneFiles))
            ImGui::TextColored(ImVec4(1.f, 0.8f, 0.3f, 1.f), "Two scenes are called %s: ray::Scene::Load(\"%s\") loads the first. "
                "Rename one, or load it by its path.", name.c_str(), name.c_str());
        ImGui::PopTextWrapPos();
        if (scenesChanged)
            m_viewer.SetGameScenes(scenes);
    }

    void Editor::DrawAlwaysLoaded()
    {
        // ---- Always loaded: the game's singletons ----
        std::vector<Guid> kept = m_viewer.AlwaysLoaded();
        std::vector<ListedAsset> prefabAssets;
        if (const AssetDatabase* assets = m_viewer.Assets())
            for (const auto& [path, guid] : assets->Paths())
                if (AssetTypeFromPath(path) == AssetType::Prefab)
                    prefabAssets.push_back({ guid, path });
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted("Prefabs made once when the game starts (and whenever Play is pressed, in any scene), kept "
                               "through every scene load and never placed in a scene: a game manager, music. This is how "
                               "to make a singleton. Drag prefabs here from the Explorer.");
        ImGui::PopTextWrapPos();
        if (AssetList("kept", kept, prefabAssets, AssetType::Prefab, "None.", nullptr, 110.f * m_scale, m_scale))
            m_viewer.SetAlwaysLoaded(kept);
    }

    void Editor::LoadGameBuildSettings()
    {
        const std::filesystem::path project = m_viewer.ProjectFolder();
        if (!m_gameBuildLoaded)
        {
            // The folder last built into, else one beside the project ("<project> Build").
            std::string folder;
            if (std::ifstream file(GameBuildFile(project)); file)
                std::getline(file, folder);
            if (folder.empty())
                folder = ToUtf8(project.parent_path() / (ToUtf8(project.filename()) + " Build"));
            CopyText(m_gameBuildFolder, sizeof(m_gameBuildFolder), folder);
            CopyText(m_gameName, sizeof(m_gameName), m_viewer.GameNameSetting());
            m_gameBuildLoaded = true;
        }
    }

    void Editor::DrawGameIdentity(float labelWidth)
    {
        // ---- The game: its name and icon ----
        const std::filesystem::path project = m_viewer.ProjectFolder();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Name");
        ImGui::SameLine(labelWidth);
        ImGui::SetNextItemWidth(-1.f);
        const std::string projectName = ToUtf8(project.filename());
        ImGui::InputTextWithHint("##gameName", projectName.c_str(), m_gameName, sizeof(m_gameName));
        if (ImGui::IsItemDeactivatedAfterEdit())
            m_viewer.SetGameName(m_gameName);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The game's program (%s.exe) and its window's title.", GameProgramName(m_viewer.GameName()).c_str());

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Icon");
        ImGui::SameLine(labelWidth);
        const Guid icon = m_viewer.GameIcon();
        std::string iconPath;
        if (!icon.IsNull())
            if (const AssetDatabase* assets = m_viewer.Assets())
                if (const AssetRecord* record = assets->Find(icon))
                    iconPath = record->path;
        const float clearWidth = 60.f * m_scale;
        ImGui::Button(icon.IsNull() ? "None: the engine's icon (drop a picture here)" : iconPath.empty() ? "Missing (deleted?)" : iconPath.c_str(),
            ImVec2(ImGui::GetContentRegionAvail().x - (icon.IsNull() ? 0.f : clearWidth + ImGui::GetStyle().ItemSpacing.x), 0.f));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("A picture from the Explorer (PNG, JPG, TGA or BMP), made into the game's program icon.\n"
                              "Square, at least 256 x 256 pixels, looks best.");
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
            {
                const std::string path(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                std::string extension = ToUtf8(FromUtf8(path).extension());
                std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                const AssetDatabase* assets = m_viewer.Assets();
                const AssetRecord* record = assets ? assets->FindByPath(path) : nullptr;
                if (record && (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".tga" || extension == ".bmp"))
                    m_viewer.SetGameIcon(record->guid);
                else
                    donut::log::warning("The game's icon is a PNG, JPG, TGA or BMP picture (%s isn't one).", path.c_str());
            }
            ImGui::EndDragDropTarget();
        }
        if (!icon.IsNull())
        {
            ImGui::SameLine();
            if (ImGui::Button("Clear", ImVec2(clearWidth, 0.f)))
                m_viewer.SetGameIcon(Guid());
        }

        // The credits every build writes (Credits.txt beside the game; a Text with a Credits component shows
        // them): every asset license, or only those asking for attribution (2026-11-20).
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Credits");
        ImGui::SameLine(labelWidth);
        int credits = m_viewer.CreditsAttributionOnly() ? 1 : 0;
        ImGui::SetNextItemWidth(std::min(320.f * m_scale, ImGui::GetContentRegionAvail().x - 110.f * m_scale));
        if (ImGui::Combo("##credits", &credits, "Every asset license\0Only those asking for attribution\0"))
            m_viewer.SetCreditsAttributionOnly(credits == 1);
        ImGui::SetItemTooltip("Which assets the game's credits name (Credits.txt, written beside the game by every build, and "
                              "any Text with a Credits component). Only the assets the game uses; never the team's own work. "
                              "The software the engine is built on is always there, and an installed denoiser plugin's notice.");
        ImGui::SameLine();
        if (ImGui::Button("Report...", ImVec2(-1.f, 0.f)))
        {
            m_showLicenseReport = true;
            m_licenseReportRead = false;
        }
        ImGui::SetItemTooltip("File > License Report: every source, and the files with none.");
        // With a denoiser plugin installed: whether the game's splash shows the plugin's line (2026-12-08:
        // "an option in the build settings (default checked on) ... alternative being the user adds their own
        // stuff to splash"). Named by the plugin, not by its maker's marks: the editor shows none.
        if (const DenoiserPlugin* plugin = LoadedDenoiserPlugin(); plugin && !plugin->SplashLine().empty())
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Splash");
            ImGui::SameLine(labelWidth);
            bool show = m_viewer.PluginSplashLine();
            if (ImGui::Checkbox(("Show the line for " + plugin->Name()).c_str(), &show))
                m_viewer.SetPluginSplashLine(show);
            const std::string makers = plugin->MakersPossessive();
            ImGui::SetItemTooltip("The game's splash screen shows the line %s supplies (%s marks, which %s licence may ask of a "
                                  "game that ships it). On by default. Off: the splash shows nothing of it, and meeting what %s "
                                  "licence asks of your game's splash is yours to do in your own way. Its notice stays in "
                                  "Credits.txt either way.", plugin->Name().c_str(), makers.c_str(), makers.c_str(), makers.c_str());
        }

    }

    void Editor::DrawGraphicsDefaults(float labelWidth)
    {
        // ---- Graphics: the game's defaults (game builds GB5) ----
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextDisabled("The game's settings the first time a player starts it; after that, the player's own (the game's "
                            "settings page changes them with ray::Graphics). The engine shows no settings menu of its own.");
        ImGui::PopTextWrapPos();
        {
            GameGraphics g = m_viewer.GraphicsDefaults();
            bool changed = false;
            const float fieldWidth = std::min(220.f * m_scale, ImGui::GetContentRegionAvail().x - labelWidth * 1.6f);
            auto label = [&](const char* text) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(text);
                ImGui::SameLine(labelWidth * 1.6f);
                ImGui::SetNextItemWidth(fieldWidth);
            };
            int display = int(g.display);
            label("Display");
            if (ImGui::Combo("##display", &display, "Full screen\0Windowed\0"))
            {
                g.display = GameGraphics::Display(display);
                changed = true;
            }
            label("Vsync");
            changed |= ImGui::Checkbox("##vsync", &g.vsync);
            ImGui::SetItemTooltip("Wait for the screen's refresh: no tearing, never faster than the screen.");
            int percent = int(g.resolutionScale);
            label("Resolution Scale");
            if (ImGui::SliderInt("##resolutionScale", &percent, int(kMinResolutionScale), 100, "%d%%", ImGuiSliderFlags_AlwaysClamp))
            {
                g.resolutionScale = uint32_t((percent + 2) / 5 * 5);
                changed = true;
            }
            ImGui::SetItemTooltip("%s", ResolutionScaleHelp(g.resolutionScale, 0, 0).c_str());
            int resolution = int(g.resolution);
            label("Resolution");
            if (ImGui::Combo("##resolution", &resolution, "Native\0Quality\0Balanced\0Performance\0"))
            {
                g.resolution = uint32_t(resolution);
                changed = true;
            }
            ImGui::SetItemTooltip("How many pixels are rendered, the lighting included, before the denoiser rebuilds the full picture: Native "
                                  "every one (slowest), Performance a quarter (fastest). Of Resolution Scale's picture.");
            int bounces = int(g.bounces);
            label("Bounces");
            if (ImGui::SliderInt("##bounces", &bounces, 0, 4))
            {
                g.bounces = uint32_t(bounces);
                changed = true;
            }
            ImGui::SetItemTooltip("%s", BouncesHelp(uint32_t(bounces)).c_str());
            int lights = int(LightSamplesStep(g.lightPicking));
            label("Light Picking");
            const std::string lightsShown = std::to_string(LightSamplesAt(uint32_t(lights)));
            if (ImGui::SliderInt("##lightPicking", &lights, 0, int(kLightSamplesSteps) - 1, lightsShown.c_str()))   // (five stops, as Bounces')
            {
                g.lightPicking = LightSamplesAt(uint32_t(lights));
                changed = true;
            }
            ImGui::SetItemTooltip("%s", LightSamplesHelp(g.lightPicking).c_str());
            int fog = int(g.fogQuality);
            label("Fog Quality");
            if (ImGui::Combo("##fogQuality", &fog, "Low\0Medium\0High\0Ultra\0"))
            {
                g.fogQuality = uint32_t(fog);
                changed = true;
            }
            ImGui::SetItemTooltip("%s", FogQualityHelp(g.fogQuality, 0, 0).c_str());
            int textures = int(g.textureQuality);
            label("Texture Quality");
            if (ImGui::Combo("##textureQuality", &textures, "Full\0Half\0Quarter\0"))
            {
                g.textureQuality = uint32_t(textures);
                changed = true;
            }
            ImGui::SetItemTooltip("%s", TextureQualityHelp(g.textureQuality).c_str());
            if (changed)
                m_viewer.SetGraphicsDefaults(g);
        }
    }

    void Editor::DrawGameBuild()
    {
        const std::filesystem::path project = m_viewer.ProjectFolder();
        const float labelWidth = 70.f * m_scale;
        // ---- Building it ----
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Folder");
        ImGui::SameLine(labelWidth);
        const float browseWidth = 84.f * m_scale;
        ImGui::SetNextItemWidth(HasFolderDialog() ? ImGui::GetContentRegionAvail().x - browseWidth - ImGui::GetStyle().ItemSpacing.x : -1.f);
        ImGui::InputText("##buildFolder", m_gameBuildFolder, sizeof(m_gameBuildFolder));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Where the game is built: an empty folder, a new one, or one it was built into before.");
        if (HasFolderDialog())
        {
            ImGui::SameLine();
            if (ImGui::Button("Browse...", ImVec2(browseWidth, 0.f)))
                if (const std::optional<std::filesystem::path> chosen = PickFolder("Build the game into", FromUtf8(m_gameBuildFolder)))
                    CopyText(m_gameBuildFolder, sizeof(m_gameBuildFolder), ToUtf8(*chosen));
        }

        const bool running = m_gameBuild.Running();
        // (The build compiles shaders into the same Cache/Shaders as the editor: one at a time.)
        std::string blocked;
        if (m_viewer.ShadersCompiling())
            blocked = "Waiting for the editor's shaders to finish compiling.";
        else if (m_viewer.GameScenes().empty())
            blocked = "Add the game's scenes first (the Scenes tab).";
        else
            CheckGameFolder(FromUtf8(m_gameBuildFolder), project, ResourceFolder(), blocked);
        if (std::exchange(m_buildGameAsked, false) && blocked.empty() && !running)
            StartGameBuild();
        ImGui::PushTextWrapPos(0.f);
        if (HasUnsavedChanges() && !running)
        {
            ImGui::TextColored(ImVec4(1.f, 0.8f, 0.3f, 1.f), "Unsaved changes: the game gets the files as last saved.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Save"))
                Save();
        }
        if (!blocked.empty() && !running)
            ImGui::TextDisabled("%s", blocked.c_str());
        ImGui::PopTextWrapPos();
        ImGui::BeginDisabled(running || !blocked.empty());
        if (ImGui::Button(running ? "Building..." : "Build Game", ImVec2(140.f * m_scale, 0.f)))
            StartGameBuild();
        ImGui::EndDisabled();
        if (m_gameBuildResult && !running)
        {
            ImGui::SameLine();
            if (*m_gameBuildResult == 0)
            {
                if (ImGui::Button("Play"))
                {
                    std::string error;
                    if (!LaunchProgram(m_gameBuildProgram, {}, error))
                        donut::log::error("Couldn't start the game: %s", error.c_str());
                }
                ImGui::SameLine();
                if (ImGui::Button("Show in Explorer"))
                {
                    std::string error;
                    if (!RevealInFileBrowser(m_gameBuildShown, error))
                        donut::log::error("Couldn't show the game: %s", error.c_str());
                }
            }
            else
                ImGui::TextColored(ImVec4(1.f, 0.45f, 0.4f, 1.f), "Not built: see below.");
        }
        if (running || !m_gameBuildLog.empty())
        {
            if (running)
                ImGui::TextDisabled("Building in the background: the editor can be used meanwhile.");
            if (ImGui::BeginChild("##buildLog", ImVec2(0.f, 160.f * m_scale), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
            {
                for (const std::string& line : m_gameBuildLog)
                    ImGui::TextUnformatted(line.c_str());
                if (m_gameBuildScroll)
                {
                    ImGui::SetScrollHereY(1.f);
                    m_gameBuildScroll = false;
                }
            }
            ImGui::EndChild();
        }
    }

    void Editor::StartGameBuild()
    {
        const std::filesystem::path project = m_viewer.ProjectFolder();
        if (project.empty() || m_gameBuild.Running())
            return;
        const std::string folder = m_gameBuildFolder;
        std::string error;
        if (!CheckGameFolder(FromUtf8(folder), project, ResourceFolder(), error))
        {
            donut::log::error("%s", error.c_str());
            return;
        }
        if (std::ofstream file(GameBuildFile(project)); file)
            file << folder << "\n";
        m_gameBuildLog.clear();
        m_gameBuildResult.reset();
        const GameLayout layout = GameLayoutFor(FromUtf8(folder), GameProgramName(m_viewer.GameName()));
        m_gameBuildProgram = layout.program;
        m_gameBuildShown = layout.shown;
        donut::log::info("Building the game into %s", folder.c_str());
        m_gameBuild.Start(BackgroundCommand::ThisProgram(), { "--project", ToUtf8(project), "--build-game", folder });
    }

    void Editor::UpdateGameBuild()
    {
        std::vector<std::string> lines = m_gameBuild.TakeOutput();
        if (!lines.empty())
        {
            m_gameBuildLog.insert(m_gameBuildLog.end(), std::make_move_iterator(lines.begin()), std::make_move_iterator(lines.end()));
            m_gameBuildScroll = true;
        }
        if (const std::optional<int> code = m_gameBuild.TakeExitCode())
        {
            m_gameBuildResult = code;
            m_gameBuildScroll = true;
            const std::string last = m_gameBuildLog.empty() ? std::string() : m_gameBuildLog.back();
            if (*code == 0)
                donut::log::info("%s", last.c_str());
            else
                donut::log::error("The game wasn't built (File > Build Settings shows why). %s", last.c_str());
        }
    }
}

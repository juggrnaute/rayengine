// RayEngine - the Inspector for assets (Milestone 1, step 8b): an asset clicked in the Explorer
// shows here, each kind its own way, as in Unity. A material is edited (every change a command,
// written to its file at once, the scene updating live); a mesh shows its counts and its material
// slots (editable: the mesh's default materials, kept in its sidecar); a texture its picture, size
// and format; a prefab what it holds, with Open Prefab.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "SystemWords.h"
#include "project/AssetSource.h"
#include "ImportMake.h"
#include "editor/EditorIcons.h"
#include "assets/TextureChannels.h"

#include "Viewer.h"
#include "project/AssetFiles.h"
#include "editor/AssetCommands.h"
#include "editor/EditorTheme.h"
#include "editor/EditorScene.h"
#include "editor/EditorWidgets.h"
#include "project/AssetMeta.h"
#include "scene/ComponentReflection.h"

#include <donut/core/log.h>

#include <cmath>

#include <imgui_internal.h>   // ImGuiKeyOwner_Any: Esc closes the picker while typing in it

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <iterator>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        // The asset's name as Unity shows it: the file name without its extension.
        std::string NameOf(const std::string& path)
        {
            return AssetStem(FromUtf8(path));
        }

        std::string FileSize(uint64_t bytes)
        {
            char text[32];
            if (bytes >= 1024ull * 1024ull)
                std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / (1024.0 * 1024.0));
            else
                std::snprintf(text, sizeof(text), "%.0f KB", std::max(1.0, double(bytes) / 1024.0));
            return text;
        }

        // A read-only row: label and text.
        void InfoRow(const char* label, const char* format, ...) IM_FMTARGS(2);
        void InfoRow(const char* label, const char* format, ...)
        {
            widgets::PropertyLabel(label);
            va_list args;
            va_start(args, format);
            ImGui::TextV(format, args);
            va_end(args);
        }
    }

    void Editor::InspectAsset(const std::string& path)
    {
        m_inspectedAssetPath = path;
        const AssetDatabase* assets = m_viewer.Assets();
        const AssetRecord* record = assets && !path.empty() ? assets->FindByPath(path) : nullptr;
        m_inspectedAssetGuid = record ? record->guid : Guid();
        m_selectedAssetField.clear();
        // Selecting an asset deselects the scene's instances, as in Unity (one undo step).
        if (!path.empty() && m_scene && !m_scene->Selection().empty())
            Execute(std::make_unique<SelectCommand>(std::vector<std::string>()));
        m_inspectedAssetScene = m_scene.get();
        m_inspectedAssetSelection = m_scene ? m_scene->SelectionVersion() : 0;
    }

    void Editor::DrawLicenseSection(const std::string& assetPath)
    {
        // Read again when the asset changes; a file's every few seconds (a sidecar edited by hand shows up).
        // A folder's only when selected or after an edit: it reads every sidecar under it.
        LicenseLookup& l = m_licenseLookup;
        if (l.path != assetPath || (!l.isFolder && ImGui::GetTime() - l.at > 3.0))
        {
            l = LicenseLookup();
            l.path = assetPath;
            l.at = ImGui::GetTime();
            const std::filesystem::path assets = m_viewer.AssetsFolder();
            const std::filesystem::path full = assets / FromUtf8(assetPath);
            std::error_code ec;
            l.isFolder = std::filesystem::is_directory(full, ec);
            if (l.isFolder)
            {
                l.folderSources = ReadFolderSources(assets, full);
                l.found = l.folderSources.shared && l.folderSources.recorded == l.folderSources.files;
                if (l.found)
                    l.source = *l.folderSources.shared;
            }
            else
                l.found = FindAssetSource(assets, full, l.source);
            // A license file: in its folder or the nearest one above (a pack keeps it at its top). "From"
            // links to that folder (the pack), else the file's own.
            std::filesystem::path at = l.isFolder ? full : full.parent_path();
            l.from = ToUtf8(std::filesystem::relative(at, assets, ec));
            for (; l.found && !at.empty() && at.lexically_normal() != assets.lexically_normal() && at.has_parent_path(); at = at.parent_path())
            {
                for (const auto& item : std::filesystem::directory_iterator(at, ec))
                    if (item.is_regular_file(ec) && ImportFileKindOf(ToUtf8(item.path().filename())) == ImportFileKind::License)
                        l.licenseFile = item.path();
                if (!l.licenseFile.empty())
                {
                    l.from = ToUtf8(std::filesystem::relative(at, assets, ec));
                    break;
                }
            }
            if (l.from == ".")
                l.from.clear();
        }

        ImGui::Spacing();
        ImGui::BeginDisabled();
        ImGui::SeparatorText("License");
        ImGui::EndDisabled();
        ImGui::PushTextWrapPos(0.f);
        // An add-on's, with nothing of its own recorded: what its Addon.json says, as a game's credits have it.
        if (const Addon* addon = l.found ? nullptr : AddonOf(Addons(), l.isFolder ? assetPath + "/" : assetPath);
            addon && l.folderSources.recorded == 0)
        {
            ImGui::TextUnformatted(("From the add-on " + addon->info.name + (addon->info.author.empty() ? "" : ", by " + addon->info.author)
                + (addon->info.license.empty() ? "" : " (" + addon->info.license + ")") + ".").c_str());
            ImGui::PopTextWrapPos();
            return;
        }
        if (l.isFolder && !l.found)
        {
            // A folder of files with no source, or with different ones: say so, and offer one for all.
            const FolderSources& f = l.folderSources;
            if (f.files == 0)
                ImGui::TextDisabled("No files in it.");
            else if (f.recorded == 0)
                ImGui::TextDisabled("None of its %zu files has a source recorded.", f.files);
            else
                ImGui::TextDisabled("%zu of its %zu files have a source recorded%s%s.", f.recorded, f.files,
                    f.kinds > 1 ? ", " : "", f.kinds > 1 ? (std::to_string(f.kinds) + " different ones").c_str() : "");
            ImGui::PopTextWrapPos();
            if (f.files > 0)
            {
                if (ImGui::SmallButton("Record Source..."))
                    OpenEditSource(assetPath, true, f.shared ? *f.shared : AssetSource());
                ImGui::SetItemTooltip("Where the files in Assets/%s came from: written into each file's sidecar (asks first if "
                                      "some have one already).", assetPath.c_str());
            }
            return;
        }
        if (!l.found)
        {
            ImGui::TextDisabled("No source recorded (where it came from, its license: the Import Assistant records one).");
            ImGui::PopTextWrapPos();
            if (ImGui::SmallButton("Record Source..."))
                OpenEditSource(assetPath, false, AssetSource());
            ImGui::SetItemTooltip("Where this file came from, saved in its sidecar. To record one for a whole folder, select "
                                  "the folder.");
            return;
        }
        const AssetSource& s = l.source;
        if (l.isFolder)
            ImGui::TextDisabled("All %zu files in it share one source:", l.folderSources.files);
        ImGui::TextDisabled("%s%s%s", s.license.empty() ? "License not recorded" : s.license.c_str(), s.author.empty() ? "" : ", by ",
            s.author.c_str());
        if (!s.assetName.empty())
        {
            // A link to its pack's folder, shown in the Explorer (2026-11-20).
            ImGui::TextDisabled("From");
            ImGui::SameLine();
            if (!l.isFolder || l.from != assetPath)
            {
                if (ImGui::TextLink(s.assetName.c_str()))
                {
                    SelectAsset(l.from);
                    m_explorerReveal = l.from;
                }
                ImGui::SetItemTooltip("Show Assets/%s in the Explorer", l.from.c_str());
            }
            else
                ImGui::TextDisabled("%s", s.assetName.c_str());
        }
        if (s.attribution)
            ImGui::TextDisabled("Attribution required%s%s", s.attributionText.empty() ? "" : ": ", s.attributionText.c_str());
        if (s.generativeAi == GenerativeAi::Yes)
            ImGui::TextDisabled("Made with generative AI%s%s", s.generativeAiTool.empty() ? "" : ": ", s.generativeAiTool.c_str());
        else if (s.generativeAi == GenerativeAi::Unknown)
            ImGui::TextDisabled("Made with generative AI: unknown");
        ImGui::PopTextWrapPos();
        if (!l.licenseFile.empty())
        {
            const std::string label = "Open " + ToUtf8(l.licenseFile.filename());
            if (ImGui::TextLink(label.c_str()))
            {
                std::string error;
                if (!OpenWithDefaultProgram(l.licenseFile, error))
                    log::warning("Couldn't open %s: %s", ToUtf8(l.licenseFile).c_str(), error.c_str());
            }
            ImGui::SetItemTooltip("%s", ToUtf8(l.licenseFile).c_str());
        }
        if (!s.link.empty())
            ImGui::TextLinkOpenURL("Source page", s.link.c_str());
        // Changed after the import (a wrong license, the generative AI answer learnt later).
        if (ImGui::SmallButton("Edit Source..."))
            OpenEditSource(assetPath, l.isFolder, s);
        if (l.isFolder)
            ImGui::SetItemTooltip("Change where the %zu files in Assets/%s came from (each file's sidecar).", l.folderSources.files,
                assetPath.c_str());
        else
            ImGui::SetItemTooltip("Change where this file came from (its sidecar). To change a whole pack's, select its folder.");
    }

    void Editor::OpenEditSource(const std::string& target, bool folder, const AssetSource& start)
    {
        const std::filesystem::path full = m_viewer.AssetsFolder() / FromUtf8(target);
        OpenEditSourceFiles(target, folder ? FilesWithSidecars(full) : std::vector<std::filesystem::path>{ full }, start);
        m_editSourceFolder = folder;
        m_editSourceJustAdded = false;
    }

    void Editor::OpenEditSourceFiles(const std::string& target, std::vector<std::filesystem::path> files, const AssetSource& start)
    {
        m_editSourceTarget = target;
        m_editSourceFolder = true;
        m_editSourceJustAdded = true;
        m_editSourceFiles = std::move(files);
        m_editSourceMissing = m_editSourceOther = 0;
        for (const std::filesystem::path& file : m_editSourceFiles)
        {
            AssetSource own;
            if (!ReadMetaSource(MetaPathFor(file), own))
                ++m_editSourceMissing;
            else if (!(own == start))
                ++m_editSourceOther;
        }
        m_editSourceOnlyMissing = false;
        m_editSource = start;
        if (m_editSource.Empty() && m_editSourceFiles.size() > 1)
            m_editSource.assetName = target.empty() ? std::string() : ToUtf8(FromUtf8(target).filename());
        m_editSourceOpen = true;
    }

    void Editor::DrawEditSourcePrompt()
    {
        static const char* kTitle = "Edit Source";
        if (std::exchange(m_editSourceOpen, false))
            ImGui::OpenPopup(kTitle);
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(520.f * m_scale, 0.f), ImGuiCond_Appearing);
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        ImGui::PushTextWrapPos(0.f);
        const size_t files = m_editSourceFiles.size();
        if (m_editSourceFolder)
        {
            // Says how many first (2026-11-20: a folder can hold files from different places).
            ImGui::Text(m_editSourceJustAdded ? "Where the %zu %s just added to Assets/%s came from." : "Where the %zu %s in Assets/%s came from.",
                files, files == 1 ? "file" : "files", m_editSourceTarget.c_str());
            if (m_editSourceOther > 0)
            {
                ImGui::TextColored(ImVec4(0.88f, 0.66f, 0.23f, 1.f), "%zu of them %s a different source, which this replaces.",
                    m_editSourceOther, m_editSourceOther == 1 ? "has" : "have");
                if (m_editSourceMissing > 0)
                {
                    bool only = m_editSourceOnlyMissing;
                    const std::string label = "Only the " + std::to_string(m_editSourceMissing) + " with none";
                    if (ImGui::Checkbox(label.c_str(), &only))
                        m_editSourceOnlyMissing = only;
                    ImGui::SetItemTooltip("Keep the sources already recorded; write this one only into the files with none.");
                }
            }
        }
        else
            ImGui::Text("Where %s came from.", ToUtf8(FromUtf8(m_editSourceTarget).filename()).c_str());
        ImGui::TextDisabled("Saved in each file's sidecar, so it goes wherever the file goes.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        DrawSourceFields(m_editSource, false);
        ImGui::Spacing();
        ImGui::Separator();
        const float width = 150.f * m_scale;
        if (widgets::AccentButton("Save", ImVec2(width, 0.f)))
        {
            std::vector<std::filesystem::path> targets;
            for (const std::filesystem::path& file : m_editSourceFiles)
            {
                AssetSource own;
                if (!m_editSourceOnlyMissing || !ReadMetaSource(MetaPathFor(file), own))
                    targets.push_back(file);
            }
            std::vector<std::string> paths;
            std::error_code ec;
            for (const std::filesystem::path& file : targets)
                paths.push_back(ToUtf8(std::filesystem::relative(file, m_viewer.AssetsFolder(), ec)));
            m_viewer.NoteSourcesWritten(paths, !m_editSource.Empty());
            std::vector<std::string> problems;
            const size_t written = WriteFilesSource(targets, m_editSource, problems);
            log::info("Saved the source of %zu %s in Assets/%s.", written, written == 1 ? "file" : "files", m_editSourceTarget.c_str());
            for (const std::string& problem : problems)
                log::error("Couldn't save the source of %s", problem.c_str());
            m_licenseLookup = LicenseLookup();   // (read again at once)
            m_missingSourcesAt = -10.0;          // (the Explorer's dots counted again)
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    bool Editor::DrawOutsideAssetInspector()
    {
        const std::string& path = m_inspectedAssetPath;
        const bool shader = path.rfind(kEngineShaderSelection, 0) == 0;
        if (!shader)
            return false;
        auto title = [&](const std::string& name) {
            if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
                ImGui::PushFont(bold, bold->LegacySize * 1.15f);
            else
                ImGui::PushFont(nullptr, 0.f);
            ImGui::TextUnformatted(name.c_str());
            ImGui::PopFont();
        };
        if (shader)
        {
            const std::string include = path.substr(std::string(kEngineShaderSelection).size());
            const SurfaceShader* found = nullptr;
            for (const SurfaceShader& s : m_viewer.EngineShaders().Shaders())
                if (s.include == include)
                    found = &s;
            if (!found)
                return false;
            title(found->header.name);
            ImGui::TextDisabled("The engine's own shader: read-only. Copy to Assets to make your own version.");
            const std::filesystem::path file = m_viewer.ShaderFile(*found);
            ImGui::TextDisabled("%s", ToUtf8(file.filename()).c_str());
            if (ImGui::Button("Open (read-only)"))
            {
                std::string error;
                if (!OpenInTextEditor(file, error))
                    log::warning("Couldn't open %s: %s", ToUtf8(file).c_str(), error.c_str());
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy to Assets"))
            {
                const std::string copy = m_viewer.CreateShader("Shaders", *found, found->header.name + " Copy");
                if (!copy.empty())
                {
                    m_touchedAssets.push_back(copy);
                    m_explorerReveal = copy;
                    SelectAsset(copy);
                    InspectAsset(copy);
                    return true;
                }
            }
            ImGui::Spacing();
            ImGui::SeparatorText("Properties");
            for (const ShaderProperty& property : found->header.properties)
            {
                ImGui::BulletText("%s", property.label.c_str());
                if (!property.tooltip.empty())
                    ImGui::SetItemTooltip("%s", property.tooltip.c_str());
            }
            return true;
        }
        return false;
    }

    bool Editor::DrawAssetInspector()
    {
        if (m_inspectedAssetPath.empty())
            return false;
        // Selecting in the scene (or opening another scene, or prefab mode) brings the Inspector back.
        // A selection that changed but stayed empty (a reload) doesn't.
        if (m_scene && m_scene.get() == m_inspectedAssetScene && m_scene->SelectionVersion() != m_inspectedAssetSelection
            && m_scene->Selection().empty())
            m_inspectedAssetSelection = m_scene->SelectionVersion();
        if (m_scene.get() != m_inspectedAssetScene || (m_scene && m_scene->SelectionVersion() != m_inspectedAssetSelection))
        {
            m_inspectedAssetPath.clear();
            m_inspectedAssetGuid = Guid();
            return false;
        }
        if (DrawOutsideAssetInspector())
            return true;
        const AssetDatabase* assets = m_viewer.Assets();
        const AssetRecord* record = assets && !m_inspectedAssetGuid.IsNull() ? assets->Find(m_inspectedAssetGuid) : nullptr;
        if (!m_inspectedAssetGuid.IsNull() && !record)
        {
            m_inspectedAssetPath.clear();   // deleted
            m_inspectedAssetGuid = Guid();
            return false;
        }
        if (record)
            m_inspectedAssetPath = record->path;   // follows a rename or move
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            m_selectedAssetField.clear();

        // The header: the asset's name (bold), what it is and where.
        const bool folder = !record;
        if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
            ImGui::PushFont(bold, bold->LegacySize * 1.15f);
        else
            ImGui::PushFont(nullptr, 0.f);
        // Its kind's icon (as the Explorer's), at the name's height.
        {
            const Icon icon = folder ? Icon::Folder
                                     : IconFor(record->type, record->path, record->type == AssetType::Mesh && MeshIsAnimated(*record));
            const float size = ImGui::GetFontSize();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            DrawIcon(ImGui::GetWindowDrawList(), ImVec2(std::floor(at.x), std::floor(at.y)), size, icon, IconColour(icon));
            ImGui::SetCursorScreenPos(ImVec2(at.x + (icon == Icon::None ? 0.f : size + ImGui::GetStyle().ItemInnerSpacing.x + 2.f), at.y));
        }
        ImGui::TextUnformatted(folder ? ToUtf8(FromUtf8(m_inspectedAssetPath).filename()).c_str() : NameOf(m_inspectedAssetPath).c_str());
        ImGui::PopFont();
        ImGui::TextDisabled("%s   Assets/%s", folder ? "Folder" : AssetTypeName(record->type), m_inspectedAssetPath.c_str());
        if (m_explorerSelection.size() > 1 && IsAssetSelected(m_inspectedAssetPath))
            ImGui::TextDisabled("%zu assets selected: this shows the one clicked last.", m_explorerSelection.size());
        ImGui::Separator();
        ImGui::Spacing();

        if (folder)
        {
            DrawAddonNote(m_inspectedAssetPath);
            ImGui::TextDisabled("A folder. Its files are in the Explorer.");
        }
        else if (record->type == AssetType::Material)
            DrawMaterialInspector(*record);
        else if (record->type == AssetType::Mesh)
            DrawMeshInspector(*record);
        else if (record->type == AssetType::Texture)
            DrawTextureInspector(*record);
        else if (record->type == AssetType::Prefab)
            DrawPrefabInspector(*record);
        else if (record->type == AssetType::Scene)
            ImGui::TextDisabled("A scene. Double-click it in the Explorer to open it.");
        else if (record->type == AssetType::Shader)
            DrawShaderInspector(*record);
        else if (record->type == AssetType::Lookup)
            ImGui::TextWrapped("A colour lookup table (.cube), made in an image editor or grading program. Set it as a Colour "
                               "Lookup component's Lookup (on the Settings prefab) to grade the picture with it.");
        else if (record->type == AssetType::Theme)
            DrawThemeInspector(*record);
        else if (record->type == AssetType::Code)
            DrawCodeInspector(*record);
        else if (record->type == AssetType::Sound)
            DrawSoundInspector(*record);
        else if (record->type == AssetType::Font)
            ImGui::TextWrapped("A font. Set it as a Text component's Font to write in it; its letters are drawn sharp at any size, "
                               "made the first time each one shows.");
        else
            ImGui::TextDisabled("Nothing to show for this kind of file. Double-click opens it in its own program.");

        // A held field (a drag, the colour picker) is one undo step; it ends when nothing is held.
        if (m_assetGestureOpen && !ImGui::IsAnyItemActive())
        {
            m_history.EndGesture();
            m_assetGestureOpen = false;
        }
        return true;
    }

    // ---- Sounds ----------------------------------------------------------------------------------

    void Editor::DrawSoundInspector(const AssetRecord& record)
    {
        // What it holds (read once a file, again when it changes), and a Play button to hear it.
        if (m_soundInfoGuid != record.guid || m_soundInfoHash != record.contentHash)
        {
            m_soundInfoGuid = record.guid;
            m_soundInfoHash = record.contentHash;
            m_soundInfoError.clear();
            m_soundInfoBytes = m_viewer.ReadSoundAsset(record.guid, m_soundInfoError);
            if (m_soundInfoBytes && !ReadSoundInfo(*m_soundInfoBytes, m_soundInfo, m_soundInfoError))
                m_soundInfoBytes.reset();
        }
        if (!m_soundInfoBytes)
        {
            ImGui::TextWrapped("This sound can't be played: %s.", m_soundInfoError.c_str());
            return;
        }
        const SoundInfo& info = m_soundInfo;
        SoundSystem& sound = m_viewer.Sound();
        const bool playing = m_soundPreview != 0 && m_soundPreviewGuid == record.guid && sound.IsPlaying(m_soundPreview);
        if (ImGui::Button(playing ? "Stop" : "Play", ImVec2(90.f * m_scale, 0.f)))
        {
            sound.Stop(m_soundPreview);
            m_soundPreview = 0;
            if (!playing)
            {
                // As the game plays it (S4c: trimmed, mono, resampled as its settings say), once prepared.
                std::shared_ptr<const std::vector<uint8_t>> bytes = m_soundInfoBytes;
                const std::filesystem::path prepared = m_viewer.PreparedSound(record, true);
                if (!prepared.empty())
                {
                    std::ifstream in(prepared, std::ios::binary);
                    auto read = std::make_shared<std::vector<uint8_t>>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                    if (!read->empty())
                        bytes = read;
                }
                std::string error;
                m_soundPreview = sound.Play(bytes, 1.f, error);
                m_soundPreviewGuid = record.guid;
                if (!m_soundPreview)
                    log::warning("Sound %s: %s.", record.path.c_str(), error.c_str());
            }
        }
        ImGui::SetItemTooltip("Hear it as the game plays it, its import settings applied (at full volume, not placed "
                              "anywhere)%s.",
            sound.Muted() ? ": the Scene panel's Mute is on" : !sound.HasDevice() ? ": there's no audio device" : "");
        ImGui::SameLine();
        const double at = playing ? sound.Position(m_soundPreview) : 0.0;
        ImGui::TextDisabled("%d:%04.1f / %d:%04.1f", int(at) / 60, std::fmod(at, 60.0), int(info.seconds) / 60, std::fmod(info.seconds, 60.0));
        ImGui::Spacing();
        // (Rows of a property table: PropertyLabel moves to the table's next row, so it needs one; with
        // none it crashed, 2026-11-17.)
        if (widgets::BeginProperties("sound"))
        {
            InfoRow("Format", "%s", info.format.c_str());
            InfoRow("Length", "%.2f s", info.seconds);
            InfoRow("Channels", "%s", info.channels == 1 ? "1 (mono)" : info.channels == 2 ? "2 (stereo)" : std::to_string(info.channels).c_str());
            InfoRow("Sample Rate", "%u Hz", info.sampleRate);
            InfoRow("File Size", "%s", FileSize(m_soundInfoBytes->size()).c_str());
            // Import settings (S4a): how a game reads it. Kept in its sidecar; undoable.
            if (record.file.empty())
            {
                widgets::PropertyLabel("Loading");
                ImGui::SetItemTooltip("Always Load: read into memory when a scene that plays it starts (or the first time code "
                                      "plays it), and kept: it starts at once, every time. For effects, footsteps, the UI.\n"
                                      "Stream: read a little at a time while it plays, never held: little memory, a moment to "
                                      "start, a disk read each play. For music, ambience and dialogue.");
                static const char* kLoading[] = { "Always Load", "Stream" };
                SoundImportSettings next = record.soundImport;
                int loading = next.stream ? 1 : 0;
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##loading", &loading, kLoading, 2))
                    next.stream = loading == 1;
                // Loudness (S4b): measured once in the background (shown for every sound), and Normalize.
                LoudnessMeasure measure;
                const bool measured = m_viewer.SoundLoudness(record, measure, true);
                widgets::PropertyLabel("Loudness");
                ImGui::SetItemTooltip("How loud it's perceived over its length (LUFS, as broadcast and games measure it: "
                                      "pauses left out), and its loudest moment (dB below full scale). Measured once.");
                if (!measured)
                    ImGui::TextDisabled("Measuring...");
                else if (measure.lufs <= -69.9f)
                    ImGui::TextUnformatted("Silent");
                else
                    ImGui::Text("%.1f LUFS, peak %.1f dB", measure.lufs, 20.f * std::log10(std::max(measure.peak, 1e-6f)));
                widgets::PropertyLabel("Normalize");
                ImGui::SetItemTooltip("Plays at its bus's Loudness Target (Build Settings > Audio), whatever it was recorded at: "
                                      "turned up or down once (at most 12 dB up), no cost while playing. Off: as recorded. The "
                                      "file isn't changed. The preview here plays it without it.");
                ImGui::Checkbox("##normalize", &next.normalize);
                if (measured && next.normalize && measure.lufs > -69.9f)
                {
                    ImGui::SameLine();
                    const float gain = NormalizeGainDb(measure, m_viewer.AudioSettings().buses[kBusEffects].loudness);
                    ImGui::TextDisabled("%+.1f dB on Effects (each bus's own target)", gain);
                }
                // Loop points: a looping play goes from the start, then loops between them. (Saved when the drag
                // or typing ends: one undo step, one write of its sidecar.)
                auto secondsField = [&](const char* id, const char* label, const char* tooltip, double& value, const char* zero) {
                    static std::string s_editing;
                    static float s_value = 0.f;
                    widgets::PropertyLabel(label);
                    ImGui::SetItemTooltip("%s", tooltip);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    float shown = s_editing == id ? s_value : float(value);
                    if (ImGui::DragFloat(id, &shown, 0.01f, 0.f, float(info.seconds), shown <= 0.f ? zero : "%.2f s", ImGuiSliderFlags_AlwaysClamp))
                    {
                        s_editing = id;
                        s_value = shown;
                    }
                    if (ImGui::IsItemDeactivated() && s_editing == id)
                    {
                        value = s_value;
                        s_editing.clear();
                    }
                };
                secondsField("##loopStart", "Loop Start", "Where a looping play goes back to, in seconds: an intro played once, "
                    "then the loop. 0: the start.", next.loopStart, "The start");
                secondsField("##loopEnd", "Loop End", "Where a looping play jumps back from, in seconds (an outro never heard "
                    "while it loops). 0: the end.", next.loopEnd, "The end");
                // S4c: worked out once on the audio, in the background (the source file untouched); the DC
                // offset is always taken off.
                widgets::PropertyLabel("Trim Silence");
                ImGui::SetItemTooltip("Cuts the dead air (quieter than -60 dB) from its start and end, so a one-shot starts "
                                      "the moment it's played. With it on, loop points count from the trimmed start.");
                ImGui::Checkbox("##trimSilence", &next.trimSilence);
                widgets::PropertyLabel("Force Mono");
                ImGui::SetItemTooltip("Mixes its channels into one: half the memory and size. A sound placed in the world is "
                                      "heard from one point anyway; keep stereo for music, ambience and the UI.");
                ImGui::Checkbox("##forceMono", &next.forceMono);
                widgets::PropertyLabel("Sample Rate");
                ImGui::SetItemTooltip("As Recorded, or lower: 22,050 Hz is half the memory of 44,100, losing the treble above "
                                      "11 kHz (unheard in rumbles, engines, wind). Never raised.");
                {
                    static const uint32_t kRates[] = { 0, 44100, 32000, 22050 };
                    static const char* kRateNames[] = { "As Recorded", "44,100 Hz", "32,000 Hz", "22,050 Hz" };
                    int rate = 0;
                    for (int i = 0; i < 4; ++i)
                        if (kRates[i] == next.sampleRate)
                            rate = i;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::Combo("##sampleRate", &rate, kRateNames, 4))
                        next.sampleRate = kRates[rate] >= info.sampleRate ? 0 : kRates[rate];
                }
                widgets::PropertyLabel("Compress");
                ImGui::SetItemTooltip("In a built game: Ogg Vorbis, about a tenth of the size, decoded as it plays (a little of "
                                      "the sound thread's time, none of the frame's), at Build Settings > Audio's Compression "
                                      "Quality. Off: plain 16-bit audio, nothing to decode: for a short sound played dozens of "
                                      "times at once.");
                ImGui::Checkbox("##compress", &next.compress);
                {
                    const uint32_t channels = next.forceMono ? 1 : info.channels;
                    const uint32_t rate = next.sampleRate != 0 && next.sampleRate < info.sampleRate ? next.sampleRate : info.sampleRate;
                    InfoRow("In the Game", "%s, %s, %u Hz", next.compress ? "Ogg Vorbis" : "16-bit WAV", channels == 1 ? "mono" : "stereo", rate);
                    ImGui::SetItemTooltip("How a built game holds it. (Ogg Vorbis at quality %d: Build Settings > Audio.)",
                        m_viewer.AudioSettings().compressionQuality);
                }
                if (!(next == record.soundImport))
                    Execute(std::make_unique<SetSoundImportCommand>(record.guid, NameOf(record.path), record.soundImport, next,
                        [this](const Guid& guid, const SoundImportSettings& settings) { return m_viewer.WriteSoundImport(guid, settings); }));
            }
            widgets::EndProperties();
        }
        ImGui::Spacing();
        ImGui::TextWrapped("%s", info.channels > 1
            ? "Stereo: fine for music, ambience and the UI. A sound placed in the world is heard from its place in mono, so "
              "a mono file is half the size for the same result."
            : "Mono: right for a sound placed in the world.");
    }

    // ---- Asset slots and the picker -------------------------------------------------------------

    void Editor::DrawPickerScope(AssetType type)
    {
        if (!m_import || !m_import->drafted || (type != AssetType::Material && type != AssetType::Texture))
            return;
        ImGui::Checkbox(("Only " + ToUtf8(FromUtf8(m_import->folder).filename())).c_str(), &m_pickerPackOnly);
        ImGui::SetItemTooltip("While the Import Assistant is open: only the %ss of the pack being imported (Assets/%s).",
            type == AssetType::Material ? "material" : "texture", m_import->folder.c_str());
    }

    bool Editor::PickerHides(const std::string& path, AssetType type) const
    {
        if (!m_import || !m_import->drafted || !m_pickerPackOnly || (type != AssetType::Material && type != AssetType::Texture))
            return false;
        return path.rfind(m_import->folder + "/", 0) != 0;
    }

    std::optional<Guid> Editor::AssetPicker(const char* popup, AssetType type, const Guid& current, const char* none)
    {
        std::optional<Guid> chosen;
        if (!ImGui::BeginPopup(popup))
            return chosen;
        ImGui::SetNextItemWidth(260.f * m_scale);
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        if (ImGui::InputTextWithHint("##search", "Search", m_pickerFilter, sizeof(m_pickerFilter)) || ImGui::IsWindowAppearing())
            m_pickerCursor = -1;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, ImGuiKeyOwner_Any))
            ImGui::CloseCurrentPopup();
        DrawPickerScope(type);
        ImGui::BeginChild("assets", ImVec2(260.f * m_scale, 220.f * m_scale));
        widgets::PickerKeys keys(m_pickerCursor);
        if (none)
        {
            const int lit = keys.Next();
            if (ImGui::Selectable(none, current.IsNull(), lit) || keys.Enter())
            {
                chosen = Guid();
                ImGui::CloseCurrentPopup();
            }
        }
        if (const AssetDatabase* assets = m_viewer.Assets())
            for (const auto& [path, guid] : assets->Paths())
            {
                const AssetRecord* record = assets->Find(guid);
                if (!record || record->type != type)
                    continue;
                if (!ContainsIgnoringCase(path, m_pickerFilter) || PickerHides(path, type))
                    continue;
                const int lit = keys.Next();
                if (widgets::PickerRow(path, guid == current, lit) || keys.Enter())
                {
                    chosen = guid;
                    ImGui::CloseCurrentPopup();
                }
            }
        ImGui::EndChild();
        ImGui::EndPopup();
        return chosen;
    }

    bool Editor::AssetSlotField(const char* label, const char* tooltip, AssetType type, const Guid& current, const char* none, Guid& chosen)
    {
        bool changed = false;
        ImGui::PushID(label);
        widgets::PropertyLabel(label);
        const bool labelHovered = ImGui::IsItemHovered();
        const std::string path = current.IsNull() ? std::string() : m_viewer.AssetPath(current);
        const std::string text = current.IsNull() ? std::string("None") : path.empty() ? "Missing (" + current.ToString().substr(0, 8) + ")" : NameOf(path);
        const widgets::AssetFieldClick click = widgets::AssetField("value", text.c_str());
        const bool fieldHovered = ImGui::IsItemHovered();

        // Clicked: pinged in the Explorer and selected (outlined); Delete or Backspace sets None.
        const std::string key = "asset|" + m_inspectedAssetGuid.ToString() + "|" + label;
        if (click == widgets::AssetFieldClick::Field)
        {
            m_selectedAssetField = key;
            if (!path.empty())
                RevealAsset(path);
        }
        if (m_selectedAssetField == key && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
        {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kEditorAccent, ImGui::GetStyle().FrameRounding, 0,
                1.5f * m_scale);
            if (!ImGui::GetIO().WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
                && !current.IsNull())
            {
                chosen = Guid();
                changed = true;
            }
        }
        if (fieldHovered || labelHovered)
        {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(path.empty() ? text.c_str() : path.c_str());
            if (tooltip)
                ImGui::TextDisabled("%s", tooltip);
            ImGui::EndTooltip();
        }
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
            {
                const std::string dropped(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(dropped) : nullptr;
                if (record && record->type == type)
                {
                    chosen = record->guid;
                    changed = record->guid != current;
                }
                else
                    log::warning("%s can't go in %s: it takes a %s.", dropped.c_str(), label, AssetTypeName(type));
            }
            ImGui::EndDragDropTarget();
        }
        if (click == widgets::AssetFieldClick::Picker)
        {
            m_pickerFilter[0] = 0;
            ImGui::OpenPopup("picker");
        }
        if (const std::optional<Guid> picked = AssetPicker("picker", type, current, none))
        {
            chosen = *picked;
            changed = *picked != current;
        }
        ImGui::PopID();
        return changed;
    }

    // ---- Materials ------------------------------------------------------------------------------

    void Editor::SetMaterial(const MaterialAsset& next, const char* what)
    {
        if (!m_assetGestureOpen)
        {
            ++m_gesture;
            m_assetGestureOpen = true;
        }
        const std::string name = NameOf(m_viewer.AssetPath(m_materialGuid));
        Execute(std::make_unique<SetMaterialCommand>(m_materialGuid, name, m_material, next, what, m_gesture,
            [this](const Guid& guid, const MaterialAsset& data) {
                if (!m_viewer.WriteMaterial(guid, data))
                    return false;
                if (guid == m_materialGuid)
                    m_material = data;   // undo and redo show at once, before the file is read again
                return true;
            }));
        m_material = next;
    }

    void Editor::SetTheme(const ThemeData& next, const std::string& what)
    {
        if (!m_assetGestureOpen)
        {
            ++m_gesture;
            m_assetGestureOpen = true;
        }
        const std::string name = NameOf(m_viewer.AssetPath(m_themeGuid));
        Execute(std::make_unique<SetThemeCommand>(m_themeGuid, name, m_theme, next, what, m_gesture,
            [this](const Guid& guid, const ThemeData& data) {
                if (!m_viewer.WriteTheme(guid, data))
                    return false;
                if (guid == m_themeGuid)
                    m_theme = data;   // undo and redo show at once, before the file is read again
                return true;
            }));
        m_theme = next;
    }

    void Editor::DrawThemeInspector(const AssetRecord& record)
    {
        // Read again when the file changes (an undo, a text editor) or another Theme is shown.
        if (m_themeGuid != record.guid || m_themeRead != m_viewer.AssetsVersion())
        {
            if (m_themeGuid != record.guid)
                m_themeRenaming.clear();
            m_themeGuid = record.guid;
            m_themeRead = m_viewer.AssetsVersion();
            m_themeError.clear();
            m_theme = ThemeData();
            if (!m_viewer.ReadTheme(record.guid, m_theme, m_themeError) && m_themeError.empty())
                m_themeError = "couldn't read it";
        }
        if (!m_themeError.empty() && m_theme.values.empty())
        {
            ImGui::TextWrapped("This theme can't be read: %s. Fix the file (or undo), and it shows here again.", m_themeError.c_str());
            return;
        }
        ImGui::TextWrapped("Named values for the game's UI. A UI component's colour, number or font field linked to one "
                           "(right-click the field > Link to Theme) follows it: change a value here and every field linked to "
                           "it changes, in every prefab and scene.");
        ImGui::Spacing();

        ThemeData next = m_theme;
        std::string removed;
        if (widgets::BeginProperties("themeValues"))
        {
            for (ThemeValue& value : next.values)
            {
                ImGui::PushID(value.id.c_str());
                widgets::PropertyLabel(value.name.c_str());
                const bool labelHovered = ImGui::IsItemHovered();
                bool changed = false;
                switch (value.kind)
                {
                case ThemeKind::Colour:
                {
                    // Picked as it looks on screen, stored linear (as every colour field).
                    float3 linear(value.value[0].asFloat(), value.value[1].asFloat(), value.value[2].asFloat());
                    float3 shown = LinearToDisplay(linear);
                    if (widgets::ColorField("##value", &shown.x))
                    {
                        linear = DisplayToLinear(shown);
                        value.value[0] = linear.x, value.value[1] = linear.y, value.value[2] = linear.z;
                        changed = true;
                    }
                    break;
                }
                case ThemeKind::Number:
                {
                    float n = value.value.asFloat();
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::DragFloat("##value", &n, 0.25f, 0.f, 0.f, "%.2f"))
                    {
                        value.value = double(n);
                        changed = true;
                    }
                    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                        m_wantCursorLock = true;
                    break;
                }
                case ThemeKind::Font:
                {
                    const std::optional<Guid> font = value.value.isString() ? Guid::Parse(value.value.asString()) : std::nullopt;
                    const Guid current = font ? *font : Guid();
                    const std::string path = current.IsNull() ? std::string() : m_viewer.AssetPath(current);
                    const std::string text = current.IsNull() ? std::string("Inter (the engine's own)") : path.empty() ? std::string("(missing)") : NameOf(path);
                    if (widgets::AssetField("value", text.c_str()) == widgets::AssetFieldClick::Picker)
                    {
                        m_pickerFilter[0] = 0;
                        ImGui::OpenPopup("fontPicker");
                    }
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
                        {
                            const std::string dropped(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                            const AssetRecord* droppedRecord = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(dropped) : nullptr;
                            if (droppedRecord && droppedRecord->type == AssetType::Font)
                                value.value = droppedRecord->guid.ToString(), changed = true;
                            else
                                log::warning("%s can't go in %s: it takes a font.", dropped.c_str(), value.name.c_str());
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (const std::optional<Guid> picked = AssetPicker("fontPicker", AssetType::Font, current, "Inter (the engine's own)"))
                    {
                        value.value = picked->IsNull() ? std::string() : picked->ToString();
                        changed = *picked != current;
                    }
                    break;
                }
                }
                if (changed)
                    SetTheme(next, value.name);
                // Right-click the name: rename, remove.
                if (labelHovered)
                    ImGui::SetTooltip("Right-click to rename or remove it. Fields linked to it keep the link through a rename.");
                if (labelHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                    ImGui::OpenPopup("value");
                if (ImGui::BeginPopup("value"))
                {
                    if (ImGui::MenuItem("Rename"))
                    {
                        m_themeRenaming = value.id;
                        std::snprintf(m_themeRenameText, sizeof m_themeRenameText, "%s", value.name.c_str());
                    }
                    if (ImGui::MenuItem("Remove"))
                        removed = value.id;
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            widgets::EndProperties();
        }
        if (!removed.empty())
        {
            const ThemeValue* gone = m_theme.Find(removed);
            const std::string name = gone ? gone->name : std::string("value");
            next.values.erase(std::remove_if(next.values.begin(), next.values.end(), [&](const ThemeValue& v) { return v.id == removed; }),
                next.values.end());
            ++m_gesture;
            m_assetGestureOpen = false;
            SetTheme(next, "Remove " + name);
            log::info("Removed %s from the theme: fields linked to it keep the value they had.", name.c_str());
        }

        // Renaming: a line of its own under the values, Enter keeps it, Esc leaves it.
        if (const ThemeValue* renaming = m_theme.Find(m_themeRenaming))
        {
            ImGui::Spacing();
            ImGui::TextDisabled("Rename %s:", renaming->name.c_str());
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::IsWindowAppearing() || !ImGui::IsAnyItemActive())
                ImGui::SetKeyboardFocusHere();
            const bool enter = ImGui::InputText("##rename", m_themeRenameText, sizeof m_themeRenameText, ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                m_themeRenaming.clear();
            else if (enter)
            {
                ThemeData renamed = m_theme;
                for (ThemeValue& v : renamed.values)
                    if (v.id == m_themeRenaming && m_themeRenameText[0])
                        v.name = m_themeRenameText;
                ++m_gesture;
                m_assetGestureOpen = false;
                SetTheme(renamed, "Rename " + renaming->name);
                m_themeRenaming.clear();
            }
        }

        ImGui::Spacing();
        auto add = [&](ThemeKind kind, const char* button) {
            if (ImGui::Button(button))
            {
                ThemeData added = m_theme;
                const std::string name = added.Add(kind).name;
                ++m_gesture;
                m_assetGestureOpen = false;
                SetTheme(added, "Add " + name);
            }
        };
        add(ThemeKind::Colour, "+ Colour");
        ImGui::SameLine();
        add(ThemeKind::Number, "+ Number");
        ImGui::SameLine();
        add(ThemeKind::Font, "+ Font");
    }

    void Editor::DrawMaterialInspector(const AssetRecord& record)
    {
        // Read again when the file changes (an undo, a text editor) or another material is shown.
        if (m_materialGuid != record.guid || m_materialRead != m_viewer.AssetsVersion())
        {
            m_materialGuid = record.guid;
            m_materialRead = m_viewer.AssetsVersion();
            m_materialError.clear();
            m_material = MaterialAsset();
            if (!m_viewer.ReadMaterial(record.guid, m_material, m_materialError) && m_materialError.empty())
                m_materialError = "couldn't read it";
        }
        if (!m_materialError.empty())
        {
            ImGui::TextWrapped("This material can't be read: %s. Fix the file (or undo), and it shows here again.", m_materialError.c_str());
            return;
        }

        MaterialAsset next = m_material;
        const SurfaceShaderLibrary& library = m_viewer.SurfaceShaders();
        const SurfaceShader* shader = library.Find(next.shader);
        const bool missing = !shader;
        if (!shader)
            shader = library.Find(kStandardShader);   // (drawn with Standard, as the renderer does)

        // The shader: the engine's library (a project's own shaders join it in step S3).
        if (widgets::BeginProperties("shader"))
        {
            widgets::PropertyLabel("Shader");
            ImGui::SetNextItemWidth(-FLT_MIN);
            const std::string current = !missing ? shader->header.name
                : m_viewer.ShadersCompiling() ? "Compiling... (drawn as Standard)" : "Missing (drawn as Standard)";
            if (ImGui::BeginCombo("##shader", current.c_str()))
            {
                for (const SurfaceShader& option : library.Shaders())
                {
                    if (option.header.terrain && option.header.id != next.shader)
                        continue;   // (a Terrain component's, not a material's: terrain T1)
                    if (ImGui::Selectable(option.header.name.c_str(), !missing && option.header.id == next.shader) && option.header.id != next.shader)
                    {
                        // Values are kept by name: what the new shader shares carries over, the rest
                        // stays in the file for switching back.
                        next.shader = option.header.id;
                        if (option.header.model == ShadingModel::HairSimple)
                            next.surface = SurfaceType::Cutout;   // (cards are nothing but cut out)
                        SetMaterial(next, "Shader");
                    }
                    ImGui::SetItemTooltip("%s", option.asset.empty() ? ("Engine shader: " + option.include).c_str()
                                                                      : ("Assets/" + option.asset).c_str());
                }
                ImGui::EndCombo();
            }
            if (missing)
                ImGui::SetItemTooltip("This engine has no shader with GUID %s; the material is drawn with Standard until it does, "
                                      "or another shader is picked.", m_material.shader.ToString().c_str());
            else
                ImGui::SetItemTooltip("The surface shader (docs/shaders.md): its properties are listed below. Switching keeps the values "
                                      "whose names the shaders share.");

            // Surface (as HDRP's Surface Options): Opaque, or Cutout when the shader has an Opacity.
            // (A Sky shader's material has no surface: lights and sky K3.)
            const bool canCut = shader && shader->header.cutout;
            // Ignore Surface Effect (surface effects, 2026-11-26; "a checkbox on each material ... that
            // says to ignore the layer"): on any surface's material, whatever its shader. Not water's or
            // glass's, which no effect touches.
            const auto effectRow = [&]() {
                if (!shader || !IsSurfaceModel(shader->header.model) || shader->header.model == ShadingModel::Transparent)
                    return;
                widgets::PropertyLabel("Ignore Surface Effect");
                ImGui::SetItemTooltip("The scene's Surface Effect (a Surface Effect component: the project's own step after every "
                                      "surface's shader, such as rain wetting everything or snow settling) leaves this material "
                                      "alone: for what's under cover or shouldn't change. Does nothing in a scene without one. "
                                      "Ticked, the effect costs nothing on this material.");
                bool ignore = next.ignoreSurfaceEffect;
                if (ImGui::Checkbox("##ignoreSurfaceEffect", &ignore))
                {
                    next.ignoreSurfaceEffect = ignore;
                    SetMaterial(next, "Ignore Surface Effect");
                }
            };
            // Copies (Deform D3), for a shader with a Deform function: how many bent copies of each mesh.
            const auto copiesRow = [&]() {
                if (!shader || !shader->header.deform)
                    return;
                // Per Instance (Deform D5): each instance its own copy, at its true place.
                widgets::PropertyLabel("Per Instance");
                ImGui::SetItemTooltip("Each instance gets its own moving copy of the mesh, deformed where it really stands, "
                                      "so neighbours line up exactly: water tiles whose waves meet at their edges, a hero "
                                      "plant. Costs a copy per instance (memory and refit time), so keep it to tens of "
                                      "instances. Off: the instances share a few copies (Copies).");
                bool perInstance = next.perInstance;
                if (ImGui::Checkbox("##perInstance", &perInstance))
                {
                    next.perInstance = perInstance;
                    SetMaterial(next, "Per Instance");
                }
                widgets::PropertyLabel("Copies");
                ImGui::SetItemTooltip("How many bent copies of each mesh with this material its instances share, each a "
                                      "different moment of the sway, so neighbours move out of step. 1: every instance bends "
                                      "alike (the cheapest). Each copy costs a little memory and refit time, whatever the "
                                      "number of instances (docs/research/deform.md).");
                ImGui::SetNextItemWidth(-FLT_MIN);
                // Each change rebuilds the meshes' copies, so a drag (or Ctrl+click and typing) is
                // applied when it ends, not on every step; the value being dragged lives in ImGui's
                // own storage meanwhile.
                ImGuiStorage* storage = ImGui::GetStateStorage();
                const ImGuiID key = ImGui::GetID("copiesPending");
                int pending = storage->GetInt(key, next.copies);
                ImGui::BeginDisabled(next.perInstance);
                ImGui::SliderInt("##copies", &pending, 1, kMaxDeformCopies, "%d", ImGuiSliderFlags_AlwaysClamp);
                ImGui::EndDisabled();
                if (ImGui::IsItemDeactivatedAfterEdit() && pending != next.copies)
                {
                    next.copies = pending;
                    SetMaterial(next, "Copies");
                }
                else if (!ImGui::IsItemActive())
                    pending = next.copies;   // (follows undo and edits made elsewhere)
                storage->SetInt(key, pending);
            };
            if (shader && !IsSurfaceModel(shader->header.model))
            {
                if (shader->header.model == ShadingModel::Decal)
                {
                    // A decal's Surface: Blend or Cutout, the material's Opaque or Cutout (it costs
                    // nothing either way: the surface under it is already found).
                    const bool cut = next.surface == SurfaceType::Cutout;
                    widgets::PropertyLabel("Surface");
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::BeginCombo("##decalSurface", cut ? "Cutout" : "Blend"))
                    {
                        if (ImGui::Selectable("Blend", !cut) && cut)
                        {
                            next.surface = SurfaceType::Opaque;
                            SetMaterial(next, "Surface");
                        }
                        if (ImGui::Selectable("Cutout", cut) && !cut)
                        {
                            next.surface = SurfaceType::Cutout;
                            SetMaterial(next, "Surface");
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SetItemTooltip("Blend: the Base Color Map's alpha blends the decal in softly, as painted (stains, grime). "
                                          "Cutout: the decal is solid where the alpha is at least Alpha Clip and absent below it, with "
                                          "a crisp edge, for a map made as a cutout. They cost the same.");
                    if (next.surface == SurfaceType::Cutout)
                    {
                        widgets::PropertyLabel("Alpha Clip");
                        ImGui::SetItemTooltip("Solid where the map's alpha is at least this; none of the decal below it.");
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        if (ImGui::SliderFloat("##alphaClip", &next.alphaClip, 0.f, 1.f, "%.3f", ImGuiSliderFlags_AlwaysClamp))
                            SetMaterial(next, "Alpha Clip");
                    }
                }
                widgets::EndProperties();
                if (shader->header.model == ShadingModel::Decal)
                    ImGui::TextDisabled("A decal's look: put it on a Decal component's Material (Hierarchy > Create > Decal).");
                else if (m_viewer.MaterialOnMeshes(record.path))
                    ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.35f, 1.f),
                        "Meshes use this material, but a Sky or Clouds shader has no surface: they draw it as Standard. "
                        "Pick the shader on the Sky or Clouds component instead.");
            }
            else if (!canCut && next.surface != SurfaceType::Cutout)
            {
                copiesRow();
                effectRow();
                widgets::EndProperties();   // (one choice, Opaque: not shown; 2026-10-15)
            }
            else
            {
            widgets::PropertyLabel("Surface");
            ImGui::SetNextItemWidth(-FLT_MIN);
            const char* surfaceName = next.surface == SurfaceType::Cutout && !canCut ? "Cutout (this shader can't: opaque)"
                                                                                       : SurfaceTypeName(next.surface);
            if (ImGui::BeginCombo("##surface", surfaceName))
            {
                if (ImGui::Selectable("Opaque", next.surface == SurfaceType::Opaque) && next.surface != SurfaceType::Opaque)
                {
                    next.surface = SurfaceType::Opaque;
                    SetMaterial(next, "Surface");
                }
                if (ImGui::Selectable("Cutout", next.surface == SurfaceType::Cutout, canCut ? 0 : ImGuiSelectableFlags_Disabled)
                    && next.surface != SurfaceType::Cutout)
                {
                    next.surface = SurfaceType::Cutout;
                    SetMaterial(next, "Surface");
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip(canCut ? "Opaque: solid everywhere (the fastest). Cutout: holes where the shader's Opacity (Standard: the "
                                           "Opacity Map, or without one the Base Color Map's alpha) is below Alpha Clip, for fences, leaves and grass cards; every ray "
                                           "that touches it asks, so use it only where needed."
                                         : "This shader has no Opacity (no `cutout` on its [Shader] line), so it's always opaque.");
            if (next.surface == SurfaceType::Cutout && canCut)
            {
                widgets::PropertyLabel("Alpha Clip");
                ImGui::SetItemTooltip("Solid where Opacity is at least this; a hole below it.");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::SliderFloat("##alphaClip", &next.alphaClip, 0.f, 1.f, "%.3f", ImGuiSliderFlags_AlwaysClamp))
                    SetMaterial(next, "Alpha Clip");
            }
            copiesRow();
            effectRow();
            widgets::EndProperties();
            }
        }
        if (!shader)
        {
            ImGui::TextWrapped("The engine's shader library wasn't found beside the executable (shaders/library).");
            return;
        }

        if (widgets::ComponentHeader(shader->header.name.c_str()) && widgets::BeginProperties("properties"))
        {
            bool sectionOpen = true;   // (a [Section] heading folds the properties after it)
            bool sectionOff = false;   // (its switch is off: greyed out)
            for (const ShaderProperty& property : shader->header.properties)
            {
                if (property.engine)
                    continue;   // (filled in by the engine: a Terrain shader's layers)
                if (!property.section.empty())
                {
                    // Its switch, a toggle property drawn in the heading (`switch` on the line).
                    const ShaderProperty* toggle = property.sectionSwitch.empty() ? nullptr : shader->header.Find(property.sectionSwitch);
                    MaterialValue toggleValue = toggle ? ValueOf(next.values, *toggle) : MaterialValue();
                    bool on = toggle && toggleValue.number.x != 0.f;
                    const widgets::SectionState section = widgets::PropertySection(property.section.c_str(), !property.sectionClosed,
                        toggle ? &on : nullptr);
                    if (toggle && !toggle->tooltip.empty())
                        ImGui::SetItemTooltip("%s", toggle->tooltip.c_str());
                    if (section.switched)
                    {
                        toggleValue.number.x = on ? 1.f : 0.f;
                        next.values[toggle->name] = toggleValue;
                        SetMaterial(next, toggle->label.c_str());
                    }
                    sectionOpen = section.open;
                    sectionOff = toggle && !on;
                }
                if (!sectionOpen || shader->header.IsSectionSwitch(property.name))
                    continue;
                ImGui::PushID(property.name.c_str());
                MaterialValue value = ValueOf(next.values, property);
                const char* label = property.label.c_str();
                std::string tooltip = (property.tooltip.empty() ? std::string() : property.tooltip + "\n\n") + "In the shader: " + property.name;
                bool changed = false;
                // Taken from a map while it's set (ignoredWith): greyed out, saying which.
                bool ignored = false;
                if (!property.ignoredWith.empty())
                    if (const ShaderProperty* map = shader->header.Find(property.ignoredWith))
                        if (!ValueOf(next.values, *map).texture.IsNull())
                        {
                            ignored = true;
                            tooltip = "Ignored: " + map->label + " sets it. " + tooltip;
                        }
                // Unused while a toggle is on (ignoredWhen): greyed out, saying which.
                if (!property.ignoredWhen.empty())
                    if (const ShaderProperty* toggle = shader->header.Find(property.ignoredWhen))
                        if (ValueOf(next.values, *toggle).number.x != 0.f)
                        {
                            ignored = true;
                            tooltip = "Not used while " + toggle->label + " is on. " + tooltip;
                        }
                // Unused while a toggle is off (ignoredUnless): greyed out, saying which.
                if (!property.ignoredUnless.empty())
                    if (const ShaderProperty* toggle = shader->header.Find(property.ignoredUnless))
                        if (ValueOf(next.values, *toggle).number.x == 0.f)
                        {
                            ignored = true;
                            tooltip = "Not used while " + toggle->label + " is off. " + tooltip;
                        }
                if (sectionOff && !ignored)
                {
                    tooltip = "Switched off: the checkbox in its heading turns it on.\n\n" + tooltip;
                    ignored = true;
                }
                if (ignored)
                    ImGui::BeginDisabled();
                switch (property.type)
                {
                case ShaderPropertyType::Texture:
                {
                    if (property.fallback == TextureFallback::FlatNormal)
                        tooltip += ". Normal map: OpenGL-style (green up, as Blender and Substance's OpenGL preset bake them).";
                    else
                        tooltip += property.srgb ? ". Colour (sRGB)." : ". Data (linear).";
                    if (property.channel)
                        tooltip += " One value: the Channel below says which of the texture's channels holds it, so a packed "
                                   "map (an ORM, a Mask Map) works as it comes; the engine packs the material's maps into one "
                                   "texture of its own.";
                    Guid chosen;
                    if (AssetSlotField(label, tooltip.c_str(), AssetType::Texture, value.texture, "None", chosen))
                    {
                        const Guid before = value.texture;
                        value.texture = chosen;
                        value.channel = 0;
                        value.invert = false;
                        changed = true;
                        if (!chosen.IsNull() && property.name == shader->header.opacityMap)
                            next.surface = SurfaceType::Cutout;   // (an opacity map does nothing on an Opaque one)
                        // A texture whose name says how it's packed (an ORM, a Mask Map) sets this slot's channel,
                        // and fills the other slots it holds that are empty or held the texture this one did.
                        const AssetRecord* picked = chosen.IsNull() || !m_viewer.Assets() ? nullptr : m_viewer.Assets()->Find(chosen);
                        if (property.channel && picked)
                            for (const ChannelPick& pick : ChannelPicksForTexture(picked->path, property.name))
                            {
                                const ShaderProperty* slot = shader->header.Find(pick.property);
                                if (!slot || !slot->channel || slot->engine)
                                    continue;
                                if (pick.property == property.name)
                                {
                                    value.channel = pick.channel;
                                    value.invert = pick.invert;
                                    continue;
                                }
                                const MaterialValue other = ValueOf(next.values, *slot);
                                if (other.texture.IsNull() || (!before.IsNull() && other.texture == before))
                                    next.values[pick.property] = MaterialValue::MakeTexture(chosen, pick.channel, pick.invert);
                            }
                    }
                    if (property.channel && !value.texture.IsNull())
                    {
                        // Which channel, and inverted (a smoothness map read as roughness).
                        static const char* kChannels[] = { "Red", "Green", "Blue", "Alpha" };
                        widgets::PropertyLabel("    Channel");
                        ImGui::SetItemTooltip("Which of the texture's channels holds %s: red for a black-and-white map; an ORM's "
                                              "roughness is green and its metallic blue; a Mask Map's metallic is red and its "
                                              "smoothness alpha (Invert on, for roughness).", label);
                        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
                        int channel = value.channel & 3;
                        if (ImGui::Combo("##channel", &channel, kChannels, 4))
                        {
                            value.channel = uint8_t(channel);
                            changed = true;
                        }
                        ImGui::SameLine();
                        bool invert = value.invert;
                        if (ImGui::Checkbox("Invert##invert", &invert))
                        {
                            value.invert = invert;
                            changed = true;
                        }
                        ImGui::SetItemTooltip("Read it the other way up (1 minus it): a smoothness or gloss map as roughness.");
                    }
                    break;
                }
                case ShaderPropertyType::Color:
                {
                    // Picked as it looks on screen and stored linear (see LinearToDisplay).
                    widgets::PropertyLabel(label);
                    ImGui::SetItemTooltip("%s", tooltip.c_str());
                    float3 shown = LinearToDisplay(value.number);
                    if (widgets::ColorField("##value", &shown.x))
                    {
                        value.number = DisplayToLinear(shown);
                        changed = true;
                    }
                    break;
                }
                case ShaderPropertyType::Toggle:
                {
                    widgets::PropertyLabel(label);
                    ImGui::SetItemTooltip("%s", tooltip.c_str());
                    bool on = value.number.x != 0.f;
                    if (ImGui::Checkbox("##value", &on))
                    {
                        value.number.x = on ? 1.f : 0.f;
                        changed = true;
                    }
                    break;
                }
                case ShaderPropertyType::Float:
                default:
                {
                    widgets::PropertyLabel(label);
                    ImGui::SetItemTooltip("%s", tooltip.c_str());
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    // A short range is a slider (0 to 1); a long one or none, a drag field.
                    if (property.hasRange && property.max - property.min <= 10.f)
                        changed = ImGui::SliderFloat("##value", &value.number.x, property.min, property.max, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                    else
                    {
                        const float speed = property.hasRange ? std::max((property.max - property.min) * 0.0005f, 0.01f) : 0.01f;
                        changed = ImGui::DragFloat("##value", &value.number.x, speed, property.hasRange ? property.min : 0.f,
                            property.hasRange ? property.max : 0.f, "%.3f", property.hasRange ? ImGuiSliderFlags_AlwaysClamp : 0);
                        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                            m_wantCursorLock = true;
                    }
                    break;
                }
                }
                if (ignored)
                {
                    ImGui::EndDisabled();
                    ImGui::SetItemTooltip("%s", tooltip.c_str());
                }
                if (changed)
                {
                    next.values[property.name] = value;
                    SetMaterial(next, label);
                }
                ImGui::PopID();
            }
            widgets::EndProperties();
        }
        ImGui::Spacing();
        ImGui::TextDisabled("Changes are saved to the file at once; " RAY_CTRL "+Z undoes them.");
    }

    // ---- Meshes ---------------------------------------------------------------------------------

    void Editor::DrawMeshInspector(const AssetRecord& record)
    {
        const Viewer::MeshSummary& mesh = m_viewer.SummarizeMesh(record.guid);
        if (!mesh.ok)
        {
            ImGui::TextWrapped("This mesh can't be read (the Console says why).");
            return;
        }
        if (widgets::BeginProperties("mesh"))
        {
            if (mesh.triangles == 0 && !mesh.clips.empty())
                InfoRow("Contents", "Animations only (nothing to draw)");
            else
            {
                InfoRow("Vertices", "%u", mesh.vertices);
                InfoRow("Triangles", "%u", mesh.triangles);
            }
            if (mesh.bones > 0)
                InfoRow("Skeleton", "%u bones%s", mesh.bones, mesh.skinned ? ", skinned" : "");
            if (!mesh.shapes.empty())
                InfoRow("Blend Shapes", "%zu", mesh.shapes.size());
            const float3 size = mesh.bounds.isempty() ? float3(0.f) : mesh.bounds.diagonal();
            if (mesh.triangles > 0)   // (a file of animations only has no size)
                InfoRow("Size", "%.2f x %.2f x %.2f m", size.x, size.y, size.z);
            InfoRow("File", "%s", FileSize(record.state.size).c_str());
            widgets::EndProperties();
        }
        if (!mesh.clips.empty() && widgets::ComponentHeader("Animations"))
        {
            // (Animation A1: listed with their GUIDs in the sidecar; A6b: each opens to its events.)
            for (const Viewer::MeshSummary::Clip& clip : mesh.clips)
            {
                const auto listed = mesh.events.clips.find(clip.name);
                const size_t count = listed == mesh.events.clips.end() ? 0 : listed->second.size();
                ImGui::PushID(clip.name.c_str());
                const bool open = ImGui::TreeNodeEx("clip", ImGuiTreeNodeFlags_SpanAvailWidth, "%s    %.2f s, %u frames%s", clip.name.c_str(),
                    clip.seconds, clip.frames, count ? ("    " + std::to_string(count) + (count == 1 ? " event" : " events")).c_str() : "");
                if (open)
                {
                    DrawClipEvents(record, clip.name, clip.guid, clip.seconds);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
        }
        if (!mesh.skeleton.empty() && widgets::ComponentHeader("Humanoid"))
            DrawHumanoidSection(record);
        if (widgets::ComponentHeader("Material Slots"))
        {
            if (mesh.slots.empty())
                ImGui::TextDisabled("The file has no material slots.");
            else if (widgets::BeginProperties("slots"))
            {
                for (const std::string& slot : mesh.slots)
                {
                    const auto it = mesh.assignments.slots.find(slot);
                    const Guid current = it != mesh.assignments.slots.end() ? it->second : Guid();
                    Guid chosen;
                    if (AssetSlotField(slot.c_str(), "This mesh's material for the slot, wherever it's used. A prefab's Materials component, "
                                                     "or an instance's override, wins over it. None: the mesh file's own colours.",
                            AssetType::Material, current, "None (the file's own colours)", chosen))
                    {
                        MetaMaterials after = mesh.assignments;
                        after.slots[slot] = chosen;
                        Execute(std::make_unique<SetMeshMaterialsCommand>(record.guid, NameOf(record.path), mesh.assignments, after,
                            "Assign Material to " + slot, [this](const Guid& guid, const MetaMaterials& slots) {
                                return m_viewer.WriteMeshMaterials(guid, slots);
                            }));
                    }
                }
                widgets::EndProperties();
            }
        }
        // An object of a split file: the file's settings.
        if (!record.object.empty())
        {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("One object of %s (Split objects): its Import Settings are the file's.",
                ToUtf8(AssetFile(std::filesystem::path(), record)).c_str());
            ImGui::PopTextWrapPos();
        }
        if (record.file.empty() && record.object.empty() && mesh.triangles > 0 && widgets::ComponentHeader("Import Settings")
            && widgets::BeginProperties("import"))
        {
            widgets::PropertyLabel("Pivot");
            ImGui::SetNextItemWidth(-FLT_MIN);
            int pivot = mesh.import.pivotBottomCentre ? 1 : 0;
            const int before = pivot;
            if (ImGui::BeginCombo("##pivot", pivot ? "Bottom centre" : "As authored"))
            {
                if (ImGui::Selectable("As authored", pivot == 0))
                    pivot = 0;
                if (ImGui::Selectable("Bottom centre", pivot == 1))
                    pivot = 1;
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("Where the mesh's origin is. Bottom centre: moved to the middle of its bottom, so it stands on what "
                                  "it's placed on and scales from there. Applied when the mesh is read: the file is untouched.");
            if (pivot != before)
            {
                MeshImportSettings after = mesh.import;
                after.pivotBottomCentre = pivot == 1;
                Execute(std::make_unique<SetMeshImportCommand>(record.guid, NameOf(record.path), mesh.import, after,
                    [this](const Guid& guid, const MeshImportSettings& settings) { return m_viewer.WriteMeshImport(guid, settings); }));
            }
            // Split objects: offered for a file of two or more (a sheet of props), static meshes only.
            if (mesh.objects.size() > 1 || mesh.import.splitObjects)
            {
                widgets::PropertyLabel("Split objects");
                bool split = mesh.import.splitObjects;
                ImGui::BeginDisabled(mesh.skinned);
                if (ImGui::Checkbox("##split", &split))
                {
                    MeshImportSettings after = mesh.import;
                    after.splitObjects = split;
                    Execute(std::make_unique<SetMeshImportCommand>(record.guid, NameOf(record.path), mesh.import, after,
                        [this](const Guid& guid, const MeshImportSettings& settings) { return m_viewer.WriteMeshImport(guid, settings); }));
                    m_explorerTreeDirty = true;
                }
                ImGui::EndDisabled();
                ImGui::SetItemTooltip("%s", mesh.skinned ? "A skinned mesh stays whole (its objects share one skeleton)."
                    : "Each object in the file (a sheet of props) becomes a mesh of its own, listed under the file in the Explorer, "
                      "at its own origin, with this file's materials. Pivot applies to each. The file is untouched; off again, "
                      "they go (their GUIDs kept for next time).");
            }
            widgets::EndProperties();
            if (mesh.import.splitObjects)
            {
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextDisabled("%zu objects: %s", mesh.objects.size(), [&] {
                    std::string names;
                    for (size_t i = 0; i < mesh.objects.size() && i < 8; ++i)
                        names += (i ? ", " : "") + mesh.objects[i];
                    return names + (mesh.objects.size() > 8 ? ", ..." : "");
                }().c_str());
                ImGui::PopTextWrapPos();
                if (ImGui::Button("Create a Prefab for Each"))
                    for (const std::string& name : mesh.objects)
                    {
                        const std::string prefab = m_viewer.CreatePrefabForMesh(ObjectAssetPath(record.path, name));
                        if (!prefab.empty())
                            m_touchedAssets.push_back(prefab);
                    }
                ImGui::SetItemTooltip("A prefab beside the file for every object, named after it.");
            }
        }
    }

    // Animation A6b: a clip's events on a timeline: click or drag along it to see that moment on the
    // scene's characters playing the clip; Add Event there; each event's name and time below.
    void Editor::DrawClipEvents(const AssetRecord& record, const std::string& clip, const std::string& clipGuid, float seconds)
    {
        const Viewer::MeshSummary& mesh = m_viewer.SummarizeMesh(record.guid);
        if (!m_eventsEditing || m_eventsDraftFor != record.guid)
        {
            m_eventsDraft = mesh.events;
            m_eventsDraftFor = record.guid;
        }
        std::vector<MetaEvent>& events = m_eventsDraft.clips[clip];
        const float length = std::max(seconds, 1e-3f);
        bool commit = false;
        std::string what = "Edit Event";

        // The timeline.
        const float width = std::max(ImGui::GetContentRegionAvail().x, 50.f);
        const float height = ImGui::GetFrameHeight() * 1.6f;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("timeline", ImVec2(width, height));
        const bool scrubbing = ImGui::IsItemActive();
        if (scrubbing && !clipGuid.empty())
        {
            m_scrubClip = clipGuid;
            m_scrubTime = std::clamp((ImGui::GetIO().MousePos.x - at.x) / width, 0.f, 1.f) * seconds;
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImU32 back = ImGui::GetColorU32(ImGuiCol_FrameBg);
        const ImU32 line = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        draw->AddRectFilled(at, ImVec2(at.x + width, at.y + height), back, ImGui::GetStyle().FrameRounding);
        // (A tick each second, or tenth for short clips.)
        const float tick = seconds > 4.f ? 1.f : seconds > 0.8f ? 0.25f : 0.1f;
        for (float t = 0.f; t <= seconds + 1e-4f; t += tick)
        {
            const float x = at.x + t / length * width;
            draw->AddLine(ImVec2(x, at.y + height * 0.75f), ImVec2(x, at.y + height), line);
        }
        for (const MetaEvent& event : events)
        {
            const float x = at.x + std::clamp(event.time / length, 0.f, 1.f) * width;
            const float y = at.y + height * 0.35f;
            const float r = height * 0.18f;
            draw->AddQuadFilled(ImVec2(x, y - r), ImVec2(x + r, y), ImVec2(x, y + r), ImVec2(x - r, y), kEditorAccent);
            if (ImGui::IsMouseHoveringRect(ImVec2(x - r, y - r), ImVec2(x + r, y + r)))
                ImGui::SetTooltip("%s at %.2f s", event.name.c_str(), event.time);
        }
        const bool scrubbed = m_scrubClip == clipGuid && !clipGuid.empty();
        if (scrubbed)
        {
            const float x = at.x + std::clamp(m_scrubTime / length, 0.f, 1.f) * width;
            draw->AddLine(ImVec2(x, at.y), ImVec2(x, at.y + height), ImGui::GetColorU32(ImGuiCol_Text), 2.f * m_scale);
            m_viewer.PreviewClip(clipGuid, m_scrubTime);
        }
        if (ImGui::IsItemHovered() && !scrubbing)
            ImGui::SetTooltip("Click or drag to see this moment on the scene's characters playing the clip.");
        const size_t showing = clipGuid.empty() ? 0 : m_viewer.AnimatorsWithClip(clipGuid);
        if (scrubbed && showing == 0)
            ImGui::TextDisabled("To see the pose, place a character whose Animator plays this clip.");
        else if (scrubbed)
            ImGui::TextDisabled("%.2f s, shown on %zu character%s in the scene.", m_scrubTime, showing, showing == 1 ? "" : "s");

        // Add one at the moment chosen (or the start).
        if (ImGui::Button("Add Event"))
        {
            MetaEvent event;
            event.name = events.empty() ? "Event" : events.back().name;
            event.time = scrubbed ? m_scrubTime : 0.f;
            events.push_back(event);
            what = "Add Event";
            commit = true;
        }
        ImGui::SetItemTooltip("A named moment in the clip, at the time on the timeline: game code asks whether it fired "
                              "(Animator Fired(\"Footstep\")) to play a sound, deal a hit or spawn dust.");

        // Each event: its name and time.
        int remove = -1;
        for (size_t i = 0; i < events.size(); ++i)
        {
            ImGui::PushID(int(i));
            char name[64] = {};
            std::snprintf(name, sizeof(name), "%s", events[i].name.c_str());
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
            if (ImGui::InputText("##name", name, sizeof(name)))
                events[i].name = name;
            m_eventsEditing = m_eventsEditing || ImGui::IsItemActive();
            commit = commit || ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() * 2.4f);
            if (ImGui::DragFloat("##time", &events[i].time, seconds / 200.f + 1e-3f, 0.f, seconds, "%.2f s"))
                events[i].time = std::clamp(events[i].time, 0.f, seconds);
            m_eventsEditing = m_eventsEditing || ImGui::IsItemActive();
            commit = commit || ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SameLine();
            if (ImGui::Button("Here", ImVec2(ImGui::GetFrameHeight() * 2.f, 0.f)) && scrubbed)
            {
                events[i].time = m_scrubTime;
                commit = true;
            }
            ImGui::SetItemTooltip(scrubbed ? "Move it to the moment chosen on the timeline. Right-click: remove it."
                                           : "Click the timeline first to choose a moment. Right-click: remove it.");
            if (ImGui::BeginPopupContextItem("event"))
            {
                if (ImGui::MenuItem("Remove Event"))
                    remove = int(i);
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        if (remove >= 0)
        {
            events.erase(events.begin() + remove);
            what = "Remove Event";
            commit = true;
        }
        if (commit)
        {
            m_eventsEditing = false;
            for (auto it = m_eventsDraft.clips.begin(); it != m_eventsDraft.clips.end();)
            {
                std::stable_sort(it->second.begin(), it->second.end(), [](const MetaEvent& a, const MetaEvent& b) { return a.time < b.time; });
                it = it->second.empty() ? m_eventsDraft.clips.erase(it) : std::next(it);
            }
            Execute(std::make_unique<SetMeshEventsCommand>(record.guid, NameOf(record.path), mesh.events, m_eventsDraft, what + " on " + clip,
                [this](const Guid& guid, const MetaEvents& after) { return m_viewer.WriteMeshEvents(guid, after); }));
        }
        else if (!ImGui::IsAnyItemActive())
            m_eventsEditing = false;
    }

    // Animation A5: which bone is each body part, guessed from the bones' names, each pickable by hand
    // (kept in the file's sidecar); what lets clips play between different humanoids.
    void Editor::DrawHumanoidSection(const AssetRecord& record)
    {
        const Viewer::MeshSummary& mesh = m_viewer.SummarizeMesh(record.guid);
        const HumanoidMap& map = mesh.humanoid;
        if (map.IsHumanoid())
            ImGui::TextWrapped("A humanoid: %zu of %zu body parts found. Clips made for other humanoids play on it through these "
                               "parts, and its clips on them.", map.Matched(), kHumanParts);
        else
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.78f, 0.35f, 1.f));
            ImGui::TextWrapped("Not recognised as a humanoid: no %s. Pick their bones below to play other humanoids' clips on it; "
                               "until then clips play on it by bone names only.", map.MissingRequired().c_str());
            ImGui::PopStyleColor();
        }
        auto choose = [&](const MetaHumanoid& after, const std::string& what) {
            Execute(std::make_unique<SetMeshHumanoidCommand>(record.guid, NameOf(record.path), mesh.choices, after, what,
                [this](const Guid& guid, const MetaHumanoid& choices) { return m_viewer.WriteMeshHumanoid(guid, choices); }));
        };
        if (!mesh.choices.parts.empty())
        {
            if (ImGui::Button("Guess All Again"))
                choose(MetaHumanoid(), "Guess Humanoid Again");
            ImGui::SetItemTooltip("Forget the bones picked by hand: every body part guessed from the bones' names again.");
        }
        auto row = [&](HumanPart part) {
            const std::string key = HumanPartKey(part);
            const std::string label = HumanPartLabel(part);
            ImGui::PushID(key.c_str());
            const int32_t bone = map[part];
            const bool picked = mesh.choices.parts.count(key) != 0;
            const bool missing = bone < 0 && HumanPartRequired(part);
            if (missing)
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.4f, 1.f));
            widgets::PropertyLabel(label.c_str(), picked ? widgets::Origin::Overridden : widgets::Origin::Prefab);
            if (missing)
                ImGui::PopStyleColor();
            const bool labelHovered = ImGui::IsItemHovered();
            const std::string shown = bone >= 0 && size_t(bone) < mesh.skeleton.size() ? mesh.skeleton[size_t(bone)].name
                : HumanPartRequired(part) ? std::string("None (needed)") : std::string("None");
            ImGui::SetNextItemWidth(-FLT_MIN);
            MetaHumanoid after = mesh.choices;
            bool changed = false;
            if (ImGui::BeginCombo("##bone", shown.c_str(), ImGuiComboFlags_HeightLarge))
            {
                if (ImGui::IsWindowAppearing())
                {
                    m_pickerFilter[0] = 0;
                    ImGui::SetKeyboardFocusHere();
                }
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint("##search", "Search bones", m_pickerFilter, sizeof(m_pickerFilter));
                const int32_t guessed = mesh.guessed[part];
                // (A pick the same as the guess isn't kept: the sidecar lists only what differs.)
                auto set = [&](int32_t chosen) {
                    if (chosen == guessed)
                        after.parts.erase(key);
                    else
                        after.parts[key] = chosen >= 0 ? mesh.skeleton[size_t(chosen)].name : std::string();
                    changed = true;
                };
                if (m_pickerFilter[0] == 0 && ImGui::Selectable("None", bone < 0) && bone >= 0)
                    set(-1);
                for (size_t b = 0; b < mesh.skeleton.size(); ++b)
                {
                    const std::string& name = mesh.skeleton[b].name;
                    if (ContainsIgnoringCase(name, m_pickerFilter) && ImGui::Selectable(name.c_str(), int32_t(b) == bone) && int32_t(b) != bone)
                        set(int32_t(b));
                }
                ImGui::EndCombo();
            }
            if (labelHovered || ImGui::IsItemHovered())
                ImGui::SetItemTooltip(picked ? "Picked by hand (right-click: guess it again)."
                                             : "Guessed from the bones' names. Pick another bone to change it.");
            if ((ImGui::IsItemHovered() || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && picked)
                ImGui::OpenPopup("part");
            if (ImGui::BeginPopup("part"))
            {
                if (ImGui::MenuItem("Guess Again"))
                {
                    after.parts.erase(key);
                    changed = true;
                }
                ImGui::EndPopup();
            }
            if (changed)
                choose(after, "Set " + label);
            ImGui::PopID();
        };
        if (widgets::BeginProperties("humanoid"))
        {
            for (size_t p = 0; p < size_t(HumanPart::LeftThumb1); ++p)
                row(HumanPart(p));
            widgets::EndProperties();
        }
        if (ImGui::TreeNode("Fingers"))
        {
            if (widgets::BeginProperties("fingers"))
            {
                for (size_t p = size_t(HumanPart::LeftThumb1); p < kHumanParts; ++p)
                    row(HumanPart(p));
                widgets::EndProperties();
            }
            ImGui::TreePop();
        }
    }

    // ---- Textures -------------------------------------------------------------------------------

    void Editor::DrawTextureInspector(const AssetRecord& record)
    {
        const Viewer::TexturePreview& preview = m_viewer.PreviewTexture(record.guid);
        if (widgets::BeginProperties("texture"))
        {
            if (preview.texture)
            {
                InfoRow("Size", "%u x %u", preview.width, preview.height);
                InfoRow("Format", "%s", preview.format.c_str());
            }
            InfoRow("File", "%s", FileSize(record.state.size).c_str());
            widgets::PropertyLabel("Colour space");
            ImGui::TextWrapped("Set by the slot it's in: sRGB as a base colour or emissive map, linear as a roughness, metallic, height or normal map.");
            // (Its compressed copies: docs/assets.md, "The texture cache".)
            const Viewer::TextureCopies copies = m_viewer.CompressedCopies(record.guid);
            if (!copies.compressible)
                InfoRow("Compression", "None: HDR pictures are drawn as they are");
            else if (copies.made.empty())
                InfoRow("Compression", "BC7, made in the background the first time something draws it (not yet)");
            else
            {
                // (BC7: a byte a pixel, and a third more for the smaller copies; the plain picture four. At
                // its Max Size, if that's smaller.)
                uint32_t width = preview.width, height = preview.height;
                while (record.textureImport.maxSize > 0 && std::max(width, height) > record.textureImport.maxSize && (width > 1 || height > 1))
                {
                    width = std::max(1u, width / 2);
                    height = std::max(1u, height / 2);
                }
                const uint64_t gpu = preview.texture ? uint64_t((width + 3) / 4) * ((height + 3) / 4) * 16 * 4 / 3 : 0;
                if (gpu)
                    InfoRow("Compression", "BC7 with its mips: %s on the GPU, a quarter of the plain picture's", FileSize(gpu).c_str());
                else
                    InfoRow("Compression", "BC7 with its mips");
                std::string made;
                for (const auto& [use, bytes] : copies.made)
                    made += (made.empty() ? "" : ", ") + std::string(use == TextureUse::Color ? "colour" : use == TextureUse::Normal ? "normal map" : "data")
                        + " (" + FileSize(bytes) + ")";
                widgets::PropertyLabel("Compressed copies");
                ImGui::TextWrapped("%s: one for each way it's used, in the project's Cache/Textures. A game's pack carries them "
                                   "instead of the picture.", made.c_str());
            }
            if (copies.compressible && !m_viewer.CompressTextures())
            {
                widgets::PropertyLabel("");
                ImGui::TextDisabled("Drawn as the plain picture: View > Debug > Compressed Textures is off.");
            }
            // Import settings (2026-11-18): applied when its compressed copies (and the packed
            // textures it goes into) are made; the file never changes. Kept in its sidecar; undoable.
            if (copies.compressible && record.file.empty())
            {
                TextureImportSettings next = record.textureImport;
                widgets::PropertyLabel("Flip Green");
                ImGui::SetItemTooltip("Read its green the other way up. For a normal map made green-down (the DirectX style, "
                                      "common in store assets): its dents look raised until this is on. Any texture can use it. "
                                      "The file isn't changed; its compressed copy is made again.");
                bool flip = next.flipGreen;
                if (ImGui::Checkbox("##flipGreen", &flip))
                    next.flipGreen = flip;
                widgets::PropertyLabel("Max Size");
                ImGui::SetItemTooltip("The most pixels along its longer side on the graphics card: a bigger picture is halved "
                                      "until it fits (a quarter of the memory each time). None keeps it as it is. The file isn't "
                                      "changed; its compressed copy (and any packed texture it's in) is made again.");
                auto sizeName = [](uint32_t size) { return size == 0 ? std::string("None") : std::to_string(size); };
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##maxSize", sizeName(next.maxSize).c_str()))
                {
                    for (const uint32_t size : kTextureMaxSizes)
                        if (ImGui::Selectable(sizeName(size).c_str(), size == next.maxSize))
                            next.maxSize = size;
                    ImGui::EndCombo();
                }
                if (!(next == record.textureImport))
                    Execute(std::make_unique<SetTextureImportCommand>(record.guid, NameOf(record.path), record.textureImport, next,
                        [this](const Guid& guid, const TextureImportSettings& settings) { return m_viewer.WriteTextureImport(guid, settings); }));
            }
            widgets::EndProperties();
        }
        ImGui::Spacing();
        if (!preview.texture)
        {
            ImGui::TextWrapped("This texture can't be shown (PNG, TGA, JPG and EXR are supported).");
            return;
        }
        if (preview.texture.Get() != m_previewShown)
        {
            if (m_previewShown && imgui_nvrhi)
                imgui_nvrhi->bindingsCache.erase(m_previewShown);
            m_previewShown = preview.texture.Get();
        }
        // The picture, as wide as the panel (not wider than it is), keeping its proportions.
        const float available = ImGui::GetContentRegionAvail().x;
        const float width = std::min(available, float(preview.width) * m_scale * 2.f);
        const float height = width * float(preview.height) / float(std::max(1u, preview.width));
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        // A checkerboard behind it, so transparent parts read as transparent.
        const float cell = 8.f * m_scale;
        for (float y = 0.f; y < height; y += cell)
            for (float x = 0.f; x < width; x += cell)
            {
                const bool dark = (int(x / cell) + int(y / cell)) % 2 == 0;
                drawList->AddRectFilled(ImVec2(corner.x + x, corner.y + y), ImVec2(corner.x + std::min(x + cell, width), corner.y + std::min(y + cell, height)),
                    dark ? IM_COL32(60, 60, 60, 255) : IM_COL32(90, 90, 90, 255));
            }
        drawList->AddImage(ImTextureRef(ImTextureID(reinterpret_cast<uintptr_t>(preview.texture.Get()))), corner,
            ImVec2(corner.x + width, corner.y + height));
        ImGui::Dummy(ImVec2(width, height));
    }

    // ---- Prefabs --------------------------------------------------------------------------------

    void Editor::DrawShaderInspector(const AssetRecord& record)
    {
        // A project's surface shader (docs/shaders.md): whether it compiled, what's wrong if not,
        // and the properties materials get from it. Edited in a text editor; saving compiles it.
        const std::filesystem::path file = AssetFile(m_viewer.AssetsFolder(), record);
        if (ImGui::Button("Open in Text Editor"))
        {
            std::string error;
            if (!OpenInTextEditor(file, error))
                log::warning("Couldn't open %s: %s", record.path.c_str(), error.c_str());
        }
        ImGui::SetItemTooltip("Edit the HLSL (double-clicking it in the Explorer does the same). Saving it compiles it again.");
        ImGui::Spacing();

        const SurfaceShader* compiled = m_viewer.SurfaceShaders().Find(record.guid);
        const std::vector<std::string>* problems = m_viewer.ShaderProblems(record.path);
        if (widgets::BeginProperties("shader"))
        {
            widgets::PropertyLabel("State");
            if (!m_viewer.CanCompileShaders())
                ImGui::TextWrapped("Can't be compiled here (it needs the engine's source folder); materials using it draw as Standard.");
            else if (m_viewer.ShadersCompiling())
                ImGui::TextUnformatted("Compiling...");
            else if (problems && !problems->empty())
                ImGui::TextColored(ImVec4(1.f, 0.45f, 0.4f, 1.f), "Not compiled: see below and the Console");
            else if (compiled)
                ImGui::TextUnformatted("Compiled");
            else
                ImGui::TextUnformatted("Not compiled");
            if (compiled)
            {
                InfoRow("Name", "%s", compiled->header.name.c_str());
                InfoRow("Shading Model", "%s", ShadingModelName(compiled->header.model));
            }
            widgets::EndProperties();
        }
        if (problems && !problems->empty())
        {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.55f, 0.5f, 1.f));
            for (const std::string& problem : *problems)
                ImGui::TextWrapped("%s", problem.c_str());
            ImGui::PopStyleColor();
            if (compiled)
                ImGui::TextDisabled("The last version that compiled keeps running meanwhile.");
        }
        if (compiled && widgets::ComponentHeader("Properties") && widgets::BeginProperties("properties"))
        {
            for (const ShaderProperty& p : compiled->header.properties)
            {
                if (p.engine)
                    continue;   // (a Terrain shader's layers, listed once below)
                const char* type = p.type == ShaderPropertyType::Texture ? "texture"
                    : p.type == ShaderPropertyType::Color ? "color" : p.type == ShaderPropertyType::Toggle ? "toggle" : "float";
                InfoRow(p.label.c_str(), "%s %s", type, p.name.c_str());
            }
            if (compiled->header.terrain)
                InfoRow("Layers", "%d, from the Terrain's Layers (TerrainLayers)", kTerrainLayers);
            widgets::EndProperties();
        }
    }

    void Editor::DrawPrefabInspector(const AssetRecord& record)
    {
        if (m_prefabViewGuid != record.guid || m_prefabViewRead != m_viewer.AssetsVersion())
        {
            m_prefabViewGuid = record.guid;
            m_prefabViewRead = m_viewer.AssetsVersion();
            PrefabFileData data;
            m_prefabView.reset();
            if (m_viewer.ReadPrefabFile(record.path, data))
                m_prefabView = std::move(data);
        }
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kEditorAccent));
        const bool open = ImGui::Button("Open Prefab", ImVec2(-FLT_MIN, 0.f));
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("Edit it in prefab edit mode (or double-click it in the Explorer).");
        if (open)
        {
            OpenPrefab(record.guid);
            return;
        }
        ImGui::Spacing();
        const PrefabEntityData* root = m_prefabView ? m_prefabView->Root() : nullptr;
        if (!root)
        {
            ImGui::TextWrapped("This prefab can't be read (the Console says why).");
            return;
        }
        // A value as shown: an asset's name, or the JSON as written.
        auto valueText = [&](const Json::Value& value) {
            if (value.isString())
            {
                const std::string text = value.asString();
                if (text.empty())
                    return std::string("None");
                if (const std::optional<Guid> guid = Guid::Parse(text))
                {
                    const std::string path = m_viewer.AssetPath(*guid);
                    return path.empty() ? "Missing (" + text.substr(0, 8) + ")" : NameOf(path);
                }
                return text;
            }
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "";
            return Json::writeString(builder, value);
        };
        if (root->IsNested())
            ImGui::Text("A variant of %s", NameOf(m_viewer.AssetPath(root->prefab)).c_str());

        // The root's components, read-only (edited in prefab mode).
        ImGui::BeginDisabled();
        for (const ComponentData& component : root->components)
        {
            ImGui::PushID(component.id.c_str());
            if (widgets::ComponentHeader(ComponentLabel(component.Type()).c_str()) && widgets::BeginProperties("fields"))
            {
                if (component.fields.empty())
                {
                    widgets::PropertyLabel("");
                    ImGui::TextUnformatted("(nothing set)");
                }
                for (const std::string& field : component.fields.getMemberNames())
                {
                    const std::string label = component.Type() == "StaticMesh" && field == "mesh" ? "Mesh" : field;
                    InfoRow(label.c_str(), "%s", valueText(component.fields[field]).c_str());
                }
                widgets::EndProperties();
            }
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        if (root->components.empty() && !root->IsNested())
            ImGui::TextDisabled("No components on the root.");

        // What's inside it.
        size_t children = 0;
        for (const PrefabEntityData& entity : m_prefabView->entities)
            children += &entity != root ? 1 : 0;
        if (children > 0 && widgets::ComponentHeader("Inside"))
        {
            for (const PrefabEntityData& entity : m_prefabView->entities)
            {
                if (&entity == root)
                    continue;
                const int depth = int(std::count(entity.parent.begin(), entity.parent.end(), '/'));
                ImGui::Indent(float(depth + 1) * 12.f * m_scale);
                const std::string name = !entity.name.empty() ? entity.name : entity.IsNested() ? NameOf(m_viewer.AssetPath(entity.prefab)) : entity.id;
                if (entity.IsNested())
                    ImGui::TextColored(kPrefabTextColour, "%s", name.c_str());
                else
                    ImGui::TextUnformatted(name.c_str());
                ImGui::Unindent(float(depth + 1) * 12.f * m_scale);
            }
        }
        ImGui::Spacing();
        ImGui::TextDisabled("Open it in prefab edit mode to change it.");
    }
}

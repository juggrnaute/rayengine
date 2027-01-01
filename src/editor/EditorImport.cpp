// RayEngine - the Import Assistant in the editor (docs/plans/asset-import.md): the popup when files
// are dropped in from Windows, the Assistant's window (Source, Materials, Prefabs, Tidy), its File
// menu items, and the Explorer's notice for art copied in from outside the editor. The guesses and
// the making are ImportGuess and ImportMake (no GPU, tested); this is their window.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "editor/Menus.h"
#include "SystemWords.h"
#include "Viewer.h"
#include "assets/ShaderHeader.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "editor/FolderDialog.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"

#include <donut/core/log.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <sstream>
#include <chrono>
#include <cstdio>
#include <set>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        using widgets::AccentButton;

        // The sure / guess / none tag beside a guess.
        void ConfidenceTag(ImportConfidence confidence, const std::string& why)
        {
            const ImVec4 colour = confidence == ImportConfidence::Sure ? ImVec4(0.55f, 0.75f, 0.95f, 1.f)
                : confidence == ImportConfidence::Guess ? ImVec4(0.96f, 0.86f, 0.60f, 1.f) : ImVec4(0.65f, 0.65f, 0.65f, 1.f);
            ImGui::TextColored(colour, "%s", ImportConfidenceName(confidence));
            if (!why.empty())
                ImGui::SetItemTooltip("%s", why.c_str());
        }

        std::string FileName(const std::string& path)
        {
            const size_t slash = path.find_last_of('/');
            return slash == std::string::npos ? path : path.substr(slash + 1);
        }

        std::string Megabytes(uint64_t bytes)
        {
            char text[32];
            std::snprintf(text, sizeof(text), bytes >= 10ull * 1024 * 1024 ? "%.0f MB" : "%.1f MB", double(bytes) / (1024.0 * 1024.0));
            return text;
        }

        // What a drop holds, counted through its folders: "14 meshes, 52 textures, 23 other files".
        // The .cpp files among what was dropped: in Assets they are built and run.
        size_t CountCode(const std::vector<std::filesystem::path>& files)
        {
            size_t n = 0;
            std::error_code ec;
            for (const std::filesystem::path& f : files)
            {
                n += IsCodeSource(ToUtf8(f)) ? 1 : 0;
                if (std::filesystem::is_directory(f, ec))
                    for (const auto& item : std::filesystem::recursive_directory_iterator(f, ec))
                        n += item.is_regular_file(ec) && IsCodeSource(ToUtf8(item.path())) ? 1 : 0;
            }
            return n;
        }

        std::string DropSummary(const std::vector<std::filesystem::path>& files)
        {
            size_t meshes = 0, textures = 0, sounds = 0, others = 0;
            auto count = [&](const std::filesystem::path& file) {
                switch (ImportFileKindOf(ToUtf8(file.filename())))
                {
                case ImportFileKind::Mesh: ++meshes; break;
                case ImportFileKind::Texture: ++textures; break;
                case ImportFileKind::Sound: ++sounds; break;
                default:
                    if (file.extension() != ".meta")
                        ++others;
                    break;
                }
            };
            std::error_code ec;
            for (const std::filesystem::path& f : files)
            {
                if (std::filesystem::is_directory(f, ec))
                {
                    for (const auto& item : std::filesystem::recursive_directory_iterator(f, ec))
                        if (item.is_regular_file(ec))
                            count(item.path());
                }
                else
                    count(f);
            }
            std::string text;
            auto add = [&](size_t n, const char* one, const char* many) {
                if (n == 0)
                    return;
                if (!text.empty())
                    text += ", ";
                text += std::to_string(n) + " " + (n == 1 ? one : many);
            };
            add(meshes, "mesh", "meshes");
            add(textures, "texture", "textures");
            add(sounds, "sound", "sounds");
            add(others, "other file", "other files");
            return text.empty() ? "nothing" : text;
        }
    }

    bool Editor::HoldsCode(const std::vector<std::filesystem::path>& files) { return CountCode(files) > 0; }

    std::vector<std::string> Editor::CopyDroppedFiles(const std::vector<std::filesystem::path>& files, const std::string& folder)
    {
        std::vector<std::string> copies;
        for (const std::filesystem::path& file : files)
        {
            std::string copy, error;
            if (CopyIntoAssets(m_viewer.AssetsFolder(), file, folder, copy, error))
            {
                log::info("Copied %s into Assets/%s", ToUtf8(file).c_str(), copy.c_str());
                m_touchedAssets.push_back(copy);
                copies.push_back(copy);
            }
            else
                log::error("Couldn't copy %s into the project: %s", ToUtf8(file).c_str(), error.c_str());
        }
        if (!copies.empty())
        {
            m_explorerSelection = copies;   // selected once the file watcher lists them
            m_explorerSelected = copies.back();
            m_explorerAnchor = copies.back();
        }
        return copies;
    }

    namespace
    {
        // A short text field for a name prefix ("M_", "Prop_"), on its own line.
        void PrefixField(const char* label, std::string& prefix, const char* tooltip)
        {
            char text[32];
            std::snprintf(text, sizeof(text), "%s", prefix.c_str());
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120.f * ImGui::GetFontSize() / 13.f);
            if (ImGui::InputText((std::string("##") + label).c_str(), text, sizeof(text)))
                prefix = text;
            ImGui::SetItemTooltip("%s", tooltip);
        }
    }

    namespace
    {
        // Copies dropped files into Packages (on a worker): one folder is the pack; loose files go into
        // a new folder named after them. The pack's folder ("" when nothing could be copied).
        std::string CopyPack(const std::filesystem::path& assets, const std::vector<std::filesystem::path>& files, const std::string& name,
            std::vector<std::string>& problems)
        {
            std::error_code ec;
            std::filesystem::create_directories(assets / "Packages", ec);
            std::string pack;
            if (files.size() == 1 && std::filesystem::is_directory(files[0], ec))
            {
                std::string error;
                if (!CopyIntoAssets(assets, files[0], "Packages", pack, error))
                    problems.push_back("Couldn't copy " + ToUtf8(files[0]) + " into the project: " + error);
                return pack;
            }
            const std::string base = name.empty() ? "Imported" : name;
            pack = "Packages/" + base;
            for (int n = 2; std::filesystem::exists(assets / FromUtf8(pack), ec); ++n)
                pack = "Packages/" + base + " " + std::to_string(n);
            std::filesystem::create_directories(assets / FromUtf8(pack), ec);
            for (const std::filesystem::path& file : files)
            {
                std::string copy, error;
                if (!CopyIntoAssets(assets, file, pack, copy, error))
                    problems.push_back("Couldn't copy " + ToUtf8(file) + " into the project: " + error);
            }
            return pack;
        }
    }

    void Editor::ImportDroppedFiles(const std::vector<std::filesystem::path>& files, const std::string& name)
    {
        // The copy runs on a worker with the Assistant's window open, showing it; the asset watch held
        // meanwhile (a pack's files met half copied, or its sidecars before they're set aside).
        m_viewer.HoldAssetWatch(true);
        StartImport("", name, [files, name](const std::filesystem::path& assets, std::vector<std::string>& problems) {
            return CopyPack(assets, files, name, problems);
        });
    }

    void Editor::OpenImportAssistant(const std::string& folder)
    {
        StartImport(folder, FileName(folder), nullptr);
    }

    void Editor::StartImport(const std::string& folder, const std::string& name, ImportCopy copy)
    {
        m_import = std::make_unique<ImportSession>();
        ImportSession& s = *m_import;
        s.folder = folder;
        s.copying = bool(copy);
        s.copiedIn = bool(copy);
        // Its name from its folder ("Packages/Ruins Kit" is Ruins Kit); the source its files already share
        // (imported before), prefilled.
        s.source.assetName = name;
        if (!folder.empty() && !copy)
            if (const FolderSources there = ReadFolderSources(m_viewer.AssetsFolder(), FromUtf8(folder)); there.shared)
            {
                s.source = *there.shared;
                s.inherited = true;
            }
        const std::filesystem::path assets = m_viewer.AssetsFolder();
        s.progress->stage = copy ? 0 : 1;
        s.scanning = std::async(std::launch::async, [assets, folder, name, copy, progress = s.progress] {
            std::pair<std::string, PackScan> out{ folder, {} };
            std::vector<std::string> problems;
            if (copy)
            {
                out.first = copy(assets, problems);
                if (!out.first.empty())
                {
                    ImportState state;
                    state.copiedIn = true;
                    state.source.assetName = name;
                    std::string error;
                    WriteImportState(assets, out.first, state, error);
                }
            }
            progress->stage = 1;
            if (!out.first.empty())
                out.second = ScanPack(assets, out.first, progress.get());
            out.second.problems.insert(out.second.problems.begin(), problems.begin(), problems.end());
            return out;
        });
        log::info("Import Assistant: %s %s", copy ? "copying in" : "reading Assets/", copy ? name.c_str() : folder.c_str());
    }

    void Editor::DrawImportMenuItems()
    {
        const bool project = !m_viewer.ProjectFolder().empty();
        if (menu::Item("Import Assets...", nullptr, false, project && !m_import && HasFolderDialog()))
        {
            if (const std::optional<std::filesystem::path> chosen = PickFolder("Import Assets: choose the pack's folder", {}))
                ImportDroppedFiles({ *chosen }, ToUtf8(chosen->filename()));
        }
        if (!menu::InTopBar() && !HasFolderDialog() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Needs the desktop's folder picker: install zenity (or kdialog), then start the editor again. "
                              "Files dropped on the Explorer work without it.");
        menu::Tip("Copies a folder into the project's Packages and opens the Import Assistant on it: where it came "
                              "from, its materials, prefabs and colliders, checked by you before anything is made.");
        bool ask = !m_prefs.importJustCopy;
        if (menu::Item("Ask When Files Are Dropped", nullptr, &ask))
            m_prefs.importJustCopy = !ask;
        menu::Tip("Files dragged in from outside the editor open a small Import prompt (Just Copy, or the Import Assistant). "
                              "Off: they're copied in as they are, without asking.");
    }

    void Editor::DrawImportPrompt()
    {
        static const char* kTitle = "Import";
        static std::vector<std::filesystem::path> files;
        static std::string folder, summary, name;
        static AssetSource neighbours;
        static bool hasSource = false;
        static size_t code = 0;
        if (m_importPromptOpen)
        {
            m_importPromptOpen = false;
            files = std::exchange(m_importDropped, {});
            folder = m_importDropFolder;
            summary = DropSummary(files);
            code = CountCode(files);
            name = files.empty() ? std::string() : ToUtf8(files[0].stem());
            // Into a folder whose files share one source: offered for them, never given without asking
            // (2026-11-20: a folder can mix sources, and a license wrongly handed on is worse than none).
            hasSource = false;
            if (!folder.empty())
                if (const FolderSources there = ReadFolderSources(m_viewer.AssetsFolder(), FromUtf8(folder), false); there.shared)
                {
                    neighbours = *there.shared;
                    hasSource = true;
                }
            if (!files.empty())
                ImGui::OpenPopup(kTitle);
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        const float width = 190.f * m_scale;
        if (code)
        {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.f * m_scale);
            ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.35f, 1.f), "It has code (%zu .cpp %s), which is built with the project and runs on your "
                               "computer as any program does. Copy it in only if you trust where it's from.", code, code == 1 ? "file" : "files");
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
        }
        // The copies' files (a dropped folder's, every file in it), for their source.
        auto copiedFiles = [&](const std::vector<std::string>& copies) {
            std::vector<std::filesystem::path> out;
            for (const std::string& copy : copies)
                for (const std::filesystem::path& file : AssetFilesUnder(m_viewer.AssetsFolder() / FromUtf8(copy), false))
                    out.push_back(file);
            return out;
        };
        if (hasSource)
        {
            ImGui::Text("Add %s to %s", files.size() == 1 ? ToUtf8(files[0].filename()).c_str() : summary.c_str(),
                folder.empty() ? "Assets" : folder.c_str());
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.f * m_scale);
            ImGui::TextDisabled("The files already in this folder share a source: %s%s%s. Is it theirs too?",
                neighbours.assetName.empty() ? neighbours.author.c_str() : neighbours.assetName.c_str(),
                neighbours.license.empty() ? "" : ", ", neighbours.license.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
            const float third = 130.f * m_scale;
            if (widgets::AccentButton("Use It", ImVec2(third, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
            {
                const std::vector<std::filesystem::path> copied = copiedFiles(CopyDroppedFiles(files, folder));
                std::vector<std::string> problems;
                const size_t written = WriteFilesSource(copied, neighbours, problems);
                log::info("Recorded the folder's source for %zu %s.", written, written == 1 ? "file" : "files");
                for (const std::string& problem : problems)
                    log::error("Couldn't record the source of %s", problem.c_str());
                m_missingSourcesAt = -10.0;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemTooltip("Copy them in with that source, in each file's sidecar.");
            ImGui::SameLine();
            if (ImGui::Button("Edit First", ImVec2(third, 0.f)))
            {
                OpenEditSourceFiles(folder, copiedFiles(CopyDroppedFiles(files, folder)), neighbours);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemTooltip("Copy them in, then change the source before it's saved (another license, another author).");
            ImGui::SameLine();
            if (ImGui::Button("Not Now", ImVec2(third, 0.f)))
            {
                CopyDroppedFiles(files, folder);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemTooltip("Copy them in with no source: the Explorer marks them, and Record Source... in the Inspector "
                                  "adds one later.");
            if (ImGui::TextLink("Open the Import Assistant instead"))
            {
                ImportDroppedFiles(files, name);
                ImGui::CloseCurrentPopup();
            }
        }
        else
        {
            ImGui::Text("%s: %s", name.c_str(), summary.c_str());
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.f * m_scale);
            ImGui::TextDisabled("The Import Assistant records where it came from and suggests materials, prefabs and colliders for "
                                "you to check. Or copy the files in as they are.");
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
            bool always = m_prefs.importJustCopy;
            if (ImGui::Checkbox("Always just copy", &always))
                m_prefs.importJustCopy = always;
            ImGui::SetItemTooltip("Don't ask again: files dropped in are copied as they are. File > Ask When Files Are Dropped "
                                  "brings this back.");
            ImGui::Spacing();
            if (ImGui::Button("Just Copy", ImVec2(width, 0.f)))
            {
                CopyDroppedFiles(files, folder);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (AccentButton("Open Import Assistant", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
            {
                ImportDroppedFiles(files, name);
                ImGui::CloseCurrentPopup();
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();   // (nothing copied)
        ImGui::EndPopup();
    }

    void Editor::DrawImportNotice()
    {
        // Art copied in from outside the editor, under no folder with a source: one notice, for the
        // folder most of it went into. No popup (it would come out of nowhere).
        std::vector<std::string> added = m_viewer.TakeAddedArt();
        for (const std::string& path : added)
        {
            if (m_import && path.rfind(m_import->folder + "/", 0) == 0)
                continue;
            AssetSource source;
            if (FindAssetSource(m_viewer.AssetsFolder(), FromUtf8(path), source))
                continue;
            m_importNotice.push_back(path);
        }
        if (m_importNotice.empty())
            return;
        // The folder: the top folder under Assets most of them share (Packages/<pack> under Packages).
        std::map<std::string, size_t> count;
        for (const std::string& path : m_importNotice)
        {
            const size_t first = path.find('/');
            std::string top = first == std::string::npos ? std::string() : path.substr(0, first);
            if (top == "Packages")
            {
                const size_t second = path.find('/', first + 1);
                top = second == std::string::npos ? top : path.substr(0, second);
            }
            ++count[top];
        }
        const auto most = std::max_element(count.begin(), count.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
        m_importNoticeFolder = most->first;
        ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "%zu new file%s in %s, no source recorded", m_importNotice.size(),
            m_importNotice.size() == 1 ? "" : "s", m_importNoticeFolder.empty() ? "Assets" : m_importNoticeFolder.c_str());
        ImGui::SetItemTooltip("Copied in from outside the editor. They work as they are; the Import Assistant records where they "
                              "came from (and makes materials and prefabs, if you like).");
        if (ImGui::SmallButton("Import Assistant...") && !m_import)
        {
            OpenImportAssistant(m_importNoticeFolder);
            m_importNotice.clear();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Dismiss"))
            m_importNotice.clear();
        ImGui::Separator();
    }

    void Editor::DrawImportAssistant()
    {
        if (!m_import)
            return;
        ImportSession& s = *m_import;
        auto ready = [](auto& future) { return future.valid() && future.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
        // The workers, once done.
        if (ready(s.making))
        {
            EndImport(s.making.get(), true);
            return;
        }
        if (ready(s.cancelling))
        {
            m_viewer.HoldAssetWatch(false);
            for (const std::string& problem : s.cancelling.get())
                log::warning("Import Assistant: %s", problem.c_str());
            RemoveImportState(m_viewer.AssetsFolder(), s.folder);
            if (s.copiedIn)
                log::info("Import Assistant: cancelled. Assets/%s went to the " RAY_BIN ".", s.folder.c_str());
            else
                log::info("Import Assistant: cancelled. The drafts went to the " RAY_BIN "; Assets/%s stays as it was.", s.folder.c_str());
            m_import.reset();
            return;
        }
        if (ready(s.drafting))
            OpenImportShowroom(s.drafting.get());
        if (s.preloading)
        {
            const auto [done, all] = m_viewer.PreloadProgress();
            if (done >= all)
                OpenImportPreviewScene();
        }
        if (!s.scanned && ready(s.scanning))
        {
            auto [folder, scan] = s.scanning.get();
            s.scan = std::move(scan);
            s.scanned = true;
            if (s.copying)
            {
                m_viewer.HoldAssetWatch(false);   // the copy registered now, in one go
                s.copying = false;
                if (folder.empty())
                {
                    for (const std::string& problem : s.scan.problems)
                        log::error("Import Assistant: %s", problem.c_str());
                    m_import.reset();
                    return;
                }
                s.folder = folder;
                m_touchedAssets.push_back(folder);
                if (s.source.assetName.empty())
                    s.source.assetName = FileName(folder);
                if (const FolderSources there = ReadFolderSources(m_viewer.AssetsFolder(), FromUtf8(folder)); there.shared)
                {
                    s.source = *there.shared;
                    s.inherited = true;
                }
            }
            if (s.scan.unpacked)
                log::info("Import Assistant: unpacked %zu texture%s from inside the mesh files of Assets/%s.", s.scan.unpacked,
                    s.scan.unpacked == 1 ? "" : "s", s.folder.c_str());
            for (const std::string& problem : s.scan.problems)
                log::warning("Import Assistant: %s", problem.c_str());
            if (s.resume)
            {
                // The drafts and the preview aren't the pack's own files.
                std::set<std::string> ours = { s.resume->showroom };
                const AssetDatabase* database = m_viewer.Assets();
                for (const Draft& d : s.resume->drafts)
                {
                    ours.insert(d.path);
                    if (const AssetRecord* record = database ? database->Find(d.guid) : nullptr)
                        ours.insert(record->path);
                }
                std::erase_if(s.scan.files, [&](const std::string& f) { return ours.count(f) > 0; });
            }
            s.guesses = GuessImport(s.scan.textures, ImportMeshes(), s.scan.pack);
            s.materials = s.guesses.materials;
            SetImportPrefabs(s.guesses.prefabs);
            if (s.resume)
                ResumeImportDrafts();
        }
        if (s.redrafting.valid() && s.redrafting.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            FinishImportRedraft();
        // A Split or Join asked for last frame, before anything holding the drafts is drawn (2026-11-21:
        // Join crashed: the details panel's selected draft was freed under it).
        if (s.pendingSplit)
        {
            const auto [file, as] = *std::exchange(s.pendingSplit, std::nullopt);
            SplitImportMesh(file, as);
        }
        if (s.drafted)
        {
            FollowShowroomSelection();
        }
        SaveImportState();
        // (Drawn at the Hierarchy's bottom, from the start: DrawImportFooter. 2026-11-22: "import
        // assistance shows up at first, cannot be closed, forces you to populate the license information before
        // proceeding, including AI disclosure ... it can also occupy the same space under hierarchy".)
    }

    bool Editor::DrawImportProgress()
    {
        ImportSession& s = *m_import;
        const bool working = !s.scanned || s.drafting.valid() || s.redrafting.valid() || s.making.valid() || s.cancelling.valid() || s.preloading;
        if (!working)
            return false;
        // What the worker is on, with a bar (moving back and forth while there's no count yet).
        const size_t done = s.progress->done, total = s.progress->total;
        bool counted = total > 0;
        if (s.making.valid())
            ImGui::Text("Finishing: %zu of %zu steps (textures' sizes, Tidy, sorting the folder)...", done, total);
        else if (s.cancelling.valid())
        {
            ImGui::TextUnformatted("Cancelling: the drafts to the " RAY_BIN "...");
            counted = false;
        }
        else if (s.redrafting.valid())
        {
            ImGui::TextUnformatted("Making that file's prefabs again...");
            counted = false;
        }
        else if (s.drafting.valid() && s.resumed)
        {
            ImGui::TextUnformatted("Taking up the drafts again: the preview scene...");
            counted = false;
        }
        else if (s.drafting.valid())
            ImGui::Text("Making the drafts: %zu of %zu materials and prefabs...", done, total);
        else if (s.preloading)
        {
            const auto [read, all] = m_viewer.PreloadProgress();
            ImGui::TextWrapped("Loading the drafts' textures and meshes: %zu of %zu (the preview opens when they're in)...", read, all);
            ImGui::ProgressBar(all ? float(read) / float(all) : 0.f, ImVec2(-FLT_MIN, 0.f), "");
            return true;
        }
        else if (s.progress->stage == 0)
        {
            ImGui::TextUnformatted("Copying the files into Assets/Packages...");
            counted = false;
        }
        else
            ImGui::Text("Reading the pack: %zu of %zu pictures and meshes looked at...", done, total);
        ImGui::ProgressBar(counted ? float(done) / float(total) : -1.f * float(ImGui::GetTime()), ImVec2(-FLT_MIN, 0.f), "");
        return true;
    }

    void Editor::DrawImportLockedNotice()
    {
        static const char* kTitle = "An Import Is Open";
        static const char* kDraftTitle = "An Import's Draft Stays";
        if (std::exchange(m_draftDeleteNotice, false))
            ImGui::OpenPopup(kDraftTitle);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::BeginPopupModal(kDraftTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        {
            widgets::ModalBackdrop();
            ImGui::TextUnformatted("The import's drafts can't be deleted from the preview (nor Prefabs and Materials, which hold them).");
            ImGui::TextDisabled("To leave one out, select it and untick Keep at Finish under Selected, at the bottom of the Hierarchy.");
            ImGui::Spacing();
            if (ImGui::Button("OK", ImVec2(110.f * m_scale, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false)
                || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if (std::exchange(m_importLockedNotice, false))
            ImGui::OpenPopup(kTitle);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        ImGui::TextUnformatted("Finish or cancel the import first (at the bottom of the Hierarchy).");
        ImGui::TextDisabled("Its drafts aren't kept until Finish: one placed in another scene would be left missing by Cancel.");
        ImGui::Spacing();
        if (ImGui::Button("Back to the import", ImVec2(180.f * m_scale, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false)
            || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    std::vector<std::string> ImportSourceMissing(const AssetSource& source)
    {
        // What the Source tab must have before anything is made (2026-11-22: "forces you to populate the
        // license information before proceeding, including AI disclosure"); Finish asks the same of a resumed one.
        std::vector<std::string> missing;
        if (source.license.empty())
            missing.push_back("License");
        if (source.generativeAi == GenerativeAi::Unset)
            missing.push_back("Made with generative AI");
        return missing;
    }

    void Editor::DrawImportFooter()
    {
        // The Import Assistant, at the Hierarchy's bottom from the moment an import starts, with no closing it
        // (Cancel import is the way out). First the Source tab and Make drafts; then the tabs Selected, Source,
        // Textures and Tidy, each with a place of its own (2026-11-22: "when the selected part changes, the
        // whole thing readjusts down which makes it hard to read"). The line above them (to check, Next) and the
        // one below (Cancel, Finish far from Join / Split / Parts) stay put.
        ImportSession& s = *m_import;
        const std::vector<std::string> missing = ImportSourceMissing(s.source);
        std::vector<const Draft*> toCheck;
        for (const Draft& d : s.drafts.drafts)
            if (ImportDraftToCheck(d) && !s.reviewed.count(d.guid.ToString()) && !s.leftOut.count(d.guid.ToString()))
                toCheck.push_back(&d);

        // The top line.
        if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
            ImGui::PushFont(bold, 0.f);
        else
            ImGui::PushFont(nullptr, 0.f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(("Import: " + (s.source.assetName.empty() ? s.folder : s.source.assetName)).c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        if (!s.drafted)
        {
            if (s.scanned)
            {
                ImGui::TextDisabled("%zu meshes, %zu textures", s.scan.meshes.size(), s.scan.textures.size());
                if (s.scan.unpacked)
                {
                    ImGui::SameLine(0.f, 0.f);
                    ImGui::TextDisabled(" (%zu unpacked)", s.scan.unpacked);
                    ImGui::SetItemTooltip("Textures that were packed inside the mesh files, now files of their own so the materials "
                                          "can use them.");
                }
            }
        }
        else if (toCheck.empty())
            ImGui::TextDisabled("nothing to check");
        else
        {
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "%zu to check", toCheck.size());
            ImGui::SetItemTooltip("Drafts with a guess that isn't sure or a slot left empty: select one to see under Selected "
                                  "what was guessed; Looks right takes it off the count.");
        }
        if (s.footerFolded)
            return;
        if (DrawImportProgress())
            return;
        if (s.drafted && m_viewer.OpenScenePath() != s.showroom && !m_viewer.SceneOpening())
        {
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "The preview scene isn't open.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Open it"))
                RequestOpenScene(s.showroom);
        }

        const float bottom = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2.f
            + (missing.empty() ? 0.f : ImGui::GetTextLineHeightWithSpacing());
        if (!s.drafted)
        {
            // First: where it came from, and what to call things.
            if (ImGui::BeginChild("source", ImVec2(0.f, -bottom)))
            {
                DrawImportSourcePage();
                ImGui::Spacing();
                ImGui::Separator();
                PrefixField("Material name prefix", s.materialPrefix, "Put before every material's name (not twice when a name already "
                                                                       "starts with it). Empty: none.");
                PrefixField("Prefab name prefix", s.prefabPrefix, "Put before every prefab's name (\"Prop_\", say). None by default.");
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextDisabled("%zu materials and %zu prefabs will be made as drafts.", s.materials.size(), s.prefabs.size());
                ImGui::PopTextWrapPos();
            }
            ImGui::EndChild();
        }
        else if (ImGui::BeginTabBar("pages"))
        {
            auto tab = [&](const char* label, ImportSession::Tab which, auto&& draw) {
                const bool force = s.tabChosen && s.tab == which;
                if (ImGui::BeginTabItem(label, nullptr, force ? ImGuiTabItemFlags_SetSelected : 0))
                {
                    if (!s.tabChosen)
                        s.tab = which;
                    if (ImGui::BeginChild("page", ImVec2(0.f, -bottom)))
                    {
                        ImGui::PushTextWrapPos(0.f);
                        draw();
                        ImGui::PopTextWrapPos();
                    }
                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }
            };
            tab("Selected", ImportSession::Tab::Selected, [&] {
                const Draft* selected = nullptr;
                for (const Draft& d : s.drafts.drafts)
                    if (d.guid.ToString() == s.selected)
                        selected = &d;
                if (selected)
                {
                    ImGui::TextUnformatted(ImportDraftName(*selected).c_str());
                    DrawImportDraftDetails(*selected);
                }
                else
                    ImGui::TextDisabled("Select a material's sphere or a prefab (in the Hierarchy or the Scene) to see what was "
                                        "guessed for it and why.");
            });
            tab(missing.empty() ? "Source" : "Source (to answer)", ImportSession::Tab::Source, [&] { DrawImportSourcePage(); });
            tab("Textures", ImportSession::Tab::Textures, [&] { DrawImportTexturesPage(); });
            tab("Tidy", ImportSession::Tab::Tidy, [&] { DrawImportTidyPage(); });
            s.tabChosen = false;
            ImGui::EndTabBar();
        }

        // The bottom line.
        ImGui::Separator();
        if (!missing.empty())
        {
            std::string list;
            for (const std::string& m : missing)
                list += (list.empty() ? "" : " and ") + m;
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.45f, 0.4f, 1.f));
            ImGui::TextUnformatted(((s.drafted ? "Before Finish: " : "First: ") + list + " under Source.").c_str());
            ImGui::PopStyleColor();
        }
        bool cancel = false, go = false;
        if (ImGui::Button("Cancel import"))
            cancel = true;
        ImGui::SetItemTooltip("%s", !s.drafted ? (s.copiedIn ? "Nothing is made, and the files it copied in go to the " RAY_BIN "."
                                                             : "Nothing is made; the folder stays as it is.")
                                   : s.copiedIn ? "Everything it copied in goes to the " RAY_BIN ", the drafts with it. Your scene opens again."
                                                : "The drafts go to the " RAY_BIN " and the meshes' settings are put back; the folder stays as it "
                                                  "was. Your scene opens again.");
        const char* label = s.drafted ? "Finish" : "Make drafts and preview";
        const float width = std::max(140.f * m_scale, ImGui::CalcTextSize(label).x + 40.f * m_scale);
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 24.f * m_scale, ImGui::GetContentRegionMax().x - width));
        if (AccentButton(label, ImVec2(width, 0.f), missing.empty() && s.scanned))
            go = true;
        if (!missing.empty())
            ImGui::SetItemTooltip("Not yet: answer the License and Made with generative AI under Source. There's no default, so "
                                  "nothing is marked by accident.");
        else if (!s.drafted)
            ImGui::SetItemTooltip("Writes the materials and prefabs as drafts and shows them in a temporary scene, every prefab laid "
                                  "out. Nothing is permanent until Finish; Cancel removes the drafts.");
        else
            ImGui::SetItemTooltip("Keeps the drafts (all but those left out), then Tidy's " RAY_BIN ", sorting the folder and the "
                                  "source. Your scene opens again.");
        if (cancel)
            CancelImportNow();
        else if (go)
        {
            if (s.drafted)
                FinishImportNow();
            else
                MakeImportDrafts();
        }
    }

    void Editor::DrawImportSourcePage()
    {
        ImportSession& s = *m_import;
        AssetSource& src = s.source;
        // (Wrapped: the panel can be narrow, docked beside the Hierarchy.)
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted("Where this came from, kept beside it so it's never lost.");
        if (s.inherited)
            ImGui::TextDisabled("Filled in from the source its files already share.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        DrawSourceFields(src, true);
        ImGui::PushTextWrapPos(0.f);
        // License files found in the pack (kept, never tidied).
        for (const std::string& file : s.scan.files)
            if (ImportFileKindOf(file) == ImportFileKind::License)
                ImGui::TextDisabled("Found in the pack: %s (kept)", FileName(file).c_str());
        ImGui::PopTextWrapPos();
    }

    void Editor::DrawSourceFields(AssetSource& src, bool packFolder)
    {
        // The Source page's fields (the Import Assistant's, and Edit Source in an asset's License section).
        if (ImGui::Checkbox("Made by me", &src.madeByMe) && src.madeByMe)
            MakeOwnWork(src);
        ImGui::SetItemTooltip("Sets Author to \"Own work\" (you can change it) and the license to Own work; no link or attribution.");
        // As wide as the panel allows (docked beside the Hierarchy, it can be narrow), the label beside it.
        const float field = std::max(140.f * m_scale, std::min(420.f * m_scale, ImGui::GetContentRegionAvail().x * 0.62f));
        auto text = [&](const char* label, std::string& value, const char* tip) {
            char buffer[512];
            std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
            ImGui::SetNextItemWidth(field);
            if (ImGui::InputText(label, buffer, sizeof(buffer)))
                value = buffer;
            if (tip)
                ImGui::SetItemTooltip("%s", tip);
        };
        text("Asset name", src.assetName, "What the pack is called: its folder is named after it and the author.");
        text("Author", src.author, "Who made it: a store seller, a friend, or Own work.");
        if (packFolder)
        {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("Goes to Assets/%s, its own files sorted into Meshes, Textures, Sounds and Other.", PackFolderFor(src).c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(src.madeByMe);
        text("Source link", src.link, "Where it came from, so its license can be found again.");
        ImGui::SetNextItemWidth(field);
        if (ImGui::BeginCombo("License", src.license.empty() ? "(choose)" : src.license.c_str()))
        {
            for (const char* kind : kLicenseKinds)
                if (ImGui::Selectable(kind, src.license == kind))
                    src.license = kind;
            ImGui::EndCombo();
        }
        if (src.license.empty())
        {
            // (As the generative AI question's: needed before anything is made. 2026-11-22.)
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "Choose one (Not sure is fine): needed to go on.");
            ImGui::PopTextWrapPos();
        }
        ImGui::Checkbox("Requires attribution", &src.attribution);
        if (src.attribution)
        {
            char buffer[2048];
            std::snprintf(buffer, sizeof(buffer), "%s", src.attributionText.c_str());
            if (ImGui::InputTextMultiline("Attribution text", buffer, sizeof(buffer), ImVec2(field, 70.f * m_scale)))
                src.attributionText = buffer;
        }
        ImGui::EndDisabled();
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextUnformatted("Made with generative AI");
        int ai = int(src.generativeAi);
        ImGui::RadioButton("No", &ai, int(GenerativeAi::No));
        ImGui::SameLine();
        ImGui::RadioButton("Yes", &ai, int(GenerativeAi::Yes));
        ImGui::SameLine();
        ImGui::RadioButton("Unknown", &ai, int(GenerativeAi::Unknown));
        src.generativeAi = GenerativeAi(ai);
        if (src.generativeAi == GenerativeAi::Yes)
        {
            ImGui::SameLine();
            char buffer[256];
            std::snprintf(buffer, sizeof(buffer), "%s", src.generativeAiTool.c_str());
            ImGui::SetNextItemWidth(std::min(220.f * m_scale, ImGui::GetContentRegionAvail().x));
            if (ImGui::InputTextWithHint("##tool", "Which tool", buffer, sizeof(buffer)))
                src.generativeAiTool = buffer;
        }
        ImGui::PushTextWrapPos(0.f);
        if (src.generativeAi == GenerativeAi::Unset)
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "Choose one: no default, so nothing is marked No by accident.");
        ImGui::PopTextWrapPos();
    }

    bool Editor::ImportDraftToCheck(const Draft& draft) const
    {
        // A guess somewhere in it, or a slot left empty: worth a look.
        const ImportSession& s = *m_import;
        if (draft.kind == DraftKind::Material)
        {
            const auto found = s.materialGuessOf.find(draft.name);
            if (found == s.materialGuessOf.end())
                return false;
            const MaterialGuess& m = s.materials[found->second];
            if (m.shaderConfidence != ImportConfidence::Sure)
                return true;
            return std::any_of(m.slots.begin(), m.slots.end(), [](const SlotGuess& g) { return g.confidence != ImportConfidence::Sure; });
        }
        const auto found = s.prefabGuessOf.find(draft.name);
        if (found == s.prefabGuessOf.end())
            return false;
        const PrefabGuess& p = s.prefabs[found->second].guess;
        auto unsure = [](const PrefabGuess& g) {
            return std::any_of(g.materials.begin(), g.materials.end(),
                [](const SlotMaterialGuess& m) { return m.confidence != ImportConfidence::Sure || m.material.empty(); });
        };
        return unsure(p) || std::any_of(p.parts.begin(), p.parts.end(), unsure);
    }

    std::string Editor::ImportDraftName(const Draft& draft) const
    {
        // As it's called now (renamed in the Explorer, it follows).
        const AssetDatabase* assets = m_viewer.Assets();
        const AssetRecord* record = assets ? assets->Find(draft.guid) : nullptr;
        return record ? std::filesystem::path(FromUtf8(record->path)).stem().string() : draft.name;
    }

    void Editor::DrawImportDraftDetails(const Draft& selected)
    {
        // What was guessed for the selected draft and why, Keep, Looks right, and (a prefab) Join / Split / Parts and
        // Pivot: the import's decisions, not the asset's (the Inspector edits the asset itself).
        ImportSession& s = *m_import;
        const bool materials = selected.kind == DraftKind::Material;
        auto line = [](const std::string& what, ImportConfidence confidence, const std::string& why) {
            ImGui::Bullet();
            ImGui::TextWrapped("%s", what.c_str());
            ImGui::Indent();
            ConfidenceTag(confidence, why);
            if (!why.empty())
            {
                ImGui::SameLine();
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextDisabled("%s", why.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::Unindent();
        };
        if (materials)
        {
            const MaterialGuess& m = s.materials[s.materialGuessOf.at(selected.name)];
            if (const SurfaceShader* shader = m_viewer.EngineShaders().Find(m.shader))
                line("Shader: " + shader->header.name, m.shaderConfidence, m.shaderWhy);
            for (const SlotGuess& g : m.slots)
                line(g.property + ": " + FileName(g.texture) + (g.channel ? std::string(" (") + "RGBA"[g.channel] + ")" : "")
                        + (g.invert ? ", inverted" : ""), g.confidence, g.why);
            if (m.slots.empty())
                ImGui::BulletText("No textures found for it");
        }
        else
        {
            const size_t index = s.prefabGuessOf.at(selected.name);
            ImportSession::Prefab& p = s.prefabs[index];
            for (const SlotMaterialGuess& g : p.guess.materials)
            {
                std::string material = "(none)";
                for (const Draft& d : s.drafts.drafts)
                    if (d.kind == DraftKind::Material && s.materialGuessOf.count(d.name) && s.materials[s.materialGuessOf.at(d.name)].key == g.material)
                        material = ImportDraftName(d);
                line((g.slot.empty() ? std::string("(slot)") : g.slot) + ": " + material, g.material.empty() ? ImportConfidence::None : g.confidence, g.why);
            }
            line(std::string("Collider: ") + ColliderGuessName(p.guess.collider), p.guess.colliderConfidence, p.guess.colliderWhy);
            uint32_t triangles = 0;
            for (const MeshFacts& m : s.scan.meshes)
                if (m.path == p.guess.mesh)
                    triangles = m.triangles;
            ImGui::BulletText("%u triangles, %s graphics memory%s", triangles, Megabytes(p.guess.memory).c_str(),
                p.guess.heavy ? ": heavy, worth simplifying" : "");
            // (Not for Parts: each part stays where the file placed it.)
            if (p.guess.parts.empty())
            {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("Pivot");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(160.f * m_scale);
                int pivot = p.pivotBottomCentre ? 1 : 0;
                static const char* kPivots[] = { "As authored", "Bottom centre" };
                if (ImGui::Combo("##pivot", &pivot, kPivots, 2) && (pivot == 1) != p.pivotBottomCentre)
                    SetImportPivot(index, pivot == 1);
                ImGui::SetItemTooltip("Where the mesh's origin is. Bottom centre: the middle of its bottom, so it stands on what it's "
                                      "placed on. A mesh import setting: the file is untouched. A Box collider is fitted again.");
            }
            // Split objects by hand (2026-11-21: "it needs a manual switch"): a file of several
            // objects, as one prefab or one per object.
            const size_t objectAt = p.guess.mesh.rfind(kObjectSeparator);
            const std::string file = objectAt == std::string::npos ? p.guess.mesh : p.guess.mesh.substr(0, objectAt);
            size_t objects = 0;
            for (const MeshFacts& m : s.scan.meshes)
                if (m.path == file)
                    objects = m.objects.size();
            if (objects > 1)
            {
                // As it is now: one prefab for the file (Join), one of its objects' (Split), or the file's with parts.
                using FileAs = ImportSession::FileAs;
                const FileAs now = objectAt != std::string::npos ? FileAs::Split : p.guess.parts.empty() ? FileAs::Join : FileAs::Parts;
                ImGui::BeginDisabled(s.redrafting.valid());
                ImGui::TextDisabled("Its file holds %zu objects:", objects);
                bool first = true;
                auto choice = [&](FileAs as, const std::string& label, const char* tooltip) {
                    if (as == now)
                        return;
                    if (!first)
                        ImGui::SameLine();
                    first = false;
                    if (ImGui::Button(label.c_str()))
                        s.pendingSplit = { file, as };   // (next frame: this panel holds the drafts it changes)
                    ImGui::SetItemTooltip("%s", tooltip);
                };
                choice(FileAs::Join, "Join into one prefab",
                    "One prefab for the whole file, its objects one mesh (one Materials row per material). The drafts of it now go "
                    "to the " RAY_BIN "; the materials stay as they are.");
                choice(FileAs::Split, "Split into " + std::to_string(objects) + " prefabs",
                    "A prefab for each object (a sheet of separate props). The drafts of it now go to the " RAY_BIN "; the "
                    "materials stay as they are.");
                choice(FileAs::Parts, "Parts: one prefab, a part each",
                    "One prefab for the whole file with each object a part of it, where the file placed it: each with its own mesh, "
                    "Materials and Collider (a desk whose knobs are metal and top wood, a door that opens). Never chosen for you.");
                if (now == FileAs::Parts)
                    for (const PrefabGuess& part : p.guess.parts)
                        for (const SlotMaterialGuess& g : part.materials)
                        {
                            std::string material = "(none)";
                            for (const Draft& d : s.drafts.drafts)
                                if (d.kind == DraftKind::Material && s.materialGuessOf.count(d.name)
                                    && s.materials[s.materialGuessOf.at(d.name)].key == g.material)
                                    material = ImportDraftName(d);
                            const size_t at = part.mesh.rfind(kObjectSeparator);
                            line((at == std::string::npos ? part.name : part.mesh.substr(at + 1)) + ", " + (g.slot.empty() ? std::string("(slot)") : g.slot)
                                    + ": " + material,
                                g.material.empty() ? ImportConfidence::None : g.confidence, g.why);
                        }
                ImGui::EndDisabled();
            }
        }
        const std::string key = selected.guid.ToString();
        if (ImportDraftToCheck(selected))
        {
            const bool done = s.reviewed.count(key) > 0;
            if (ImGui::Button(done ? "Marked as looking right" : "Looks right") && !done)
                s.reviewed.insert(key);
            ImGui::SetItemTooltip("Takes it off the list to check (it stays as it is).");
        }
        bool keep = !s.leftOut.count(key);
        if (ImGui::Checkbox("Keep at Finish", &keep))
        {
            if (keep)
                s.leftOut.erase(key);
            else
                s.leftOut.insert(key);
        }
        ImGui::SetItemTooltip("Unticked: it goes to the " RAY_BIN " at Finish%s.",
            materials ? " (a prefab using it is left with that slot empty)" : "");
        if (s.edited.count(key))
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.55f, 0.85f, 0.55f, 1.f), "edited");
            ImGui::SetItemTooltip("Changed by you: in its file already (what you see in the preview is the asset).");
        }
    }

    bool Editor::IsImportDraftLine(const std::string& id) const
    {
        // A draft's instance in the import's preview (a prefab, or a material's sphere), or a part of one.
        if (!m_import || !m_import->drafted || !m_scene || InPrefabMode() || m_viewer.OpenScenePath() != m_import->showroom)
            return false;
        const std::string instance = id.substr(0, id.find('/'));
        for (const auto* map : { &m_import->room.instanceOfPrefab, &m_import->room.instanceOfMaterial })
            for (const auto& [guid, line] : *map)
                if (line == instance)
                    return true;
        return false;
    }

    void Editor::FollowShowroomSelection()
    {
        // What's selected in the preview, if it's a draft's (its instance, a part of it, or a material's sphere): the
        // Assistant's Selected shows that draft; anything else, none.
        ImportSession& s = *m_import;
        if (!m_scene || InPrefabMode() || m_viewer.OpenScenePath() != s.showroom)
            return;
        const auto& selection = m_scene->Selection();
        const std::string now = selection.size() == 1 ? *selection.begin() : std::string();
        if (now == s.lastSceneSelection)
            return;
        s.lastSceneSelection = now;
        const std::string instance = now.substr(0, now.find('/'));   // (a part: its instance's)
        s.selected.clear();
        for (const auto* map : { &s.room.instanceOfPrefab, &s.room.instanceOfMaterial })
            for (const auto& [guid, id] : *map)
                if (id == instance)
                    s.selected = guid;
        if (!s.selected.empty())
        {
            // A draft selected: its tab shown (2026-11-22: "if you select something, it makes sense for the
            // selected tab to activate").
            s.tab = ImportSession::Tab::Selected;
            s.tabChosen = true;
        }
    }

    namespace
    {
        // A prefab's mesh as the showroom draws it: its Pivot applied.
        donut::math::box3 DrawnBounds(const donut::math::box3& bounds, bool bottomCentre)
        {
            if (!bottomCentre || bounds.isempty())
                return bounds;
            const donut::math::float3 size = bounds.diagonal();
            return donut::math::box3(donut::math::float3(-size.x * 0.5f, 0.f, -size.z * 0.5f), donut::math::float3(size.x * 0.5f, size.y, size.z * 0.5f));
        }

        // The showroom for the drafts: their prefabs (left-out ones too: still there until Finish), and a
        // sphere for every material (picking a material frames its own sphere, not a prefab that happens to
        // use it: 2026-11-20).
        Showroom ShowroomFor(const ImportPlan& plan, const std::vector<Draft>& drafts, const Guid& floor)
        {
            std::vector<ShowroomPrefab> prefabs;
            for (const PrefabPlan& p : plan.prefabs)
            {
                for (const Draft& d : drafts)
                    if (d.kind == DraftKind::Prefab && d.name == p.name)
                {
                    // A file split into several: its prefabs under an Empty named after it.
                    const size_t at = p.mesh.rfind(kObjectSeparator);
                    const std::string group = at == std::string::npos ? std::string() : FileName(p.mesh.substr(0, at));
                    prefabs.push_back({ d.guid, d.path, DrawnBounds(p.bounds, p.pivotBottomCentre), group });
                }
            }
            std::vector<ShowroomSphere> spheres;
            for (const Draft& d : drafts)
                if (d.kind == DraftKind::Material)
                    spheres.push_back({ d.guid, ToUtf8(FromUtf8(d.path).stem()) });
            return BuildShowroom(prefabs, spheres, floor);
        }

        bool WriteShowroom(const std::filesystem::path& assets, const std::string& path, const Showroom& room, bool newFile)
        {
            std::string error;
            if (newFile && !WriteMetaGuid(MetaPathFor(assets / FromUtf8(path)), Guid::Generate(), error))
                return false;
            return WriteTextFile(assets / FromUtf8(path), FormatSceneFile(room.scene));
        }
    }

    void Editor::PlanImportDrafts()
    {
        ImportSession& s = *m_import;
        ImportPlan plan;
        plan.pack = s.folder;
        plan.source = s.source;
        std::map<std::string, std::string> nameOfKey;
        for (size_t i = 0; i < s.materials.size(); ++i)
        {
            const MaterialGuess& m = s.materials[i];
            MaterialPlan material;
            material.name = WithPrefix(s.materialPrefix, m.name);
            material.shader = m.shader;
            material.emission = m.emission;
            material.values = m.values;
            material.cutout = m.cutout;
            material.alphaClip = m.alphaClip;
            material.slots = m.slots;
            plan.materials.push_back(material);
            nameOfKey[m.key] = material.name;
            s.materialGuessOf[material.name] = i;
        }
        for (size_t i = 0; i < s.prefabs.size(); ++i)
        {
            const ImportSession::Prefab& p = s.prefabs[i];
            PrefabPlan prefab;
            prefab.name = WithPrefix(s.prefabPrefix, p.guess.name);
            prefab.mesh = p.guess.mesh;
            for (const SlotMaterialGuess& slot : p.guess.materials)
            {
                const auto made = nameOfKey.find(slot.material);
                prefab.slots.push_back({ slot.slot, made == nameOfKey.end() ? std::string() : made->second });
            }
            // Parts: each object a part, with its own slots and Collider, where the file placed it.
            for (const PrefabGuess& g : p.guess.parts)
            {
                PrefabPlan part;
                const size_t objectAt = g.mesh.rfind(kObjectSeparator);
                part.name = objectAt == std::string::npos ? g.name : g.mesh.substr(objectAt + 1);
                part.mesh = g.mesh;
                for (const SlotMaterialGuess& slot : g.materials)
                {
                    const auto made = nameOfKey.find(slot.material);
                    part.slots.push_back({ slot.slot, made == nameOfKey.end() ? std::string() : made->second });
                }
                part.collider = g.collider;
                for (const MeshFacts& m : s.scan.objects)
                    if (m.path == g.mesh)
                    {
                        part.bounds = m.bounds;
                        part.position = m.origin;
                    }
                prefab.parts.push_back(part);
            }
            prefab.collider = p.guess.collider;
            prefab.pivotBottomCentre = p.pivotBottomCentre;
            prefab.bounds = p.bounds;
            plan.prefabs.push_back(prefab);
            s.prefabGuessOf[prefab.name] = i;
        }
        s.plan = plan;
    }

    void Editor::MakeImportDrafts()
    {
        // The plan from the guesses, every material and prefab drafted (their names with the prefixes),
        // then on a worker: the drafts and the showroom scene, the asset watch held meanwhile.
        ImportSession& s = *m_import;
        const std::filesystem::path assets = m_viewer.AssetsFolder();
        PlanImportDrafts();
        const ImportPlan plan = s.plan;
        MakeImportTidy(s);
        m_viewer.HoldAssetWatch(true);
        s.progress->done = 0;
        s.progress->total = 0;
        const Guid floor = StandardMaterial();
        s.drafting = std::async(std::launch::async, [assets, plan, floor, progress = s.progress] {
            ImportSession::DraftsDone done;
            done.result = MakeDrafts(assets, plan, progress.get());
            done.room = ShowroomFor(plan, done.result.drafts, floor);
            // "(Temporary)": it goes at Finish (2026-11-22: "to make clear it will be destroyed after the import is done").
            std::string path = plan.pack + "/Import Preview (Temporary).scene";
            std::error_code ec;
            for (int n = 2; std::filesystem::exists(assets / FromUtf8(path), ec); ++n)
                path = plan.pack + "/Import Preview " + std::to_string(n) + " (Temporary).scene";
            if (WriteShowroom(assets, path, done.room, true))
                done.scenePath = path;
            return done;
        });
    }

    void Editor::OpenImportShowroom(ImportSession::DraftsDone done)
    {
        ImportSession& s = *m_import;
        m_viewer.HoldAssetWatch(false);   // the drafts registered now, in one go
        // (Files split into objects: their objects listed now, as the drafts' prefabs name them.)
        SyncImportObjects();
        s.drafts = std::move(done.result);
        s.room = std::move(done.room);
        s.showroom = done.scenePath;
        s.drafted = true;
        for (const std::string& problem : s.drafts.problems)
            log::warning("Import Assistant: %s", problem.c_str());
        log::info("Import Assistant: %zu drafts %s in Assets/%s; shown in %s until Finish or Cancel.", s.drafts.made.size(),
            s.resumed ? "taken up again" : "made", s.folder.c_str(), s.showroom.c_str());
        m_touchedAssets.push_back(s.folder);
        if (s.showroom.empty())
        {
            log::warning("Import Assistant: couldn't write the preview scene; the drafts are in Assets/%s.", s.folder.c_str());
            return;
        }
        // Its textures read in the background first (with the panel's bar), so the preview opens without
        // the editor stopping to read them all in one frame (2026-11-20: "the editor gets the spinning
        // wheel unresponsive while stuff loads in").
        std::vector<std::pair<std::string, TextureUse>> textures;
        std::set<std::string> seen;
        for (const MaterialPlan& m : s.plan.materials)
        {
            const SurfaceShader* shader = m_viewer.EngineShaders().Find(m.shader);
            for (const SlotGuess& slot : m.slots)
            {
                TextureUse use = TextureUse::Data;
                if (shader)
                    for (const ShaderProperty& p : shader->header.properties)
                        if (p.name == slot.property && p.type == ShaderPropertyType::Texture)
                            use = p.srgb ? TextureUse::Color : p.fallback == TextureFallback::FlatNormal ? TextureUse::Normal : TextureUse::Data;
                if (seen.insert(slot.texture + "|" + std::to_string(int(use))).second)
                    textures.push_back({ slot.texture, use });
            }
        }
        m_viewer.PreloadTextures(textures);
        // And their meshes, imported into the mesh cache on workers (else parsed one by one as it opens).
        std::vector<Guid> meshes;
        if (const AssetDatabase* assets = m_viewer.Assets())
            for (const PrefabPlan& p : s.plan.prefabs)
                if (const AssetRecord* mesh = assets->FindByPath(p.mesh))
                    meshes.push_back(mesh->guid);
        m_viewer.PreloadMeshes(meshes);
        s.preloading = true;
    }

    void Editor::NoteDraftEdited(const Guid& prefab)
    {
        if (!m_import)
            return;
        for (const Draft& d : m_import->drafts.drafts)
            if (d.kind == DraftKind::Prefab && d.guid == prefab)
            {
                m_import->edited.insert(d.guid.ToString());
                m_import->reviewed.insert(d.guid.ToString());
            }
    }

    void Editor::RememberShowroomInstances()
    {
        // Every draft's instance as it is now, its own edits left out: what an edit's undo puts back.
        ImportSession& s = *m_import;
        SceneDocument& document = m_scene->Document();
        s.clean.clear();
        for (const auto& [prefab, id] : s.room.instanceOfPrefab)
            if (const flecs::entity line = document.FindInstance(id))
                s.clean[id] = CleanInstanceOf(document, line);
    }

    void Editor::BakeShowroomEdits(bool force)
    {
        // One copy (2026-11-22: "it really needs to be foolproof"): in the preview a draft's instance is its
        // prefab. Whatever changed it since the last look (the Inspector, a material dropped on it or on a field, a
        // dropdown, something placed inside it) is written into the prefab file, and the instance is left with no
        // changes of its own, all as one undo step that puts both back. As prefab mode does with its one prefab
        // (BakePrefabEdits): after each gesture ends, at once before an undo, Finish, a remake or leaving.
        if (!m_import || !m_import->drafted || !m_scene || InPrefabMode() || m_playing)
            return;
        ImportSession& s = *m_import;
        if (s.showroom.empty() || m_viewer.OpenScenePath() != s.showroom || m_viewer.SceneOpening())
            return;
        SceneDocument& document = m_scene->Document();
        if (!s.bakeGeneration || *s.bakeGeneration != m_sceneGeneration)
        {
            // (Opened again: a new history; the instances as written, unless a reload kept edits: baked below.)
            s.bakeGeneration = m_sceneGeneration;
            s.bakeMark = 0;
            RememberShowroomInstances();
        }
        if (!force && (ImGui::IsAnyItemActive() || m_gizmoDragging || m_drag != Drag::None || !m_previewId.empty()))
            return;   // mid-gesture: when it ends
        if (m_history.UndoCount() < s.bakeMark)
            s.bakeMark = m_history.UndoCount();   // (undone past it)
        if (!m_history.ChangesSince(s.bakeMark))
        {
            s.bakeMark = m_history.UndoCount();
            return;
        }
        std::vector<std::unique_ptr<Command>> steps;
        std::vector<std::string> names;
        for (const auto& [draft, id] : s.room.instanceOfPrefab)
        {
            const flecs::entity line = document.FindInstance(id);
            if (!line || (document.GetEdits(line).Empty() && document.Descendants(line).empty()))
                continue;
            const Guid prefab = line.get<InstanceInfo>().prefab;
            const std::string path = m_viewer.AssetPath(prefab);
            PrefabFileData before;
            std::string error;
            const auto found = s.clean.find(id);
            std::unique_ptr<Command> step = path.empty() || !m_viewer.ReadPrefabFile(path, before) ? nullptr
                : DraftEditStep(document, line, path, std::move(before), found != s.clean.end() ? found->second : CleanInstanceOf(document, line),
                      [this](const Guid& guid, const PrefabFileData& data) { return WritePrefabAsset(guid, data); }, error);
            const std::string name = SceneDocument::NameOf(line);
            if (!step)
            {
                log::warning("Import Assistant: couldn't write %s's change into %s (%s).", name.c_str(), path.c_str(),
                    error.empty() ? "the prefab can't be read" : error.c_str());
                continue;
            }
            if (!step->Do(*m_scene))
            {
                log::warning("Import Assistant: couldn't write %s (is it read-only?); that change stays in the preview only.", path.c_str());
                continue;
            }
            s.edited.insert(draft);
            s.reviewed.insert(draft);   // (looked at and changed: not on the list to check any more)
            names.push_back(name);
            steps.push_back(std::move(step));
        }
        if (!steps.empty())
            m_history.ReplaceSince(s.bakeMark, std::make_unique<CommandGroup>(
                names.size() == 1 ? "Edit " + names[0] : "Edit " + std::to_string(names.size()) + " prefabs", std::move(steps)));
        s.bakeMark = m_history.UndoCount();
        RememberShowroomInstances();
    }

    std::vector<MeshFacts> Editor::ImportMeshes() const
    {
        // The scan's meshes, each file of several objects split or not: as guessed, or as chosen on the
        // Prefabs page. A split file's objects follow it (its own prefab none).
        const ImportSession& s = *m_import;
        std::vector<MeshFacts> meshes;
        for (const MeshFacts& m : s.scan.meshes)
        {
            if (m.path.find(kObjectSeparator) != std::string::npos)
                continue;   // (objects: from `objects`, below)
            MeshFacts file = m;
            // One prefab for the file unless Split or Parts is picked: never guessed (2026-11-22: "I'd prefer if
            // the importer always defaults to one behavior (the single combined mesh prefab)"). (Parts: its objects'
            // guesses, made one prefab in SetImportPrefabs.)
            file.split = s.splitChosen.count(m.path) || s.partsChosen.count(m.path);
            meshes.push_back(file);
            if (file.split)
                for (const MeshFacts& o : s.scan.objects)
                    if (o.path.rfind(m.path + kObjectSeparator, 0) == 0)
                        meshes.push_back(o);
        }
        return meshes;
    }

    void Editor::SetImportPrefabs(const std::vector<PrefabGuess>& found)
    {
        ImportSession& s = *m_import;
        // Files chosen as Parts: their objects' guesses made one prefab's parts, where the first of them was.
        std::vector<PrefabGuess> guesses;
        for (const PrefabGuess& p : found)
        {
            const size_t objectAt = p.mesh.rfind(kObjectSeparator);
            const std::string file = objectAt == std::string::npos ? std::string() : p.mesh.substr(0, objectAt);
            if (file.empty() || !s.partsChosen.count(file))
            {
                guesses.push_back(p);
                continue;
            }
            auto whole = std::find_if(guesses.begin(), guesses.end(), [&](const PrefabGuess& g) { return g.mesh == file; });
            if (whole == guesses.end())
            {
                PrefabGuess prefab;
                prefab.mesh = file;
                prefab.name = ToUtf8(FromUtf8(file).stem());
                for (const char* prefix : { "SM_", "sm_", "S_", "Mesh_", "mesh_" })
                    if (prefab.name.rfind(prefix, 0) == 0)
                    {
                        prefab.name = prefab.name.substr(std::string(prefix).size());
                        break;
                    }
                prefab.collider = ColliderGuess::None;   // (each part has its own)
                prefab.colliderConfidence = ImportConfidence::Sure;
                prefab.colliderWhy = "each part has its own";
                guesses.push_back(prefab);
                whole = guesses.end() - 1;
            }
            whole->parts.push_back(p);
            whole->memory += p.memory;
            whole->heavy = whole->heavy || p.heavy;
        }
        std::vector<ImportSession::Prefab> before = std::move(s.prefabs);
        s.prefabs.clear();
        for (const PrefabGuess& p : guesses)
        {
            ImportSession::Prefab prefab;
            prefab.guess = p;
            for (const MeshFacts& m : s.scan.meshes)
                if (m.path == p.mesh)
                    prefab.bounds = m.bounds;
            for (const MeshFacts& m : s.scan.objects)
                if (m.path == p.mesh)
                    prefab.bounds = m.bounds;
            // (Kept from before: its Pivot, by its mesh.)
            for (const ImportSession::Prefab& old : before)
                if (old.guess.mesh == p.mesh)
                    prefab.pivotBottomCentre = old.pivotBottomCentre;
            s.prefabs.push_back(prefab);
        }
    }

    void Editor::SplitImportMesh(const std::string& file, ImportSession::FileAs as)
    {
        // The Prefabs page's Split / Join / Parts: that file's prefab drafts made again (the others, and every
        // material, as they are), the preview written again (it reloads).
        ImportSession& s = *m_import;
        BakeShowroomEdits(true);   // (the other drafts' edits kept: the preview is written again)
        if (s.redrafting.valid() || !s.drafted)
            return;
        using FileAs = ImportSession::FileAs;
        s.splitChosen.erase(file);
        s.joinChosen.erase(file);
        s.partsChosen.erase(file);
        (as == FileAs::Split ? s.splitChosen : as == FileAs::Join ? s.joinChosen : s.partsChosen).insert(file);
        auto ofFile = [&](const std::string& mesh) { return mesh == file || mesh.rfind(file + kObjectSeparator, 0) == 0; };

        // The file's prefab drafts, to the Recycle Bin.
        std::set<std::string> oldNames;
        for (const PrefabPlan& p : s.plan.prefabs)
            if (ofFile(p.mesh))
                oldNames.insert(p.name);
        const AssetDatabase* assets = m_viewer.Assets();
        std::vector<std::filesystem::path> goes;
        std::vector<Draft> kept;
        // The materials set on them carried into the new ones (2026-11-22: "it really needs to be foolproof").
        CarriedMaterials carried;
        m_viewer.HoldAssetWatch(true);   // (from here: nothing half way seen by the asset list)
        for (const Draft& d : s.drafts.drafts)
        {
            if (d.kind == DraftKind::Prefab && oldNames.count(d.name))
            {
                const AssetRecord* record = assets ? assets->Find(d.guid) : nullptr;
                goes.push_back(m_viewer.AssetsFolder() / FromUtf8(record ? record->path : d.path));
                if (s.edited.erase(d.guid.ToString()))
                    ReadCarriedMaterials(goes.back(), carried);
                std::erase(s.drafts.made, d.path);
                s.reviewed.erase(d.guid.ToString());
                s.leftOut.erase(d.guid.ToString());
            }
            else
                kept.push_back(d);
        }
        s.drafts.drafts = std::move(kept);
        std::string error;
        if (!goes.empty() && !RecycleFiles(goes, error))
            log::warning("Import Assistant: the old drafts couldn't go to the " RAY_BIN " (%s).", error.c_str());

        // Guessed again with the choice, the file's prefabs planned and drafted, using the materials drafted.
        const ImportGuesses guesses = GuessImport(s.scan.textures, ImportMeshes(), s.scan.pack);
        SetImportPrefabs(guesses.prefabs);
        PlanImportDrafts();
        ImportPlan plan;
        plan.pack = s.plan.pack;
        for (const PrefabPlan& p : s.plan.prefabs)
            if (ofFile(p.mesh))
                plan.prefabs.push_back(p);
        for (const Draft& d : s.drafts.drafts)
            if (d.kind == DraftKind::Material)
                plan.knownMaterials[d.name] = d.guid;
        const ImportPlan whole = s.plan;
        const std::filesystem::path root = m_viewer.AssetsFolder();
        const std::vector<Draft> others = s.drafts.drafts;
        const std::string showroom = s.showroom;
        const Guid floor = StandardMaterial();
        s.carrying = !carried.Empty();
        s.redrafting = std::async(std::launch::async, [root, plan, whole, others, showroom, floor, carried] {
            ImportSession::DraftsDone done;
            done.result = MakeDrafts(root, plan);
            for (const Draft& d : done.result.drafts)
                if (d.kind == DraftKind::Prefab)
                    CarryMaterials(root / FromUtf8(d.path), carried);
            std::vector<Draft> all = others;
            all.insert(all.end(), done.result.drafts.begin(), done.result.drafts.end());
            done.room = ShowroomFor(whole, all, floor);
            if (!showroom.empty() && WriteShowroom(root, showroom, done.room, false))
                done.scenePath = showroom;
            return done;
        });
        log::info("Import Assistant: %s %s...", as == FileAs::Split ? "splitting" : as == FileAs::Join ? "joining" : "making parts of",
            file.c_str());
    }

    void Editor::SyncImportObjects()
    {
        // Files split into objects (Split, or Parts: each part an object): their objects listed in the asset list
        // now, as the drafts' prefabs name them.
        std::set<std::string> files;
        for (const PrefabPlan& p : m_import->plan.prefabs)
        {
            if (const size_t at = p.mesh.rfind(kObjectSeparator); at != std::string::npos)
                files.insert(p.mesh.substr(0, at));
            for (const PrefabPlan& part : p.parts)
                if (const size_t at = part.mesh.rfind(kObjectSeparator); at != std::string::npos)
                    files.insert(part.mesh.substr(0, at));
        }
        for (const std::string& file : files)
            m_viewer.SyncMeshObjects(file);
    }

    void Editor::FinishImportRedraft()
    {
        ImportSession& s = *m_import;
        ImportSession::DraftsDone done = s.redrafting.get();
        m_viewer.HoldAssetWatch(false);
        SyncImportObjects();
        for (const std::string& problem : done.result.problems)
            log::warning("Import Assistant: %s", problem.c_str());
        if (std::exchange(s.carrying, false))
            for (const Draft& d : done.result.drafts)
                if (d.kind == DraftKind::Prefab)
                    s.edited.insert(d.guid.ToString());   // (it has the materials set on the one it replaces)
        s.drafts.made.insert(s.drafts.made.end(), done.result.made.begin(), done.result.made.end());
        s.drafts.drafts.insert(s.drafts.drafts.end(), done.result.drafts.begin(), done.result.drafts.end());
        for (const auto& [sidecar, text] : done.result.sidecarsBefore)
            s.drafts.sidecarsBefore.try_emplace(sidecar, text);   // (the first, from before any draft, is what Cancel restores)
        s.room = done.room;
        m_touchedAssets.insert(m_touchedAssets.end(), done.result.made.begin(), done.result.made.end());
        ReopenShowroom();   // (written again: opened again)
        log::info("Import Assistant: %zu prefab drafts made again.", done.result.drafts.size());
    }

    void Editor::OpenImportPreviewScene()
    {
        ImportSession& s = *m_import;
        s.preloading = false;
        // (Resumed with the preview already open: the scene before it, as written down.)
        if (m_viewer.OpenScenePath() != s.showroom || s.previousScene.empty())
            s.previousScene = m_viewer.OpenScenePath();
        RequestOpenScene(s.showroom);
    }

    void Editor::SetImportPivot(size_t prefab, bool bottomCentre)
    {
        // The mesh's Pivot in its sidecar, the draft's Box collider fitted to it again, and the showroom
        // written again so it still stands in its place (the scene reloads).
        ImportSession& s = *m_import;
        ImportSession::Prefab& p = s.prefabs[prefab];
        p.pivotBottomCentre = bottomCentre;
        const std::string name = WithPrefix(s.prefabPrefix, p.guess.name);
        for (PrefabPlan& plan : s.plan.prefabs)
            if (plan.name == name)
                plan.pivotBottomCentre = bottomCentre;
        const AssetDatabase* assets = m_viewer.Assets();
        if (const AssetRecord* mesh = assets ? assets->FindByPath(p.guess.mesh) : nullptr)
        {
            MeshImportSettings settings;
            std::string error;
            ReadMetaMeshImport(MetaPathFor(AssetFile(m_viewer.AssetsFolder(), *mesh)), settings, error);   // (Split objects kept)
            settings.pivotBottomCentre = bottomCentre;
            m_viewer.WriteMeshImport(mesh->guid, settings);
        }
        const std::filesystem::path root = m_viewer.AssetsFolder();
        for (const Draft& d : s.drafts.drafts)
        {
            if (d.kind != DraftKind::Prefab || d.name != name || p.bounds.isempty())
                continue;
            const AssetRecord* record = assets ? assets->Find(d.guid) : nullptr;
            const std::filesystem::path file = root / FromUtf8(record ? record->path : d.path);
            std::string text, error;
            PrefabFileData data;
            if (!ReadTextFile(file, text) || !ParsePrefabFile(text, data, error) || data.entities.empty())
                continue;
            for (ComponentData& c : data.entities.front().components)
                if (c.Type() == "Collider" && c.fields["shape"].asString() == "Box")
                {
                    const donut::math::float3 size = p.bounds.diagonal();
                    const donut::math::float3 centre = bottomCentre ? donut::math::float3(0.f, size.y * 0.5f, 0.f) : p.bounds.center();
                    Json::Value offset(Json::arrayValue);
                    offset.append(centre.x), offset.append(centre.y), offset.append(centre.z);
                    c.fields["offset"] = offset;
                }
            WriteTextFile(file, FormatPrefabFile(data));
        }
        if (s.showroom.empty())
            return;
        // The same instances where they were, moved so they stand on the floor again.
        Showroom room = ShowroomFor(s.plan, s.drafts.drafts, StandardMaterial());
        s.room = room;
        WriteShowroom(root, s.showroom, room, false);
        ReopenShowroom();
    }

    void Editor::ReopenShowroom()
    {
        // The preview written again, opened again at once. Its own edits are the drafts' already (taken in first), so
        // there is nothing in it to keep: not RequestOpenScene, which asks to save a changed scene first, and not the
        // file watcher, which doesn't reload a changed scene over its edits. Either left the old preview up, its
        // instance of a draft made again pointing at the prefab gone (2026-11-22: "desk disappeared when
        // [Parts]"; "the prefab exists in the explorer, but it wasnt placed in the scene").
        ImportSession& s = *m_import;
        if (s.showroom.empty() || m_viewer.OpenScenePath() != s.showroom)
            return;
        BakeShowroomEdits(true);
        if (InPrefabMode())
            LeavePrefab(m_prefabTrail.size());
        m_viewer.OpenScene(s.showroom);
    }

    void Editor::LeaveShowroom()
    {
        // Back to the scene that was open (the showroom's own changes dropped: it's about to go).
        ImportSession& s = *m_import;
        if (InPrefabMode())
            LeavePrefab(m_prefabTrail.size());
        if (m_viewer.OpenScenePath() == s.showroom && !s.previousScene.empty() && s.previousScene != s.showroom)
            m_viewer.OpenScene(s.previousScene);
    }

    void Editor::CancelImportNow()
    {
        ImportSession& s = *m_import;
        if (InPrefabMode() && PrefabUnsaved())
        {
            log::warning("Save %s (" RAY_CTRL "+S) or leave prefab mode first.", m_prefabStage->Path().c_str());
            return;
        }
        if (!s.drafted && !s.copiedIn)
        {
            log::info("Import Assistant closed: nothing made; Assets/%s stays as it is%s.", s.folder.c_str(),
                s.scan.unpacked ? ", with the textures unpacked from its mesh files" : "");
            RemoveImportState(m_viewer.AssetsFolder(), s.folder);
            m_import.reset();
            return;
        }
        if (s.drafted)
            LeaveShowroom();
        m_viewer.HoldAssetWatch(true);
        std::vector<std::string> made = s.drafts.made;
        const AssetDatabase* assets = m_viewer.Assets();
        for (std::string& path : made)   // (where they are now: renamed in the Explorer, say)
            for (const Draft& d : s.drafts.drafts)
                if (d.path == path)
                    if (const AssetRecord* record = assets ? assets->Find(d.guid) : nullptr)
                        path = record->path;
        if (!s.showroom.empty())
            made.push_back(s.showroom);
        // Copied in by the Assistant (dropped files): the copy goes too, the drafts inside it with it.
        if (s.copiedIn && !s.folder.empty())
            made = { s.folder };
        const std::filesystem::path root = m_viewer.AssetsFolder();
        // (The meshes' sidecars put back only when their folder stays.)
        const std::map<std::string, std::string> before = s.copiedIn ? std::map<std::string, std::string>() : s.drafts.sidecarsBefore;
        s.cancelling = std::async(std::launch::async, [root, made, before] {
            return CancelImport(root, made, before, [](const std::vector<std::filesystem::path>& files) {
                std::string error;
                return RecycleFiles(files, error);
            });
        });
    }

    void Editor::MakeImportTidy(ImportSession& s)
    {
        // Made once, from the guesses (when the drafts are: Finish uses it whether or not the page was
        // opened). Textures picked in the Inspector since are kept at Finish whatever is ticked.
        if (s.tidyMade)
            return;
        std::vector<std::string> used;
        for (const MaterialGuess& m : s.materials)
            for (const SlotGuess& slot : m.slots)
                used.push_back(slot.texture);
        s.tidy = TidyItems(s.scan.files, s.guesses.unused, used, s.scan.pack.sidecars);
        s.tidyMade = true;
    }

    void Editor::DrawImportTexturesPage()
    {
        // How big each texture needs to be: its pixels per metre on the meshes it covers, against a target
        // (2026-11-19 and 2026-11-20). Applied at Finish: a Max Size, or (ticked) the files smaller.
        ImportSession& s = *m_import;
        if (s.sizedFor != s.texelTarget)
        {
            std::vector<PrefabGuess> prefabs;
            for (const ImportSession::Prefab& p : s.prefabs)
                prefabs.push_back(p.guess);
            s.sizing = PlanTextureSizes(s.scan.textures, s.materials, prefabs, s.scan.meshes, s.texelTarget);
            s.textureSize.clear();
            for (const TextureSizing& t : s.sizing)
                if (t.suggested > 0 && t.suggested < uint32_t(std::max(t.width, t.height)))
                    s.textureSize[t.path] = t.suggested;
            s.sizedFor = s.texelTarget;
        }
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted("How big each texture needs to be: its pixels per metre on the meshes it covers, where it's stretched most.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::Checkbox("Set texel density", &s.setTexelDensity);
        ImGui::SetItemTooltip("Off: every texture left as it is, at its full size. On: each texture's size from the target below, "
                              "applied at Finish.");
        ImGui::BeginDisabled(!s.setTexelDensity);
        ImGui::SetNextItemWidth(120.f * m_scale);
        float target = s.texelTarget;
        if (ImGui::InputFloat("Texel density (px/m)", &target, 128.f, 512.f, "%.0f", ImGuiInputTextFlags_EnterReturnsTrue) ||
            ImGui::IsItemDeactivatedAfterEdit())
            s.texelTarget = std::clamp(target, 16.f, 16384.f);
        ImGui::SetItemTooltip("%s\n\nChanging it suggests every size again (sizes you picked are replaced).", kTexelDensityGuide);

        // What the sizes save: compressed textures take about a byte a pixel, a third more with their mips.
        uint64_t before = 0, after = 0;
        size_t smaller = 0;
        for (const TextureSizing& t : s.sizing)
        {
            const uint64_t full = uint64_t(t.width) * uint64_t(t.height) * 4u / 3u;
            before += full;
            const uint32_t side = uint32_t(std::max(t.width, t.height));
            const auto chosen = s.textureSize.find(t.path);
            if (chosen != s.textureSize.end() && chosen->second < side && side > 0)
            {
                const double f = double(chosen->second) / double(side);
                after += uint64_t(double(full) * f * f);
                ++smaller;
            }
            else
                after += full;
        }
        if (s.setTexelDensity)
            ImGui::TextDisabled("%zu of %zu textures smaller; graphics memory about %.0f MB, from %.0f MB.", smaller, s.sizing.size(),
                double(after) / (1024.0 * 1024.0), double(before) / (1024.0 * 1024.0));
        else
            ImGui::TextDisabled("%zu textures, graphics memory about %.0f MB: all left as they are.", s.sizing.size(),
                double(before) / (1024.0 * 1024.0));

        ImGui::Spacing();
        int how = s.resizeFiles ? 1 : 0;
        ImGui::RadioButton("Limit size (keeps the file)", &how, 0);
        ImGui::SetItemTooltip("Each texture's Max Size (its Import Settings): the game and the graphics card use the smaller size, the "
                              "full-size file stays. Changed back any time in the texture's Inspector.");
        ImGui::RadioButton("Resize the files (permanent)", &how, 1);
        ImGui::SetItemTooltip("At Finish the files themselves are made smaller: the full-size ones go to the " RAY_BIN ". Less disk, "
                              "but the full size is only back by downloading the pack again.");
        s.resizeFiles = how == 1;
        if (s.resizeFiles)
        {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "Permanent: at Finish the full-size files go to the " RAY_BIN ".");
            if (!s.source.link.empty())
            {
                ImGui::TextDisabled("To get them back, the pack's");
                ImGui::SameLine();
                ImGui::TextLinkOpenURL("source page", s.source.link.c_str());
            }
            else
                ImGui::TextDisabled("No source link recorded (Source page): note where the pack came from first.");
            ImGui::PopTextWrapPos();
        }
        ImGui::EndDisabled();
        // TGA and BMP: lossless to PNG, for the project's storage (2026-11-20: "those exr and tga files
        // are brutal on storage"; EXR keeps its precision, so it's left).
        size_t convertible = 0;
        uintmax_t convertibleBytes = 0;
        std::error_code ec;
        for (const std::string& file : s.scan.files)
            if (ConvertsToPng(file))
            {
                ++convertible;
                convertibleBytes += std::filesystem::file_size(m_viewer.AssetsFolder() / FromUtf8(file), ec);
            }
        if (convertible > 0)
        {
            ImGui::Spacing();
            const std::string label = "Convert " + std::to_string(convertible) + " TGA and BMP files to PNG (lossless, "
                + std::to_string(convertibleBytes / (1024 * 1024)) + " MB now)";
            ImGui::Checkbox(label.c_str(), &s.convertToPng);
            ImGui::SetItemTooltip("At Finish: rewritten as PNG, the same pixels, usually a third to a half of the size on disk. Their "
                                  "GUIDs stay, so materials keep them; the originals go to the " RAY_BIN ". A game's size doesn't "
                                  "change (it ships compressed copies). EXR files are left: they hold more than PNG can.");
        }
        ImGui::Spacing();

        if (!ImGui::BeginTable("textures", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                ImVec2(0.f, std::max(ImGui::GetContentRegionAvail().y, ImGui::GetTextLineHeightWithSpacing() * 8.f))))
            return;
        ImGui::TableSetupColumn("Texture", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Size");
        ImGui::TableSetupColumn("px/m");
        ImGui::TableSetupColumn("Use");
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();
        for (const TextureSizing& t : s.sizing)
        {
            ImGui::PushID(t.path.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(FileName(t.path).c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s%s%s", t.path.c_str(), t.mesh.empty() ? "\nOn no prefab's mesh: no density to go by." : "\nMost stretched on ",
                    t.mesh.empty() ? "" : FileName(t.mesh).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%d x %d", t.width, t.height);
            ImGui::TableNextColumn();
            if (t.density > 0.0)
                ImGui::Text("%.0f", t.density);
            else
                ImGui::TextDisabled("-");
            ImGui::TableNextColumn();
            const uint32_t side = uint32_t(std::max(t.width, t.height));
            uint32_t chosen = s.textureSize.count(t.path) ? s.textureSize[t.path] : 0;
            const std::string label = chosen == 0 ? "As it is" : std::to_string(chosen);
            ImGui::SetNextItemWidth(100.f * m_scale);
            ImGui::BeginDisabled(!s.setTexelDensity);
            const bool open = ImGui::BeginCombo("##size", s.setTexelDensity ? label.c_str() : "As it is");
            ImGui::EndDisabled();
            if (open)
            {
                if (ImGui::Selectable("As it is", chosen == 0))
                    s.textureSize.erase(t.path);
                for (uint32_t size = 64; size < side; size *= 2)
                {
                    std::string option = std::to_string(size);
                    if (size == t.suggested)
                        option += " (suggested)";
                    if (ImGui::Selectable(option.c_str(), chosen == size))
                        s.textureSize[t.path] = size;
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    void Editor::DrawResizeFilesPrompt()
    {
        const char* kTitle = m_resizeConvert ? "Convert to PNG###ResizeFiles" : "Resize Files###ResizeFiles";
        // Done on its worker: said, and the files listed again.
        if (m_resizing.valid() && m_resizing.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            m_viewer.HoldAssetWatch(false);
            const std::vector<std::string> problems = m_resizing.get();
            for (const std::string& problem : problems)
                log::warning("Resize Files: %s", problem.c_str());
            log::info("%s: done; the originals are in the " RAY_BIN ".", m_resizeConvert ? "Convert to PNG" : "Resize Files");
            m_touchedAssets.insert(m_touchedAssets.end(), m_resizeTextures.begin(), m_resizeTextures.end());
            m_resizeTextures.clear();
        }
        if (std::exchange(m_resizeOpen, false))
            ImGui::OpenPopup(kTitle);
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        if (m_resizeConvert)
        {
            ImGui::Text("%zu TGA and BMP file%s rewritten as PNG: the same pixels, usually a third to a half of the size.",
                m_resizeTextures.size(), m_resizeTextures.size() == 1 ? "" : "s");
            ImGui::TextDisabled("Their GUIDs stay (materials keep them); the originals go to the " RAY_BIN ".");
        }
        else
        {
            ImGui::Text("%zu texture%s: those bigger than the size below are made smaller.", m_resizeTextures.size(),
                m_resizeTextures.size() == 1 ? "" : "s");
            static const int kSizes[] = { 4096, 2048, 1024, 512, 256 };
            ImGui::SetNextItemWidth(120.f * m_scale);
            if (ImGui::BeginCombo("Longer side at most", std::to_string(m_resizeSize).c_str()))
            {
                for (int size : kSizes)
                    if (ImGui::Selectable(std::to_string(size).c_str(), m_resizeSize == size))
                        m_resizeSize = size;
                ImGui::EndCombo();
            }
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.f * m_scale);
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "Permanent: the full-size files go to the " RAY_BIN ". Their shape, "
                                                                 "format and settings are kept. To keep the files, set Max Size in a "
                                                                 "texture's Inspector instead.");
            ImGui::PopTextWrapPos();
        }
        ImGui::Spacing();
        const float width = 150.f * m_scale;
        const bool busy = m_resizing.valid();
        if (widgets::AccentButton(m_resizeConvert ? "Convert" : "Resize", ImVec2(width, 0.f), !busy))
        {
            const RecycleCallback recycle = [](const std::vector<std::filesystem::path>& paths) {
                std::string error;
                return RecycleFiles(paths, error);
            };
            m_viewer.HoldAssetWatch(true);
            if (m_resizeConvert)
            {
                std::vector<std::filesystem::path> files;
                for (const std::string& texture : m_resizeTextures)
                    files.push_back(m_viewer.AssetsFolder() / FromUtf8(texture));
                m_resizing = std::async(std::launch::async, [files, recycle] { return ConvertTexturesToPng(files, recycle); });
                log::info("Convert to PNG: %zu files...", files.size());
            }
            else
            {
                std::vector<std::pair<std::filesystem::path, uint32_t>> files;
                for (const std::string& texture : m_resizeTextures)
                    files.push_back({ m_viewer.AssetsFolder() / FromUtf8(texture), uint32_t(m_resizeSize) });
                m_resizing = std::async(std::launch::async, [files, recycle] { return ResizeTextureFiles(files, recycle); });
                log::info("Resize Files: %zu textures to at most %d...", files.size(), m_resizeSize);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            m_resizeTextures.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void Editor::DrawImportTidyPage()
    {
        ImportSession& s = *m_import;
        MakeImportTidy(s);
        ImGui::TextWrapped("Files nothing will use. At Finish, ticked ones go to the " RAY_BIN ", so a wrong guess can be undone.");
        for (int g = 0; g < 4; ++g)
        {
            const TidyGroup group = TidyGroup(g);
            std::vector<TidyItem*> items;
            for (TidyItem& item : s.tidy)
                if (item.group == group)
                    items.push_back(&item);
            if (items.empty())
                continue;
            ImGui::PushID(g);
            bool all = std::all_of(items.begin(), items.end(), [](const TidyItem* i) { return i->ticked; });
            if (ImGui::Checkbox("##all", &all))
                for (TidyItem* i : items)
                    i->ticked = all;
            ImGui::SameLine();
            if (ImGui::TreeNodeEx("group", ImGuiTreeNodeFlags_SpanAvailWidth, "%s (%zu)", TidyGroupName(group), items.size()))
            {
                for (TidyItem* item : items)
                {
                    ImGui::PushID(item->path.c_str());
                    ImGui::Checkbox(item->path.c_str(), &item->ticked);
                    ImGui::SetItemTooltip("%s", item->why.c_str());
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        ImGui::TextWrapped("Kept whatever you tick: license files, and every texture a kept material uses at Finish (one you "
                           "picked in the Inspector too).");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Checkbox("Sort the folder", &s.layout);
        ImGui::SetItemTooltip("Every file moved by what it is: Meshes, Textures, Sounds, Other, license files at the top; "
                              "Materials and Prefabs made beside them. Safe: assets are found by GUID, not by path. A pack "
                              "kept as it came can take an author's update straight over it; a sorted one is imported again.");
        if (s.layout)
        {
            std::set<std::string> recycled;
            for (const TidyItem& item : s.tidy)
                if (item.ticked)
                    recycled.insert(item.path);
            std::map<std::string, size_t> into;
            for (const std::string& file : s.scan.files)
                if (!recycled.count(file))
                {
                    const char* folder = LayoutFolderOf(ImportFileKindOf(file));
                    ++into[*folder ? folder : "(top)"];
                }
            std::string after = "Assets/" + PackFolderFor(s.source) + ":";
            for (const auto& [folder, n] : into)
                after += "  " + folder + " " + std::to_string(n);
            size_t materials = 0, prefabs = 0;
            for (const Draft& d : s.drafts.drafts)
                if (!s.leftOut.count(d.guid.ToString()))
                    ++(d.kind == DraftKind::Material ? materials : prefabs);
            after += "  Materials " + std::to_string(materials) + "  Prefabs " + std::to_string(prefabs);
            ImGui::TextDisabled("%s", after.c_str());
        }
    }

    void Editor::FinishImportNow()
    {
        ImportSession& s = *m_import;
        if (InPrefabMode() && PrefabUnsaved())
        {
            log::warning("Save %s (" RAY_CTRL "+S) or leave prefab mode first.", m_prefabStage->Path().c_str());
            return;
        }
        BakeShowroomEdits(true);   // (the last edit, if the preview hadn't taken it in yet)
        LeaveShowroom();
        const std::filesystem::path assets = m_viewer.AssetsFolder();
        const AssetDatabase* database = m_viewer.Assets();
        // Nothing left to take up from here: Finish doesn't stop half way to ask anything.
        RemoveImportState(assets, s.folder);
        // Held until the worker below is done: nothing the folder's listing sees half way is applied.
        m_viewer.HoldAssetWatch(true);

        // What goes at Finish: Tidy's ticked files, but never a texture a kept draft uses now (it may have
        // been picked in the Inspector since); the drafts left out; the showroom.
        std::set<std::string> usedNow;
        for (const Draft& d : s.drafts.drafts)
        {
            if (d.kind != DraftKind::Material || s.leftOut.count(d.guid.ToString()))
                continue;
            const AssetRecord* record = database ? database->Find(d.guid) : nullptr;
            MaterialAsset material;
            std::string error;
            if (!record || !ReadMaterialFile(assets / FromUtf8(record->path), material, error))
                continue;
            for (const auto& [property, value] : material.values)
                if (value.type == ShaderPropertyType::Texture)
                    if (const AssetRecord* texture = database->Find(value.texture))
                        usedNow.insert(texture->path);
        }
        std::vector<std::string> recycle;
        for (const TidyItem& item : s.tidy)
            if (item.ticked && !usedNow.count(item.path))
                recycle.push_back(item.path);
        for (const Draft& d : s.drafts.drafts)
            if (s.leftOut.count(d.guid.ToString()))
                if (const AssetRecord* record = database ? database->Find(d.guid) : nullptr)
                    recycle.push_back(record->path);
        if (!s.showroom.empty())
            recycle.push_back(s.showroom);

        // The pack's folder named after its name and author: moved there first, every path with it.
        std::string pack = PackFolderFor(s.source);
        std::error_code ec;
        if (pack != s.folder)
        {
            std::string base = pack;
            for (int n = 2; std::filesystem::exists(assets / FromUtf8(pack), ec); ++n)
                pack = base + " " + std::to_string(n);
            std::filesystem::create_directories((assets / FromUtf8(pack)).parent_path(), ec);
            std::filesystem::rename(assets / FromUtf8(s.folder), assets / FromUtf8(pack), ec);
            if (ec)
            {
                log::warning("Import Assistant: couldn't move Assets/%s to Assets/%s (%s); finished where it is.", s.folder.c_str(),
                    pack.c_str(), ec.message().c_str());
                pack = s.folder;
            }
        }
        auto rebase = [&](const std::string& path) {
            return path.rfind(s.folder + "/", 0) == 0 ? pack + path.substr(s.folder.size()) : path;
        };
        ImportPlan plan;
        plan.pack = pack;
        plan.source = s.source;
        plan.layout = s.layout;
        // The pack's own files (not the drafts, already in Materials and Prefabs), as they are now.
        std::set<std::string> drafts;
        for (const Draft& d : s.drafts.drafts)
            if (const AssetRecord* record = database ? database->Find(d.guid) : nullptr)
                drafts.insert(rebase(record->path));
        for (const std::string& file : ListPackFiles(assets, pack))
            if (!drafts.count(file) && file != rebase(s.showroom))
                plan.files.push_back(file);
        for (const std::string& path : recycle)
            plan.recycle.push_back(rebase(path));
        if (s.setTexelDensity)
            for (const auto& [texture, size] : s.textureSize)
                if (size > 0 && std::find(recycle.begin(), recycle.end(), texture) == recycle.end())
                    plan.textureSizes.push_back({ rebase(texture), size });
        plan.resizeFiles = s.resizeFiles;
        plan.convertToPng = s.convertToPng;

        s.madeIn = pack;
        s.progress->done = 0;
        s.progress->total = 0;
        s.making = std::async(std::launch::async, [assets, plan, progress = s.progress] {
            return FinishImport(assets, plan, [](const std::vector<std::filesystem::path>& files) {
                std::string error;
                return RecycleFiles(files, error);
            }, progress.get());
        });
    }

    void Editor::EndImport(const ImportResult& result, bool finished)
    {
        ImportSession& s = *m_import;
        m_viewer.HoldAssetWatch(false);
        for (const std::string& problem : result.problems)
            log::warning("Import Assistant: %s", problem.c_str());
        if (finished)
            log::info("Import Assistant: finished Assets/%s: %zu drafts kept, %zu files sorted, %zu to the " RAY_BIN ".", s.madeIn.c_str(),
                s.drafts.drafts.size() - s.leftOut.size(), result.moved.size(), result.recycled.size());
        m_touchedAssets.push_back(s.madeIn);
        m_explorerReveal = s.madeIn;
        m_import.reset();
    }

    ImportState Editor::ImportStateNow() const
    {
        const ImportSession& s = *m_import;
        ImportState state;
        state.source = s.source;
        state.inherited = s.inherited;
        state.copiedIn = s.copiedIn;
        state.materialPrefix = s.materialPrefix;
        state.prefabPrefix = s.prefabPrefix;
        state.layout = s.layout;
        if (!s.drafted)
            return state;
        state.drafts = s.drafts.drafts;
        state.sidecarsBefore = s.drafts.sidecarsBefore;
        state.showroom = s.showroom;
        state.previousScene = s.previousScene;
        state.reviewed = s.reviewed;
        state.leftOut = s.leftOut;
        for (const ImportSession::Prefab& p : s.prefabs)
            if (p.pivotBottomCentre)
                state.pivots[WithPrefix(s.prefabPrefix, p.guess.name)] = true;
        for (const TidyItem& item : s.tidy)
            state.tidy[item.path] = item.ticked;
        state.setTexelDensity = s.setTexelDensity;
        state.texelTarget = s.texelTarget;
        state.resizeFiles = s.resizeFiles;
        state.convertToPng = s.convertToPng;
        state.splitChosen = s.splitChosen;
        state.joinChosen = s.joinChosen;
        state.partsChosen = s.partsChosen;
        state.edited = s.edited;
        if (s.sizedFor >= 0.f)
            state.textureSizes = s.textureSize;
        return state;
    }

    void Editor::SaveImportState()
    {
        // From the copy (or the drafts) until Finish or Cancel; not while those run, nor before a resumed
        // run's drafts are taken up again (it would write over what it's about to read).
        if (!m_import)
            return;
        ImportSession& s = *m_import;
        if (s.folder.empty() || s.resume || s.making.valid() || s.cancelling.valid() || s.drafting.valid() || s.redrafting.valid())
            return;
        if (!s.drafted && !(s.copiedIn && s.scanned))
            return;
        const double now = ImGui::GetTime();
        if (s.stateWritten && now - s.stateCheckedAt < 0.5)
            return;
        s.stateCheckedAt = now;
        ImportState state = ImportStateNow();
        if (s.stateWritten && state == s.saved)
            return;
        std::string error;
        if (WriteImportState(m_viewer.AssetsFolder(), s.folder, state, error))
        {
            s.saved = std::move(state);
            s.stateWritten = true;
        }
        else if (!s.stateWritten)
        {
            log::warning("Import Assistant: %s; if the editor closes now, this import can't be taken up again.", error.c_str());
            s.stateWritten = true;   // (said once)
            s.saved = std::move(state);
        }
    }

    void Editor::DrawLeftImportsNotice()
    {
        // Looked for once a project opens (off the main thread: the whole Assets folder is walked).
        const std::filesystem::path project = m_viewer.ProjectFolder();
        if (project != m_leftImportsFor)
        {
            m_leftImportsFor = project;
            m_leftImports.clear();
            if (!project.empty())
                m_leftImportsFinding = std::async(std::launch::async, [assets = m_viewer.AssetsFolder()] { return FindImportStates(assets); });
        }
        if (m_leftImportsFinding.valid() && m_leftImportsFinding.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            m_leftImports = m_leftImportsFinding.get();
        for (size_t i = 0; i < m_leftImports.size(); ++i)
        {
            const std::string folder = m_leftImports[i];
            if (m_import && m_import->folder == folder)
                continue;
            ImGui::PushID(folder.c_str());
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "Import of %s left unfinished", folder.c_str());
            ImGui::SetItemTooltip("The Import Assistant was still open on this folder when the editor closed. Resume takes it up "
                                  "where it was: its drafts, what you'd checked, left out and ticked.");
            if (ImGui::SmallButton("Resume") && !m_import)
            {
                m_leftImports.erase(m_leftImports.begin() + i);
                ResumeImport(folder);
                ImGui::PopID();
                return;
            }
            if (m_import)
                ImGui::SetItemTooltip("Finish or cancel the import that's open first.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Cancel Import") && !m_import)
            {
                m_leftImports.erase(m_leftImports.begin() + i);
                CancelLeftImport(folder);
                ImGui::PopID();
                return;
            }
            ImGui::SetItemTooltip("Puts things back as they were before the import: its drafts and preview scene go to the Recycle "
                                  "Bin, and so does the whole folder if the Assistant copied it in.");
            ImGui::Separator();
            ImGui::PopID();
        }
    }

    void Editor::ResumeImport(const std::string& folder)
    {
        ImportState state;
        std::string error;
        if (!ReadImportState(m_viewer.AssetsFolder(), folder, state, error))
        {
            log::warning("Import Assistant: %s.", error.c_str());
            return;
        }
        StartImport(folder, FileName(folder), nullptr);
        ImportSession& s = *m_import;
        s.source = state.source;
        s.inherited = state.inherited;
        s.copiedIn = state.copiedIn;
        s.materialPrefix = state.materialPrefix;
        s.prefabPrefix = state.prefabPrefix;
        s.layout = state.layout;
        s.splitChosen = state.splitChosen;
        s.joinChosen = state.joinChosen;
        s.partsChosen = state.partsChosen;
        s.edited = state.edited;
        s.resume = std::move(state);
        log::info("Import Assistant: taking up the import of Assets/%s again.", folder.c_str());
    }

    void Editor::ResumeImportDrafts()
    {
        // The pack read again (the guesses and their reasons), then the drafts as they are: none made again.
        ImportSession& s = *m_import;
        ImportState state = std::move(*s.resume);
        s.resume.reset();
        s.saved = state;
        s.stateWritten = true;
        if (state.drafts.empty())
            return;   // (left before the drafts: the Source page again, as filled in)
        const std::filesystem::path assets = m_viewer.AssetsFolder();
        const AssetDatabase* database = m_viewer.Assets();
        std::error_code ec;
        for (Draft& d : state.drafts)   // (where they are now: renamed in the Explorer, say)
            if (const AssetRecord* record = database ? database->Find(d.guid) : nullptr)
                d.path = record->path;
        std::erase_if(state.drafts, [&](const Draft& d) { return !std::filesystem::exists(assets / FromUtf8(d.path), ec); });
        for (ImportSession::Prefab& p : s.prefabs)
        {
            const auto pivot = state.pivots.find(WithPrefix(s.prefabPrefix, p.guess.name));
            p.pivotBottomCentre = pivot != state.pivots.end() && pivot->second;
        }
        PlanImportDrafts();
        MakeImportTidy(s);
        for (TidyItem& item : s.tidy)
            if (const auto ticked = state.tidy.find(item.path); ticked != state.tidy.end())
                item.ticked = ticked->second;
        s.reviewed = state.reviewed;
        s.leftOut = state.leftOut;
        s.previousScene = state.previousScene;
        s.setTexelDensity = state.setTexelDensity;
        s.texelTarget = state.texelTarget;
        s.resizeFiles = state.resizeFiles;
        s.convertToPng = state.convertToPng;
        if (!state.textureSizes.empty())
        {
            // (The page's sizes as they were: not suggested afresh until the target changes.)
            std::vector<PrefabGuess> prefabs;
            for (const ImportSession::Prefab& p : s.prefabs)
                prefabs.push_back(p.guess);
            s.sizing = PlanTextureSizes(s.scan.textures, s.materials, prefabs, s.scan.meshes, s.texelTarget);
            s.sizedFor = s.texelTarget;
            s.textureSize = state.textureSizes;
        }
        s.resumed = true;

        ImportSession::DraftsDone done;
        done.result.drafts = state.drafts;
        for (const Draft& d : state.drafts)
            done.result.made.push_back(d.path);
        done.result.sidecarsBefore = state.sidecarsBefore;
        std::string path = state.showroom;
        if (path.empty())
            path = s.folder + "/Import Preview (Temporary).scene";
        // The preview written again (the drafts may have changed since), on a worker like the first time.
        m_viewer.HoldAssetWatch(true);
        const ImportPlan plan = s.plan;
        const Guid floor = StandardMaterial();
        s.drafting = std::async(std::launch::async, [assets, plan, floor, path, done = std::move(done)]() mutable {
            done.room = ShowroomFor(plan, done.result.drafts, floor);
            std::error_code ec;
            const bool fresh = !std::filesystem::exists(MetaPathFor(assets / FromUtf8(path)), ec);
            if (WriteShowroom(assets, path, done.room, fresh))
                done.scenePath = path;
            return done;
        });
    }

    void Editor::CancelLeftImport(const std::string& folder)
    {
        // The Assistant's Cancel, with what was written down: no need to read the pack again.
        ImportState state;
        std::string error;
        if (!ReadImportState(m_viewer.AssetsFolder(), folder, state, error))
        {
            log::warning("Import Assistant: %s.", error.c_str());
            return;
        }
        m_import = std::make_unique<ImportSession>();
        ImportSession& s = *m_import;
        s.folder = folder;
        s.scanned = true;
        s.copiedIn = state.copiedIn;
        s.drafted = !state.drafts.empty();
        s.drafts.drafts = state.drafts;
        for (const Draft& d : state.drafts)
            s.drafts.made.push_back(d.path);
        s.drafts.sidecarsBefore = state.sidecarsBefore;
        s.showroom = state.showroom;
        s.previousScene = state.previousScene;
        s.source = state.source;
        s.stateWritten = true;
        s.saved = state;
        s.docked = true;   // (a panel for the moment it takes, not moved into the Hierarchy's place)
        CancelImportNow();
    }
}

// RayEngine - the editor's screenshots and Align with View (the author's list, 2026-11-03; 2026-11-04:
// "Screenshot should also have some feedback ... aside from console, because console could be
// hidden"; Align with View without a question first, Ctrl+Z undoing it).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "SystemWords.h"
#include "Viewer.h"
#include "Screenshots.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "project/AssetFiles.h"
#include <donut/core/log.h>
#include <algorithm>
#include <ctime>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        // How long the notice over the Scene stays, and how long it takes to fade at the end.
        constexpr double kNoticeSeconds = 6.0;
        constexpr double kNoticeFade = 1.0;
    }

    void Editor::TakePhoto()
    {
        if (m_viewer.StartPhoto())
        {
            m_screenshotFile.clear();
            m_screenshotError.clear();
        }
    }

    void Editor::TakeScreenshot()
    {
        m_screenshotIsPhoto = false;
        m_screenshotTime = std::chrono::steady_clock::now();
        m_screenshotFile.clear();
        m_screenshotError.clear();
        const std::filesystem::path folder = ScreenshotFolder();
        if (folder.empty())
        {
            m_screenshotError = "no Pictures folder was found";
            log::warning("Screenshot not saved: %s.", m_screenshotError.c_str());
            return;
        }
        const std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        const std::string project = m_viewer.ProjectFolder().empty() ? std::string("RayEngine") : ToUtf8(m_viewer.ProjectFolder().filename());
        const std::filesystem::path file = ScreenshotFile(folder, project, local);
        std::string error;
        if (!m_viewer.SaveScreenshot(file, error))
        {
            m_screenshotError = error;
            log::warning("Screenshot not saved: %s.", error.c_str());
            return;
        }
        m_screenshotFile = file;
        log::info("Screenshot saved: %s", ToUtf8(file).c_str());
    }

    void Editor::DrawScreenshotNotice(const ImVec2& origin, const ImVec2& size)
    {
        // A photo (View > Take Photo, or the game's ray::Graphics::TakePhoto): settling, then its notice.
        if (std::optional<Viewer::PhotoResult> photo = m_viewer.TakePhotoResult())
        {
            m_screenshotIsPhoto = true;
            m_screenshotTime = std::chrono::steady_clock::now();
            m_screenshotFile = photo->file;
            m_screenshotError = photo->error;
        }
        if (m_viewer.TakingPhoto())
        {
            const float pad = 10.f * m_scale;
            const ImVec2 inner(10.f * m_scale, 8.f * m_scale);
            const ImVec2 box(std::min(260.f * m_scale, size.x - 2.f * pad), ImGui::GetTextLineHeightWithSpacing() + ImGui::GetFrameHeight()
                + 2.f * inner.y);
            ImGui::SetCursorScreenPos(ImVec2(origin.x + pad, origin.y + size.y - pad - box.y));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, inner);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.f * m_scale);
            ImVec4 background = ImGui::GetStyle().Colors[ImGuiCol_PopupBg];
            background.w = 0.85f;
            ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
            if (ImGui::BeginChild("##PhotoNotice", box, ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav))
            {
                ImGui::TextUnformatted("Taking a photo: hold still");
                ImGui::ProgressBar(m_viewer.PhotoProgress(), ImVec2(-1.f, 0.f), "");
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
            return;
        }
        if (m_screenshotFile.empty() && m_screenshotError.empty())
            return;
        const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_screenshotTime).count();
        if (age > kNoticeSeconds)
        {
            m_screenshotFile.clear();
            m_screenshotError.clear();
            return;
        }
        // Over the Scene's bottom-left corner (its button takes clicks the Scene would otherwise get),
        // fading at the end; held while the mouse is over it.
        const bool hovered = ImGui::IsMouseHoveringRect(ImVec2(origin.x, origin.y + size.y * 0.5f), ImVec2(origin.x + size.x, origin.y + size.y));
        float alpha = float(std::clamp((kNoticeSeconds - age) / kNoticeFade, 0.0, 1.0));
        if (hovered && alpha < 1.f)
            m_screenshotTime = std::chrono::steady_clock::now() - std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(kNoticeSeconds - kNoticeFade));
        if (hovered)
            alpha = 1.f;
        // A child of the Scene's own window, not a window of its own: it stays over the picture whether
        // the Scene is docked or maximized (2026-11-04: maximized, the Scene's window covered it).
        const float pad = 10.f * m_scale;
        const ImVec2 inner(10.f * m_scale, 8.f * m_scale);
        const ImGuiStyle& style = ImGui::GetStyle();
        const std::string name = ToUtf8(m_screenshotFile.filename());
        const char* kind = m_screenshotIsPhoto ? "Photo" : "Screenshot";
        const std::string failed = std::string(kind) + " not saved: " + m_screenshotError;
        const std::string saved = std::string(kind) + " saved";
        float width = 0.f, height = 0.f;
        if (!m_screenshotFile.empty())
        {
            width = std::max({ ImGui::CalcTextSize(saved.c_str()).x, ImGui::CalcTextSize(name.c_str()).x,
                ImGui::CalcTextSize("Show in Folder").x + 2.f * style.FramePadding.x });
            height = 2.f * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetFrameHeight();
        }
        else
        {
            width = ImGui::CalcTextSize(failed.c_str()).x;
            height = ImGui::GetTextLineHeight();
        }
        const ImVec2 box(std::min(width + 2.f * inner.x, size.x - 2.f * pad), height + 2.f * inner.y);
        ImGui::SetCursorScreenPos(ImVec2(origin.x + pad, origin.y + size.y - pad - box.y));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, inner);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.f * m_scale);
        ImVec4 background = style.Colors[ImGuiCol_PopupBg];
        background.w = 0.85f;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
        if (ImGui::BeginChild("##ScreenshotNotice", box, ImGuiChildFlags_AlwaysUseWindowPadding,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav))
        {
            if (!m_screenshotFile.empty())
            {
                ImGui::TextUnformatted(saved.c_str());
                ImGui::TextDisabled("%s", name.c_str());
                if (ImGui::Button("Show in Folder"))
                {
                    std::string error;
                    if (!RevealInFileBrowser(m_screenshotFile, error))
                        log::warning("Couldn't show the screenshot: %s", error.c_str());
                }
                ImGui::SetItemTooltip("%s", ToUtf8(m_screenshotFile).c_str());
            }
            else
                ImGui::TextUnformatted(failed.c_str());
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }

    void Editor::AlignWithView()
    {
        // (No question first: 2026-11-04, "Having it on the button is enough. and ctrl z can undo".)
        if (m_playing || !m_scene)
            return;
        if (m_scene->Selection().size() != 1)
        {
            log::warning("Align with View: select one object (a Camera, say) to move to the view.");
            return;
        }
        if (m_viewer.Isometric())
        {
            log::warning("Align with View: not from the isometric view (5): its camera is far back, with a very narrow lens.");
            return;
        }
        const std::string id = m_scene->Selection().back();
        SceneDocument& document = m_scene->Document();
        const flecs::entity target = document.Find(id);
        if (!target)
            return;
        const affine3 parentWorld = document.ParentWorld(target);
        const SceneDocument::Placement local = document.GetPlacement(target);
        const SceneDocument::Placement world = WorldPlacement(local, parentWorld);
        const EditorCamera& view = m_viewer.Camera();
        const SceneDocument::Placement aligned = AlignedWithView(world, view.Position(), view.Forward(), view.Up());
        SetPlacementCommand::Change change;
        change.id = id;
        change.before = local;
        change.after = LocalPlacement(aligned, parentWorld, local.rotationDegrees);
        Execute(std::make_unique<SetPlacementCommand>(std::vector<SetPlacementCommand::Change>{ change }, ++m_gesture, "Align with View"));
        m_history.EndGesture();
        log::info("Align with View: %s moved to the view (" RAY_CTRL "+Z puts it back).", SceneDocument::NameOf(target).c_str());
    }
}

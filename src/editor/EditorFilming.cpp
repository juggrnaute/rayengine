// RayEngine - View > Camera Path (docs/plans/video.md): a strip of time with the path's keys on it, to lay a camera move out, watch it and
// film it. The keys are ordinary objects under the path (a Camera Key each), so they move with the gizmos, undo and are saved
// with the scene. In the Scene view the path is a line, with a small camera at each key. The filming is ViewerRecording.cpp's.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "SystemWords.h"
#include "Viewer.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "editor/GizmoMath.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"
#include "scene/CameraPaths.h"
#include "scene/ComponentReflection.h"
#include "video/VideoWriter.h"

#include <algorithm>
#include <cmath>
#include <donut/core/log.h>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr float kNewKeyGap = 2.f;                                   // seconds after the last key a new one goes
        constexpr ImU32 kPathColour = IM_COL32(255, 190, 90, 220);
        constexpr ImU32 kPathFaint = IM_COL32(255, 190, 90, 110);

        std::string Clock(float seconds)
        {
            char text[32];
            std::snprintf(text, sizeof text, "%.2f s", double(seconds));
            return text;
        }

        std::string Long(float seconds)
        {
            const int s = int(std::lround(seconds));
            char text[48];
            if (s >= 3600)
                std::snprintf(text, sizeof text, "%d h %02d min", s / 3600, s / 60 % 60);
            else if (s >= 60)
                std::snprintf(text, sizeof text, "%d min %02d s", s / 60, s % 60);
            else
                std::snprintf(text, sizeof text, "%d s", s);
            return text;
        }

        // A component's id on an object ("CameraKey#0001"), to change its fields by.
        std::string ComponentOn(flecs::entity entity, const char* type)
        {
            for (const ComponentView& view : InspectInstance(entity, nullptr))
                if (view.type == type)
                    return view.componentId;
            return {};
        }
    }

    flecs::entity Editor::ShownPath()
    {
        if (!m_scene)
            return {};
        const std::vector<flecs::entity> paths = ScenePaths(m_viewer.World());
        if (paths.empty())
            return {};
        // The selected one, or the one a selected key is under; else the last shown; else the first.
        if (!m_scene->Selection().empty())
            for (flecs::entity e = m_scene->Document().Find(m_scene->Selection().back()); e && e.is_alive(); e = SceneWorld::ParentOf(e))
                if (std::find(paths.begin(), paths.end(), e) != paths.end())
                {
                    m_pathShownId = m_scene->Document().AddressOf(e);
                    return e;
                }
        for (const flecs::entity path : paths)
            if (m_scene->Document().AddressOf(path) == m_pathShownId)
                return path;
        m_pathShownId = m_scene->Document().AddressOf(paths.front());
        return paths.front();
    }

    void Editor::AddCameraKey(flecs::entity path, float seconds)
    {
        if (!m_scene || !path || RefuseWhilePlaying("Can't add a key"))
            return;
        if (m_viewer.Isometric())
        {
            log::warning("Camera Path: not from the isometric view (5): its camera is far back, with a very narrow lens.");
            return;
        }
        const EditorCamera& view = m_viewer.Camera();
        SceneDocument::Placement world;
        world.position = view.Position();
        world.rotationDegrees = CameraRotationDegrees(view.Forward());
        const affine3 parent = path.has<WorldTransform>() ? path.get<WorldTransform>().value : affine3::identity();
        auto command = std::make_unique<CreateObjectCommand>(BuiltinPrefabGuid(kGroupPrefab), "CameraKey", UniqueInstanceName(m_scene->Document(), "Key"),
            m_scene->Document().AddressOf(path), LocalPlacement(world, parent, world.rotationDegrees));
        Json::Value fields(Json::objectValue);
        fields["seconds"] = std::round(double(seconds) * 100.0) / 100.0;
        fields["fieldOfView"] = std::round(double(view.verticalFovDegrees) * 10.0) / 10.0;
        command->SetFields(std::move(fields));
        Execute(std::move(command));
        m_viewer.World().UpdateTransforms();
        m_pathTime = seconds;
    }

    void Editor::NewCameraPath()
    {
        if (!m_scene || RefuseWhilePlaying("Can't create objects"))
            return;
        CreateObject("CameraPath", "Camera Path");   // (selected, so it's the one shown)
        m_showCameraPath = true;
        if (const flecs::entity path = ShownPath())
            AddCameraKey(path, 0.f);                 // (its first key: where the view is)
    }

    void Editor::StartFilming(flecs::entity path)
    {
        const CameraPath& settings = path.get<CameraPath>();
        Viewer::RecordingAsk ask;
        ask.keys = PathKeys(m_viewer.World(), path);
        ask.easeEnds = settings.easeEnds;
        ask.width = settings.width;
        ask.height = settings.height;
        ask.frameRate = settings.frameRate;
        ask.movie = settings.movie;
        ask.finalSamples = settings.finalSamples;
        const std::string project = m_viewer.ProjectFolder().empty() ? std::string("RayEngine") : ToUtf8(m_viewer.ProjectFolder().filename());
        ask.name = project + " " + SceneDocument::NameOf(path);
        m_pathPlaying = false;
        m_pathThrough = false;
        m_filmSaid.reset();
        std::string error;
        if (!m_viewer.StartRecording(std::move(ask), error))
        {
            m_filmSaid = FilmSaid{ {}, error, 0 };
            log::warning("Camera Path: not recorded: %s.", error.c_str());
        }
    }

    void Editor::UpdateCameraPath()
    {
        if (auto result = m_viewer.TakeRecordingResult())
            m_filmSaid = FilmSaid{ result->file, result->error, result->pictures };
        const flecs::entity path = m_pathThrough && !m_playing ? ShownPath() : flecs::entity();
        const std::vector<PathKey> keys = path ? PathKeys(m_viewer.World(), path) : std::vector<PathKey>();
        if (keys.empty() || m_viewer.Recording())
        {
            if (m_viewer.ShowingPathView())
                m_viewer.LeavePathView();
            m_pathPlaying = false;
            if (!m_viewer.Recording())
                m_pathThrough = false;
            return;
        }
        if (m_pathPlaying)
        {
            m_pathTime += std::min(ImGui::GetIO().DeltaTime, 0.25f);
            if (m_pathTime >= PathSeconds(keys))
            {
                m_pathTime = PathSeconds(keys);
                m_pathPlaying = false;
            }
        }
        if (!m_viewer.ShowPathView(PathViewAt(keys, m_pathTime, path.get<CameraPath>().easeEnds)))
        {
            m_pathThrough = false;   // (the view was moved: it's the editor's again, there)
            m_pathPlaying = false;
        }
    }

    void Editor::DrawCameraPathWindow()
    {
        UpdateCameraPath();
        if (!m_showCameraPath)
        {
            m_pathThrough = m_pathThrough && m_viewer.Recording();
            return;
        }
        ImGui::SetNextWindowSize(ImVec2(760.f * m_scale, 210.f * m_scale), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Camera Path###CameraPath", &m_showCameraPath))
        {
            ImGui::End();
            return;
        }
        const flecs::entity path = ShownPath();
        if (!path)
        {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextUnformatted("Film the scene: lay out a camera move with a few keys, watch it, then record it as a video that plays smoothly however slowly it's made.");
            ImGui::PopTextWrapPos();
            ImGui::BeginDisabled(!m_scene || m_playing);
            if (ImGui::Button("New Camera Path"))
                NewCameraPath();
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Makes one, with its first key where the Scene view is now.");
            ImGui::End();
            return;
        }
        const CameraPath settings = path.get<CameraPath>();
        const std::vector<PathKey> keys = PathKeys(m_viewer.World(), path);
        const float end = PathSeconds(keys);
        if (m_viewer.Recording())
        {
            DrawFilming();
            ImGui::End();
            return;
        }
        const SceneDocument& document = m_scene->Document();

        // The buttons.
        ImGui::BeginDisabled(m_playing || keys.size() < 2);
        if (ImGui::Button(m_pathPlaying ? "Pause" : "Preview"))
        {
            m_pathPlaying = !m_pathPlaying;
            m_pathThrough = m_pathThrough || m_pathPlaying;
            if (m_pathPlaying && m_pathTime >= end)
                m_pathTime = 0.f;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Plays the move in the Scene view, as fast as this machine draws it.");
        ImGui::SameLine();
        ImGui::BeginDisabled(m_playing || keys.empty());
        if (ImGui::Checkbox("Through the Path", &m_pathThrough) && !m_pathThrough)
            m_viewer.LeavePathView();
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("The Scene view from the path's camera, at the marker's time. Moving the view leaves it.");
        ImGui::SameLine();
        ImGui::BeginDisabled(m_playing);
        if (ImGui::Button("Add Key"))
        {
            // At the marker, or, when a key is there already, after the last one.
            const bool taken = std::any_of(keys.begin(), keys.end(), [&](const PathKey& key) { return std::abs(key.seconds - m_pathTime) < 0.05f; });
            const bool looking = m_pathThrough;
            m_pathThrough = false;
            AddCameraKey(path, keys.empty() ? 0.f : taken || m_pathTime > end ? end + kNewKeyGap : m_pathTime);
            if (looking)
                m_viewer.LeavePathView();
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("A key where the Scene view is now, looking the same way: at the marker's time, or 2 seconds\n"
                              "after the last key when there's one at the marker.\nTo change a key, select it and move it, or Align with View (" RAY_CTRL "+Shift+F).");
        ImGui::SameLine();
        if (ImGui::Button("Settings"))
            Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ document.AddressOf(path) }));
        ImGui::SetItemTooltip("Selects the path: its size, frame rate and what it's saved as are in the Inspector.");
        ImGui::SameLine();
        // How it's made: the path's Quality, here too as it decides how long a film takes.
        ImGui::BeginDisabled(m_playing);
        ImGui::SetNextItemWidth(105.f * m_scale);
        int quality = settings.finalSamples > 0 ? 1 : 0;
        if (ImGui::Combo("##Quality", &quality, "As Played\0Final\0"))
            if (const std::string component = ComponentOn(path, "CameraPath"); !component.empty())
                Execute(std::make_unique<OverrideCommand>(std::vector<OverrideCommand::Change>{ { document.AddressOf(path), component, "quality", quality == 1 ? "Final" : "As Played" } }, "Quality", ++m_gesture));
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("As Played: the picture a game shows, denoised.\nFinal: each picture held still and path traced without a denoiser. Far slower.\n"
                              "How many samples is in the path's settings.");
        ImGui::SameLine();
        ImGui::BeginDisabled(keys.empty());
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(150, 45, 45, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(180, 60, 60, 255));
        const bool record = ImGui::Button("Record");
        ImGui::PopStyleColor(2);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Films the move from start to end into your Videos folder, one picture at a time,\nwith the graphics settings as they are. "
                              "Press Play first to film the game running.\nNo sound, and the game's UI is left out.");
        if (record)
            StartFilming(path);
        const uint32_t pictures = PathFrames(end, settings.frameRate);
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s: %u pictures, %u x %u, %u a second, %s%s", Clock(end).c_str(), pictures, settings.width, settings.height, settings.frameRate,
            settings.movie && CanWriteMovies() ? "MP4" : "PNGs",
            settings.finalSamples > 0 ? (", " + std::to_string(settings.finalSamples) + " samples").c_str() : "");

        // The strip: seconds along it, a diamond a key, the marker.
        const ImVec2 strip = ImGui::GetCursorScreenPos();
        const ImVec2 size(std::max(ImGui::GetContentRegionAvail().x, 60.f * m_scale), 58.f * m_scale);
        // (How much time it shows stays put during a drag: the last key would run away from the mouse.)
        if (m_pathDragged.empty())
            m_pathStripSeconds = std::max(end * 1.15f, end + kNewKeyGap);
        const float pad = 14.f * m_scale, shown = m_pathStripSeconds;
        const auto at = [&](float seconds) { return strip.x + pad + (size.x - 2.f * pad) * seconds / shown; };
        const auto timeAt = [&](float x) { return std::clamp((x - strip.x - pad) / (size.x - 2.f * pad), 0.f, 1.f) * shown; };
        ImGui::InvisibleButton("##strip", size);
        const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(strip, ImVec2(strip.x + size.x, strip.y + size.y), ImGui::GetColorU32(ImGuiCol_FrameBg), 3.f * m_scale);
        float step = 1.f;
        for (const float wider : { 2.f, 5.f, 10.f, 30.f, 60.f, 300.f })
            if ((size.x - 2.f * pad) * step / shown < 46.f * m_scale)
                step = wider;
        for (float s = 0.f; s <= shown; s += step)
        {
            draw->AddLine(ImVec2(at(s), strip.y), ImVec2(at(s), strip.y + 7.f * m_scale), ImGui::GetColorU32(ImGuiCol_TextDisabled));
            char text[16];
            std::snprintf(text, sizeof text, "%g", double(s));
            draw->AddText(ImVec2(at(s) + 3.f * m_scale, strip.y + 1.f * m_scale), ImGui::GetColorU32(ImGuiCol_TextDisabled), text);
        }
        const float middle = strip.y + size.y * 0.62f, reach = 8.f * m_scale;
        if (keys.size() > 1)
            draw->AddLine(ImVec2(at(keys.front().seconds), middle), ImVec2(at(end), middle), kPathFaint, 2.f * m_scale);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        // The key under the mouse, the nearest.
        std::string under;
        float nearest = reach + 2.f * m_scale;
        for (const PathKey& key : keys)
            if (const float away = std::abs(mouse.x - at(key.seconds)); hovered && std::abs(mouse.y - middle) < reach + 3.f * m_scale && away < nearest)
            {
                nearest = away;
                under = document.AddressOf(flecs::entity(m_viewer.World().World(), key.entity));
            }
        if (ImGui::IsItemActivated())
        {
            m_pathDragged = m_playing ? std::string() : under;
            m_pathDragMoved = false;
            if (!under.empty())
                Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ under }));
        }
        if (held && m_pathDragged.empty() && !keys.empty() && !m_playing)
        {
            // Along the strip: the marker, and the view with it.
            m_pathTime = std::min(timeAt(mouse.x), end);
            m_pathPlaying = false;
            m_pathThrough = true;
        }
        else if (held && !m_pathDragged.empty() && (m_pathDragMoved || ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.f * m_scale)))
        {
            // A key: its time, one undo step for the drag. (To the twentieth of a second; Ctrl: anywhere.)
            if (!m_pathDragMoved)
                ++m_gesture;
            m_pathDragMoved = true;
            double seconds = double(timeAt(mouse.x));
            seconds = ImGui::GetIO().KeyCtrl ? std::round(seconds * 100.0) / 100.0 : std::round(seconds * 20.0) / 20.0;
            const flecs::entity key = document.Find(m_pathDragged);
            const CameraKey* now = key ? key.try_get<CameraKey>() : nullptr;
            const std::string component = now ? ComponentOn(key, "CameraKey") : std::string();
            if (!component.empty() && std::abs(double(now->seconds) - seconds) > 1e-4)
                Execute(std::make_unique<OverrideCommand>(std::vector<OverrideCommand::Change>{ { m_pathDragged, component, "seconds", seconds } }, "Time", m_gesture));
        }
        if (ImGui::IsItemDeactivated())
        {
            if (m_pathDragMoved)
                m_history.EndGesture();
            else if (!m_pathDragged.empty())
                if (const flecs::entity key = document.Find(m_pathDragged); key && key.has<CameraKey>())
                {
                    m_pathTime = key.get<CameraKey>().seconds;   // (a click: the view goes there)
                    m_pathThrough = !m_playing;
                }
            m_pathDragged.clear();
        }
        for (const PathKey& key : keys)
        {
            const std::string id = document.AddressOf(flecs::entity(m_viewer.World().World(), key.entity));
            const bool selected = std::find(m_scene->Selection().begin(), m_scene->Selection().end(), id) != m_scene->Selection().end();
            const float x = at(key.seconds);
            draw->AddQuadFilled(ImVec2(x - reach, middle), ImVec2(x, middle - reach), ImVec2(x + reach, middle), ImVec2(x, middle + reach),
                selected ? IM_COL32(255, 255, 255, 255) : id == under ? IM_COL32(255, 215, 150, 255) : kPathColour);
        }
        if (!keys.empty())
        {
            m_pathTime = std::clamp(m_pathTime, 0.f, PathSeconds(PathKeys(m_viewer.World(), path)));   // (a key may just have been added past the end)
            draw->AddLine(ImVec2(at(m_pathTime), strip.y), ImVec2(at(m_pathTime), strip.y + size.y), kEditorAccent, 2.f * m_scale);
        }
        if (!under.empty() && !held)
            if (const flecs::entity key = document.Find(under); key && key.has<CameraKey>())
                ImGui::SetTooltip("%s, %s\nClick: go there. Drag: another time (" RAY_CTRL ": to the hundredth). Delete: select it and press Delete.",
                    SceneDocument::NameOf(key).c_str(), Clock(key.get<CameraKey>().seconds).c_str());

        DrawFilmSaid();
        ImGui::End();
    }

    void Editor::DrawFilming()
    {
        const Viewer::RecordingProgress progress = m_viewer.RecordingSoFar();
        const std::string shaders = m_viewer.ShaderWork();
        if (!shaders.empty())
            ImGui::TextUnformatted("Recording: waiting for shaders...");
        else if (progress.samplesWanted > 0 && progress.secondsLeft >= 0.f)
            ImGui::Text("Recording: picture %u of %u (sample %u of %u), about %s left.", progress.made + 1, progress.total, progress.samples,
                progress.samplesWanted, Long(progress.secondsLeft).c_str());
        else if (progress.samplesWanted > 0)
            ImGui::Text("Recording: picture %u of %u (sample %u of %u).", progress.made + 1, progress.total, progress.samples, progress.samplesWanted);
        else if (progress.made == 0)
            ImGui::TextUnformatted("Recording: the light is settling at the first key...");
        else if (progress.secondsLeft >= 0.f)
            ImGui::Text("Recording: picture %u of %u, about %s left.", progress.made, progress.total, Long(progress.secondsLeft).c_str());
        else
            ImGui::Text("Recording: picture %u of %u.", progress.made, progress.total);
        const float part = progress.samplesWanted > 0 ? float(progress.samples) / float(progress.samplesWanted) : 0.f;
        ImGui::ProgressBar(progress.total > 0 ? (float(progress.made) + part) / float(progress.total) : 0.f, ImVec2(-1.f, 0.f), "");
        if (ImGui::Button("Stop"))
            m_viewer.StopRecording();
        ImGui::SetItemTooltip("Ends it here and keeps what has been filmed.");
        ImGui::SameLine();
        ImGui::TextDisabled("It can stay in the background. Changes to the scene show in the film.");
    }

    void Editor::DrawFilmSaid()
    {
        if (!m_filmSaid)
            return;
        if (!m_filmSaid->error.empty())
            ImGui::TextWrapped("%s: %s.", m_filmSaid->pictures > 0 ? "The film stopped early" : "Not recorded", m_filmSaid->error.c_str());
        if (m_filmSaid->file.empty())
            return;
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Saved: %s", ToUtf8(m_filmSaid->file.filename()).c_str());
        ImGui::SameLine();
        if (ImGui::Button("Show in Folder"))
        {
            std::string error;
            if (!RevealInFileBrowser(m_filmSaid->file, error))
                log::warning("Couldn't show the film: %s", error.c_str());
        }
        ImGui::SetItemTooltip("%s", ToUtf8(m_filmSaid->file).c_str());
    }

    void Editor::DrawCameraPaths(const ImVec2& origin, const ImVec2& size)
    {
        // (Not through the path itself: the line would run out of the lens. Nor while filming.)
        if (!m_scene || m_viewer.ShowingPathView() || m_viewer.Recording())
            return;
        const EditorCamera& camera = m_viewer.Camera();
        const float2 viewport(size.x, size.y);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        const auto line = [&](const float3& a, const float3& b, ImU32 colour, float thickness) {
            float2 pa, pb;
            if (ProjectToViewport(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees, viewport, a, pa)
                && ProjectToViewport(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees, viewport, b, pb))
                draw->AddLine(ImVec2(origin.x + pa.x, origin.y + pa.y), ImVec2(origin.x + pb.x, origin.y + pb.y), colour, thickness * m_scale);
        };
        const flecs::entity shown = m_showCameraPath ? ShownPath() : flecs::entity();
        for (const flecs::entity path : ScenePaths(m_viewer.World()))
        {
            const std::vector<PathKey> keys = PathKeys(m_viewer.World(), path);
            const ImU32 colour = path == shown ? kPathColour : kPathFaint;
            const CameraPath& settings = path.get<CameraPath>();
            const float end = PathSeconds(keys);
            if (keys.size() > 1)
            {
                const int pieces = int(std::min(keys.size() * 24, size_t(600)));
                float3 before = PathViewAt(keys, 0.f, settings.easeEnds).eye;
                for (int i = 1; i <= pieces; ++i)
                {
                    const float3 next = PathViewAt(keys, end * float(i) / float(pieces), settings.easeEnds).eye;
                    line(before, next, colour, 2.f);
                    before = next;
                }
            }
            for (const PathKey& key : keys)
            {
                // A small camera: what it sees 0.4 m on. (Not one the view stands in: its frame would run round the picture's edge.)
                if (length(key.eye - camera.Position()) < 0.1f)
                    continue;
                const std::string id = m_scene->Document().AddressOf(flecs::entity(m_viewer.World().World(), key.entity));
                const bool selected = std::find(m_scene->Selection().begin(), m_scene->Selection().end(), id) != m_scene->Selection().end();
                const float3 right = normalize(cross(key.forward, std::abs(key.forward.y) > 0.999f ? float3(0.f, 0.f, 1.f) : float3(0.f, 1.f, 0.f)));
                const float3 up = cross(right, key.forward);
                const float tall = 0.4f * std::tan(radians(std::min(key.fieldOfView, 100.f)) * 0.5f), wide = tall * float(settings.width) / float(settings.height);
                float3 corners[4];
                for (int i = 0; i < 4; ++i)
                    corners[i] = key.eye + key.forward * 0.4f + right * (i == 0 || i == 3 ? -wide : wide) + up * (i < 2 ? tall : -tall);
                for (int i = 0; i < 4; ++i)
                {
                    line(key.eye, corners[i], selected ? IM_COL32(255, 255, 255, 255) : colour, 1.5f);
                    line(corners[i], corners[(i + 1) % 4], selected ? IM_COL32(255, 255, 255, 255) : colour, 1.5f);
                }
            }
        }
        draw->PopClipRect();
    }

    flecs::entity Editor::CameraKeyAt(const ImVec2& origin, const ImVec2& size, const ImVec2& mouse)
    {
        const EditorCamera& camera = m_viewer.Camera();
        flecs::entity found;
        float nearest = 12.f * m_scale;
        for (const flecs::entity path : ScenePaths(m_viewer.World()))
            for (const PathKey& key : PathKeys(m_viewer.World(), path))
            {
                float2 at;
                if (!ProjectToViewport(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees, float2(size.x, size.y),
                        key.eye + key.forward * 0.2f, at))
                    continue;
                const float away = length(at - float2(mouse.x - origin.x, mouse.y - origin.y));
                if (away < nearest)
                {
                    nearest = away;
                    found = flecs::entity(m_viewer.World().World(), key.entity);
                }
            }
        return found;
    }
}

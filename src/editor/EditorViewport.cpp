// RayEngine - the editor's Scene panel: shows the rendered image, moves the camera with Unity's
// mouse controls, selects by clicking, outlines the selection, and moves, rotates and scales it
// with gizmos (ImGuizmo).
// Copyright (c) 2026 RayEngine contributors.

#include "render/ScenePost.h"
#include "SystemWords.h"
#include "editor/Editor.h"
#include "project/AssetMeta.h"
#include "scene/UiComponents.h"
#include "editor/PlacementEdits.h"
#include "scene/StarterObjects.h"

#include <donut/core/log.h>

#include <cstdlib>

#include "Viewer.h"
#include "editor/EditorTheme.h"

#include <imgui_internal.h>   // MarkIniSettingsDirty: the Stats button remembered with the layout

#include <ImGuizmo.h>
#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

using namespace donut::math;

namespace ray
{
    void Editor::DrawScenePanel()
    {
        const ImGuiWindowFlags flags = kPanelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
        bool visible;
        if (m_sceneMaximized)
        {
            // Maximized: a window of its own over the whole work area (the docked panels are kept,
            // just hidden). Double-click its title bar, Shift+Space or Esc to go back.
            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->WorkPos);
            ImGui::SetNextWindowSize(viewport->WorkSize);
            visible = ImGui::Begin("Scene (maximized)###SceneMaximized", nullptr,
                flags | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse
                    | ImGuiWindowFlags_NoSavedSettings);
        }
        else
            visible = ImGui::Begin("Scene", nullptr, flags);
        ImGui::PopStyleVar();
        // Right after Begin, the "item" is the panel's tab (or title bar): double-click toggles.
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            m_sceneMaximized = !m_sceneMaximized;
        if (!m_sceneMaximized)
            KeepReachable();
        if (!visible)
        {
            // Hidden behind another tab: the viewer keeps rendering at the last size.
            m_viewportHovered = m_viewportFocused = false;
            m_captured = false;   // (playing: the mouse is freed)
            m_flyTool = false;
            ImGui::End();
            return;
        }
        DrawSceneContents();
        ImGui::End();
    }

    void Editor::DrawSceneToolbar()
    {
        // Unity's tool buttons, top left: the tool, then where the handle sits and how it's turned.
        const float pad = 6.f * m_scale;
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + pad, ImGui::GetCursorPosY() + 4.f * m_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f * m_scale, 3.f * m_scale));
        auto button = [&](const char* label, bool on, const char* tip) {
            if (on)
                ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
            const bool pressed = ImGui::Button(label);
            if (on)
                ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", tip);
            ImGui::SameLine(0.f, 2.f * m_scale);
            return pressed;
        };
        auto tool = [&](GizmoTool which) {
            m_tool = which;
            SetScatterTool(false);
            SetSculptTool(false);
        };
        const bool brush = m_scatterTool || m_sculptTool || m_flyTool;   // (a brush or flying instead of a gizmo)
        ImGui::BeginDisabled(m_playing);   // editing tools wait while playing
        if (button("View", !brush && m_tool == GizmoTool::View, "View tool (Q): no gizmo, just look around"))
            tool(GizmoTool::View);
        if (button("Move", !brush && m_tool == GizmoTool::Move,
                "Move tool (W). Hold " RAY_CTRL " to snap to steps; " RAY_CTRL "+Shift while dragging the handle puts the pivot on the surface under the cursor"))
            tool(GizmoTool::Move);
        if (button("Rotate", !brush && m_tool == GizmoTool::Rotate, "Rotate tool (E). Hold " RAY_CTRL " to snap"))
            tool(GizmoTool::Rotate);
        if (button("Scale", !brush && m_tool == GizmoTool::Scale, "Scale tool (R). Hold " RAY_CTRL " to snap"))
            tool(GizmoTool::Scale);
        if (button("Fly", m_flyTool,
                "Fly tool (G): fly the camera through the scene. Mouse looks, WASD moves, Space/E up, " RAY_CTRL "/Q down, Shift faster, "
                "scroll sets the speed. Esc or G stops flying (the camera stays there)"))
            SetFlyTool(true);
        if (button("Scatter", m_scatterTool, "Scatter brush (B): paint prefabs onto surfaces; Shift erases. Its settings are in the Scatter panel"))
            SetScatterTool(!m_scatterTool);
        DrawUiToolbar();
        ImGui::SameLine(0.f, 12.f * m_scale);
        if (button(m_pivotAtCentre ? "Center" : "Pivot", false,
                "Handle position (Z): at the active object's pivot, or at the centre of the selection"))
            m_pivotAtCentre = !m_pivotAtCentre;
        if (button(m_localGizmo ? "Local" : "Global", false,
                "Handle rotation (X): turned like the active object, or lined up with the world"))
            m_localGizmo = !m_localGizmo;
        ImGui::EndDisabled();
        // Play and Stop, in the middle of the bar.
        {
            const char* label = m_playing ? "Stop" : "Play";
            const float width = ImGui::CalcTextSize("Play").x + ImGui::GetStyle().FramePadding.x * 2.f + 16.f * m_scale;
            const float centre = (ImGui::GetWindowWidth() - width) * 0.5f;
            if (centre > ImGui::GetCursorPosX())
                ImGui::SetCursorPosX(centre);
            ImGui::BeginDisabled(!m_playing && !CanPlay());
            // (Pushed and popped by what was so before the click: clicking changes m_playing in
            // between, which unbalanced ImGui's colour stack: "PopStyleColor() too many times".)
            const bool accent = m_playing;
            if (accent)
                ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccent);
            if (ImGui::Button(label, ImVec2(width, 0.f)))
                m_playing ? StopPlay() : StartPlay();
            if (accent)
                ImGui::PopStyleColor();
            ImGui::EndDisabled();
            ImGui::SetItemTooltip(m_playing ? "Stop playing (" RAY_CTRL "+P): everything the game changed goes back as it was. Click the Scene to "
                                              "give the game the mouse and keys; Esc frees them."
                : CanPlay() ? "Play (" RAY_CTRL "+P): run the project's code (its systems) on the scene; Stop puts everything back. "
                              "Click the Scene to give the game the mouse and keys; Esc frees them."
                : "Open a scene to play it (not in prefab mode)");
            // Mute, beside Play: the editor silent (the game's sounds and the Inspector's preview).
            ImGui::SameLine(0.f, 6.f * m_scale);
            const bool muted = m_viewer.SoundMuted();
            if (muted)
                ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
            if (ImGui::Button("Mute"))
                SetMutedPref(!muted);
            if (muted)
                ImGui::PopStyleColor();
            ImGui::SetItemTooltip(muted ? "Muted: nothing is heard (the game's sounds play on, silent). Click to hear them."
                                        : m_viewer.SoundReady() && !m_viewer.Sound().HasDevice() ? "No audio device: nothing can be heard (the Console says why)."
                                        : "Silence the editor: the game's sounds and the Inspector's preview. Remembered.");
        }
        // Stats, at the right end of the bar: the frame's time and the rest over the Scene view; before it Noise (with
        // --developer-menus only: 2026-12-29), and before that the Agent button while an agent is connected (agents A4).
        {
            const float width = ImGui::CalcTextSize("Stats").x + ImGui::GetStyle().FramePadding.x * 2.f;
            const bool agent = AgentConnected();
            const float agentWidth = agent ? ImGui::CalcTextSize("Agent").x + ImGui::GetStyle().FramePadding.x * 2.f : 0.f;
            const float noiseWidth = m_developerMenus ? ImGui::CalcTextSize("Noise").x + ImGui::GetStyle().FramePadding.x * 2.f : 0.f;
            ImGui::SameLine();
            const float right = ImGui::GetWindowWidth() - width - 6.f * m_scale
                - (m_developerMenus ? noiseWidth + ImGui::GetStyle().ItemSpacing.x : 0.f)
                - (agent ? agentWidth + ImGui::GetStyle().ItemSpacing.x : 0.f);
            if (right > ImGui::GetCursorPosX())
                ImGui::SetCursorPosX(right);
            if (agent)
            {
                DrawAgentIndicator(agentWidth);
                ImGui::SameLine();
            }
            if (m_developerMenus)
            {
                const bool noise = m_showNoiseMeter;
                if (noise)
                    ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
                if (ImGui::Button("Noise"))
                    m_showNoiseMeter = !m_showNoiseMeter;   // (not remembered: it costs GPU time while on)
                if (noise)
                    ImGui::PopStyleColor();
                ImGui::SetItemTooltip("How noisy the picture is going into the denoiser and coming out of it, for a still view");
                ImGui::SameLine();
            }
            const bool on = m_prefs.sceneStats;
            if (on)
                ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
            if (ImGui::Button("Stats"))
            {
                m_prefs.sceneStats = !m_prefs.sceneStats;
                ImGui::MarkIniSettingsDirty();   // remembered with the layout
            }
            if (on)
                ImGui::PopStyleColor();
            ImGui::SetItemTooltip("The frame's time and frame rate, GPU and CPU timings, the scene and memory, over the Scene view "
                                  "(maximized and while playing too)");
        }
        ImGui::PopStyleVar();
        ImGui::NewLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.f * m_scale);
    }

    void Editor::DrawSceneContents()
    {
        if (InPrefabMode())
            DrawPrefabBar();
        DrawSceneToolbar();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImVec2 size = ImGui::GetContentRegionAvail();
        size.x = std::max(size.x, 1.f);
        size.y = std::max(size.y, 1.f);
        const ImVec2 pixelScale = ImGui::GetIO().DisplayFramebufferScale;
        m_viewer.SetViewportSize(uint2(uint32_t(size.x * pixelScale.x), uint32_t(size.y * pixelScale.y)));

        // One invisible button over the whole image takes every mouse button, so drags that start
        // here stay here even when the cursor leaves the panel. Not while the mouse is on a gizmo
        // handle: ImGuizmo only takes a click that no ImGui item wants.
        bool previewing = false;
        if (m_drag == Drag::None && (m_gizmoHovered || m_gizmoDragging) && !ImGui::GetDragDropPayload())
            ImGui::Dummy(size);
        else
        {
            ImGui::InvisibleButton("##viewport", size,
                ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload* payload =
                        ImGui::AcceptDragDropPayload(kAssetPayload, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
                {
                    const ImVec2 mouse = ImGui::GetMousePos();
                    const std::string path(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                    const float2 uv((mouse.x - origin.x) / size.x, (mouse.y - origin.y) / size.y);
                    // A prefab follows the cursor on the surface under it until it is dropped (Unity's
                    // drag preview); anything else is dealt with on the drop.
                    const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(path) : nullptr;
                    if (record && record->type == AssetType::Prefab && m_scene && m_scene->Document().Prefab(record->guid))
                    {
                        previewing = true;
                        UpdateDragPreview(record->guid, uv);
                        if (payload->IsDelivery())
                        {
                            if (m_previewPlaced)
                                EndDragPreview(true);
                            else
                            {
                                EndDragPreview(false);
                                DropAsset(path, uv);   // no surface answer yet: the drop's own ray decides
                            }
                        }
                    }
                    else if (payload->IsDelivery())
                        DropAsset(path, uv);
                    // The Scene takes the keys from the panel the drag came from: Delete then deletes what
                    // was just placed, not the asset still selected in the Explorer (2026-11-18).
                    if (payload->IsDelivery())
                        ImGui::SetWindowFocus();
                }
                // A Material Preview from the Hierarchy: its material, as if dragged from the Explorer.
                else if (const std::string material = PreviewedMaterialDragged(); !material.empty())
                    if (const ImGuiPayload* object = ImGui::AcceptDragDropPayload(kInstancePayload); object && object->IsDelivery())
                    {
                        DropAsset(material, float2((ImGui::GetMousePos().x - origin.x) / size.x, (ImGui::GetMousePos().y - origin.y) / size.y));
                        ImGui::SetWindowFocus();
                    }
                ImGui::EndDragDropTarget();
            }
        }
        if (!previewing)
            EndDragPreview(false);   // dragged out of the Scene, or the drag was cancelled
        m_viewportHovered = ImGui::IsItemHovered();
        m_viewportFocused = ImGui::IsWindowFocused();

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        if (nvrhi::ITexture* texture = m_viewer.ViewportTexture())
        {
            const float2 uv = m_viewer.ViewportUv();
            // (Filming: the film's own shape, as big as fits.)
            ImVec2 from = origin, to(origin.x + size.x, origin.y + size.y);
            if (m_viewer.Recording())
            {
                const float2 film(m_viewer.ViewportSize());
                const float scale = std::min(size.x / std::max(film.x, 1.f), size.y / std::max(film.y, 1.f));
                from = ImVec2(origin.x + 0.5f * (size.x - film.x * scale), origin.y + 0.5f * (size.y - film.y * scale));
                to = ImVec2(from.x + film.x * scale, from.y + film.y * scale);
            }
            drawList->AddImage(ImTextureRef(ImTextureID(reinterpret_cast<uintptr_t>(texture))), from, to, ImVec2(0.f, 0.f), ImVec2(uv.x, uv.y));
            // The scene's Aspect Ratio: its bars over the picture (the game draws only what's between),
            // dimmed while editing so what's under them can still be worked on, black while playing.
            if (m_viewer.PictureAspect() > 0.f && size.x >= 1.f && size.y >= 1.f)
            {
                const PictureRect picture = PictureOnScreen(uint32_t(size.x), uint32_t(size.y), m_viewer.PictureAspect(), 60.f);
                const ImU32 bar = m_playing ? IM_COL32(0, 0, 0, 255) : IM_COL32(0, 0, 0, 150);
                const ImVec2 a(origin.x + float(picture.x), origin.y + float(picture.y));
                const ImVec2 b(a.x + float(picture.width), a.y + float(picture.height));
                if (picture.y > 0)
                {
                    drawList->AddRectFilled(origin, ImVec2(origin.x + size.x, a.y), bar);
                    drawList->AddRectFilled(ImVec2(origin.x, b.y), ImVec2(origin.x + size.x, origin.y + size.y), bar);
                }
                if (picture.x > 0)
                {
                    drawList->AddRectFilled(origin, ImVec2(a.x, origin.y + size.y), bar);
                    drawList->AddRectFilled(ImVec2(b.x, origin.y), ImVec2(origin.x + size.x, origin.y + size.y), bar);
                }
            }
        }
        DrawNavigation(origin, size);   // (View > Navigation: under the colliders and the game's own drawing)
        if (!m_playing)   // (hidden while playing: 2026-10-20)
        {
            DrawVolumes(origin, size);
            DrawColliders(origin, size);
            DrawCameraPaths(origin, size);
        }
        else
        {
            m_viewer.SetColliderOutlined({});
            DrawGameDebug(origin, size);
        }
        if (m_viewer.TakingPhoto() || m_viewer.Recording())
            m_drag = Drag::None;   // (a photo settling, or a film: the view is the camera's, nothing moved or picked)
        else if (m_playing || m_flyTool)
        {
            UpdateFlying(origin, size);
            DrawFlyOverlay(origin, size);
        }
        else if (m_uiView)
            DrawUiView(origin, size);   // (the UI view: its own clicking and dragging, no gizmo)
        else
        {
            DrawGizmo(origin, size);
            HandleViewportInput(origin, size);
            UpdateScatterBrush(origin, size);
            UpdateSculptBrush(origin, size);
        }
        if (m_drag == Drag::Box)
        {
            // The selection box, in the accent colour, clipped to the image.
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const ImVec2 a(std::clamp(std::min(m_clickStart.x, mouse.x), origin.x, origin.x + size.x),
                std::clamp(std::min(m_clickStart.y, mouse.y), origin.y, origin.y + size.y));
            const ImVec2 b(std::clamp(std::max(m_clickStart.x, mouse.x), origin.x, origin.x + size.x),
                std::clamp(std::max(m_clickStart.y, mouse.y), origin.y, origin.y + size.y));
            drawList->AddRectFilled(a, b, IM_COL32(69, 141, 214, 40));
            drawList->AddRect(a, b, kEditorAccent, 0.f, 1.f * m_scale);
        }
        if (m_prefs.sceneStats)
            DrawSceneStats(origin, size);
        if (m_showNoiseMeter)
            DrawSceneNoise(origin, size);
        DrawScreenshotNotice(origin, size);
        // The shaders compiling or loading: said over the Scene's bottom-right corner while it lasts, with
        // the time so far (2026-11-04: "it should be made clear whenever there's a long wait").
        if (const std::string work = m_viewer.ShaderWork(); !work.empty())
        {
            const ImVec2 text = ImGui::CalcTextSize(work.c_str());
            const float pad = 10.f * m_scale, inner = 6.f * m_scale;
            const ImVec2 b(origin.x + size.x - pad, origin.y + size.y - pad);
            const ImVec2 a(std::max(origin.x + pad, b.x - text.x - 2.f * inner), b.y - text.y - 2.f * inner);
            drawList->AddRectFilled(a, b, IM_COL32(20, 20, 20, 210), 4.f * m_scale);
            drawList->PushClipRect(a, b, true);
            drawList->AddText(ImVec2(a.x + inner, a.y + inner), IM_COL32(235, 235, 235, 255), work.c_str());
            drawList->PopClipRect();
        }
        // A scene asked for: said in the middle of the Scene view for the frame before its load (which
        // holds the editor until it's in), so the wait isn't mistaken for a hang.
        if (m_viewer.SceneOpening())
        {
            const std::string title = "Opening " + ToUtf8(FromUtf8(m_viewer.OpenScenePath()).stem()) + "...";
            const std::string step = m_viewer.SceneOpeningStep();
            const char* note = step.empty() ? "Starting..." : step.c_str();
            const ImVec2 t = ImGui::CalcTextSize(title.c_str()), n = ImGui::CalcTextSize(note);
            const float inner = 12.f * m_scale, line = 4.f * m_scale;
            const ImVec2 box(std::max(t.x, n.x) + 2.f * inner, t.y + n.y + line + 2.f * inner);
            const ImVec2 a(origin.x + (size.x - box.x) * 0.5f, origin.y + (size.y - box.y) * 0.5f);
            // Over everything in the Scene view, Stats' window included (2026-11-20).
            ImDrawList* top = ImGui::GetForegroundDrawList();
            top->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
            top->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), IM_COL32(0, 0, 0, 90));
            top->AddRectFilled(a, ImVec2(a.x + box.x, a.y + box.y), IM_COL32(20, 20, 20, 230), 4.f * m_scale);
            top->AddText(ImVec2(a.x + (box.x - t.x) * 0.5f, a.y + inner), IM_COL32(235, 235, 235, 255), title.c_str());
            top->AddText(ImVec2(a.x + (box.x - n.x) * 0.5f, a.y + inner + t.y + line), IM_COL32(160, 160, 160, 255), note);
            top->PopClipRect();
        }

        if (m_playing || m_flyTool)
            return;
        // With no scene, how to open one (the controls' hint is gone: 2026-10-15).
        if (!m_scene)
            drawList->AddText(ImVec2(origin.x + 8.f * m_scale, origin.y + size.y - ImGui::GetFontSize() - 6.f * m_scale),
                IM_COL32(255, 255, 255, 110), "Asset preview. Open a scene with --open Scenes/<name>.scene");
    }

    float3 Editor::SelectionCentre()
    {
        // The centre of the selection's bounding box, as Unity's "Center" handle position. Cached:
        // a large selection takes a moment to measure, and it only changes when something moves.
        const uint64_t render = m_viewer.World().RenderVersion();
        if (m_centreSelection == m_scene->SelectionVersion() && m_centreRender == render)
            return m_centre;
        box3 bounds = box3::empty();
        float3 sum(0.f);
        uint32_t count = 0;
        for (const std::string& id : m_scene->Selection())
            if (flecs::entity instance = m_scene->Document().Find(id))
            {
                sum += m_scene->Document().WorldOf(instance).m_translation;
                ++count;
                if (const auto instanceBounds = InstanceBounds(instance, true))
                    bounds = bounds | *instanceBounds;
            }
        m_centre = !bounds.isempty() ? bounds.center() : count ? sum / float(count) : float3(0.f);
        m_centreSelection = m_scene->SelectionVersion();
        m_centreRender = render;
        return m_centre;
    }

    std::optional<box3> Editor::InstanceBounds(flecs::entity entity, bool withHung)
    {
        // The entity's own mesh and its parts' (a wall and its torch); with `withHung`, also what
        // hangs under it (a Group's content).
        box3 bounds = box3::empty();
        const flecs::entity_t owner = SceneDocument::OwnerOf(entity).id();
        std::vector<flecs::entity> stack = { entity };
        while (!stack.empty())
        {
            const flecs::entity e = stack.back();
            stack.pop_back();
            if (const auto own = m_viewer.WorldBounds(e))
                bounds = bounds | *own;
            // (A Volume has no mesh: its box.)
            if (const Volume* volume = e.try_get<Volume>(); volume && volume->present && e.has<WorldTransform>())
                bounds = bounds | box3(float3(-0.5f), float3(0.5f)) * e.get<WorldTransform>().value;
            SceneWorld::ForEachChild(e, [&](flecs::entity child) {
                const PartOf* part = child.try_get<PartOf>();
                if (withHung || (part && part->owner == owner))
                    stack.push_back(child);
            });
        }
        if (bounds.isempty())
            return std::nullopt;
        return bounds;
    }

    void Editor::DrawGizmo(const ImVec2& origin, const ImVec2& size)
    {
        ImGuizmo::SetDrawlist();
        const flecs::entity active = m_scene ? m_scene->ActiveInstance() : flecs::entity();
        // Prefab mode's root isn't moved: where it sits is each instance's own.
        const bool rootOnly = InPrefabMode() && m_scene->Selection().size() == 1 && IsPrefabRoot(m_scene->Selection().back());
        // (Nor a game UI element: the UI view moves those. U1.)
        const bool uiElement = active && (active.has<UiRect>() || active.has<Screen>());
        if (!active || rootOnly || uiElement || m_tool == GizmoTool::View || m_scatterTool || m_sculptTool
            || m_sceneGeneration != m_viewer.SceneGeneration())
        {
            if (m_gizmoDragging)
                m_history.EndGesture();
            m_gizmoDragging = m_gizmoHovered = false;
            return;
        }

        SceneDocument& document = m_scene->Document();
        const EditorCamera& camera = m_viewer.Camera();
        float view[16], projection[16];
        GizmoCameraMatrices(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees, size.x / size.y, view, projection);

        // Between drags the gizmo sits on the selection; during one, ImGuizmo moves it. Placements
        // are relative to what each instance hangs under; the gizmo works in the world.
        if (!m_gizmoDragging)
        {
            const SceneDocument::Placement placement = WorldPlacement(document.GetPlacement(active), document.ParentWorld(active));
            const float3 pivot = m_pivotAtCentre ? SelectionCentre() : placement.position;
            // Scaling always happens along the object's own axes, as in Unity.
            ToGizmoMatrix(GizmoFrame(placement, pivot, m_localGizmo || m_tool == GizmoTool::Scale), m_gizmoMatrix);
        }
        const affine3 before = FromGizmoMatrix(m_gizmoMatrix);

        const ImGuizmo::OPERATION operation = m_tool == GizmoTool::Move ? ImGuizmo::TRANSLATE
            : m_tool == GizmoTool::Rotate                              ? ImGuizmo::ROTATE
                                                                       : ImGuizmo::SCALE;
        const ImGuizmo::MODE mode = m_localGizmo || m_tool == GizmoTool::Scale ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
        const float step = m_tool == GizmoTool::Move ? m_snap.move : m_tool == GizmoTool::Rotate ? m_snap.rotate : m_snap.scale;
        const float snap[3] = { step, step, step };
        ImGuizmo::SetOrthographic(false);
        // Each arrow always along its axis's + side (2026-11-03: zoomed in on a Camera, its blue
        // arrow flipped to point backwards): the gizmo's own flipping, which turns an arrow towards the
        // viewer when it points away, is off, so local Z is always the object's forward.
        ImGuizmo::AllowAxisFlip(false);
        ImGuizmo::SetRect(origin.x, origin.y, size.x, size.y);
        // Ctrl snaps to steps; Ctrl+Shift on the move handle is surface snapping instead (below).
        const bool stepSnap = ImGui::GetIO().KeyCtrl && !(m_tool == GizmoTool::Move && ImGui::GetIO().KeyShift);
        ImGuizmo::Manipulate(view, projection, operation, mode, m_gizmoMatrix, nullptr, stepSnap ? snap : nullptr);
        const bool using_ = ImGuizmo::IsUsing();
        m_gizmoHovered = ImGuizmo::IsOver();

        if (using_ && !m_gizmoDragging)
        {
            // A drag begins: remember the selection as it is, so every frame starts from there.
            m_gizmoDragging = true;
            m_gizmoStart = before;
            // Only the selected ones not under another selected one: a child moves with its parent
            // (moving it as well would move it twice).
            m_gizmoTargets.clear();
            m_gizmoParents.clear();
            std::unordered_set<flecs::entity_t> selected;
            for (const std::string& id : m_scene->Selection())
                if (flecs::entity instance = document.Find(id))
                    selected.insert(instance.id());
            for (const std::string& id : m_scene->Selection())
                if (flecs::entity instance = document.Find(id))
                {
                    bool under = false;
                    for (flecs::entity p = SceneWorld::ParentOf(instance); p && !under; p = SceneWorld::ParentOf(p))
                        under = selected.count(p.id()) != 0;
                    if (under)
                        continue;
                    const affine3 parentWorld = document.ParentWorld(instance);
                    const SceneDocument::Placement local = document.GetPlacement(instance);
                    const SceneDocument::Placement world = WorldPlacement(local, parentWorld);
                    m_gizmoTargets.push_back({ id, local, world, instance.id() });   // `after` holds where it began in the world
                    m_gizmoParents.push_back(parentWorld);
                }
            ++m_gesture;
            m_snapHit.reset();
            m_snapIgnore.clear();
            m_snapSince = m_surfaceCounter;
        }
        if (!m_gizmoDragging)
            return;

        affine3 now = FromGizmoMatrix(m_gizmoMatrix);
        // Unity's surface snapping: Ctrl+Shift while moving puts the pivot on the surface under the
        // cursor (traced through what's drawn, so no colliders are needed).
        if (m_tool == GizmoTool::Move && ImGui::GetIO().KeyCtrl && ImGui::GetIO().KeyShift)
            SnapToSurface(origin, size, now);
        std::vector<SetPlacementCommand::Change> changes = m_gizmoTargets;
        for (size_t i = 0; i < changes.size(); ++i)
        {
            // Worked out in the world from where it began (so nothing drifts over a long drag), and
            // stored relative to its parent; `before` is the placement it had, so undo is exact.
            const SceneDocument::Placement world = ApplyGizmo(m_tool, m_gizmoStart, now, m_gizmoTargets[i].after);
            changes[i].after = LocalPlacement(world, m_gizmoParents[i], m_gizmoTargets[i].before.rotationDegrees);
        }
        const char* verb = m_tool == GizmoTool::Move ? "Move" : m_tool == GizmoTool::Rotate ? "Rotate" : "Scale";
        Execute(std::make_unique<SetPlacementCommand>(std::move(changes), m_gesture, verb));   // one undo step per drag
        if (!using_)
        {
            m_gizmoDragging = false;
            m_history.EndGesture();
        }
    }

    void Editor::HandleViewportInput(const ImVec2& origin, const ImVec2& size)
    {
        const ImGuiIO& io = ImGui::GetIO();
        EditorCamera& camera = m_viewer.Camera();
        const float2 delta(io.MouseDelta.x, io.MouseDelta.y);

        // Start a drag (Unity's Scene view: right look, middle pan, Alt+left orbit, Alt+right zoom).
        if (m_drag == Drag::None && m_viewportHovered)
        {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                m_drag = io.KeyAlt ? Drag::Zoom : Drag::Look;
            else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
                m_drag = Drag::Pan;
            else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                if (io.KeyAlt)
                    m_drag = Drag::Orbit;
                else if (m_scatterTool && m_scene)
                {
                    m_drag = Drag::Paint;   // the scatter brush: a stroke
                    BeginBrushStroke();
                }
                else if (m_sculptTool && m_scene)
                {
                    m_drag = Drag::Sculpt;   // sculpting a terrain: a stroke
                    BeginSculptStroke();
                }
                else if (!m_gizmoDragging && !m_gizmoHovered)   // a click on a gizmo handle isn't a pick
                {
                    m_drag = Drag::Click;
                    m_clickStart = io.MousePos;
                    m_pickToggle = io.KeyCtrl;
                    m_pickAdd = io.KeyShift;
                }
            }
            if (io.MouseWheel != 0.f)
                camera.Zoom(io.MouseWheel);
        }

        // Camera drags run on past the screen's edge (the cursor is hidden and locked meanwhile).
        if (m_drag == Drag::Look || m_drag == Drag::Pan || m_drag == Drag::Orbit || m_drag == Drag::Zoom)
            m_wantCursorLock = true;

        switch (m_drag)
        {
        case Drag::Look:
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
                camera.Look(delta);
            else
                m_drag = Drag::None;
            break;
        case Drag::Zoom:
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
                camera.ZoomDrag(delta);
            else
                m_drag = Drag::None;
            break;
        case Drag::Pan:
            if (ImGui::IsMouseDown(ImGuiMouseButton_Middle))
                camera.Pan(delta, size.y);
            else
                m_drag = Drag::None;
            break;
        case Drag::Orbit:
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                camera.Orbit(delta);
            else
                m_drag = Drag::None;
            break;
        case Drag::Click:
        {
            const float dx = io.MousePos.x - m_clickStart.x, dy = io.MousePos.y - m_clickStart.y;
            const bool moved = std::sqrt(dx * dx + dy * dy) >= 4.f * m_scale;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                if (moved && m_scene)
                {
                    m_drag = Drag::Box;   // dragging from empty space: a selection box
                    m_boxMeasured = false;
                    m_boxStartSelection = m_scene->Selection();
                    m_boxShown = m_boxStartSelection;
                    UpdateBoxSelection(origin, size, false);
                }
            }
            else
            {
                // A click: pick what's under the cursor.
                // (A Volume's edge first: nothing else shows where its box is.)
                if (const flecs::entity key = CameraKeyAt(origin, size, m_clickStart))
                    SelectClicked(key);
                else if (const flecs::entity volume = VolumeEdgeAt(origin, size, m_clickStart))
                    SelectClicked(volume);
                else
                {
                    m_viewer.RequestPick(float2((m_clickStart.x - origin.x) / size.x, (m_clickStart.y - origin.y) / size.y));
                    m_pickPending = true;
                }
                m_drag = Drag::None;
            }
            break;
        }
        case Drag::Box:
        {
            const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
            UpdateBoxSelection(origin, size, released);
            if (released)
                m_drag = Drag::None;
            break;
        }
        case Drag::Paint:
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                EndBrushStroke();
                m_drag = Drag::None;
            }
            break;
        case Drag::Sculpt:
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                EndSculptStroke();
                m_drag = Drag::None;
            }
            break;
        case Drag::None:
            break;
        }
    }

    void Editor::ApplyPick()
    {
        const std::optional<Viewer::PickHit> hit = m_viewer.TakePick();
        if (!hit || !m_scene)
            return;
        // A prefab dropped in the Scene: its pivot goes where the ray met a surface.
        if (!m_placePrefab.IsNull())
        {
            const Guid prefab = std::exchange(m_placePrefab, Guid());
            PlacePrefab(prefab, DropPoint(hit->origin, hit->direction, hit->hit, hit->distance));
            return;
        }
        // A material dropped in the Scene: the part of the instance under the cursor gets it.
        if (!m_dropMaterial.IsNull())
        {
            const Guid material = std::exchange(m_dropMaterial, Guid());
            // A decal's material (on a Decal shader) dropped on a surface makes a Decal there, facing
            // into the surface, with a random turn about the way it projects, so the same grime dropped
            // again and again doesn't repeat (decals D2; "fast placement in the editor would be
            // nice early"). Shift held: upright.
            MaterialAsset asset;
            std::string error;
            const SurfaceShader* shader = m_viewer.ReadMaterial(material, asset, error) ? m_viewer.SurfaceShaders().Find(asset.shader) : nullptr;
            if (shader && shader->header.model == ShadingModel::Decal)
            {
                if (!hit->hit)
                {
                    donut::log::info("%s was dropped on nothing: drop it on a surface to put a decal there.", m_viewer.AssetPath(material).c_str());
                    return;
                }
                const float turn = m_dropUpright ? 0.f : float(std::rand() % 360);
                CreatePlainObject(DecalObject(material),
                    DecalPlacementOn(hit->origin + hit->direction * hit->distance, hit->normal, turn));
                return;
            }
            AssignDroppedMaterial(material, hit->instance, hit->slot);
            return;
        }
        if (!m_pickPending)
            return;
        m_pickPending = false;
        SelectClicked(hit->instance);
    }

    void Editor::SelectClicked(flecs::entity instance)
    {
        std::vector<std::string> selection = m_scene->Selection();
        if (instance)
        {
            // Unity's prefab picking: a click selects the instance placed in the scene (a wall);
            // clicking again on it (or with it or one of its parts selected) selects the part under
            // the cursor (its torch).
            const SceneDocument& document = m_scene->Document();
            const flecs::entity owner = SceneDocument::OwnerOf(instance);
            const std::string ownerId = document.AddressOf(owner);
            std::string id = ownerId;
            if (SceneDocument::IsPart(instance) && !selection.empty()
                && (selection.back() == ownerId || selection.back().rfind(ownerId + "/", 0) == 0))
                id = document.AddressOf(instance);
            auto it = std::find(selection.begin(), selection.end(), id);
            if (m_pickToggle)
            {
                if (it != selection.end())
                    selection.erase(it);   // Ctrl+click on a selected instance deselects it
                else
                    selection.push_back(id);
            }
            else if (m_pickAdd)
            {
                if (it != selection.end())
                    selection.erase(it);
                selection.push_back(id);   // Shift+click adds it (and makes it the active one)
            }
            else
                selection = { id };
            if (!m_pickAdd)
                m_rangeAnchor = id;   // where a Shift+click in the Hierarchy starts its range
            m_scrollHierarchyToActive = true;
        }
        else if (!m_pickToggle && !m_pickAdd)
        {
            selection.clear();   // clicking empty space (or the stage) deselects
            m_inspectedAssetPath.clear();   // an asset shown in the Inspector too, as in Unity
        }
        Execute(std::make_unique<SelectCommand>(std::move(selection)));
    }

    void Editor::UpdateBoxSelection(const ImVec2& origin, const ImVec2& size, bool released)
    {
        if (!m_scene)
            return;
        const EditorCamera& camera = m_viewer.Camera();
        // Each instance's rectangle on screen, measured once when the box starts (again only if
        // the camera moves meanwhile), so the selection can follow the box every frame even
        // with 100,000 instances.
        if (!m_boxMeasured || any(camera.Position() != m_boxCameraPosition) || any(camera.Forward() != m_boxCameraForward))
        {
            m_boxCandidates.clear();
            for (flecs::entity instance : m_scene->Document().InstancesInOrder())
            {
                if (!SceneWorld::ActiveInHierarchy(instance))
                    continue;   // not drawn, so not caught by the box (as in Unity)
                const std::optional<box3> bounds = InstanceBounds(instance, false);   // a Group has none: not boxed
                BoxCandidate candidate;
                if (bounds && ProjectBox(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees,
                                  float2(size.x, size.y), *bounds, candidate.min, candidate.max))
                {
                    candidate.id = instance.get<InstanceInfo>().id;
                    m_boxCandidates.push_back(std::move(candidate));
                }
            }
            m_boxCameraPosition = camera.Position();
            m_boxCameraForward = camera.Forward();
            m_boxMeasured = true;
        }

        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const float2 rectMin(std::min(m_clickStart.x, mouse.x) - origin.x, std::min(m_clickStart.y, mouse.y) - origin.y);
        const float2 rectMax(std::max(m_clickStart.x, mouse.x) - origin.x, std::max(m_clickStart.y, mouse.y) - origin.y);

        // Unity's modifiers: Shift adds to the selection, Ctrl takes away; neither replaces it.
        std::vector<std::string> selection = (m_pickAdd || m_pickToggle) ? m_boxStartSelection : std::vector<std::string>();
        std::unordered_set<std::string> selected(selection.begin(), selection.end());
        for (const BoxCandidate& candidate : m_boxCandidates)
        {
            if (candidate.min.x > rectMax.x || candidate.max.x < rectMin.x || candidate.min.y > rectMax.y || candidate.max.y < rectMin.y)
                continue;
            if (m_pickToggle)
                selected.erase(candidate.id);
            else if (selected.insert(candidate.id).second)
                selection.push_back(candidate.id);
        }
        if (m_pickToggle)
            std::erase_if(selection, [&](const std::string& id) { return !selected.count(id); });

        if (!released)
        {
            // While dragging, show it without recording anything.
            if (selection != m_boxShown)
            {
                m_scene->SetSelection(selection);
                m_boxShown = std::move(selection);
            }
            return;
        }
        // Released: one undo step, from the selection before the box to this one.
        m_scene->SetSelection(m_boxStartSelection);
        Execute(std::make_unique<SelectCommand>(std::move(selection)));
        m_boxCandidates.clear();
        m_boxMeasured = false;
    }

    void Editor::SendOutline()
    {
        // The viewer outlines entities; the selection is instance IDs. Translate only when either
        // side changed (selection, instances added or removed, a reload).
        const uint64_t selection = m_scene ? m_scene->SelectionVersion() : 0;
        const uint64_t structure = m_scene ? m_scene->Document().StructureVersion() + m_scene->World().StructureVersion() : 0;
        const uint32_t thickness = uint32_t(std::lround(2.f * m_scale));
        if (selection == m_outlineSelection && structure == m_outlineStructure && m_sceneGeneration == m_outlineGeneration)
        {
            m_viewer.SetOutlined({}, m_outlineVersion, thickness);   // unchanged: the viewer keeps its list
            return;
        }
        m_outlineSelection = selection;
        m_outlineStructure = structure;
        m_outlineGeneration = m_sceneGeneration;
        // Each selected instance with everything under it (its parts, and what hangs under it), as
        // Unity outlines a selected object's children.
        std::vector<flecs::entity_t> entities;
        if (m_scene)
            for (const std::string& id : m_scene->Selection())
                if (flecs::entity instance = m_scene->Document().Find(id))
                {
                    std::vector<flecs::entity> stack = { instance };
                    while (!stack.empty())
                    {
                        const flecs::entity e = stack.back();
                        stack.pop_back();
                        entities.push_back(e.id());
                        SceneWorld::ForEachChild(e, [&](flecs::entity child) { stack.push_back(child); });
                    }
                }
        m_viewer.SetOutlined(entities, ++m_outlineVersion, thickness);
    }
}

// RayEngine - placing on surfaces in the Scene panel (Milestone 1, step 8c): a prefab dragged in
// from the Explorer follows the cursor on the surface under it before it is dropped (as in Unity);
// Ctrl+Shift while dragging the move handle puts the selection's pivot on the surface under the
// cursor (Unity's surface snapping); and the scatter brush paints prefabs onto surfaces. All three
// trace rays through the renderer's acceleration structure (Viewer::RequestSurfaceHits) that pass
// through what is being placed, so nothing needs colliders and nothing lands on itself.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "editor/PlacementEdits.h"
#include "scene/SceneFiles.h"

#include <donut/core/log.h>

#include <imgui_internal.h>   // docking the Scatter panel beside the Inspector

#include <algorithm>
#include <cmath>
#include <unordered_set>

using namespace donut;
using namespace donut::math;

namespace ray
{
    // Rays sent for one dab of the brush (besides the one at its centre).
    static constexpr size_t kBrushSamples = 96;

    uint64_t Editor::RequestSurface(SurfaceUse use, std::vector<float2> points, std::vector<flecs::entity_t> ignore)
    {
        Viewer::SurfaceQuery query;
        query.id = (uint64_t(use) << 56) | ++m_surfaceCounter;
        query.points = std::move(points);
        query.ignore = std::move(ignore);
        const uint64_t id = query.id;
        m_viewer.RequestSurfaceHits(std::move(query));
        return id;
    }

    void Editor::TakeSurfaceAnswers()
    {
        std::optional<Viewer::SurfaceAnswer> answer = m_viewer.TakeSurfaceHits();
        if (!answer || answer->hits.empty())
            return;
        std::vector<SurfacePoint> hits;
        hits.reserve(answer->hits.size());
        for (const Viewer::PickHit& hit : answer->hits)
            hits.push_back({ hit.hit, hit.origin, hit.direction, hit.distance, hit.normal, hit.instance });
        switch (SurfaceUse(answer->id >> 56))
        {
        case SurfaceUse::Preview:
            if (!m_previewId.empty() && m_scene)
                if (const flecs::entity preview = m_scene->Document().FindInstance(m_previewId))
                {
                    const SurfacePoint& hit = hits[0];
                    SceneDocument::Placement placement = m_scene->Document().GetPlacement(preview);
                    placement.position = DropPoint(hit.origin, hit.direction, hit.hit, hit.distance);
                    m_scene->Document().SetPlacement(preview, placement);
                    m_previewPlaced = true;
                }
            break;
        case SurfaceUse::Snap:
            if ((answer->id & 0x00FFFFFFFFFFFFFFull) > m_snapSince)
                m_snapHit = hits[0];
            break;
        case SurfaceUse::Brush:
            ApplyBrush(answer->id, hits);
            break;
        }
    }

    // ---- The drag preview -----------------------------------------------------------------------

    void Editor::UpdateDragPreview(const Guid& prefab, const float2& uv)
    {
        SceneDocument& document = m_scene->Document();
        flecs::entity preview = m_previewId.empty() ? flecs::entity() : document.FindInstance(m_previewId);
        if (preview && m_previewPrefab != prefab)
        {
            document.RemoveInstance(preview);
            preview = flecs::entity();
        }
        if (!preview)
        {
            // A real instance (Unity's is too: it shows in the Hierarchy while dragged), but not a
            // step in the history: the drop makes the one undoable placement.
            float3 origin, direction;
            m_viewer.ViewportRay(uv, origin, direction);
            preview = document.AddInstance(prefab, DropPoint(origin, direction, false, 0.f));
            if (!preview)
                return;
            m_previewId = document.AddressOf(preview);
            m_previewPrefab = prefab;
            m_previewPlaced = false;
            m_previewEntities = DrawnEntities(preview);
        }
        // Where the cursor's ray meets a surface, passing through the preview itself.
        RequestSurface(SurfaceUse::Preview, { uv }, m_previewEntities);
    }

    void Editor::EndDragPreview(bool place)
    {
        if (m_previewId.empty())
            return;
        const Guid prefab = m_previewPrefab;
        float3 position(0.f);
        bool found = false;
        if (m_scene)
            if (const flecs::entity preview = m_scene->Document().FindInstance(m_previewId))
            {
                position = m_scene->Document().GetPlacement(preview).position;
                found = true;
                m_scene->Document().RemoveInstance(preview);
            }
        m_previewId.clear();
        m_previewEntities.clear();
        m_previewPrefab = Guid();
        if (place && found)
            PlacePrefab(prefab, position);   // the one undo step, selected, as Unity
    }

    // ---- Surface snapping (Ctrl+Shift on the move handle) ---------------------------------------

    void Editor::SnapToSurface(const ImVec2& origin, const ImVec2& size, affine3& now)
    {
        if (m_snapIgnore.empty())
        {
            // What moves passes through the rays (so it can't land on itself): the selection,
            // with its parts and what hangs under it.
            std::unordered_set<flecs::entity_t> seen;
            for (const std::string& id : m_scene->Selection())
                if (const flecs::entity entity = m_scene->Document().Find(id))
                    for (const flecs::entity_t drawn : DrawnEntities(entity))
                        if (seen.insert(drawn).second)
                            m_snapIgnore.push_back(drawn);
            if (m_snapIgnore.empty())
                m_snapIgnore.push_back(0);   // (computed once per drag)
        }
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        RequestSurface(SurfaceUse::Snap, { float2((mouse.x - origin.x) / size.x, (mouse.y - origin.y) / size.y) }, m_snapIgnore);
        if (m_snapHit && m_snapHit->hit)
            now.m_translation = m_snapHit->Position();
    }

    // ---- The scatter brush ----------------------------------------------------------------------

    void Editor::SetScatterTool(bool on)
    {
        if (on && InPrefabMode())
        {
            log::warning("The scatter brush works in the scene, not in prefab mode.");
            return;
        }
        if (on && !m_scatterTool)
            m_focusScatterPanel = true;
        if (on)
            SetSculptTool(false);
        m_scatterTool = on;
        if (!on && m_drag == Drag::Paint)
        {
            EndBrushStroke();
            m_drag = Drag::None;
        }
    }

    void Editor::UpdateScatterBrush(const ImVec2& origin, const ImVec2& size)
    {
        if (!m_scatterTool || !m_scene || ImGui::GetDragDropPayload())
            return;   // (a prefab being dragged in uses the rays meanwhile)
        if (InPrefabMode())
        {
            SetScatterTool(false);
            return;
        }
        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 mouse = io.MousePos;
        const bool inside = mouse.x >= origin.x && mouse.y >= origin.y && mouse.x < origin.x + size.x && mouse.y < origin.y + size.y;
        const bool painting = m_drag == Drag::Paint;
        if (!inside && !painting)
            return;

        // The circle: as big on screen as the radius is at the surface under the cursor.
        const float distance = m_brushCentre && m_brushCentre->hit ? m_brushCentre->distance : 10.f;
        m_brushPixels = std::max(2.f, BrushPixels(m_scatter.radius, distance, m_viewer.Camera().verticalFovDegrees, size.y));
        const bool erase = painting ? m_brushErase : io.KeyShift;
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImU32 colour = erase ? IM_COL32(230, 90, 80, 255) : kEditorAccent;
        drawList->AddCircle(mouse, m_brushPixels, colour, 0, 2.f * m_scale);
        drawList->AddCircleFilled(mouse, 2.f * m_scale, colour);

        // A dab's rays wait for their answer: asking again meanwhile would replace them before they
        // are traced (one request at a time; see Viewer::RequestSurfaceHits). Given up after a while
        // (the scene was reloaded, say).
        if (m_brushDabId != 0 && ImGui::GetTime() - m_brushDabAsked < 0.5)
            return;
        m_brushDabId = 0;
        // A dab when the stroke starts, when the cursor has moved a quarter of the circle, and a few
        // times a second while it's held still (so a spot fills up to the density).
        const float2 uv((mouse.x - origin.x) / size.x, (mouse.y - origin.y) / size.y);
        bool dab = false;
        if (painting)
        {
            const double now = ImGui::GetTime();
            const float moved = length(float2(mouse.x, mouse.y) - m_brushLastDab);
            if (m_brushDabs == 0 || moved >= m_brushPixels * 0.25f || now - m_brushDabTime > 0.12)
            {
                dab = true;
                m_brushLastDab = float2(mouse.x, mouse.y);
                m_brushDabTime = now;
                ++m_brushDabs;
            }
        }
        std::vector<float2> points = { uv };
        if (dab && !erase)
            for (const float2& p : DiskPoints(kBrushSamples, m_scatterRandom))
                points.push_back(uv + float2(p.x * m_brushPixels / size.x, p.y * m_brushPixels / size.y));
        const uint64_t id = RequestSurface(SurfaceUse::Brush, std::move(points), {});
        if (dab)
        {
            m_brushDabId = id;
            m_brushDabAsked = ImGui::GetTime();
        }
    }

    void Editor::ApplyBrush(uint64_t id, const std::vector<SurfacePoint>& hits)
    {
        m_brushCentre = hits[0];
        if (id != m_brushDabId)
            return;
        m_brushDabId = 0;   // answered: the next dab can go
        if (m_drag != Drag::Paint || !m_scene || !hits[0].hit)
            return;
        SceneDocument& document = m_scene->Document();
        const float3 centre = hits[0].Position();
        const std::unordered_set<Guid> brushPrefabs(m_scatter.prefabs.begin(), m_scatter.prefabs.end());
        if (brushPrefabs.empty())
            return;

        // The brush's prefabs already placed, and those inside the circle.
        std::vector<float3> existing;
        std::vector<std::string> inCircle;
        for (const flecs::entity line : document.InstancesInOrder())
        {
            const InstanceInfo& info = line.get<InstanceInfo>();
            if (!brushPrefabs.count(info.prefab))
                continue;
            const float3 position = document.WorldOf(line).m_translation;
            if (length(position - centre) <= m_scatter.radius + m_scatter.spacing)
                existing.push_back(position);
            if (length(position - centre) <= m_scatter.radius)
                inCircle.push_back(info.id);
        }
        if (m_brushErase)
        {
            if (!inCircle.empty())
                Execute(std::make_unique<ScatterStrokeCommand>(std::move(inCircle), m_brushGesture));
            return;
        }
        // Surface points, leaving out those on the brush's own instances (no rocks on rocks).
        std::vector<ScatterHit> surface;
        for (size_t i = 1; i < hits.size(); ++i)
        {
            const SurfacePoint& hit = hits[i];
            if (!hit.hit)
                continue;
            if (hit.instance)
            {
                const flecs::entity owner = SceneDocument::OwnerOf(hit.instance);
                if (owner && owner.has<InstanceInfo>() && brushPrefabs.count(owner.get<InstanceInfo>().prefab))
                    continue;
            }
            surface.push_back({ hit.Position(), hit.normal });
        }
        std::vector<ScatterPlacement> chosen = ChooseScatter(m_scatter, centre, surface, existing, m_scatterRandom);
        if (!chosen.empty())
            Execute(std::make_unique<ScatterStrokeCommand>(std::move(chosen), m_brushParent, m_brushGesture));
    }

    void Editor::BeginBrushStroke()
    {
        m_brushErase = ImGui::GetIO().KeyShift;
        m_brushDabs = 0;
        m_brushDabId = 0;
        m_brushGesture = ++m_gesture;
        m_brushParent.clear();
        if (m_scatter.prefabs.empty())
            log::warning("The scatter brush has no prefabs: drop some on its list in the Scatter panel.");
        // Painted into the selected Group, if one is selected.
        if (!m_brushErase && !m_scene->Selection().empty())
            if (const flecs::entity active = m_scene->Document().Find(m_scene->Selection().back()))
                if (!SceneDocument::IsPart(active) && active.get<InstanceInfo>().prefab == BuiltinPrefabGuid(kGroupPrefab))
                    m_brushParent = m_scene->Selection().back();
    }

    void Editor::EndBrushStroke()
    {
        m_history.EndGesture();
        m_brushDabId = 0;
    }

    void Editor::DrawScatterPanel()
    {
        if (!m_scatterTool)
            return;
        // First shown beside the Inspector (a tab in its panel), later where it was left.
        if (ImGuiWindow* inspector = ImGui::FindWindowByName("Inspector"); inspector && inspector->DockId)
            ImGui::SetNextWindowDockID(inspector->DockId, ImGuiCond_FirstUseEver);
        if (std::exchange(m_focusScatterPanel, false))
            ImGui::SetNextWindowFocus();
        bool open = true;
        const bool visible = ImGui::Begin("Scatter", &open, kPanelFlags);
        if (!open)
            SetScatterTool(false);
        if (!visible)
        {
            ImGui::End();
            return;
        }
        ImGui::TextWrapped("Left-drag in the Scene paints the prefabs below onto surfaces; Shift+drag erases them (only these "
                           "prefabs). B or the toolbar's Scatter button switches the brush; Q, W, E or R go back to the other tools.");
        ImGui::Spacing();

        if (widgets::ComponentHeader("Prefabs"))
        {
            // The list: drop prefabs from the Explorer on it, or add with the picker.
            ImGui::BeginChild("prefabs", ImVec2(-FLT_MIN, std::max(3, int(m_scatter.prefabs.size()) + 1) * ImGui::GetFrameHeightWithSpacing()),
                ImGuiChildFlags_Borders);
            int remove = -1;
            for (size_t i = 0; i < m_scatter.prefabs.size(); ++i)
            {
                ImGui::PushID(int(i));
                const std::string path = m_viewer.AssetPath(m_scatter.prefabs[i]);
                ImGui::TextColored(kPrefabTextColour, "%s", path.empty() ? "Missing prefab" : ToUtf8(FromUtf8(path).stem()).c_str());
                ImGui::SetItemTooltip("%s", path.c_str());
                ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - ImGui::GetFrameHeight());
                if (ImGui::SmallButton("x"))
                    remove = int(i);
                ImGui::SetItemTooltip("Take it off the list");
                ImGui::PopID();
            }
            if (m_scatter.prefabs.empty())
                ImGui::TextDisabled("Drop prefabs here from the Explorer.");
            ImGui::EndChild();
            if (remove >= 0)
                m_scatter.prefabs.erase(m_scatter.prefabs.begin() + remove);
            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
                {
                    const std::string path(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                    const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(path) : nullptr;
                    if (record && record->type == AssetType::Prefab)
                    {
                        if (std::find(m_scatter.prefabs.begin(), m_scatter.prefabs.end(), record->guid) == m_scatter.prefabs.end())
                            m_scatter.prefabs.push_back(record->guid);
                    }
                    else
                        log::warning("%s isn't a prefab: the scatter brush paints prefabs.", path.c_str());
                }
                ImGui::EndDragDropTarget();
            }
            if (ImGui::Button("Add Prefab..."))
            {
                m_pickerFilter[0] = 0;
                ImGui::OpenPopup("scatterPicker");
            }
            if (const std::optional<Guid> picked = PrefabPicker("scatterPicker", Guid()))
                if (std::find(m_scatter.prefabs.begin(), m_scatter.prefabs.end(), *picked) == m_scatter.prefabs.end())
                    m_scatter.prefabs.push_back(*picked);
            ImGui::TextDisabled("Each instance is one of these, picked at random.");
        }

        if (widgets::ComponentHeader("Brush") && widgets::BeginProperties("brush"))
        {
            auto number = [&](const char* label, float* value, float speed, float lo, float hi, const char* format, const char* tip) {
                widgets::PropertyLabel(label);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", tip);
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::DragFloat((std::string("##") + label).c_str(), value, speed, lo, hi, format, ImGuiSliderFlags_AlwaysClamp);
            };
            number("Radius", &m_scatter.radius, 0.05f, 0.1f, 100.f, "%.2f m", "The brush's size. [ and ] change it too.");
            number("Density", &m_scatter.density, 0.01f, 0.01f, 50.f, "%.2f per m2",
                "How many instances per square metre the brush fills its circle up to. Painting over a full spot adds nothing.");
            number("Spacing", &m_scatter.spacing, 0.01f, 0.f, 20.f, "%.2f m", "The least distance between two instances' pivots.");
            widgets::PropertyLabel("Scale");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Each instance gets a size picked at random between these two.");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::DragFloatRange2("##scale", &m_scatter.scaleMin, &m_scatter.scaleMax, 0.01f, 0.01f, 100.f, "%.2f", "%.2f",
                ImGuiSliderFlags_AlwaysClamp);
            widgets::PropertyLabel("Random Turn");
            ImGui::Checkbox("##yaw", &m_scatter.randomYaw);
            ImGui::SetItemTooltip("Each instance turned at random about its up axis.");
            widgets::PropertyLabel("Align to Surface");
            ImGui::Checkbox("##align", &m_scatter.alignToSurface);
            ImGui::SetItemTooltip("Each instance's up along the surface (rocks on a slope lean with it); off: upright.");
            widgets::EndProperties();
        }

        ImGui::Spacing();
        std::string into = "the top level of the scene";
        if (m_scene && !m_scene->Selection().empty())
            if (const flecs::entity active = m_scene->Document().Find(m_scene->Selection().back()))
                if (!SceneDocument::IsPart(active) && active.get<InstanceInfo>().prefab == BuiltinPrefabGuid(kGroupPrefab))
                    into = "the Empty " + SceneDocument::NameOf(active);
        ImGui::TextWrapped("Paints into %s. Select an Empty first to paint into it.", into.c_str());
        ImGui::TextDisabled("Each stroke is one undo step.");
        ImGui::End();
    }
}

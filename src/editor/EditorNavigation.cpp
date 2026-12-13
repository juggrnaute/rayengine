// RayEngine - AI navigation in the editor (docs/plans/navigation.md, N1): View > Navigation, a window
// with the project's agent types (the sizes of things that walk, saved in Project.json) and, while it's
// open, the navigation mesh of the type chosen drawn over the Scene panel: the walkable ground near the
// camera, filled faintly and outlined. While playing, the game's own (built at Play); otherwise a view
// of it near the camera, made again a second after colliders stop moving (Viewer::ShownNavigation).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "editor/EditorWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr float kDrawRadius = 60.f;         // metres around the camera drawn
        constexpr size_t kMostPolygons = 20000;     // past this many, the rest left out (ImGui draws them all on the CPU)
        constexpr ImU32 kFill = IM_COL32(70, 170, 235, 55);
        constexpr ImU32 kEdge = IM_COL32(110, 200, 255, 150);
    }

    void Editor::DrawNavigationWindow()
    {
        if (!m_showNavigation)
            return;
        ImGui::SetNextWindowSize(ImVec2(420.f * m_scale, 360.f * m_scale), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Navigation###Navigation", &m_showNavigation))
        {
            ImGui::End();
            return;
        }
        // Whether the project uses navigation at all (off: nothing built, in the editor or the game).
        bool enabled = m_viewer.NavigationEnabled();
        ImGui::BeginDisabled(m_viewer.ProjectFolder().empty() || m_playing);
        if (ImGui::Checkbox("Use Navigation", &enabled))
            m_viewer.SetNavigationEnabled(enabled);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Navigation meshes, so characters can find paths: shown here near the camera, and built for the "
                              "game when it plays. Off, nothing is built, in the editor or the game, and nothing is spent on "
                              "it: leave it off unless something in the game walks by itself. Saved in the project.");
        if (!enabled)
        {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("%s", m_viewer.ProjectFolder().empty() ? "No project open."
                                      : "Off: this project builds no navigation, in the editor or the game.");
            ImGui::PopTextWrapPos();
            ImGui::End();
            return;
        }
        const NavWorld* nav = m_viewer.ShownNavigation();
        std::vector<NavAgentType> types = m_viewer.NavAgentTypes();
        m_navigationType = std::clamp(m_navigationType, 0, std::max(0, int(types.size()) - 1));

        // Which type's mesh is drawn, and how far it has got.
        ImGui::TextUnformatted("Show");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160.f * m_scale);
        if (ImGui::BeginCombo("##shown", types.empty() ? "" : types[size_t(m_navigationType)].name.c_str()))
        {
            for (size_t i = 0; i < types.size(); ++i)
                if (ImGui::Selectable(types[i].name.c_str(), int(i) == m_navigationType))
                    m_navigationType = int(i);
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Whose walkable ground is drawn over the Scene panel: each agent type has its own.");
        if (!nav || !nav->Running())
            ImGui::TextDisabled(m_viewer.ProjectFolder().empty() ? "No project open." : "Nothing to walk on: no Collider or Terrain in the scene.");
        else if (const NavMesh* mesh = nav->Mesh(size_t(m_navigationType)))
        {
            char status[160];
            std::snprintf(status, sizeof status, "%s: %zu of %zu tiles built, %zu polygons%s", m_playing ? "Playing" : "Near the camera",
                nav->TilesBuilt(), nav->TilesTotal(), mesh->PolygonCount(), nav->Ready() ? "" : "...");
            ImGui::TextDisabled("%s", status);
        }

        // The agent types (Project.json): each a size of thing that walks.
        ImGui::SeparatorText("Agent Types");
        bool changed = false;
        int remove = -1;
        if (ImGui::BeginTable("##types", 7, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
        {
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 2.f);
            ImGui::TableSetupColumn("Radius", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("Height", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("Step", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("Slope", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("Water", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < types.size(); ++i)
            {
                NavAgentType& type = types[i];
                ImGui::PushID(int(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                char name[64];
                std::snprintf(name, sizeof name, "%s", type.name.c_str());
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputText("##name", name, sizeof name);
                ImGui::SetItemTooltip("What code and the NavAgent component call it.");
                if (ImGui::IsItemDeactivatedAfterEdit() && name[0] && type.name != name)
                {
                    type.name = name;
                    changed = true;
                }
                auto number = [&](const char* id, float& value, float speed, float lo, float hi, const char* format, const char* tip) {
                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    // (Applied when let go: each change builds the meshes again.)
                    ImGuiStorage* storage = ImGui::GetStateStorage();
                    const ImGuiID key = ImGui::GetID(id);
                    float pending = storage->GetFloat(key, value);
                    ImGui::DragFloat(id, &pending, speed, lo, hi, format, ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SetItemTooltip("%s", tip);
                    if (ImGui::IsItemDeactivatedAfterEdit() && pending != value)
                    {
                        value = pending;
                        changed = true;
                    }
                    else if (!ImGui::IsItemActive())
                        pending = value;
                    storage->SetFloat(key, pending);
                };
                number("##radius", type.radius, 0.01f, 0.05f, 10.f, "%.2f m",
                    "Metres: how close to a wall its middle comes (its Character's Radius).");
                number("##height", type.height, 0.01f, 0.1f, 20.f, "%.2f m", "Metres: the headroom it needs (its Character's Height).");
                number("##step", type.stepHeight, 0.01f, 0.f, 5.f, "%.2f m",
                    "Metres: the highest step or kerb it walks up (its Character's Step Height).");
                number("##slope", type.maxSlope, 0.5f, 0.f, 89.f, "%.0f\xC2\xB0",
                    "Degrees: the steepest ground it walks on (its Character's Max Slope).");
                number("##water", type.maxWaterDepth, 0.01f, 0.f, 100.f, type.maxWaterDepth > 0.f ? "%.2f m" : "any",
                    "Metres: the deepest water it walks through; its paths keep out of water deeper than this. "
                    "0 (any): water doesn't stop it, and it walks the ground under a Water like any other ground.");
                ImGui::TableNextColumn();
                ImGui::BeginDisabled(types.size() <= 1);
                if (ImGui::SmallButton("x"))
                    remove = int(i);
                ImGui::EndDisabled();
                ImGui::SetItemTooltip("Remove this agent type (a project keeps at least one).");
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (remove >= 0)
        {
            types.erase(types.begin() + remove);
            changed = true;
        }
        if (ImGui::Button("Add Agent Type"))
        {
            NavAgentType added;
            added.name = "Agent " + std::to_string(types.size() + 1);
            types.push_back(added);
            changed = true;
        }
        ImGui::SetItemTooltip("Another size of thing that walks: it gets a navigation mesh of its own (each one's build time and "
                              "memory are added).");
        if (changed && !m_viewer.ProjectFolder().empty())
            m_viewer.SetNavAgentTypes(std::move(types));
        ImGui::End();
    }

    void Editor::DrawNavigation(const ImVec2& origin, const ImVec2& size)
    {
        if (!m_showNavigation || size.x < 1.f || size.y < 1.f)
            return;
        const NavWorld* nav = m_viewer.ShownNavigation();
        const NavMesh* mesh = nav ? nav->Mesh(size_t(std::max(m_navigationType, 0))) : nullptr;
        if (!mesh)
            return;
        const EditorCamera& camera = m_viewer.Camera();
        const float3 eye = camera.Position();
        const float3 f = normalize(camera.Forward());
        const float3 r = normalize(cross(f, camera.Up()));
        const float3 u = cross(r, f);
        const float tanHalf = std::tan(radians(camera.verticalFovDegrees) * 0.5f);
        const float aspect = size.x / size.y;
        constexpr float kNear = 0.05f;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        size_t drawn = 0;
        ImVec2 points[8];
        mesh->ForEachPolygon(eye, kDrawRadius, [&](const float3* corners, int count) {
            if (drawn >= kMostPolygons)
                return;
            for (int i = 0; i < count; ++i)
            {
                // A little above the ground, so it isn't lost in it.
                const float3 d = corners[i] + float3(0.f, 0.05f, 0.f) - eye;
                const float3 v(dot(d, r), dot(d, u), dot(d, f));
                if (v.z < kNear)
                    return;   // (any corner behind the camera: left out rather than drawn wrong)
                points[i] = ImVec2(origin.x + (0.5f + 0.5f * v.x / (v.z * tanHalf * aspect)) * size.x,
                    origin.y + (0.5f - 0.5f * v.y / (v.z * tanHalf)) * size.y);
            }
            draw->AddConvexPolyFilled(points, count, kFill);
            draw->AddPolyline(points, count, kEdge, ImDrawFlags_Closed, 1.f * m_scale);
            ++drawn;
        });
        // While playing: where each Nav Agent is headed (its next corners), a line and a dot at its end.
        if (const GameRuntime* runtime = m_viewer.Runtime(); runtime && runtime->Playing())
        {
            std::vector<std::vector<float3>> paths;
            runtime->NavAgentPaths(paths);
            const auto place = [&](const float3& point, ImVec2& out) {
                const float3 d = point + float3(0.f, 0.1f, 0.f) - eye;
                const float3 v(dot(d, r), dot(d, u), dot(d, f));
                if (v.z < kNear)
                    return false;
                out = ImVec2(origin.x + (0.5f + 0.5f * v.x / (v.z * tanHalf * aspect)) * size.x,
                    origin.y + (0.5f - 0.5f * v.y / (v.z * tanHalf)) * size.y);
                return true;
            };
            const ImU32 colour = IM_COL32(255, 200, 60, 230);
            for (const std::vector<float3>& path : paths)
            {
                ImVec2 from, to;
                for (size_t i = 1; i < path.size(); ++i)
                    if (place(path[i - 1], from) && place(path[i], to))
                        draw->AddLine(from, to, colour, 2.f * m_scale);
                if (place(path.back(), to))
                    draw->AddCircleFilled(to, 4.f * m_scale, colour);
            }
        }
        draw->PopClipRect();
    }
}
